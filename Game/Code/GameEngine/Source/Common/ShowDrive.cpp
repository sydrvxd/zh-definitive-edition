// Definitive Edition: A vehicle drives a small course, so its springs can be looked at: it starts, turns, brakes, shoots and is hit.
// Option "drive" of -lanSelfTest, what drives is in the environment variable DEFINITIVE_DRIVE:
//   object;zoom;step,step,...     a picture is taken at these steps of the match after the start
// The attitude of the vehicle is logged for each step.

#include "PreRTS.h"

#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"
#include "GameLogic/AI.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#include <cstdlib>
#include <string>
#include <vector>

Coord3D ShowObject_findPlace(Real radius);

namespace
{
Coord3D s_repairPlace;
UnsignedInt s_repairStart = 0;
}

void ShowRepair_start(const Coord3D &place)
{
	s_repairPlace = place;
	s_repairStart = TheGameLogic->getFrame();
}

/// True while it has the camera.
bool ShowRepair_update(UnsignedInt frame)
{
	static UnsignedInt last = 0;
	if (s_repairStart == 0 || frame < s_repairStart || frame > s_repairStart + 700)
		return false;
	TheTacticalView->setAngle(0.0f); // (without uncovering the map, that would change the match)
	TheTacticalView->setZoom(0.6f);
	TheTacticalView->lookAt(&s_repairPlace);
	const UnsignedInt passed = frame - s_repairStart;
	if (frame != last && ((passed >= 54 && passed <= 150 && passed % 6 == 0) || (passed > 150 && passed % 50 == 0)))
	{
		char text[64];
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		snprintf(text, ARRAY_SIZE(text), "SHOT %u REPAIR%u", passed, frame);
		LanSelfTest_log(text);
	}
	last = frame;
	return true;
}

/// Returns false as soon as the course is over.
bool ShowDrive_update(UnsignedInt frame)
{
	constexpr UnsignedInt START = 120, TURN = 90, STOP = 170, SHOOT = 230, REST = 330, HIT = 360, BLAST = 420, END = 480;
	static UnsignedInt last = 0;
	static ObjectID id = INVALID_ID, enemy = INVALID_ID;
	static Real zoom = 0.3f;
	static std::vector<UnsignedInt> pictures;
	static Coord3D from, ahead;
	char text[256];

	if (frame == last || frame < 60)
		return true;
	last = frame;
	if (id == INVALID_ID)
	{
		const char *wanted = getenv("DEFINITIVE_DRIVE");
		std::string name = wanted ? wanted : "", rest;
		if (const size_t at = name.find(';'); at != std::string::npos)
		{
			rest = name.substr(at + 1);
			name.resize(at);
		}
		zoom = static_cast<Real>(atof(rest.c_str()));
		for (size_t at = rest.find(';'); at != std::string::npos; at = rest.find(',', at + 1))
			pictures.push_back(static_cast<UnsignedInt>(atoi(rest.c_str() + at + 1)));
		const ThingTemplate *kind = TheThingFactory->findTemplate(AsciiString(name.c_str()), FALSE);
		const ThingTemplate *other = TheThingFactory->findTemplate("GLAVehicleRocketBuggy", FALSE);
		if (kind == nullptr || other == nullptr)
		{
			LanSelfTest_log("DRIVE object not found");
			return false;
		}
		Player *player = ThePlayerList->getLocalPlayer();
		ThePartitionManager->revealMapForPlayerPermanently(player->getPlayerIndex());
		from = ShowObject_findPlace(180.0f);
		from.x -= 90.0f;
		from.z = TheTerrainLogic->getGroundHeight(from.x, from.y);
		Object *object = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(kind, player->getDefaultTeam()); });
		object->setPosition(&from);
		object->setOrientation(0.0f);
		id = object->getID();
		Object *shooter = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(other, ThePlayerList->getNeutralPlayer()->getDefaultTeam()); });
		Coord3D place = { from.x, from.y + 260.0f, 0.0f };
		place.z = TheTerrainLogic->getGroundHeight(place.x, place.y);
		shooter->setPosition(&place);
		enemy = shooter->getID();
	}
	Object *object = TheGameLogic->findObjectByID(id);
	Object *shooter = TheGameLogic->findObjectByID(enemy);
	if (object == nullptr || object->getDrawable() == nullptr || object->getAI() == nullptr || shooter == nullptr)
		return false;
	if (frame < START)
		return true;

	const auto order = [&](Real forward, Real left)
	{
		const Coord3D *at = object->getPosition(), *dir = object->getUnitDirectionVector2D();
		Coord3D to = { at->x + dir->x * forward - dir->y * left, at->y + dir->y * forward + dir->x * left, 0.0f };
		to.z = TheTerrainLogic->getGroundHeight(to.x, to.y);
		return to;
	};
	const auto damage = [&](Real amount, DamageType type)
	{
		DamageInfo info;
		info.in.m_damageType = type;
		info.in.m_deathType = DEATH_NORMAL;
		info.in.m_sourceID = enemy;
		info.in.m_amount = amount;
		shooter->setPosition(&ahead); // to the left
		object->attemptDamage(&info);
	};
	const UnsignedInt now = frame - START;
	switch (now)
	{
		case 0:
			ahead = order(400.0f, 0.0f);
			object->getAI()->aiMoveToPosition(&ahead, CMD_FROM_PLAYER);
			break;
		case TURN:
			ahead = order(20.0f, 300.0f);
			object->getAI()->aiMoveToPosition(&ahead, CMD_FROM_PLAYER);
			break;
		case STOP:
		case REST:
			object->getAI()->aiIdle(CMD_FROM_PLAYER);
			break;
		case SHOOT:
			ahead = order(100.0f, 0.0f);
			object->getAI()->aiAttackPosition(&ahead, NO_MAX_SHOTS_LIMIT, CMD_FROM_PLAYER);
			break;
		case HIT:
			ahead = order(0.0f, 120.0f);
			damage(60.0f, DAMAGE_ARMOR_PIERCING);
			break;
		case BLAST:
			damage(80.0f, DAMAGE_EXPLOSION);
			break;
	}
	if (now >= END)
		return false;

	TheInGameUI->deselectAllDrawables();
	TheTacticalView->setAngle(0.0f);
	TheTacticalView->setZoom(zoom);
	TheTacticalView->lookAt(object->getPosition());
	Real pitch, roll, z;
	object->getDrawable()->getRide(pitch, roll, z);
	const TWheelInfo *wheels = object->getDrawable()->getWheelInfo();
	snprintf(text, ARRAY_SIZE(text), "DRIVE %u x=%.2f y=%.2f pitch=%.4f roll=%.4f z=%.3f wheels=%.2f,%.2f,%.2f,%.2f", now, object->getPosition()->x, object->getPosition()->y, pitch, roll, z,
		wheels ? wheels->m_frontLeftHeightOffset : 0.0f, wheels ? wheels->m_frontRightHeightOffset : 0.0f, wheels ? wheels->m_rearLeftHeightOffset : 0.0f, wheels ? wheels->m_rearRightHeightOffset : 0.0f);
	LanSelfTest_log(text);
	for (const UnsignedInt picture : pictures)
		if (picture == now)
		{
			TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
			snprintf(text, ARRAY_SIZE(text), "SHOT %u DRIVE%u angle=0 zoom=%.2f", now, now, zoom);
			LanSelfTest_log(text);
		}
	return true;
}
