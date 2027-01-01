// Definitive Edition: Puts any object on the map and takes pictures of it in all its states, to look at new models.
// Option "show" of -lanSelfTest, what to show is in the environment variable DEFINITIVE_SHOW:
//   object;view,view,...;state,state,...;place     view = angle:zoom[:pitch], state = names of model conditions joined by +, NONE, KILL or BUY=name of an upgrade (stays for all later pictures)
//   further states: MORNING, EVENING, STEALTH, FLASH (just selected), LIGHT (an explosion beside it), FOG (only what the object sees itself)
//   READY=n: its special powers are ready in n steps of the match, HURT=n: real damage until n percent of its health are left, HEAL,
//   FIRE: its special power hits the corner of the map, POWEROFF / POWERON: the buildings of DEFINITIVE_SHOW_WITH vanish and come back, AWAY: the view is somewhere else. Without names of model conditions in all states the game
//   sets these itself, so that the way through a match can be seen (silo with a ready missile that is shot at): NONE,READY=300,NONE,HURT=55,HURT=20,HEAL
//   DRIVE: it drives off and the view follows it (tracks, wheels, dust); as states DRIVE,DRIVE+NONE the second one shows it later on its way
//   (DEFINITIVE_SHOW_DEATH=EXPLODED: it dies by an explosion)
//   DIE12 = the picture 12 steps of the match after the death of the object, for how it falls apart: DIE3,DIE9,DIE30 ...
// Called by Tests/Lan/object.ps1.

#include "PreRTS.h"

#include "Common/LanSelfTest.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Damage.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BehaviorModule.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/CreateModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "Definitive/Diagnostics/PerfStats.h"
#include "GraphicsDriver/GraphicsDriver.h"

#include <string>
#include <vector>

namespace
{
struct ViewOfObject { Real angle = 0.0f, zoom = 0.5f, pitch = 0.0f; };

}

std::vector<std::string> ShowObject_split(const std::string& text, char at)
{
	std::vector<std::string> parts(1);
	for (char c : text)
		if (c == at)
			parts.emplace_back();
		else
			parts.back() += c;
	return parts;
}

bool contains(const std::string& state, const char* name)
{
	return state.find(name) != std::string::npos;
}

/// The flattest place without anything on it; on request one with water beside it.
Coord3D ShowObject_findPlace(Real radius, bool besideWater)
{
	Region3D area;
	TheTerrainLogic->getExtent(&area);
	Coord3D best = { (area.lo.x + area.hi.x) / 2, (area.lo.y + area.hi.y) / 2, 0.0f };
	Real bestDifference = 1e9f;
	for (Real y = area.lo.y + radius * 2; y < area.hi.y - radius * 2; y += 40.0f)
		for (Real x = area.lo.x + radius * 2; x < area.hi.x - radius * 2; x += 40.0f)
		{
			Real low = 1e9f, high = -1e9f;
			for (Int i = 0; i < 25; ++i)
			{
				const Real px = x + (i % 5 - 2) * radius / 2, py = y + (i / 5 - 2) * radius / 2, h = TheTerrainLogic->getGroundHeight(px, py);
				low = std::min(low, h);
				high = std::max(high, h);
				if (TheTerrainLogic->isUnderwater(px, py))
					high = 1e9f;
			}
			if (high - low >= bestDifference)
				continue;
			if (besideWater)
			{
				Int wet = 0;
				for (Int i = 0; i < 16; ++i)
					wet += TheTerrainLogic->isUnderwater(x + radius * 1.5f * cosf(i * PI / 8), y + radius * 1.5f * sinf(i * PI / 8));
				if (wet < 4)
					continue;
			}
			const Coord3D pos = { x, y, 0.0f };
			if (ThePartitionManager->getClosestObject(&pos, radius * 1.3f, FROM_CENTER_2D))
				continue;
			best = pos;
			bestDifference = high - low;
		}
	best.z = TheTerrainLogic->getGroundHeight(best.x, best.y);
	return best;
}

static const auto split = ShowObject_split;

Coord3D ShowObject_findPlace(Real radius)
{
	return ShowObject_findPlace(radius, false);
}

/// What happens when a building is finished: its countdowns start.
static void finish(Object* obj)
{
	TheGameLogic->asPartOfUpdate([&] {
		for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
			if (CreateModuleInterface* create = (*m)->getCreate())
				create->onBuildComplete();
		return true;
	});
}

/// DEFINITIVE_SHOW_WITH=ChinaPowerPlant,...: further buildings of the same player outside of the picture, for example for electricity.
static void placeHelpers(const Coord3D& place, Player* player, bool wanted)
{
	static std::vector<ObjectID> helpers;
	for (ObjectID helper : helpers)
		if (Object* obj = wanted ? nullptr : TheGameLogic->findObjectByID(helper))
			TheGameLogic->asPartOfUpdate([&] { TheGameLogic->destroyObject(obj); return true; });
	helpers.clear();
	const char* with = getenv("DEFINITIVE_SHOW_WITH");
	Real aside = 260.0f;
	if (wanted)
		for (const std::string& name : split(with ? with : "", ','))
			if (const ThingTemplate* tmpl = TheThingFactory->findTemplate(AsciiString(name.c_str()), FALSE))
			{
				Coord3D pos = place;
				pos.x += place.x > 1000.0f ? -aside : aside;
				pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
				Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, player->getDefaultTeam()); });
				obj->setPosition(&pos);
				finish(obj);
				helpers.push_back(obj->getID());
				aside += 130.0f;
			}
}

/// Returns false as soon as everything was shown.
bool ShowObject_update(UnsignedInt frame)
{
	const UnsignedInt first = 90, step = 45, afterKill = 330;
	static UnsignedInt last = 0, begin = first;
	static size_t shot = 0;
	static UnsignedInt killed = 0;
	static ObjectID id = INVALID_ID;
	static Coord3D place;
	static std::vector<ViewOfObject> views;
	static std::vector<std::string> states;
	static ModelConditionFlags used;
	char text[256];

	if (const char* effects = getenv("DEFINITIVE_SHOW"); effects && strncmp(effects, "fx:", 3) == 0)
		return ShowEffects_update(frame, effects + 3);
	if (frame == last || frame < first)
		return true;
	last = frame;
	if (views.empty())
	{
		const char* wanted = getenv("DEFINITIVE_SHOW");
		const std::vector<std::string> parts = split(wanted ? wanted : "", ';');
		for (const std::string& view : split(parts.size() > 1 ? parts[1] : "", ','))
		{
			views.emplace_back();
			sscanf(view.c_str(), "%f:%f:%f", &views.back().angle, &views.back().zoom, &views.back().pitch);
		}
		states = split(parts.size() > 2 ? parts[2] : "NONE", ',');
		for (const std::string& state : states)
			for (const std::string& name : split(state, '+'))
			{
				const Int bit = ModelConditionFlags::getSingleBitFromName(name.c_str());
				if (bit >= 0)
					used.set(bit);
				else if (name != "NONE" && name != "KILL" && name.compare(0, 3, "DIE") != 0 && name != "MORNING" && name != "EVENING" && name != "STEALTH" && name != "FLASH" && name != "LIGHT" && name != "FOG" && name.compare(0, 4, "BUY=") != 0 && name.compare(0, 6, "READY=") != 0 && name.compare(0, 5, "HURT=") != 0 && name != "HEAL" && name != "FIRE" && name != "DRIVE" && name != "AWAY" && name != "POWEROFF" && name != "POWERON")
				{
					snprintf(text, ARRAY_SIZE(text), "SHOW unknown state %.100s", name.c_str());
					LanSelfTest_log(text);
				}
			}
		const ThingTemplate* tmpl = TheThingFactory->findTemplate(AsciiString(parts[0].c_str()), FALSE);
		if (!tmpl)
		{
			LanSelfTest_log("SHOW object not found");
			return false;
		}
		Player* player = ThePlayerList->getLocalPlayer();
		ThePartitionManager->revealMapForPlayerPermanently(player->getPlayerIndex());
		place = ShowObject_findPlace(110.0f, parts.size() > 3 && parts[3] == "water");
		Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, player->getDefaultTeam()); });
		obj->setPosition(&place);
		obj->setOrientation(tmpl->getPlacementViewAngle());
		id = obj->getID();
		if (getenv("DEFINITIVE_SHOW_WITH"))
		{
			finish(obj);
			placeHelpers(place, player, true);
		}
		snprintf(text, ARRAY_SIZE(text), "SHOW %s at %.0f %.0f height %.1f", tmpl->getName().str(), place.x, place.y, place.z);
		LanSelfTest_log(text);
	}

	if (shot >= views.size() * states.size())
		return frame < begin + 30; // the file of the last picture is still being written
	const std::string& state = states[shot / views.size()];
	const ViewOfObject& view = views[shot % views.size()];
	Object* obj = TheGameLogic->findObjectByID(id);
	const bool die = state.compare(0, 3, "DIE") == 0;
	const bool kill = state == "KILL" || die, fog = contains(state, "FOG");
	static const TimeOfDay normal = TheGlobalData->m_timeOfDay;
	const TimeOfDay time_of_day = contains(state, "NIGHT") ? TIME_OF_DAY_NIGHT : contains(state, "EVENING") ? TIME_OF_DAY_EVENING : contains(state, "MORNING") ? TIME_OF_DAY_MORNING : normal;
	static bool fogged = false;
	if (frame == begin)
	{
		if (TheWritableGlobalData->setTimeOfDay(time_of_day))
			TheGameClient->setTimeOfDay(TheGlobalData->m_timeOfDay);
		if (fog != fogged)
		{
			const Int player = ThePlayerList->getLocalPlayer()->getPlayerIndex();
			if (fog)
				ThePartitionManager->undoRevealMapForPlayerPermanently(player);
			else
				ThePartitionManager->revealMapForPlayerPermanently(player);
			fogged = fog;
		}
		TheInGameUI->deselectAllDrawables();
		TheTacticalView->setAngle(view.angle * PI / 180.0f);
		if (view.pitch != 0.0f)
			TheTacticalView->setPitch(view.pitch * PI / 180.0f);
		TheTacticalView->setZoom(view.zoom);
		Coord3D target = place;
		if (contains(state, "AWAY"))
			target.y += place.y > 1000.0f ? -700.0f : 700.0f;
		TheTacticalView->lookAt(&target);
		for (const std::string& name : split(state, '+'))
		{
			if (name.compare(0, 4, "BUY=") != 0 || !obj)
				continue;
			const UpgradeTemplate* upgrade = TheUpgradeCenter->findUpgrade(AsciiString(name.c_str() + 4));
			TheGameLogic->asPartOfUpdate([&] {
				if (upgrade && upgrade->getUpgradeType() == UPGRADE_TYPE_PLAYER)
					obj->getControllingPlayer()->addUpgrade(upgrade, UPGRADE_STATUS_COMPLETE);
				else if (upgrade)
					obj->giveUpgrade(upgrade);
				return true;
			});
			snprintf(text, ARRAY_SIZE(text), "SHOW upgrade %.100s %s", name.c_str() + 4, upgrade ? "bought" : "is unknown");
			LanSelfTest_log(text);
		}
		for (const std::string& name : split(state, '+'))
		{
			if (!obj || shot % views.size() != 0)
				continue;
			TheGameLogic->asPartOfUpdate([&] {
				if (name.compare(0, 6, "READY=") == 0)
				{
					for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
						if (SpecialPowerModuleInterface* power = (*m)->getSpecialPower())
							power->setReadyFrame(frame + atoi(name.c_str() + 6));
				}
				else if (name.compare(0, 5, "HURT=") == 0)
				{
					DamageInfo info;
					info.in.m_damageType = DAMAGE_UNRESISTABLE;
					info.in.m_deathType = DEATH_NORMAL;
					info.in.m_sourceID = INVALID_ID;
					info.in.m_amount = obj->getBodyModule()->getHealth() - obj->getBodyModule()->getMaxHealth() * atoi(name.c_str() + 5) / 100.0f;
					obj->attemptDamage(&info);
				}
				else if (name == "HEAL")
					obj->healCompletely();
				else if (name.compare(0, 5, "DRIVE") == 0 && obj->getAIUpdateInterface())
				{
					const Coord3D goal = { place.x > 1000.0f ? 200.0f : place.x + 1500.0f, place.y, 0.0f };
					obj->getAIUpdateInterface()->aiMoveToPosition(&goal, CMD_FROM_AI);
				}
				else if (name == "FIRE")
				{
					const Coord3D corner = { place.x > 1000.0f ? 150.0f : place.x + 1500.0f, place.y > 1000.0f ? 150.0f : place.y + 1500.0f, 0.0f };
					for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
						if (SpecialPowerModuleInterface* power = (*m)->getSpecialPower())
							power->doSpecialPowerAtLocation(&corner, 0.0f, 0);
				}
				return true;
			});
		}
		if (state == "POWEROFF" || state == "POWERON")
			placeHelpers(place, ThePlayerList->getLocalPlayer(), state == "POWERON");
		if (kill && obj && !obj->isEffectivelyDead())
		{
			const char* death = getenv("DEFINITIVE_SHOW_DEATH"); // EXPLODED: soldiers are thrown into the air
			if (death && strcmp(death, "EXPLODED") == 0)
				obj->kill(DAMAGE_EXPLOSION, DEATH_EXPLODED);
			else
				obj->kill();
			killed = frame;
		}
	}
	if (contains(state, "DRIVE") && obj)
		TheTacticalView->lookAt(obj->getPosition());
	else if (obj && obj->getHeightAboveTerrain() > 20.0f) // something that flies: aim behind it, so that it is in the middle of the picture
	{
		const Real angle = view.angle * PI / 180.0f, pitch = (view.pitch != 0.0f ? view.pitch : TheGlobalData->m_cameraPitch) * PI / 180.0f;
		Coord3D target = *obj->getPosition();
		target.x -= sinf(angle) * obj->getHeightAboveTerrain() / tanf(pitch);
		target.y += cosf(angle) * obj->getHeightAboveTerrain() / tanf(pitch);
		TheTacticalView->setZoom(view.zoom + obj->getHeightAboveTerrain() / (TheGlobalData->m_maxCameraHeight + obj->getPosition()->z - obj->getHeightAboveTerrain())); // same distance as to something on the ground
		target.z = 0.0f; // else lookAt corrects the height a second time, with the old direction of the camera
		TheTacticalView->lookAt(&target);
	}
	if (die)
	{
		if (frame >= killed + atoi(state.c_str() + 3))
		{
			TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
			snprintf(text, ARRAY_SIZE(text), "SHOT %u %s angle=%.0f zoom=%.2f", (UnsignedInt)shot, state.c_str(), view.angle, view.zoom);
			LanSelfTest_log(text);
			begin = frame + 1;
			++shot;
		}
		return true;
	}
	if (obj && obj->getDrawable() && !kill)
	{
		ModelConditionFlags wanted;
		for (const std::string& name : split(state, '+'))
		{
			const Int bit = ModelConditionFlags::getSingleBitFromName(name.c_str());
			if (bit >= 0)
				wanted.set(bit);
		}
		TheGameLogic->asPartOfUpdate([&] { obj->getDrawable()->clearAndSetModelConditionFlags(used, wanted); return true; });
		obj->getDrawable()->setEffectiveOpacity(0.0f, contains(state, "STEALTH") ? 0.45f : 1.0f);
	}
	const UnsignedInt time = kill && shot % views.size() == 0 ? afterKill : step;
	if (frame == begin + time - 9 && contains(state, "FLASH") && obj && obj->getDrawable())
		obj->getDrawable()->flashAsSelected();
	if (frame == begin + time - 10 && contains(state, "LIGHT"))
	{
		const RGBColor color = { 1.0f, 0.65f, 0.3f };
		const Real angle = (view.angle + 200.0f) * PI / 180.0f;
		const Coord3D from = { place.x + cosf(angle) * 90.0f, place.y + sinf(angle) * 90.0f, place.z + 25.0f };
		TheDisplay->createLightPulse(&from, &color, 40.0f, 130.0f, 2, 60);
	}
	if (frame == begin + time - 6)
	{
		// DEFINITIVE_COMPARE=skins or levels: the same moment three times, twice as usual (what differs there differs by itself) and
		// once with the skins moved on the processor or only with full models.
		const char* compare = getenv("DEFINITIVE_COMPARE");
		const bool skins = compare && strcmp(compare, "skins") == 0;
		Definitive::Diagnostics::PerfStats::Snapshot before, after;
		for (int i = 0; i < (compare ? 3 : 1); ++i)
		{
			if (compare)
			{
				// The picture on file can be the one before the last, so everything is drawn twice.
				Definitive::Graphics::setComparison(i == 2 && skins, i == 2 && !skins);
				TheDisplay->draw();
				before = Definitive::Diagnostics::PerfStats::getCurrentWindowSnapshot();
				TheDisplay->draw();
				after = Definitive::Diagnostics::PerfStats::getCurrentWindowSnapshot();
			}
			TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
			if (obj && obj->getDrawable() && getenv("DEFINITIVE_SHOW_STATE"))
			{
				std::string names;
				for (Int bit = 0; bit < MODELCONDITION_COUNT; ++bit)
					if (obj->getDrawable()->getModelConditionFlags().test(bit))
						names += std::string(" ") + ModelConditionFlags::getNameFromSingleBit(bit);
				LanSelfTest_log(("STATE" + names).substr(0, 200).c_str());
			}
			snprintf(text, ARRAY_SIZE(text), "SHOT %u %s%s angle=%.0f zoom=%.2f", (UnsignedInt)shot, state.c_str(), !compare ? "" : i == 0 ? "_a" : i == 1 ? "_b" : "_c", view.angle, view.zoom);
			LanSelfTest_log(text);
			if (compare && Definitive::Diagnostics::PerfStats::isEnabled()) // proves that the pictures were really drawn in different ways
			{
				snprintf(text, ARRAY_SIZE(text), "DRAWN %c bent=%llu triangles=%llu", 'a' + i, (unsigned long long)(after.skinBendVertices - before.skinBendVertices),
					(unsigned long long)(after.triangles - before.triangles));
				LanSelfTest_log(text);
			}
		}
		if (compare)
			Definitive::Graphics::setComparison(false, false);
	}
	if (frame >= begin + time)
	{
		begin = frame + 1;
		++shot;
	}
	return true;
}
