// Definitive Edition: The log of a match, see MatchLog.h
//
// The file is one zlib stream. Inside are lines of text up to "REPLAY <bytes>", then the recording:
//   game, rules, date, mode            with what was it played
//   options                            map, start value, money and slots as in the recording
//   P player slot kind army team start human, E, M, H (levels), X, F (Maverick), G (guest). "local" is the player of this computer.
//   T number name                      a kind of object, the other lines have only the number
//   V frame player cash earned spent army base gatherers builders depots factories defenses troops aircraft power used rank points
//                                      every 30 seconds, army and base are what the living objects have cost
//   + - x c frame player kind x y      built, lost, destroyed, captured; x has the owner of the object at the end
//   science, upgrade frame player name
//   mark frame text
//   end frame, then "out frame player" for everybody who was defeated

#include "PreRTS.h"

#include "Common/MatchLog.h"

#include "Common/Energy.h"
#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MatchShare.h"
#include "Common/Money.h"
#include "Common/OptionPreferences.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ScoreKeeper.h"
#include "Common/ThingTemplate.h"
#include "Common/version.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/GameMode.h"
#include "GameLogic/Object.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"

#define __MACTYPES__ // else zlib defines Byte once more
#include <zlib.h>

#include <map>
#include <string>
#include <vector>

namespace
{
constexpr UnsignedInt SHORTEST = 1800; // frames, a match that was left earlier tells nothing
constexpr UnsignedInt EVERY = 900;
constexpr size_t KEPT = 40;
constexpr const char* const EXTENSION = ".zhmatch";

bool s_active = false, s_isReplay = false;
std::string s_text;
std::map<const ThingTemplate*, Int> s_kinds;
UnsignedInt s_last = 0; // the frame of the last values
UnsignedInt s_now = 0; // during a repair the logic has no frame
bool s_knowsPlayers = false, s_isOut[MAX_PLAYER_COUNT] = {};
AsciiString s_recording, s_slots, s_file;
std::string s_numbers; // the match that just ended, to share it
Int s_timeAt = 0, s_slotsAt = 0;

AsciiString getFolder(const char* inside = "")
{
	AsciiString folder;
	folder.format("%sMatchLogs/%s", TheGlobalData->getPath_UserData().str(), inside);
	return folder;
}

template <typename... Args> void add(const char* format, Args... args)
{
	char line[512];
	const int length = snprintf(line, sizeof(line), format, args...);
	s_text.append(line, std::min<size_t>(length < 0 ? 0 : length, sizeof(line) - 1));
}

Int getKind(const ThingTemplate* kind)
{
	const auto known = s_kinds.find(kind);
	if (known != s_kinds.end())
		return known->second;
	const Int number = (Int)s_kinds.size();
	s_kinds[kind] = number;
	add("T %d %s\n", number, kind->getName().str());
	return number;
}

// The slot list has "H<name>,<address>,<port>,..." for every person
AsciiString withoutNames(const AsciiString& slots)
{
	std::string from = slots.str(), to;
	size_t at = from.find(";S=");
	if (at == std::string::npos)
		return AsciiString::TheEmptyString;
	at += 3;
	to = from.substr(0, at);
	for (Int i = 0, person = 1; i < MAX_SLOTS; ++i)
	{
		const size_t end = from.find(':', at) + 1;
		std::string slot = from.substr(at, end - at);
		if (end == 0 || !strchr("HCOX", slot[0]))
			return AsciiString::TheEmptyString; // a name had a colon
		if (slot[0] == 'H')
		{
			size_t rest = slot.find(','); // after the name
			for (Int k = 0; k < 2 && rest != std::string::npos; ++k)
				rest = slot.find(',', rest + 1);
			char name[32];
			snprintf(name, sizeof(name), "HPlayer%d,%X,0", person, person);
			if (rest == std::string::npos)
				return AsciiString::TheEmptyString;
			slot = name + slot.substr(rest);
			++person;
		}
		to += slot;
		at = end;
	}
	if (from.size() - at > 1) // only the semicolon may be left
		return AsciiString::TheEmptyString;
	return (to + from.substr(at)).c_str();
}

void clear()
{
	s_text.clear();
	s_kinds.clear();
	s_last = s_now = 0;
	s_knowsPlayers = false;
	std::fill(std::begin(s_isOut), std::end(s_isOut), false);
}

void addPlayers()
{
	s_knowsPlayers = true;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		const Player* const player = ThePlayerList->getNthPlayer(i);
		const Int slot = ThePlayerList->getSlotIndex(i);
		const GameSlot* const info = TheGameInfo && slot >= 0 ? TheGameInfo->getConstSlot(slot) : nullptr;
		if (!info || !player->getPlayerTemplate())
			continue;
		const char* kind = "human";
		char level[2] = {};
		if (player->getPlayerType() != PLAYER_HUMAN)
		{
			level[0] = player->livesOnItsIncome() ? 'F' : player->isMaverickAIPlayer() ? 'X' : player->isGuestAIPlayer() ? 'G' : "EMH"[player->getPlayerDifficulty()];
			kind = level;
		}
		add("P %d %d %s %s %d %d%s\n", i, slot, kind, player->getPlayerTemplate()->getName().str(), info->getTeamNumber(), info->getStartPos(), player->isLocalPlayer() ? " local" : "");
	}
}

void addValues(UnsignedInt frame)
{
	struct Values { Int army, base, gatherers, builders, depots, factories, defenses, troops, aircraft; } all[MAX_PLAYER_COUNT] = {};
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		const Player* const player = obj->getControllingPlayer();
		if (!player || obj->isEffectivelyDead())
			continue;
		Values& v = all[player->getPlayerIndex()];
		const Bool isStructure = obj->isKindOf(KINDOF_STRUCTURE), isAircraft = obj->isKindOf(KINDOF_AIRCRAFT), attacks = obj->isKindOf(KINDOF_CAN_ATTACK);
		(isStructure ? v.base : v.army) += obj->getTemplate()->friend_getBuildCost();
		v.gatherers += obj->isKindOf(KINDOF_HARVESTER);
		v.builders += obj->isKindOf(KINDOF_DOZER);
		v.depots += obj->isKindOf(KINDOF_FS_SUPPLY_CENTER);
		v.factories += obj->isKindOf(KINDOF_FS_FACTORY);
		v.defenses += obj->isKindOf(KINDOF_FS_BASE_DEFENSE);
		v.aircraft += isAircraft && attacks;
		v.troops += attacks && !isStructure && !isAircraft;
	}
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		if (ThePlayerList->getSlotIndex(i) < 0)
			continue;
		Player* const player = ThePlayerList->getNthPlayer(i);
		const Values& v = all[i];
		add("V %u %d %u %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", frame, i, player->getMoney()->countMoney(), player->getScoreKeeper()->getTotalMoneyEarned(), player->getScoreKeeper()->getTotalMoneySpent(),
			v.army, v.base, v.gatherers, v.builders, v.depots, v.factories, v.defenses, v.troops, v.aircraft, player->getEnergy()->getProduction(), player->getEnergy()->getConsumption(),
			player->getRankLevel(), player->getSciencePurchasePoints());
	}
	s_last = frame;
}

void addDefeated(UnsignedInt frame)
{
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		if (!s_isOut[i] && ThePlayerList->getSlotIndex(i) >= 0 && TheVictoryConditions->hasSinglePlayerBeenDefeated(ThePlayerList->getNthPlayer(i)))
		{
			s_isOut[i] = true;
			add("out %u %d\n", frame, i);
		}
}

std::string read(const AsciiString& name)
{
	std::string data;
	if (File* file = TheFileSystem->openFile(name.str(), File::READ | File::BINARY))
	{
		data.resize(file->size());
		data.resize(std::max(0, file->read(data.data(), (Int)data.size())));
		file->close();
	}
	return data;
}

bool write(const AsciiString& name, const std::string& data)
{
	File* file = TheFileSystem->openFile(name.str(), File::WRITE | File::CREATE | File::BINARY);
	if (!file)
		return false;
	const bool isComplete = file->write(data.data(), (Int)data.size()) == (Int)data.size();
	file->close();
	return isComplete;
}

// The recording without names, addresses and the time of day. Empty when it is not as expected: then nothing of it is kept.
std::string getRecording()
{
	std::string data = read(s_recording);
	const AsciiString slots = withoutNames(s_slots);
	const size_t length = s_slots.getLength();
	if (slots.isEmpty() || data.size() < s_slotsAt + length || data.compare(s_slotsAt, length, s_slots.str()) != 0)
		return "";
	data.replace(s_slotsAt, length, slots.str());
	constexpr Int TIMES = 6; // after the signature: begin and end in seconds
	Int times[2];
	memcpy(times, &data[TIMES], sizeof(times));
	times[1] = std::max(0, times[1] - times[0]);
	times[0] = 0;
	memcpy(&data[TIMES], times, sizeof(times));
	memset(&data[s_timeAt], 0, sizeof(SYSTEMTIME));
	return data;
}

void removeOldest()
{
	FilenameList files;
	AsciiString pattern;
	pattern.format("*%s", EXTENSION);
	TheFileSystem->getFileListInDirectory(getFolder(), pattern, files, FALSE);
	size_t tooMany = files.size() > KEPT ? files.size() - KEPT : 0;
	for (const AsciiString& name : files) // the names begin with the date
	{
		if (tooMany == 0)
			break;
		DeleteFile(name.str());
		--tooMany;
	}
}
} // namespace

void MatchLog_begin(Int mode, const AsciiString& recording, Int timeAt, Int slotsAt, const AsciiString& slots)
{
	s_active = false;
	s_file.clear();
	s_numbers.clear();
	if (mode != GAME_SKIRMISH && mode != GAME_LAN && mode != GAME_INTERNET)
		return;
	OptionPreferences options;
	if (!options.getMatchLogEnabled())
		return;
	s_active = true;
	clear();
	s_recording = recording;
	s_slots = slots;
	s_timeAt = timeAt;
	s_slotsAt = slotsAt;

	SYSTEMTIME now;
	GetLocalTime(&now);
	add("ZHMATCH 1\ngame %s %s exe=%08X\nrules %08X\ndate %04d-%02d-%02d\nmode %s\noptions %s\n", TheVersion->getAsciiVersion().str(), TheVersion->getAsciiGitShortHash().str(), TheGlobalData->m_exeCRC,
		TheGlobalData->m_iniCRC, now.wYear, now.wMonth, now.wDay, mode == GAME_SKIRMISH ? "skirmish" : mode == GAME_LAN ? "lan" : "online", withoutNames(slots).str());
}

void MatchLog_update()
{
	if (!s_active || !TheGameLogic || !TheGameLogic->isInGame())
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame == 0)
		return;
	s_now = frame;
	if (!s_knowsPlayers)
		addPlayers();
	if (frame % 30 == 0)
		addDefeated(frame);
	if (frame % EVERY == 0 && frame != s_last)
		addValues(frame);
}

void MatchLog_object(char what, Int player, const Object* obj)
{
	if (!s_active || !obj || !TheGameLogic || TheGameLogic->getFrame() == 0)
		return;
	const Int kind = getKind(obj->getTemplate());
	const Coord3D& at = *obj->getPosition();
	if (what == 'x')
		add("x %u %d %d %d %d %d\n", TheGameLogic->getFrame(), player, kind, (Int)at.x, (Int)at.y, obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1);
	else
		add("%c %u %d %d %d %d\n", what, TheGameLogic->getFrame(), player, kind, (Int)at.x, (Int)at.y);
}

void MatchLog_gained(const char* what, Int player, const AsciiString& name)
{
	if (s_active && TheGameLogic && TheGameLogic->getFrame() != 0)
		add("%s %u %d %s\n", what, TheGameLogic->getFrame(), player, name.str());
}

void MatchLog_mark(const char* what)
{
	if (s_active)
		add("mark %u %s\n", s_now, what);
}

void MatchLog_end()
{
	if (!s_active || s_isReplay)
		return;
	s_active = false;
	const UnsignedInt frame = s_now;
	if (!s_knowsPlayers || std::max(frame, s_last) < SHORTEST || !TheFileSystem || !TheGlobalData)
		return;
	if (frame > s_last && ThePlayerList && TheVictoryConditions && TheGameLogic && TheGameLogic->getFirstObject())
	{
		addDefeated(frame);
		addValues(frame);
	}
	add("end %u\n", std::max(frame, s_last));
	const std::string recording = getRecording();
	add("REPLAY %d\n", (Int)recording.size());
	s_text += recording;
	s_numbers = MatchShare_pack(recording);

	std::string packed(compressBound((uLong)s_text.size()), '\0');
	uLongf size = (uLongf)packed.size();
	if (compress2((Bytef*)packed.data(), &size, (const Bytef*)s_text.data(), (uLong)s_text.size(), 9) != Z_OK)
		return;
	packed.resize(size);
	s_text = std::string();

	SYSTEMTIME now;
	GetLocalTime(&now);
	TheFileSystem->createDirectory(getFolder());
	s_file.format("Match_%04d-%02d-%02d_%02d%02d%02d%s", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, EXTENSION);
	AsciiString path = getFolder();
	path.concat(s_file);
	if (!write(path, packed))
		s_file.clear();
	removeOldest();
}

void MatchLog_beginReplay()
{
	clear();
	add("program %08X rules %08X\n", TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC);
	s_active = s_isReplay = true;
}

bool MatchLog_endReplay(const char* path)
{
	add("end %u\n", s_now);
	s_active = s_isReplay = false;
	std::string text;
	text.swap(s_text);
	return !path || write(path, text);
}

bool MatchLog_writeNumbers(const char* recording, const char* path)
{
	return write(path, MatchShare_pack(read(recording)));
}

bool MatchLog_canShare()
{
	return s_file.isNotEmpty() || (s_active && s_last >= SHORTEST);
}

bool MatchLog_share()
{
	if (s_file.isEmpty())
		return false;
	TheFileSystem->createDirectory(getFolder());
	AsciiString name = s_file;
	name.truncateBy((Int)strlen(EXTENSION));
	return MatchShare_send(getFolder("Share/"), name, s_numbers);
}
