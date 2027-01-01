/*
**	Definitive Edition: Loads the models that a match will need before they appear for the first time.
**
**	Without this an object reads all its models, also the damaged ones, in the logic frame in which the first one of its kind is created. That
**	stopped the picture for 50 to 250 ms for every new building.
**
**	All computers of a match must calculate the same, although each of them loads at another time. That is why nothing is done here that
**	remembers the order: a model is only created ahead if its file is the only one that defines the names in it. The few files of the game that
**	share names are only fetched from the disk; the first object that needs them creates their models, as before.
*/
#include "W3DDevice/GameClient/W3DLoadAhead.h"

#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Definitive/Diagnostics/Stalls.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Image.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/hanim.h"
#include "WW3D2/modelahead.h"
#include "WW3D2/textureloader.h"
#include "WWLib/ffactory.h"
#include "WWLib/WWFILE.h"

#include <dxgi1_4.h>

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <set>
#include <string>
#include <vector>

namespace W3DLoadAhead
{

namespace
{

struct Item
{
	enum Kind { MODEL, SKELETON, ANIMATION } kind;
	std::string name;
};
std::deque<Item> s_items; // in the order in which they will be needed
std::set<std::pair<Item::Kind, std::string> > s_known;
std::set<std::string> s_files, s_textures;
Bool s_inPieces = false; // the first item is a model of which only a part is there
size_t s_created = 0, s_left = 0;
double s_time = 0.0, s_longest = 0.0;
size_t s_pictures = 0; // bytes
Bool s_running = false;
UINT64 s_usedAtStart = 0, s_limit = 0; // graphics memory

// Files that define the same names with a different content: which one counts depends on which one is read first.
const char *const SHARED[] = { "cbmilitdckcrnrd", "cbmilitdckcrnrdk", "cbmilitdckfllrd", "cbmilitdckfllrdk", "cbtsmlrtl03_dsn", "cbtsmlrtl03_dsng",
	"cvbaiktransnr_d", "cvbaiktransnr_d1", "cvbaiktransnr_d2", "pscarrapt_d", "pscarrapt_d1", "ubscudstrm_da3n", "ubscudstrm_da3ns",
	"ubscudstrm_ea3n", "ubscudstrm_ea3ns", "uvcombikejacker", "uvcombikejacker_d", "uvcombikejacker_r", "uvcombiketunfan", "uvcombiketunfan_d",
	"uvcombiketunfan_r" };

std::string lower(const char *name)
{
	std::string s(name);
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}

double now()
{
	LARGE_INTEGER count, frequency;
	QueryPerformanceCounter(&count);
	QueryPerformanceFrequency(&frequency);
	return count.QuadPart * 1000.0 / frequency.QuadPart;
}

// The graphics memory that this program uses, and what Windows allows it. Of several graphics cards the one that it uses counts.
Bool videoMemory(UINT64 &used, UINT64 &budget)
{
	static std::vector<IDXGIAdapter3 *> adapters;
	if (adapters.empty())
	{
		IDXGIFactory1 *factory = nullptr;
		if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))))
			return false;
		IDXGIAdapter1 *adapter = nullptr;
		for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i)
		{
			IDXGIAdapter3 *a = nullptr;
			if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void **>(&a))))
				adapters.push_back(a); // for the whole run
			adapter->Release();
		}
		factory->Release();
	}
	used = budget = 0;
	for (IDXGIAdapter3 *a : adapters)
	{
		DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
		if (SUCCEEDED(a->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) && info.CurrentUsage >= used)
		{
			used = info.CurrentUsage;
			budget = info.Budget;
		}
	}
	return budget != 0;
}

// Pictures only as long as they take less than a quarter of the graphics memory that was free at the start of the match. The others are loaded when they are drawn.
Bool hasRoom()
{
	UINT64 used, budget;
	return s_limit != 0 && videoMemory(used, budget) && used < s_usedAtStart + s_limit;
}

Bool isOff()
{
	static const Bool off = getenv("DEFINITIVE_NO_LOAD_AHEAD") != nullptr; // for comparisons
	return off;
}

std::string fileOf(const Item &item)
{
	return item.kind == Item::ANIMATION ? item.name.substr(item.name.find('.') + 1) : item.name.substr(0, item.name.find('.'));
}

// The content of a file that lies in an archive. It stays there while the game runs.
const void *findFile(const std::string &name, size_t &size)
{
	const void *data = nullptr;
	if (FileClass *f = _TheFileFactory->Get_File(name.c_str()))
	{
		if (f->Is_Available() && f->Open())
		{
			data = f->Peek_Memory();
			size = f->Size();
			f->Close();
		}
		_TheFileFactory->Return_File(f);
	}
	return data;
}

Bool isNew(const Item &item, bool soon)
{
	if (!s_known.insert(std::make_pair(item.kind, item.name)).second)
		return false;
	const std::string file = fileOf(item) + ".w3d";
	if (s_files.insert(file).second)
	{
		size_t size = 0;
		if (const void *data = findFile(file, size))
			modelahead::add(file.c_str(), data, size, soon);
	}
	return true;
}

// What the model in this file uses from others: they come before everything else in the list. The pictures are only fetched from the disk.
void addNeeds(const std::string &file, Bool room)
{
	for (const modelahead::Need &need : modelahead::takeNeeds(file.c_str()))
	{
		if (need.kind != modelahead::Need::TEXTURE)
		{
			const Item item = { need.kind == modelahead::Need::MODEL ? Item::MODEL : Item::SKELETON, need.name };
			if (isNew(item, true))
				s_items.push_front(item);
			continue;
		}
		const std::string base = need.name.substr(0, need.name.rfind('.'));
		if (!room || !s_textures.insert(base).second)
			continue;
		for (const char *end : { ".dds", "_nrm.dds" })
		{
			size_t size = 0;
			if (const void *data = findFile(base + end, size))
			{
				modelahead::touch(data, size);
				s_pictures += size;
			}
		}
	}
}

class List
{
public:
	List(Bool night, Bool snowy) : m_night(night), m_snowy(snowy) {}

	void add(const ThingTemplate *thing)
	{
		const ModuleInfo &draws = thing->getDrawModuleInfo();
		for (Int i = 0; i < draws.getCount(); ++i)
		{
			const ModuleData *data = draws.getNthData(i);
			const W3DModelDrawModuleData *model = data ? data->getAsW3DModelDrawModuleData() : nullptr;
			if (!model)
				continue;
			for (const ModelConditionInfo &info : model->m_conditionStates)
				if (info.matchesMode(false, false) || info.matchesMode(m_night, m_snowy))
					add(info);
			for (const auto &transition : model->m_transitionMap)
				add(transition.second);
		}
	}

	size_t getImageCount() const { return m_images.size(); }

	// The pictures of the control bar when an object of this kind is selected
	void addImages(const ThingTemplate *thing)
	{
		add(thing->getSelectedPortraitImage());
		add(thing->getButtonImage());
		if (const CommandSet *commands = TheControlBar->findCommandSet(thing->friend_getCommandSetString()))
			for (Int i = 0; i < MAX_COMMANDS_PER_SET; ++i)
				if (const CommandButton *button = commands->getCommandButton(i))
					add(button->getButtonImage());
	}

private:
	void add(const ModelConditionInfo &info)
	{
		if (info.m_modelName.isNotEmpty())
			add(Item::MODEL, lower(info.m_modelName.str()));
		for (const W3DAnimationInfo &animation : info.m_animations)
		{
			const std::string name = lower(animation.getName().str());
			const size_t dot = name.find('.');
			if (dot == std::string::npos)
				continue;
			add(Item::SKELETON, name.substr(0, dot));
			add(Item::ANIMATION, name);
		}
	}

	void add(Item::Kind kind, const std::string &name);
	void add(const Image *image)
	{
		if (!image || BitIsSet(image->getStatus(), IMAGE_STATUS_RAW_TEXTURE) || image->getFilename().isEmpty())
			return;
		if (m_onlyShared && lower(image->getFilename().str()).compare(0, 2, "sc") != 0)
			return;
		if (!m_images.insert(lower(image->getFilename().str())).second)
			return;
		// The control bar draws all its pictures this way.
		if (TextureClass *texture = WW3DAssetManager::Get_Instance()->Get_Texture(image->getFilename().str(), MIP_LEVELS_1))
			texture->Release_Ref();
	}

public:
	Bool m_onlyShared = false; // only the pictures that all armies have in common
private:
	std::set<std::string> m_images;
	const Bool m_night, m_snowy;
};

void List::add(Item::Kind kind, const std::string &name)
{
	const Item item = { kind, name };
	if (isNew(item, false))
		s_items.push_back(item);
}

} // namespace

void startMatch()
{
	stop();
	if (isOff() || !TheThingFactory || !ThePlayerList || !WW3DAssetManager::Get_Instance())
		return;
	const double begin = now();
	UINT64 used = 0, budget = 0;
	if (DX8Wrapper::_Get_D3D_Device8() && videoMemory(used, budget) && budget > used)
	{
		s_usedAtStart = used;
		s_limit = (budget - used) / 4;
	}
	s_running = true;

	std::set<std::string> sides;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		const Player *player = ThePlayerList->getNthPlayer(i);
		if (player && player->isPlayableSide())
			sides.insert(lower(player->getSide().str()));
	}

	// Buildings first, then what they produce, then the rest (projectiles, wrecks, parts).
	std::vector<const ThingTemplate *> things[3];
	for (const ThingTemplate *thing = TheThingFactory->firstTemplate(); thing; thing = thing->friend_getNextTemplate())
		if (sides.count(lower(thing->getDefaultOwningSide().str())))
			things[thing->isKindOf(KINDOF_STRUCTURE) ? 0 : thing->isKindOf(KINDOF_SELECTABLE) ? 1 : 2].push_back(thing);

	List list(TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT, TheGlobalData->m_weather == WEATHER_SNOWY);
	for (const auto &group : things)
		for (const ThingTemplate *thing : group)
			list.add(thing);
	if (s_limit != 0 && TheControlBar)
	{
		// Only one army has its control bar on the screen, that of the others would be a hundred megabytes. Who watches gets theirs when it is drawn.
		const Player *local = ThePlayerList->getLocalPlayer();
		const std::string side = local ? lower(local->getSide().str()) : std::string();
		list.m_onlyShared = !local || !local->isPlayableSide();
		TextureLoader::Set_Creation(TextureLoader::CREATE_AHEAD);
		for (const auto &group : things)
			for (const ThingTemplate *thing : group)
				if (list.m_onlyShared || lower(thing->getDefaultOwningSide().str()) == side)
					list.addImages(thing);
		TextureLoader::Set_Creation(TextureLoader::CREATE_NOW);
	}
	Definitive::Diagnostics::Stalls::text("LOAD_AHEAD start sides=%u things=%u items=%u images=%u ms=%.1f", (unsigned)sides.size(),
		(unsigned)(things[0].size() + things[1].size() + things[2].size()), (unsigned)s_items.size(), (unsigned)list.getImageCount(), now() - begin);
}

void update()
{
	if (!s_running)
		return;
	const Bool room = hasRoom(), hasPictures = DX8Wrapper::_Get_D3D_Device8() != nullptr;
	if (!room)
		TextureLoader::Drop_Ahead(false);
	if (s_items.empty())
	{
		if (TextureLoader::Has_Ahead())
			return;
		s_running = false;
		UINT64 used = 0, budget = 0;
		videoMemory(used, budget);
		Definitive::Diagnostics::Stalls::text("LOAD_AHEAD end created=%u left=%u ms=%.1f longest=%.1f unused_mb=%.1f pictures=%u pictures_mb=%.0f loaded_mb=%.0f limit_mb=%.0f used_mb=%.0f budget_mb=%.0f",
			(unsigned)s_created, (unsigned)s_left, s_time, s_longest, modelahead::waitingBytes() / 1048576.0, (unsigned)s_textures.size(), s_pictures / 1048576.0,
			TextureLoader::Get_Ahead_Bytes() / 1048576.0, s_limit / 1048576.0, used / 1048576.0, budget / 1048576.0);
		return;
	}
	STALL_CAUSE(LoadAhead);
	const double begin = now();
	double last = begin;
	WW3DAssetManager *assets = WW3DAssetManager::Get_Instance();
	while (!s_items.empty())
	{
		const std::string file = fileOf(s_items.front());
		if (!s_inPieces)
		{
			const modelahead::State state = modelahead::stateOf(file.c_str());
			if (state == modelahead::WAITING)
				break;
			const size_t before = s_items.size();
			addNeeds(file, room);
			if (s_items.size() != before)
				continue;
			const bool shared = std::any_of(std::begin(SHARED), std::end(SHARED), [&](const char *name) { return file == name; });
			if (state == modelahead::UNKNOWN || shared || !modelahead::isAlone(file.c_str()) || modelahead::startsForeign(file.c_str()))
			{
				s_items.pop_front();
				++s_left;
				continue;
			}
		}
		const Item &item = s_items.front();
		Bool finished = true;
		switch (item.kind)
		{
			case Item::MODEL:
				TextureLoader::Set_Creation(!hasPictures ? TextureLoader::CREATE_NOW : room ? TextureLoader::CREATE_AHEAD : TextureLoader::CREATE_LATER);
				if (s_inPieces ? assets->Has_3D_Assets_Pieces() : !assets->Render_Obj_Exists(item.name.c_str()))
					finished = !assets->Load_3D_Assets_Piece((file + ".w3d").c_str());
				TextureLoader::Set_Creation(TextureLoader::CREATE_NOW);
				break;
			case Item::SKELETON:
				assets->Get_HTree(item.name.c_str());
				break;
			case Item::ANIMATION:
				if (HAnimClass *animation = assets->Get_HAnim(item.name.c_str()))
					animation->Release_Ref();
				break;
		}
		s_inPieces = !finished;
		if (finished)
		{
			modelahead::finished(file.c_str());
			s_items.pop_front();
			++s_created;
		}
		const double time = now();
		s_longest = std::max(s_longest, time - last);
		last = time;
		if (time - begin > 1.0)
			break;
	}
	s_time += now() - begin;
	if (s_items.empty())
		modelahead::addedAll();
}

void stop()
{
	if (s_inPieces)
		if (WW3DAssetManager *assets = WW3DAssetManager::Get_Instance())
			assets->Drop_3D_Assets_Pieces();
	s_inPieces = s_running = false;
	TextureLoader::Drop_Ahead(true);
	modelahead::stop();
	s_items.clear();
	s_known.clear();
	s_files.clear();
	s_textures.clear();
	s_created = s_left = s_pictures = 0;
	s_usedAtStart = s_limit = 0;
	s_time = s_longest = 0.0;
}

} // namespace W3DLoadAhead
