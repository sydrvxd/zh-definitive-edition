// Definitive Edition: Sends a match as numbers, see MatchShare.h

#include "PreRTS.h"

#include "Common/MatchShare.h"

#include "Common/FileSystem.h"
#include "Common/MessageStream.h"
#include "Common/OptionPreferences.h"
#include "GameClient/MapUtil.h"
#include "GameNetwork/GameInfo.h"
#include "Platform/PlatformOS.h"

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace
{
constexpr const char* const ADDRESS = "https://zh-definitive.de/api/match";
constexpr const char* const EXTENSION = ".zhm";
constexpr size_t LARGEST = 1 << 20, AT_ONCE = 10;
constexpr UnsignedByte END_OF_MATCH = 255;

// Reads a recording. Behind the end there are only zeros, and isGood is false.
struct Reader
{
	const std::string& data;
	size_t at;
	bool isGood = true;

	template <typename T> T get()
	{
		T value = {};
		if (at + sizeof(T) > data.size())
			isGood = false;
		else
			memcpy(&value, &data[at], sizeof(T));
		at += sizeof(T);
		return value;
	}
	std::string text()
	{
		const size_t end = data.find('\0', std::min(at, data.size()));
		if (end == std::string::npos)
		{
			isGood = false;
			return "";
		}
		const std::string found = data.substr(at, end - at);
		at = end + 1;
		return found;
	}
	void skipWideText()
	{
		while (isGood && get<UnsignedShort>() != 0) {}
	}
};

template <typename T> void put(std::string& out, T value) { out.append((const char*)&value, sizeof(value)); }

std::string getOption(const std::string& options, const char* key)
{
	const std::string all = ";" + options, wanted = std::string(";") + key + "=";
	const size_t at = all.find(wanted);
	return at == std::string::npos ? "" : all.substr(at + wanted.size(), all.find(';', at + 1) - at - wanted.size());
}

bool isMapOfTheGame(UnsignedInt checksum, UnsignedInt size)
{
	for (const auto& [name, map] : *TheMapCache)
		if (map.m_CRC == checksum && map.m_filesize == size && map.m_isOfficial && map.m_isMultiplayer)
			return true;
	return false;
}

bool putSlot(std::string& out, const std::string& slot)
{
	Int color = 0, army = 0, start = 0, team = 0, kind = -1;
	if (slot == "X" || slot == "O")
		kind = slot == "O";
	else if (slot[0] == 'H' && sscanf(slot.c_str(), "HPlayer%*d,%*x,%*d,%*c%*c,%d,%d,%d,%d", &color, &army, &start, &team) == 4)
		kind = 2;
	else if (slot[0] == 'C' && slot.size() > 2 && sscanf(slot.c_str() + 2, ",%d,%d,%d,%d", &color, &army, &start, &team) == 4)
	{
		constexpr const char* LEVELS = "EMHXF"; // not the guest, which is not a part of the game
		if (const char* level = strchr(LEVELS, slot[1]))
			kind = 3 + (Int)(level - LEVELS);
	}
	put(out, (UnsignedByte)kind);
	put(out, (Byte)color);
	put(out, (Short)army);
	put(out, (Byte)start);
	put(out, (Byte)team);
	return kind >= 0;
}

// Different forms of the same order, their numbers are those in zhm.py
UnsignedByte getForm(Int order, size_t count, UnsignedByte first)
{
	switch (order)
	{
		case GameMessage::MSG_DO_WEAPON: return count == 1;
		case GameMessage::MSG_EVACUATE: return count == 1;
		case GameMessage::MSG_COMBATDROP_AT_LOCATION: return count == 1;
		case GameMessage::MSG_ENABLE_RETALIATION_MODE: return first == ARGUMENTDATATYPE_INTEGER;
		default: return 0;
	}
}

bool isGroup(Int order)
{
	return order == GameMessage::MSG_CREATE_SELECTED_GROUP || order == GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND || order == GameMessage::MSG_REMOVE_FROM_SELECTED_GROUP ||
		(order >= GameMessage::MSG_CREATE_TEAM0 && order <= GameMessage::MSG_CREATE_TEAM9);
}

struct Job
{
	struct Match { AsciiString path; std::string numbers; std::atomic<int> answer{-1}; };
	std::vector<std::unique_ptr<Match>> matches; // the one that just ended is the first
	std::atomic<bool> isDone{false};
};
std::shared_ptr<Job> s_job;

const char* getAddress()
{
	const char* test = getenv("DEFINITIVE_SHARE_URL"); // for tests, only on this computer
	return test && strncmp(test, "http://127.0.0.1:", 17) == 0 ? test : getenv("DEFINITIVE_OFFSCREEN") ? "" : ADDRESS;
}
} // namespace

std::string MatchShare_pack(const std::string& recording)
{
	Reader in{recording, 6};
	in.at += 4 + 4 + 4 + 2 + MAX_SLOTS; // times, length, flags
	in.skipWideText();
	in.at += sizeof(SYSTEMTIME);
	in.skipWideText();
	in.skipWideText();
	in.get<UnsignedInt>();
	const UnsignedInt program = in.get<UnsignedInt>(), rules = in.get<UnsignedInt>();
	const std::string options = in.text();
	const Int local = atoi(in.text().c_str());
	const Int difficulty = in.get<Int>(), mode = in.get<Int>(), rankPoints = in.get<Int>(), maxFPS = in.get<Int>();
	const UnsignedInt mapChecksum = strtoul(getOption(options, "MC").c_str(), nullptr, 16), mapSize = strtoul(getOption(options, "MS").c_str(), nullptr, 10);
	if (!in.isGood || !TheMapCache || !isMapOfTheGame(mapChecksum, mapSize))
		return "";

	std::string out = "ZHM1";
	put(out, program);
	put(out, rules);
	put(out, mapChecksum);
	put(out, mapSize);
	put(out, (Int)strtol(getOption(options, "SD").c_str(), nullptr, 10));
	put(out, (UnsignedInt)atoi(getOption(options, "C").c_str()));
	put(out, (UnsignedInt)atoi(getOption(options, "SR").c_str()));
	put(out, (UnsignedInt)strtoul(getOption(options, "SC").c_str(), nullptr, 10));
	const size_t flagsAt = out.size();
	put(out, (UnsignedByte)((atoi(getOption(options, "US").c_str()) != 0) | (getOption(options, "O") == "Y") << 1));
	put(out, (UnsignedByte)mode);
	put(out, (Byte)local);
	put(out, (UnsignedByte)difficulty);
	put(out, rankPoints);
	put(out, maxFPS);
	const std::string slots = getOption(options, "S");
	size_t slotAt = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const size_t end = slots.find(':', slotAt);
		if (end == std::string::npos || end == slotAt || !putSlot(out, slots.substr(slotAt, end - slotAt)))
			return "";
		slotAt = end + 1;
	}

	UnsignedInt last = 0;
	bool hasEnd = false;
	while (in.at < recording.size() && !hasEnd)
	{
		const UnsignedInt frame = in.get<UnsignedInt>();
		const Int order = in.get<Int>(), player = in.get<Int>();
		UnsignedByte kinds[64][2];
		const UnsignedByte groups = in.get<UnsignedByte>();
		if (groups > ARRAY_SIZE(kinds))
			return "";
		size_t count = 0, size = 0;
		for (UnsignedByte i = 0; i < groups; ++i)
		{
			static constexpr size_t SIZES[] = {4, 4, 1, 4, 4, 4, sizeof(Coord3D), sizeof(ICoord2D), sizeof(IRegion2D), 4, 2}; // as written by the recorder
			kinds[i][0] = in.get<UnsignedByte>();
			kinds[i][1] = in.get<UnsignedByte>();
			if (kinds[i][0] >= ARRAY_SIZE(SIZES))
				return "";
			count += kinds[i][1];
			size += kinds[i][1] * SIZES[kinds[i][0]];
		}
		const size_t valuesAt = in.at;
		in.at += size;
		if (!in.isGood || in.at > recording.size()) // the game ended while it wrote
			break;
		if (order == GameMessage::MSG_SET_REPLAY_CAMERA || order == GameMessage::MSG_SET_BEACON_TEXT)
			continue;
		hasEnd = order == GameMessage::MSG_CLEAR_GAME_DATA;
		if (!hasEnd && (order <= GameMessage::MSG_BEGIN_NETWORK_MESSAGES || order >= GameMessage::MSG_BEGIN_NETWORK_MESSAGES + END_OF_MATCH))
			return "";
		const size_t objects = isGroup(order) ? count - (order == GameMessage::MSG_CREATE_SELECTED_GROUP || order == GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND) : 0;
		if (objects > 255)
			return "";
		last = frame;
		put(out, frame);
		put(out, hasEnd ? END_OF_MATCH : (UnsignedByte)(order - GameMessage::MSG_BEGIN_NETWORK_MESSAGES));
		put(out, getForm(order, count, groups ? kinds[0][0] : 0));
		put(out, (UnsignedByte)player);
		put(out, (UnsignedByte)objects);
		out.append(recording, valuesAt, size);
	}
	if (!hasEnd) // after a repair in a network
	{
		out[flagsAt] |= 4;
		put(out, last);
		put(out, END_OF_MATCH);
		put(out, (UnsignedByte)0);
		put(out, (UnsignedByte)std::max(0, local));
		put(out, (UnsignedByte)0);
	}
	return out.size() <= LARGEST ? out : "";
}

bool MatchShare_send(const AsciiString& folder, const AsciiString& name, const std::string& numbers)
{
	if (s_job || numbers.empty())
		return false;
	auto job = std::make_shared<Job>();
	auto add = [&job](const AsciiString& path, std::string data) {
		job->matches.push_back(std::make_unique<Job::Match>());
		job->matches.back()->path = path;
		job->matches.back()->numbers = std::move(data);
	};
	AsciiString path = folder, fullName = name;
	fullName.concat(EXTENSION);
	path.concat(fullName);
	TheFileSystem->createDirectory(folder);
	if (File* file = TheFileSystem->openFile(path.str(), File::WRITE | File::CREATE | File::BINARY))
	{
		file->write(numbers.data(), (Int)numbers.size());
		file->close();
	}
	add(path, numbers);

	FilenameList files; // those that could not be sent before
	AsciiString pattern;
	pattern.format("*%s", EXTENSION);
	TheFileSystem->getFileListInDirectory(folder, pattern, files, FALSE);
	for (const AsciiString& other : files)
	{
		if (job->matches.size() >= AT_ONCE)
			break;
		if (other.endsWithNoCase(fullName))
			continue;
		File* file = TheFileSystem->openFile(other.str(), File::READ | File::BINARY);
		if (!file)
			continue;
		std::string data(std::min<size_t>(file->size(), LARGEST + 1), '\0');
		data.resize(std::max(0, file->read(data.data(), (Int)data.size())));
		file->close();
		if (data.size() <= LARGEST)
			add(other, std::move(data));
	}

	s_job = job;
	const std::string address = getAddress(), code = OptionPreferences().getShareCode().str();
	std::thread([job, address, code]() {
		for (const auto& match : job->matches)
		{
			match->answer = Definitive::Platform::postData(address.c_str(), match->numbers.data(), match->numbers.size(), code.c_str());
			if (match->answer <= 0)
				break; // the others would wait for nothing as well
		}
		job->isDone = true;
	}).detach();
	return true;
}

ShareResult MatchShare_update()
{
	if (!s_job)
		return ShareResult::Nothing;
	if (!s_job->isDone)
		return ShareResult::Running;
	const auto job = std::move(s_job);
	s_job = nullptr;
	for (const auto& match : job->matches)
		if (match->answer == 200 || (match->answer >= 400 && match->answer < 500 && match->answer != 429 && match->answer != 404)) // the server does not want to see it again
			DeleteFile(match->path.str());
	switch (job->matches.front()->answer)
	{
		case 200: return ShareResult::Accepted;
		case 429:
		case 503: return ShareResult::Busy;
		case 400:
		case 413: return ShareResult::Refused;
		default: return ShareResult::NoConnection;
	}
}
