// Definitive Edition: Plays like a person for the self test (option orders): selects units, clicks somewhere, places buildings, orders units and
// upgrades and uses the powers. Computer players do not need the network for that, so without this the commands are never tested. All checks of the
// user interface are used as well, because those run on one computer only and must not change the match.
#include "PreRTS.h"

#include "Common/BuildAssistant.h"
#include "Common/LanSelfTest.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/CommandXlat.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"

#include <algorithm>
#include <random>
#include <vector>

namespace
{
std::minstd_rand s_random; // not the random numbers of the match
UnsignedInt s_numOrders = 0;

Int pick(Int count) { return count > 0 ? (Int)(s_random() % (UnsignedInt)count) : 0; }

Coord3D somewhere(const Coord3D* near_, Real distance)
{
	Region3D extent;
	TheTerrainLogic->getExtent(&extent);
	Coord3D pos;
	if (near_)
	{
		pos.x = near_->x + pick((Int)(2 * distance)) - distance;
		pos.y = near_->y + pick((Int)(2 * distance)) - distance;
	}
	else
	{
		pos.x = extent.lo.x + pick((Int)(extent.hi.x - extent.lo.x));
		pos.y = extent.lo.y + pick((Int)(extent.hi.y - extent.lo.y));
	}
	pos.x = std::min(std::max(extent.lo.x + 10.0f, pos.x), extent.hi.x - 10.0f);
	pos.y = std::min(std::max(extent.lo.y + 10.0f, pos.y), extent.hi.y - 10.0f);
	pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
	return pos;
}

GameMessage* order(GameMessage::Type type)
{
	++s_numOrders;
	return TheMessageStream->appendMessage(type);
}

void select(const std::vector<Object*>& objects)
{
	TheInGameUI->deselectAllDrawables();
	GameMessage* msg = order(GameMessage::MSG_CREATE_SELECTED_GROUP);
	msg->appendBooleanArgument(TRUE);
	for (size_t i = 0; i < objects.size(); ++i)
	{
		msg->appendObjectIDArgument(objects[i]->getID());
		if (objects[i]->getDrawable())
			TheInGameUI->selectDrawable(objects[i]->getDrawable());
	}
}

void placeBuilding(Player* me, Object* builder, const ThingTemplate* what)
{
	if (TheBuildAssistant->canMakeUnit(builder, what) != CANMAKE_OK)
		return;
	const Real angle = what->getPlacementViewAngle();
	for (Int i = 0; i < 12; ++i) // moves the building over the ground until there is a place for it
	{
		const Coord3D pos = somewhere(builder->getPosition(), 150.0f + 30.0f * i);
		if (TheBuildAssistant->isLocationLegalToBuild(&pos, what, angle, BuildAssistant::USE_QUICK_PATHFIND | BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::CLEAR_PATH
			| BuildAssistant::NO_OBJECT_OVERLAP | BuildAssistant::SHROUD_REVEALED | BuildAssistant::IGNORE_STEALTHED | BuildAssistant::FAIL_STEALTHED_WITHOUT_FEEDBACK, builder, nullptr) != LBC_OK)
			continue;
		const Bool isLine = TheBuildAssistant->isLineBuildTemplate(what);
		GameMessage* msg = order(isLine ? GameMessage::MSG_DOZER_CONSTRUCT_LINE : GameMessage::MSG_DOZER_CONSTRUCT);
		msg->appendIntegerArgument(what->getTemplateID());
		msg->appendLocationArgument(pos);
		msg->appendRealArgument(angle);
		if (isLine)
			msg->appendLocationArgument(somewhere(&pos, 150.0f));
		return;
	}
}

void pressButton(Player* me, Object* obj, const CommandButton* button, Object* target, const Coord3D& pos)
{
	const ThingTemplate* what = button->getThingTemplate();
	const UpgradeTemplate* upgrade = button->getUpgradeTemplate();
	switch (button->getCommandType())
	{
		case GUI_COMMAND_DOZER_CONSTRUCT:
			if (what)
				placeBuilding(me, obj, what);
			break;
		case GUI_COMMAND_UNIT_BUILD:
		{
			ProductionUpdateInterface* production = obj->getProductionUpdateInterface();
			if (what && production && TheBuildAssistant->canMakeUnit(obj, what) == CANMAKE_OK)
			{
				const ProductionID id = production->requestUniqueUnitID();
				GameMessage* msg = order(GameMessage::MSG_QUEUE_UNIT_CREATE);
				msg->appendIntegerArgument(what->getTemplateID());
				msg->appendIntegerArgument(id);
				if (pick(12) == 0)
					order(GameMessage::MSG_CANCEL_UNIT_CREATE)->appendIntegerArgument(id);
			}
			break;
		}
		case GUI_COMMAND_PLAYER_UPGRADE:
		case GUI_COMMAND_OBJECT_UPGRADE:
			if (upgrade && TheUpgradeCenter->canAffordUpgrade(me, upgrade, TRUE))
			{
				GameMessage* msg = order(GameMessage::MSG_QUEUE_UPGRADE);
				msg->appendObjectIDArgument(obj->getID());
				msg->appendIntegerArgument(upgrade->getUpgradeNameKey());
			}
			break;
		case GUI_COMMAND_FIRE_WEAPON:
			if (button->getOptions() & NEED_TARGET_POS)
			{
				GameMessage* msg = order(GameMessage::MSG_DO_WEAPON_AT_LOCATION);
				msg->appendIntegerArgument(button->getWeaponSlot());
				msg->appendLocationArgument(pos);
				msg->appendIntegerArgument(button->getMaxShotsToFire());
				msg->appendObjectIDArgument(INVALID_ID);
			}
			else if ((button->getOptions() & COMMAND_OPTION_NEED_OBJECT_TARGET) && target)
			{
				GameMessage* msg = order(GameMessage::MSG_DO_WEAPON_AT_OBJECT);
				msg->appendIntegerArgument(button->getWeaponSlot());
				msg->appendObjectIDArgument(target->getID());
				msg->appendIntegerArgument(button->getMaxShotsToFire());
			}
			else
			{
				GameMessage* msg = order(GameMessage::MSG_DO_WEAPON);
				msg->appendIntegerArgument(button->getWeaponSlot());
				msg->appendIntegerArgument(button->getMaxShotsToFire());
			}
			break;
		case GUI_COMMAND_SPECIAL_POWER:
		case GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT:
			if (button->getSpecialPowerTemplate() == nullptr)
				break;
			if (button->getOptions() & NEED_TARGET_POS)
			{
				GameMessage* msg = order(GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION);
				msg->appendIntegerArgument(button->getSpecialPowerTemplate()->getID());
				msg->appendLocationArgument(target ? *target->getPosition() : pos);
				msg->appendRealArgument(INVALID_ANGLE);
				msg->appendObjectIDArgument(INVALID_ID);
				msg->appendIntegerArgument(button->getOptions());
				msg->appendObjectIDArgument(obj->getID());
			}
			else if ((button->getOptions() & COMMAND_OPTION_NEED_OBJECT_TARGET) && target)
			{
				GameMessage* msg = order(GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT);
				msg->appendIntegerArgument(button->getSpecialPowerTemplate()->getID());
				msg->appendObjectIDArgument(target->getID());
				msg->appendIntegerArgument(button->getOptions());
				msg->appendObjectIDArgument(obj->getID());
			}
			else
			{
				GameMessage* msg = order(GameMessage::MSG_DO_SPECIAL_POWER);
				msg->appendIntegerArgument(button->getSpecialPowerTemplate()->getID());
				msg->appendIntegerArgument(button->getOptions());
				msg->appendObjectIDArgument(obj->getID());
			}
			break;
		case GUI_COMMAND_PURCHASE_SCIENCE:
			for (size_t i = 0; i < button->getScienceVec().size(); ++i)
			{
				const ScienceType science = button->getScienceVec()[i];
				if (!me->hasScience(science) && TheScienceStore->playerHasPrereqsForScience(me, science) && TheScienceStore->getSciencePurchaseCost(science) <= me->getSciencePurchasePoints())
				{
					order(GameMessage::MSG_PURCHASE_SCIENCE)->appendIntegerArgument(science);
					break;
				}
			}
			break;
		case GUI_COMMAND_EVACUATE: order(GameMessage::MSG_EVACUATE); break;
		case GUI_COMMAND_STOP: order(GameMessage::MSG_DO_STOP); break;
		case GUI_COMMAND_HACK_INTERNET: order(GameMessage::MSG_INTERNET_HACK); break;
		case GUI_COMMAND_TOGGLE_OVERCHARGE: order(GameMessage::MSG_TOGGLE_OVERCHARGE); break;
		case GUI_COMMAND_EXECUTE_RAILED_TRANSPORT: order(GameMessage::MSG_EXECUTE_RAILED_TRANSPORT); break;
		case GUI_COMMAND_SWITCH_WEAPON: order(GameMessage::MSG_SWITCH_WEAPONS)->appendIntegerArgument(button->getWeaponSlot()); break;
		case GUI_COMMAND_COMBATDROP:
		{
			GameMessage* msg = order(GameMessage::MSG_COMBATDROP_AT_LOCATION);
			msg->appendLocationArgument(pos);
			msg->appendObjectIDArgument(INVALID_ID);
			break;
		}
		case GUI_COMMAND_SET_RALLY_POINT:
		{
			GameMessage* msg = order(GameMessage::MSG_SET_RALLY_POINT);
			msg->appendObjectIDArgument(obj->getID());
			msg->appendLocationArgument(somewhere(obj->getPosition(), 200.0f));
			break;
		}
		case GUI_COMMAND_SELL:
			if (pick(25) == 0)
				order(GameMessage::MSG_SELL);
			break;
		default:
			break;
	}
}

void pressAnyButton(Player* me, Object* obj, Object* target, const Coord3D& pos)
{
	const CommandSet* set = TheControlBar->findCommandSet(obj->getCommandSetString());
	const CommandButton* buttons[MAX_COMMANDS_PER_SET];
	Int count = 0;
	for (Int i = 0; set && i < MAX_COMMANDS_PER_SET; ++i)
		if (const CommandButton* button = set->getCommandButton(i))
			buttons[count++] = button;
	if (count > 0)
		pressButton(me, obj, buttons[pick(count)], target, pos);
}

/// The right mouse button on the ground or on something: the game itself finds out which command that is.
void clickOn(Object* target, const Coord3D& pos)
{
	Drawable* draw = target ? target->getDrawable() : nullptr;
	const Coord3D* where = target ? target->getPosition() : &pos;
	TheGameClient->evaluateContextCommand(draw, where, CommandTranslator::DO_HINT);
	TheGameClient->evaluateContextCommand(draw, where, CommandTranslator::DO_COMMAND);
	++s_numOrders;
}
}

UnsignedInt TestOrders_update(UnsignedInt frame, UnsignedInt seed)
{
	static UnsignedInt lastFrame = 0;
	if (frame < 5 || frame == lastFrame)
		return s_numOrders;
	if (lastFrame == 0)
		s_random.seed(seed * 7919u + ThePlayerList->getLocalPlayer()->getPlayerIndex());
	lastFrame = frame;
	if (frame % 6 != 0)
		return s_numOrders;

	Player* me = ThePlayerList->getLocalPlayer();
	std::vector<Object*> units, buildings, builders, others, own;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || obj->getDrawable() == nullptr)
			continue;
		if (obj->getControllingPlayer() != me)
		{
			if (obj->isKindOf(KINDOF_SELECTABLE))
				others.push_back(obj);
			continue;
		}
		own.push_back(obj);
		if (!obj->isKindOf(KINDOF_SELECTABLE) || obj->isContained())
			continue;
		if (obj->isKindOf(KINDOF_STRUCTURE))
			buildings.push_back(obj);
		else
			(obj->isKindOf(KINDOF_DOZER) ? builders : units).push_back(obj);
	}
	Object* target = others.empty() ? nullptr : others[pick((Int)others.size())];
	Object* friendly = own.empty() ? nullptr : own[pick((Int)own.size())];
	const Coord3D pos = somewhere(target && pick(2) ? target->getPosition() : nullptr, 200.0f);

	const Int kind = pick(10);
	if (kind < 3 && !builders.empty())
	{
		Object* builder = builders[pick((Int)builders.size())];
		select(std::vector<Object*>(1, builder));
		if (pick(4) == 0)
			clickOn(pick(2) ? friendly : target, pos); // repairs, captures, collects
		else
			pressAnyButton(me, builder, target, pos);
	}
	else if (kind < 7 && !buildings.empty())
	{
		Object* building = buildings[pick((Int)buildings.size())];
		select(std::vector<Object*>(1, building));
		pressAnyButton(me, building, target, pos);
	}
	else if (!units.empty())
	{
		std::vector<Object*> group;
		const Object* first = units[pick((Int)units.size())];
		const Int size = 1 + pick(12);
		for (size_t i = 0; i < units.size() && (Int)group.size() < size; ++i)
			if (units[i] == first || pick(2))
				group.push_back(units[i]);
		select(group);
		GameMessage* msg;
		switch (pick(16))
		{
			case 0: case 1: case 2: clickOn(nullptr, pos); break;
			case 3: case 4: case 5: clickOn(target, pos); break;
			case 6: clickOn(friendly, pos); break;
			case 7: pressAnyButton(me, group[0], target, pos); break;
			case 8: order(GameMessage::MSG_DO_ATTACKMOVETO)->appendLocationArgument(pos); break;
			case 9: order(GameMessage::MSG_DO_FORCEMOVETO)->appendLocationArgument(pos); break;
			case 10:
				msg = order(GameMessage::MSG_DO_GUARD_POSITION);
				msg->appendLocationArgument(pos);
				msg->appendIntegerArgument(pick(3)); // GuardMode
				break;
			case 11:
				if (friendly)
				{
					msg = order(GameMessage::MSG_DO_GUARD_OBJECT);
					msg->appendObjectIDArgument(friendly->getID());
					msg->appendIntegerArgument(pick(3));
				}
				break;
			case 12: order(pick(2) ? GameMessage::MSG_DO_SCATTER : GameMessage::MSG_CREATE_FORMATION); break;
			case 13:
				for (Int i = 0; i < 4; ++i)
					order(GameMessage::MSG_ADD_WAYPOINT)->appendLocationArgument(somewhere(&pos, 400.0f));
				break;
			case 14:
				if (target && pick(2))
					order(GameMessage::MSG_DO_FORCE_ATTACK_OBJECT)->appendObjectIDArgument(target->getID());
				else
					order(GameMessage::MSG_DO_FORCE_ATTACK_GROUND)->appendLocationArgument(pos);
				break;
			case 15:
			{
				const Int team = pick(10);
				msg = order((GameMessage::Type)(GameMessage::MSG_CREATE_TEAM0 + team));
				for (size_t i = 0; i < group.size(); ++i)
					msg->appendObjectIDArgument(group[i]->getID());
				order((GameMessage::Type)((pick(2) ? GameMessage::MSG_SELECT_TEAM0 : GameMessage::MSG_ADD_TEAM0) + pick(10)));
				break;
			}
		}
	}
	if (pick(400) == 0)
		order(GameMessage::MSG_PLACE_BEACON)->appendLocationArgument(pos);
	if (pick(60) == 0) // general's powers
	{
		const PlayerTemplate* side = me->getPlayerTemplate();
		const AsciiString sets[] = { side->getPurchaseScienceCommandSetRank1(), side->getPurchaseScienceCommandSetRank3(), side->getPurchaseScienceCommandSetRank8() };
		const CommandSet* set = TheControlBar->findCommandSet(sets[pick(3)]);
		const CommandButton* button = set ? set->getCommandButton(pick(MAX_COMMANDS_PER_SET)) : nullptr;
		if (button && button->getCommandType() == GUI_COMMAND_PURCHASE_SCIENCE && friendly)
			pressButton(me, friendly, button, nullptr, pos);
	}
	return s_numOrders;
}
