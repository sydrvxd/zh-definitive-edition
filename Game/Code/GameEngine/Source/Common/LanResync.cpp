// Definitive Edition: Repairs a match that ran out of sync, see LanResync.h

#include "PreRTS.h"

#include "Common/LanResync.h"
#include "Common/LanResyncPackets.h"
#include "Common/LanReturn.h"
#include "Common/LanSelfTest.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/Registry.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "Common/MessageStream.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/NetCommandMsg.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/networkutil.h"

#include <ctime>
#include <filesystem>
#include <random>

using namespace LanResync;

namespace
{
const char* const MESSAGE_NAME = "definitive-sync";
const Int MAX_QUEUED = 200; // messages on their way to one player
const UnsignedInt CONFIRM_TIME = 150; // ms from the last part of the state until it is loaded
const UnsignedInt GIVE_UP_TIME = 240000;
const UnsignedInt SOURCE_SILENCE = 12000; // a computer does not answer while it loads the state

bool s_active = false, s_busy = false, s_loaded = false;
UnsignedInt s_frame = 0;      // all computers wait before this logic frame
UnsignedInt s_skipBefore = 0; // no comparison of checksums before this frame
UnsignedInt s_begin = 0, s_streak = 0, s_goneSince = 0, s_waitingSince = 0, s_completeSince = 0;
bool s_isReturn = false; // somebody comes back
UnsignedInt s_absent = 0; // players who are missing at the moment and do not get the state
Int s_authority = -1;
UnsignedInt s_loadedMask = 0;
std::vector<Int> s_order; // players that may give their state, best first
std::vector<UnsignedByte> s_blob;
UnsignedInt s_sent[MAX_SLOTS];
Incoming s_incoming[MAX_SLOTS];
Loaded s_other[MAX_SLOTS]; // the own slot keeps the own checksum
std::map<Int, AsciiString> s_objectNames;
AsciiString s_report;

void report(const char* format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	text[sizeof(text) - 1] = 0;
	LanSelfTest_log(text);
	s_report.concat(text);
	s_report.concat("\n");
}

void writeReport()
{
	AsciiString path = TheGlobalData->getPath_UserData();
	path.concat("Repairs.txt");
	if (FILE* file = LanSelfTest_isActive() ? nullptr : fopen(path.str(), "a"))
	{
		const time_t now = time(nullptr);
		char when[32] = "";
		strftime(when, sizeof(when), "%Y-%m-%d %H:%M", localtime(&now));
		fprintf(file, "%s\n%s\n", when, s_report.str());
		fclose(file);
	}
	s_report.clear();
}

void tell(const WideChar* english, const WideChar* german)
{
	const bool isGerman = GetRegistryLanguage().compareNoCase("german") == 0;
	TheInGameUI->messageNoFormat(UnicodeString(isGerman ? german : english));
}

AsciiString tempPath(const char* name)
{
	static const UnsignedInt own = std::random_device{}(); // several games may run on one computer
	AsciiString fileName;
	fileName.format("definitive_%08x_%s.tmp", own, name);
	std::error_code error;
	return AsciiString((std::filesystem::temp_directory_path(error) / fileName.str()).string().c_str());
}

bool isOther(Int slot) { return slot != (Int)TheNetwork->getLocalPlayerID() && TheNetwork->isPlayerConnected(slot) && !(s_absent & (1u << slot)); }

void send(UnsignedInt mask, UnsignedInt kind, UnsignedInt total, UnsignedInt offset, UnsignedInt value, const UnsignedByte* data, UnsignedInt size)
{
	std::vector<UnsignedByte> chunk = writePacket(kind, s_frame, total, offset, value, data, size);

	NetFileCommandMsg* msg = newInstance(NetFileCommandMsg);
	msg->setPlayerID(TheNetwork->getLocalPlayerID());
	msg->setID(GenerateNextCommandID());
	msg->setPortableFilename(MESSAGE_NAME);
	msg->setFileData(chunk.data(), (UnsignedInt)chunk.size());
	TheNetwork->sendDirect(msg, (UnsignedByte)mask);
	msg->detach();
}

bool readFile(const AsciiString& path, std::vector<UnsignedByte>& data)
{
	FILE* file = fopen(path.str(), "rb");
	if (file == nullptr)
		return false;
	fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	fseek(file, 0, SEEK_SET);
	data.resize(size > 0 ? size : 0);
	const bool ok = size > 0 && fread(&data[0], 1, size, file) == (size_t)size;
	fclose(file);
	return ok;
}

bool writeFile(const AsciiString& path, const std::vector<UnsignedByte>& data)
{
	FILE* file = fopen(path.str(), "wb");
	if (file == nullptr)
		return false;
	const bool ok = fwrite(&data[0], 1, data.size(), file) == data.size();
	return fclose(file) == 0 && ok;
}

// The state of this computer, ready to be sent.
bool packState()
{
	const UnsignedInt begin = timeGetTime();
	const AsciiString path = tempPath("state");
	std::vector<UnsignedByte> raw;
	s_busy = true;
	const bool saved = TheGameState->saveForRepair(path);
	s_busy = false;
	const bool ok = saved && readFile(path, raw);
	remove(path.str());
	if (!ok)
		return false;

	const Extra extra = { timeGetTime() ^ (s_frame * 2654435761u), TheVictoryConditions->getDefeatedMask(), TheVictoryConditions->getVictoriousMask(), TheVictoryConditions->getEndFrame() };
	if (!pack(s_blob, raw, extra))
		return false;
	report("  state saved: %u KB, compressed %u KB, %u ms", (UnsignedInt)raw.size() / 1024, (UnsignedInt)s_blob.size() / 1024, timeGetTime() - begin);
	return true;
}

// Everything that belongs only to the player at this computer.
struct OwnView
{
	Real angle, pitch, zoom;
	Coord3D position;
	Bool radarHidden[MAX_PLAYER_COUNT], radarForced[MAX_PLAYER_COUNT];
	std::vector<ObjectID> selected;

	void keep()
	{
		angle = TheTacticalView->getAngle();
		pitch = TheTacticalView->getPitch();
		zoom = TheTacticalView->getZoom();
		position = TheTacticalView->getPosition();
		for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		{
			radarHidden[i] = TheRadar->isRadarHidden(i);
			radarForced[i] = TheRadar->isRadarForced(i);
		}
		const DrawableList* list = TheInGameUI->getAllSelectedDrawables();
		for (DrawableList::const_iterator it = list->begin(); it != list->end(); ++it)
			if ((*it)->getObject())
				selected.push_back((*it)->getObject()->getID());
	}

	void restore()
	{
		for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		{
			TheRadar->hide(i, radarHidden[i]);
			TheRadar->forceOn(i, radarForced[i]);
		}

		// The loaded state shows what the sender saw. Now show what the local player may see.
		const Int index = ThePlayerList->getLocalPlayer()->getPlayerIndex();
		TheParticleSystemManager->setLocalPlayerIndex(index);
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->friend_getRadarData())
			{
				TheRadar->removeObject(obj);
				TheRadar->addObject(obj);
			}
			if (Drawable* draw = obj->getDrawable())
			{
				draw->resetStealthLook();
				if (StealthUpdate* stealth = obj->getStealth())
					stealth->refreshLook();
			}
		}
		TheRadar->forgetEvents();
		ThePartitionManager->refreshShroudForLocalPlayer();
		TheGameClient->updateFakeDrawables();
		TheRadar->refreshObjects();

		for (Drawable* shown = TheGameClient->firstDrawable(); shown; shown = shown->getNextDrawable())
			if (Object* obj = shown->getObject())
			{
				const bool shrouded = obj->getShroudedStatus(index) >= OBJECTSHROUD_FOGGED;
				shown->setFullyObscuredByShroud(shrouded);
				if (shrouded)
					shown->setShroudClearFrame(InvalidShroudClearFrame);
			}

		TheTacticalView->setAngle(angle);
		TheTacticalView->setPitch(pitch);
		TheTacticalView->setZoom(zoom);
		TheTacticalView->lookAt(&position);

		TheInGameUI->deselectAllDrawables();
		GameMessage* group = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP);
		group->appendBooleanArgument(TRUE);
		for (size_t s = 0; s < selected.size(); ++s)
		{
			Object* obj = TheGameLogic->findObjectByID(selected[s]);
			if (obj && obj->getDrawable() && !obj->isEffectivelyDead() && LanResync_isSameObject(selected[s], obj) && obj->isLocallyControlled())
			{
				TheInGameUI->selectDrawable(obj->getDrawable());
				group->appendObjectIDArgument(selected[s]);
			}
		}
	}
};

bool loadState(const std::vector<UnsignedByte>& blob)
{
	const UnsignedInt begin = timeGetTime();
	std::vector<UnsignedByte> raw;
	Extra extra;
	if (!unpack(raw, extra, blob))
		return false;

	const AsciiString path = tempPath("state"), ghosts = tempPath("ghosts");
	if (!writeFile(path, raw))
		return false;

	const UnsignedInt before = TheGameLogic->getCRC(CRC_RECALC);
	s_objectNames.clear();
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		s_objectNames[obj->getID()] = obj->getTemplate()->getName();

	OwnView own;
	own.keep();
	// These windows would keep pointers to deleted parts.
	TheNetwork->closeDisconnectScreen();
	destroyQuitMenu();
	HideDiplomacy();
	ResetDiplomacy();
	HideInGameChat();
	ResetInGameChat();
	s_busy = true;
	InitRandom(extra.seed); // new objects draw random numbers before their saved values are read
	const bool ok = TheGameState->loadForRepair(path, ghosts, TheNetwork);
	s_busy = false;
	remove(path.str());
	remove(ghosts.str());
	if (!ok)
		return false;

	TheVictoryConditions->setResult(extra.defeated, extra.victorious, extra.endFrame);
	own.restore();
	InitRandom(extra.seed);
	s_other[TheNetwork->getLocalPlayerID()].value = TheGameLogic->getCRC(CRC_RECALC);
	report("  state loaded: checksum %08X -> %08X, %d objects, %u ms", before, s_other[TheNetwork->getLocalPlayerID()].value, TheGameLogic->getObjectCount(), timeGetTime() - begin);
	return true;
}

void giveUp(const char* reason)
{
	report("  NOT REPAIRED: %s", reason);
	writeReport();
	s_active = false;
	if (TheNetwork == nullptr)
		return;
	// The match ends, like in the original game.
#if DEEP_CRC_TO_MEMORY
	TheNetwork->setSawCRCMismatch(UnicodeString::TheEmptyString);
#else
	TheNetwork->setSawCRCMismatch();
#endif
}

void finish()
{
	const UnsignedInt own = s_other[TheNetwork->getLocalPlayerID()].value;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (isOther(slot) && s_loaded && s_other[slot].frame == s_frame && s_other[slot].value != 0 && s_other[slot].value != own)
			report("  still different: player %d has %08X", slot + 1, s_other[slot].value);
	report("  repaired after %u ms", timeGetTime() - s_begin);
	writeReport();
	s_active = false;
	s_blob.clear();
	s_skipBefore = s_frame + MAX_FRAMES_AHEAD + 2;
	s_absent = 0;
	if (s_isReturn)
		LanReturn_onFinished();
	else
		tell(L"The game was repaired and continues.", L"Das Spiel wurde repariert und geht weiter.");
}

void failedToLoad()
{
	report("  NOT REPAIRED: this computer could not load the state");
	writeReport();
	s_active = false;
	TheShell->showShell();
	if (s_isReturn)
		LanReturn_onFailed();
}
}

void LanResync_reset()
{
	s_active = s_busy = s_loaded = s_isReturn = false;
	s_absent = 0;
	s_frame = s_skipBefore = s_streak = s_loadedMask = 0;
	s_goneSince = s_completeSince = 0;
	s_authority = -1;
	s_order.clear();
	s_blob.clear();
	s_objectNames.clear();
	s_report.clear();
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		s_incoming[i].reset();
		s_other[i] = Loaded();
		s_sent[i] = 0;
	}
}

bool LanResync_isActive() { return s_active; }
bool LanResync_isBusy() { return s_busy; }
bool LanResync_holdDisconnectScreen() { return s_active && timeGetTime() - s_begin < 10000; }
bool LanResync_skipCRCCheck(unsigned int frame) { return frame < s_skipBefore; }

UnsignedInt LanResync_getNetworkFrame() { return s_active && s_isReturn && !s_loaded ? s_frame : TheGameLogic->getFrame(); }
UnsignedInt LanResync_getLoadedMask() { return s_active && s_isReturn ? s_loadedMask : 0; }

bool LanResync_isSourceLost()
{
	return s_active && s_isReturn && s_authority >= 0 && s_authority != (Int)TheNetwork->getLocalPlayerID()
		&& (!TheNetwork->isPlayerConnected(s_authority) || TheNetwork->getMissingTime(s_authority) > SOURCE_SILENCE);
}

Int LanResync_getBest(unsigned int players)
{
	if (s_active && !s_isReturn)
		for (size_t i = 0; i < s_order.size(); ++i)
			if (players & (1u << s_order[i]))
				return s_order[i];
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (players & (1u << slot))
			return slot;
	return -1;
}

void LanResync_beginReturn(unsigned int frame, Int source, unsigned int absent)
{
	LanResync_reset();
	s_isReturn = true;
	s_absent = absent;
	s_order.push_back(source);
	s_frame = frame;
	s_begin = s_waitingSince = timeGetTime();
	s_active = true;
	report("Return in logic frame %u, this computer was in frame %u", frame, TheGameLogic->getFrame());
}

bool LanResync_isSameObject(Int id, Object* obj)
{
	const std::map<Int, AsciiString>::const_iterator it = s_objectNames.find(id);
	return obj && it != s_objectNames.end() && it->second == obj->getTemplate()->getName();
}

// Runs in the same logic frame with the same checksums on all computers, so all decide the same.
bool LanResync_begin(unsigned int frame, const std::map<Int, UnsignedInt>& checksumsByPlayer)
{
	if (s_active)
		return true;
	if (TheNetwork == nullptr || !TheNetwork->isLocalPlayerInGame() || !LanSelfTest_allowRepair())
		return false;

	// A difference that comes back again and again has a cause that this cannot repair, for example a defective computer.
	s_streak = s_frame != 0 && frame < s_frame + 900 ? s_streak + 1 : 1;
	if (s_streak > 4)
		return false;

	report("Out of sync in logic frame %u", frame);
	std::map<UnsignedInt, Int> votes;
	std::map<Int, UnsignedInt> bySlot;
	for (std::map<Int, UnsignedInt>::const_iterator it = checksumsByPlayer.begin(); it != checksumsByPlayer.end(); ++it)
	{
		const Int slot = ThePlayerList->getSlotIndex(it->first);
		if (slot < 0 || !TheNetwork->isPlayerConnected(slot))
			continue;
		bySlot[slot] = it->second;
		++votes[it->second];
		report("  player %d: %08X%s", slot + 1, it->second, slot == (Int)TheNetwork->getLocalPlayerID() ? " (this computer)" : "");
	}

	// First the largest group with the same checksum, inside of a group the player with the lowest number.
	s_order.clear();
	for (Int count = MAX_SLOTS; count > 0; --count)
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
			if (bySlot.count(slot) && votes[bySlot[slot]] == count)
				s_order.push_back(slot);
	// With a draw the group of the lowest player wins completely.
	if (!s_order.empty())
	{
		const UnsignedInt right = bySlot[s_order[0]];
		std::vector<Int> sorted;
		for (Int pass = 0; pass < 2; ++pass)
			for (size_t i = 0; i < s_order.size(); ++i)
				if ((bySlot[s_order[i]] == right) == (pass == 0))
					sorted.push_back(s_order[i]);
		s_order = sorted;
	}
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (!bySlot.count(slot) && TheNetwork->isPlayerConnected(slot))
			s_order.push_back(slot);

	s_active = true;
	s_loaded = false;
	s_loadedMask = 0;
	s_authority = -1;
	s_goneSince = s_completeSince = 0;
	s_blob.clear();
	s_frame = frame + 1; // the current frame is still finished everywhere
	s_begin = s_waitingSince = timeGetTime();
	s_isReturn = false;
	s_absent = 0;
	tell(L"The computers are out of sync. Repairing the game ...", L"Die Computer sind nicht mehr synchron. Das Spiel wird repariert ...");
	return true;
}

bool LanResync_receive(NetFileCommandMsg* msg)
{
	if (msg->getPortableFilename() != MESSAGE_NAME)
		return false;
	const UnsignedInt player = msg->getPlayerID();
	Packet packet;
	const UnsignedInt ownFrame = s_active || TheGameLogic == nullptr ? s_frame : TheGameLogic->getFrame();
	if (player >= MAX_SLOTS || !readPacket(msg->getFileData(), msg->getFileLength(), packet)
		|| !isPlausibleFrame(packet.header.frame, ownFrame, 2 * MAX_FRAMES_AHEAD))
		return true;
	// The sender may have reached this logic frame a little earlier, so this is also stored before the repair begins here.
	if (packet.header.kind == KIND_LOADED)
		s_other[player].add(packet);
	else
		s_incoming[player].add(packet);
	return true;
}

void LanResync_update()
{
	if (!s_active)
		return;
	if (TheNetwork == nullptr || !TheGameLogic->isInMultiplayerGame() || !TheNetwork->isLocalPlayerInGame() || (!s_isReturn && TheGameLogic->getFrame() > s_frame))
	{
		report("  the match ended before the repair");
		writeReport();
		s_active = false;
		return;
	}
	if (!s_isReturn && TheGameLogic->getFrame() < s_frame)
		return;
	if (s_authority < 0)
		LanSelfTest_dumpObjects();
	if (LanReturn_isAnybodyMissing()) // the match waits for that player, not for the repair
		s_waitingSince = timeGetTime();
	if (timeGetTime() - s_waitingSince > GIVE_UP_TIME)
	{
		giveUp("time is over");
		return;
	}

	const Int local = TheNetwork->getLocalPlayerID();
	UnsignedInt others = 0;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (isOther(slot))
			others |= 1u << slot;

	// Who gives the state? If that player disappears, the next one does it. In a return that needs a new session.
	if (s_isReturn && !s_loaded && s_order[0] != local && !(others & (1u << s_order[0])))
	{
		s_authority = s_order[0];
		return;
	}
	if (s_authority < 0 || (s_authority != local && !(others & (1u << s_authority))))
	{
		if (s_authority >= 0 && s_goneSince == 0)
		{
			report("  player %d is gone", s_authority + 1);
			s_goneSince = std::max<UnsignedInt>(timeGetTime(), 1);
		}
		if (s_authority >= 0 && timeGetTime() - s_goneSince < 1500)
			return; // somebody may have loaded the state already, wait for that message
		s_goneSince = 0;

		// Whoever has loaded the state of the lost player comes first. Otherwise there would be two different states.
		Int next = -1;
		UnsignedInt loadedMask = s_loaded ? 1u << local : 0;
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
			if (s_other[slot].frame == s_frame)
				loadedMask |= s_other[slot].mask;
		for (size_t j = 0; j < s_order.size() && next < 0; ++j)
			if ((loadedMask & (1u << s_order[j])) && (s_order[j] == local || (others & (1u << s_order[j]))))
				next = s_order[j];
		for (size_t i = 0; i < s_order.size() && next < 0; ++i)
			if (s_order[i] == local || (others & (1u << s_order[i])))
				next = s_order[i];
		s_authority = next < 0 ? local : next;
		s_completeSince = 0;
		std::fill(s_sent, s_sent + MAX_SLOTS, 0);
		report("  state of player %d is used", s_authority + 1);
		if (!s_loaded)
			s_blob.clear();
		if (s_authority == local && s_blob.empty() && others != 0 && !packState())
		{
			giveUp("the state could not be saved");
			return;
		}
	}
	if (others == 0) // nobody is left to be in sync with
	{
		finish();
		return;
	}

	if (s_authority == local)
	{
		bool delivered = true;
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		{
			if (!(others & (1u << slot)) || (s_loadedMask & (1u << slot)))
				continue;
			if (s_isReturn && LanReturn_isBehind(slot)) // would throw away these packets
			{
				delivered = false;
				continue;
			}
			Int queued = TheNetwork->getSendQueueLength(slot);
			for (; queued < MAX_QUEUED && s_sent[slot] < s_blob.size(); ++queued)
			{
				const UnsignedInt size = std::min(CHUNK, (UnsignedInt)s_blob.size() - s_sent[slot]);
				send(1u << slot, KIND_DATA, s_blob.size(), s_sent[slot], 0, &s_blob[s_sent[slot]], size);
				s_sent[slot] += size;
			}
			if (s_sent[slot] >= s_blob.size() / 2)
				LanSelfTest_onRepairStage(1);
			if (s_sent[slot] < s_blob.size() || queued > 0)
				delivered = false;
		}
		if (!s_loaded && delivered) // nothing can be sent while this computer loads
		{
			report("  delivered after %u ms", timeGetTime() - s_begin);
			if (!loadState(s_blob))
			{
				failedToLoad();
				return;
			}
			s_loaded = true;
		}
	}
	else if (!s_loaded)
	{
		const Incoming& in = s_incoming[s_authority];
		if (in.isComplete(s_frame) && s_completeSince == 0)
		{
			report("  received after %u ms", timeGetTime() - s_begin);
			s_completeSince = std::max<UnsignedInt>(timeGetTime(), 1);
		}
		// Nothing leaves this computer while it loads. The sender has to get the confirmation of the last parts before that, then both load at the same time.
		if (s_completeSince != 0 && timeGetTime() - s_completeSince >= CONFIRM_TIME)
		{
			s_blob = in.getData(); // could be needed for the others, if the sender disappears
			if (!loadState(s_blob))
			{
				failedToLoad();
				return;
			}
			s_loaded = true;
			LanSelfTest_onRepairStage(2);
		}
	}

	// Everybody passes on who has loaded the state. Nobody continues before all others have it, the sender could disappear.
	UnsignedInt mask = s_loadedMask | (s_loaded ? 1u << local : 0);
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (s_other[slot].frame == s_frame)
			mask |= s_other[slot].mask;
	if (mask != s_loadedMask)
	{
		s_loadedMask = mask;
		send(others, KIND_LOADED, mask, 0, s_loaded ? s_other[local].value : 0, nullptr, 0);
	}
	if (s_loaded && (others & ~mask & ~(1u << s_authority)) == 0)
		finish();
}
