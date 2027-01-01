// Definitive Edition: A small scene that shows several improvements at once: objects are put on the map, get orders at certain times,
// and pictures are taken. Option "demo" of -lanSelfTest, the scene is in the text file DEFINITIVE_DEMO, one command in each line:
//   select <second> <names>|none                 what the player has selected, for the control bar
//   place flat <radius> | <x> <y> | fight        middle of the scene, everything else is relative to it
//   start <second>                               second 0 of the scene is this second of the match, before that nothing is drawn if it is late
//   levels <n>                                   ground and plants, 0 = like the original
//   bar                                          the control bar stays
//   color me|enemy <n>
//   put <name> <object> <x> <y> <degrees> [me|enemy|neutral]
//   shot <second> <x> <y> <degrees> <zoom> [<pitch in degrees>]      a picture, the camera is there since the last one
//   film <from> <to>                             with DEFINITIVE_FILM, see ShowFilm.h: a film of this part instead of single pictures
//   cam|cut <second> <x> <y> <degrees> <zoom> [<pitch>]              the camera of the film goes smoothly from place to place, cut = jumps there
//   speed <second> <factor>                      slow motion of the film from this second on: 1, 0.5, 0.25
//   at <second> move|shoot <name> <x> <y>  |  attack <name> <name>  |  idle|stop <name>  |  kill <name> [EXPLODED]  |  hit <name> <damage>  |  health <name> <part>
//               |  fx <name> <x> <y> <z>  |  state <name> +<condition>|-<condition>  |  light NIGHT|MORNING|AFTERNOON|EVENING  |  turn <name> <degrees>
//               |  ready <name> <seconds>  |  power <name> <x> <y>      the special power of a building is loaded in so many seconds, or is used at once
// Times are seconds of the scene, before its start they are negative.

#include "PreRTS.h"

#include "Common/GlobalData.h"
#include "Common/FramePacer.h"
#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/ShowFilm.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/FXList.h"
#include "GameClient/GameClient.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/View.h"
#include "GameLogic/AI.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

extern Int TheLandscapeTestLevel; // W3DLandscape.cpp
extern Int TheGrassTestLevel; // W3DGrass.cpp
Coord3D ShowObject_findPlace(Real radius);

namespace
{
struct Shot { Real time = 0.0f, x = 0.0f, y = 0.0f, angle = 0.0f, zoom = 1.0f, pitch = 0.0f; bool isCut = false; };
struct Event { Real time = 0.0f; std::vector<std::string> words; bool isDone = false; };
std::vector<Shot> s_shots, s_cameras;
std::vector<std::pair<Real, Real>> s_speeds;
std::vector<std::pair<Real, std::string>> s_selections;
Real s_from = 0.0f, s_to = 10.0f;
std::vector<Event> s_events;
std::vector<std::vector<std::string>> s_puts;
std::map<std::string, ObjectID> s_ids;
std::vector<std::string> s_place;
Real s_start = 8.0f;
Coord3D s_middle = {};
bool s_isRead = false, s_hasBar = false, s_isSet = false;
Int s_colors[2] = { 1, 2 };

Real number(const std::vector<std::string>& words, size_t at, Real otherwise = 0.0f) { return at < words.size() ? (Real)atof(words[at].c_str()) : otherwise; }

void read()
{
	if (s_isRead)
		return;
	s_isRead = true;
	const char* name = getenv("DEFINITIVE_DEMO");
	std::ifstream file(name ? name : "");
	for (std::string line; std::getline(file, line);)
	{
		std::istringstream in(line.substr(0, line.find('#')));
		std::vector<std::string> words;
		for (std::string word; in >> word;)
			words.push_back(word);
		if (words.empty())
			continue;
		const std::string& what = words[0];
		if (what == "place")
			s_place.assign(words.begin() + 1, words.end());
		else if (what == "start")
			s_start = number(words, 1);
		else if (what == "levels")
			TheLandscapeTestLevel = TheGrassTestLevel = (Int)number(words, 1);
		else if (what == "bar")
			s_hasBar = true;
		else if (what == "color")
			s_colors[words[1] == "me" ? 0 : 1] = (Int)number(words, 2);
		else if (what == "put")
			s_puts.push_back(words);
		else if (what == "shot")
			s_shots.push_back({ number(words, 1), number(words, 2), number(words, 3), number(words, 4), number(words, 5, 1.0f), number(words, 6) });
		else if (what == "film")
		{
			s_from = number(words, 1);
			s_to = number(words, 2);
		}
		else if (what == "cam" || what == "cut")
			s_cameras.push_back({ number(words, 1), number(words, 2), number(words, 3), number(words, 4), number(words, 5, 1.0f), number(words, 6), what == "cut" });
		else if (what == "speed")
			s_speeds.push_back({ number(words, 1), number(words, 2, 1.0f) });
		else if (what == "select")
		{
			std::string names;
			for (size_t i = 2; i < words.size(); ++i)
				names += words[i] + " ";
			s_selections.push_back({ number(words, 1), names });
		}
		else if (what == "at")
			s_events.push_back({ number(words, 1), std::vector<std::string>(words.begin() + 2, words.end()) });
		else
			LanSelfTest_log(("DEMO unknown " + what).c_str());
	}
}

Object* find(const std::vector<std::string>& words, size_t at)
{
	const auto it = at < words.size() ? s_ids.find(words[at]) : s_ids.end();
	return it != s_ids.end() ? TheGameLogic->findObjectByID(it->second) : nullptr;
}

Coord3D spot(const std::vector<std::string>& words, size_t at)
{
	Coord3D pos = { s_middle.x + number(words, at), s_middle.y + number(words, at + 1), 0.0f };
	pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
	return pos;
}

Player* getEnemy()
{
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		if (ThePlayerList->getNthPlayer(i)->getPlayerType() == PLAYER_COMPUTER && ThePlayerList->getNthPlayer(i)->isPlayerActive() && ThePlayerList->getNthPlayer(i)->isPlayableSide()) // not the civilians of the map
			return ThePlayerList->getNthPlayer(i);
	return ThePlayerList->getNeutralPlayer();
}

Coord3D findFight()
{
	Coord3D best = {};
	Int most = -1;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON))
			continue;
		Int count = 0;
		for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
			if (fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 350.0f)
				count += other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) ? 4 : other->isKindOf(KINDOF_VEHICLE) || other->isKindOf(KINDOF_INFANTRY);
		if (count > most)
		{
			most = count;
			best = *obj->getPosition();
		}
	}
	return best;
}

void set()
{
	TheWritableGlobalData->m_enableDynamicLOD = FALSE;
	ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getLocalPlayer()->getPlayerIndex());
	if (s_place.size() > 1 && s_place[0] == "flat")
		s_middle = ShowObject_findPlace((Real)atof(s_place[1].c_str()));
	else if (s_place.size() > 1)
	{
		s_middle.x = (Real)atof(s_place[0].c_str());
		s_middle.y = (Real)atof(s_place[1].c_str());
	}
	for (const std::vector<std::string>& words : s_puts)
	{
		const ThingTemplate* tmpl = TheThingFactory->findTemplate(AsciiString(words[2].c_str()), FALSE);
		if (!tmpl)
		{
			LanSelfTest_log(("DEMO object not found " + words[2]).c_str());
			continue;
		}
		const std::string owner = words.size() > 6 ? words[6] : "me";
		Player* player = owner == "enemy" ? getEnemy() : owner == "neutral" ? ThePlayerList->getNeutralPlayer() : ThePlayerList->getLocalPlayer();
		const Coord3D pos = spot(words, 3);
		Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, player->getDefaultTeam()); });
		obj->setPosition(&pos);
		obj->setOrientation(number(words, 5) * PI / 180.0f);
		s_ids[words[1]] = obj->getID();
	}
	char text[128];
	snprintf(text, ARRAY_SIZE(text), "DEMO middle %.0f %.0f, %u objects", s_middle.x, s_middle.y, (UnsignedInt)s_ids.size());
	LanSelfTest_log(text);
}

void run(const std::vector<std::string>& words)
{
	const std::string& what = words[0];
	Object* obj = find(words, 1);
	AIUpdateInterface* ai = obj ? obj->getAI() : nullptr;
	if (what == "move" && ai)
	{
		const Coord3D pos = spot(words, 2);
		ai->aiMoveToPosition(&pos, CMD_FROM_PLAYER);
	}
	else if (what == "shoot" && ai)
	{
		const Coord3D pos = spot(words, 2);
		ai->aiAttackPosition(&pos, NO_MAX_SHOTS_LIMIT, CMD_FROM_PLAYER);
	}
	else if (what == "attack" && ai && find(words, 2))
		ai->aiForceAttackObject(find(words, 2), NO_MAX_SHOTS_LIMIT, CMD_FROM_PLAYER);
	else if ((what == "idle" || what == "stop") && ai)
		ai->aiIdle(CMD_FROM_PLAYER);
	else if (what == "turn" && obj)
		obj->setOrientation(number(words, 2) * PI / 180.0f);
	else if (what == "kill" && obj)
	{
		if (words.size() > 2 && words[2] == "EXPLODED")
			obj->kill(DAMAGE_EXPLOSION, DEATH_EXPLODED);
		else
			obj->kill();
	}
	else if (what == "hit" && obj)
	{
		DamageInfo info;
		info.in.m_damageType = DAMAGE_EXPLOSION;
		info.in.m_deathType = DEATH_EXPLODED;
		info.in.m_sourceID = obj->getID();
		info.in.m_amount = number(words, 2);
		obj->attemptDamage(&info);
	}
	else if (what == "health" && obj && obj->getBodyModule())
	{
		BodyModuleInterface* body = obj->getBodyModule();
		body->internalChangeHealth(body->getMaxHealth() * number(words, 2) - body->getHealth());
	}
	else if (what == "fx")
	{
		Coord3D pos = spot(words, 2);
		pos.z += number(words, 4);
		if (const FXList* fx = TheFXListStore->findFXList(words[1].c_str()))
			FXList::doFXPos(fx, &pos);
		else
			LanSelfTest_log(("DEMO effect not found " + words[1]).c_str());
	}
	else if (what == "state" && obj && obj->getDrawable() && words.size() > 2)
	{
		const Int bit = ModelConditionFlags::getSingleBitFromName(words[2].c_str() + 1);
		if (bit >= 0)
			TheGameLogic->asPartOfUpdate([&] {
				if (words[2][0] == '+')
					obj->getDrawable()->setModelConditionState((ModelConditionFlagType)bit);
				else
					obj->getDrawable()->clearModelConditionState((ModelConditionFlagType)bit);
				return true;
			});
	}
	else if ((what == "ready" || what == "power") && obj)
	{
		// the special power of a building: "ready" says when it is loaded, "power" uses it at once (the first one, or the one with the given name)
		for (BehaviorModule** module = obj->getBehaviorModules(); *module; ++module)
		{
			SpecialPowerModuleInterface* power = (*module)->getSpecialPower();
			if (!power || (what == "power" && words.size() > 4 && power->getPowerName() != words[4].c_str()))
				continue;
			TheGameLogic->asPartOfUpdate([&] {
				power->setReadyFrame(TheGameLogic->getFrame() + (what == "ready" ? (UnsignedInt)(number(words, 2) * LOGICFRAMES_PER_SECOND) : 0));
				if (what == "power")
				{
					const Coord3D pos = spot(words, 2);
					obj->doSpecialPowerAtLocation(power->getSpecialPowerTemplate(), &pos, INVALID_ANGLE, COMMAND_FIRED_BY_SCRIPT, TRUE);
				}
				return true;
			});
			break;
		}
	}
	else if (what == "light")
	{
		const std::string& name = words[1];
		if (TheWritableGlobalData->setTimeOfDay(name == "NIGHT" ? TIME_OF_DAY_NIGHT : name == "EVENING" ? TIME_OF_DAY_EVENING : name == "MORNING" ? TIME_OF_DAY_MORNING : TIME_OF_DAY_AFTERNOON))
			TheGameClient->setTimeOfDay(TheGlobalData->m_timeOfDay);
	}
	else
		LanSelfTest_log(("DEMO cannot do " + what + (words.size() > 1 ? " " + words[1] : "")).c_str());
}
}

int ShowDemo_getColor(bool isEnemy)
{
	read();
	return s_colors[isEnemy ? 1 : 0];
}

/// Until shortly before the scene the match runs as fast as possible and without pictures.
bool ShowDemo_isSkipping()
{
	read();
	return s_start > 20.0f && TheGameLogic->getFrame() < (UnsignedInt)((s_start - 6.0f) * LOGICFRAMES_PER_SECOND);
}

namespace
{
Real groundAt(const Shot& shot) { return TheTerrainLogic->getGroundHeight(s_middle.x + shot.x, s_middle.y + shot.y); }

/// Smooth curve through the values of the keys at, at + 1, with the speed at each key taken from its neighbours.
template <typename Get> Real between(size_t first, size_t last, size_t at, Real part, Get get)
{
	const auto slope = [&](size_t key) {
		const size_t a = key > first ? key - 1 : key, b = key < last ? key + 1 : key;
		return a == b ? 0.0f : (get(s_cameras[b]) - get(s_cameras[a])) / (s_cameras[b].time - s_cameras[a].time);
	};
	if (at >= last)
		return get(s_cameras[last]);
	const Real length = s_cameras[at + 1].time - s_cameras[at].time, t2 = part * part, t3 = t2 * part;
	return (2 * t3 - 3 * t2 + 1) * get(s_cameras[at]) + (t3 - 2 * t2 + part) * length * slope(at) + (3 * t2 - 2 * t3) * get(s_cameras[at + 1]) + (t3 - t2) * length * slope(at + 1);
}

void moveCamera(Real time)
{
	if (s_cameras.empty())
		return;
	size_t at = 0;
	while (at + 1 < s_cameras.size() && s_cameras[at + 1].time <= time)
		++at;
	size_t first = at, last = at;
	while (first > 0 && !s_cameras[first].isCut)
		--first;
	while (last + 1 < s_cameras.size() && !s_cameras[last + 1].isCut)
		++last;
	const Real part = at < last ? std::clamp((time - s_cameras[at].time) / (s_cameras[at + 1].time - s_cameras[at].time), 0.0f, 1.0f) : 0.0f;
	const Coord3D to = { s_middle.x + between(first, last, at, part, [](const Shot& s) { return s.x; }), s_middle.y + between(first, last, at, part, [](const Shot& s) { return s.y; }),
		between(first, last, at, part, groundAt) };
	const Real pitch = between(first, last, at, part, [](const Shot& s) { return s.pitch; });
	ShowFilm_setGround(to.z);
	TheTacticalView->setAngle(between(first, last, at, part, [](const Shot& s) { return s.angle; }) * PI / 180.0f);
	if (pitch != 0.0f)
		TheTacticalView->setPitch(pitch * PI / 180.0f);
	TheTacticalView->setZoom(expf(between(first, last, at, part, [](const Shot& s) { return logf(s.zoom); })));
	const Coord3D onGround = { to.x, to.y, 0.0f };
	TheTacticalView->lookAt(&onGround);
}

/// Units of the script stay selected, without a line "select" nothing is selected.
void select(Real time)
{
	if (s_selections.empty())
		TheInGameUI->deselectAllDrawables();
	for (std::pair<Real, std::string>& selection : s_selections)
		if (!selection.second.empty() && time >= selection.first)
		{
			TheInGameUI->deselectAllDrawables();
			std::istringstream names(selection.second);
			for (std::string name; names >> name;)
			{
				const auto it = s_ids.find(name);
				Object* obj = it != s_ids.end() ? TheGameLogic->findObjectByID(it->second) : nullptr;
				if (obj && obj->getDrawable())
					TheInGameUI->selectDrawable(obj->getDrawable());
			}
			selection.second.clear();
		}
}

/// Called for every picture. The one that was drawn last is complete now.
bool film(UnsignedInt frame)
{
	static UnsignedInt last = 0;
	static bool isRunning = false, isOver = false;
	if (isOver || frame < 60 || ShowDemo_isSkipping())
		return !isOver;
	if (!s_isSet)
	{
		s_isSet = true;
		set();
		if (s_hasBar)
			TheRadar->forceOn(ThePlayerList->getLocalPlayer()->getPlayerIndex(), TRUE);
		ShowFilm_start();
	}
	const Real logicTime = (Real)frame / LOGICFRAMES_PER_SECOND - s_start, time = logicTime + (TheFramePacer->getLogicFramePhase() - 1.0f) / LOGICFRAMES_PER_SECOND;
	if (!s_place.empty() && s_place[0] == "fight" && time < s_from - 1.0f)
		if (const Coord3D place = findFight(); place.x != 0.0f)
			s_middle = place;
	if (isRunning)
		ShowFilm_takePicture();
	if (isRunning && time >= s_to)
	{
		isOver = true;
		char text[64];
		snprintf(text, ARRAY_SIZE(text), "DEMO film %d pictures", ShowFilm_end());
		LanSelfTest_log(text);
		return false;
	}
	if (!isRunning && time >= s_from)
	{
		isRunning = true;
		ShowFilm_run(true);
	}
	if (frame != last)
		for (Event& event : s_events)
			if (!event.isDone && logicTime >= event.time)
			{
				event.isDone = true;
				run(event.words);
			}
	last = frame;
	for (const std::pair<Real, Real>& speed : s_speeds)
		if (time >= speed.first)
			ShowFilm_setSpeed(speed.second);
	if (!s_hasBar)
	{
		HideControlBar();
		if (TheInGameUI->isMessagesOn())
			TheInGameUI->toggleMessages(); // "Unit under attack"
	}
	select(time);
	moveCamera(time);
	return true;
}
}

/// Called for every picture. Returns false as soon as everything was shown.
bool ShowDemo_update(UnsignedInt frame)
{
	static UnsignedInt last = 0;
	static size_t shown = 0;
	read();
	if (ShowFilm_isWanted())
		return film(frame);
	if (frame == last || frame < 60 || ShowDemo_isSkipping())
		return true;
	last = frame;
	if (!s_isSet)
	{
		s_isSet = true;
		set();
	}
	const Real time = ((Real)frame - s_start * LOGICFRAMES_PER_SECOND) / LOGICFRAMES_PER_SECOND;
	for (Event& event : s_events)
		if (!event.isDone && time >= event.time)
		{
			event.isDone = true;
			run(event.words);
		}
	if (!s_place.empty() && s_place[0] == "fight" && time < -1.0f)
		if (const Coord3D place = findFight(); place.x != 0.0f)
			s_middle = place;
	if (shown >= s_shots.size())
		return false;
	if (!s_hasBar)
		HideControlBar();
	select(time);
	const Shot& shot = s_shots[shown];
	Coord3D to = { s_middle.x + shot.x, s_middle.y + shot.y, 0.0f };
	to.z = TheTerrainLogic->getGroundHeight(to.x, to.y);
	TheTacticalView->setAngle(shot.angle * PI / 180.0f);
	if (shot.pitch != 0.0f)
		TheTacticalView->setPitch(shot.pitch * PI / 180.0f);
	TheTacticalView->setZoom(shot.zoom);
	TheTacticalView->lookAt(&to);
	if (time >= shot.time)
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		char text[64];
		snprintf(text, ARRAY_SIZE(text), "SHOT %u DEMO angle=%.0f zoom=%.2f", (UnsignedInt)shown, shot.angle, shot.zoom);
		LanSelfTest_log(text);
		++shown;
	}
	return true;
}
