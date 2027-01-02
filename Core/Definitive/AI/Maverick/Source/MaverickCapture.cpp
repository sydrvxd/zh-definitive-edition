/*
**	Definitive Edition
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "PreRTS.h"

#include <algorithm>
#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/ThingTemplate.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/Weapon.h"
#include "GameClient/ControlBar.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Int AT_ONCE = 3; // soldiers that are on their way
constexpr Int AFTER_LOSS = 90; // seconds: nobody is sent where one has died
constexpr Real FAR_AWAY = 600.0f; // the way counts less when it is short
constexpr Real THEIR_SIDE = 0.5f; // nearer to the base of the enemy than to ours
constexpr Real ARRIVED = 60.0f;
constexpr Real HIS_BASE = 800.0f; // what lies so near to the start of the enemy cannot be held

// What a building brings in the next minutes, in money
Real worthOf( const Object *obj )
{
	static const NameKeyType income = NAMEKEY( "AutoDepositUpdate" );
	if( obj->findUpdateModule( income ) )
		return 5000.0f;
	return obj->isKindOf( KINDOF_CAN_ATTACK ) || obj->isKindOf( KINDOF_AUTO_RALLYPOINT ) ? 2000.0f : 1200.0f; // a gun or a place where vehicles arrive, a hospital or a refinery
}

// Soldiers that can capture buildings, the cheapest there are
void orderSoldiers( Player &player, Int missing )
{
	Object *from = nullptr;
	const ThingTemplate *best = nullptr;
	Int waiting = 0;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
	{
		const CommandSet *commands = factory.isKindOf( KINDOF_FS_BARRACKS ) ? TheControlBar->findCommandSet( factory.getCommandSetString() ) : nullptr;
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
			if( kind == nullptr || kind->isKindOf( KINDOF_HERO ) )
				continue;
			const ModuleInfo &modules = kind->getBehaviorModuleInfo();
			Bool captures = FALSE;
			for( Int m = 0; m < modules.getCount() && !captures; ++m )
				if( const SpecialPowerModuleData *power = dynamic_cast<const SpecialPowerModuleData *>( modules.getNthData( m ) ) )
					captures = power->m_specialPowerTemplate && power->m_specialPowerTemplate->getSpecialPowerType() == SPECIAL_INFANTRY_CAPTURE_BUILDING;
			if( !captures )
				continue;
			waiting += production.countUnitTypeInQueue( kind );
			if( production.getProductionCount() < 2 && (best == nullptr || kind->friend_getBuildCost() < best->friend_getBuildCost()) )
			{
				best = kind;
				from = &factory;
			}
		}
	} );
	ProductionUpdateInterface *production = from ? from->getProductionUpdateInterface() : nullptr;
	for( ; production && waiting < missing && production->getProductionCount() < 2 && TheBuildAssistant->canMakeUnit( from, best ) == CANMAKE_OK; ++waiting )
		if( !production->queueCreateUnit( best, production->requestUniqueUnitID() ) )
			return;
}

} // namespace

void MaverickCapture::update( Player &player, const Coord3D &home, Bool ownBase, Int spendable, const std::vector<ObjectID> &others )
{
	if( !isTurn( m_next, 2 * LOGICFRAMES_PER_SECOND, player, Part::Capture ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int me = player.getPlayerIndex();
	m_reserve = 0;

	// 1. What there is to take, and who shoots there. The neutral ones are known from the map.
	struct Site { Object *obj; Real worth; Bool taken; };
	struct Guard { Coord3D pos; Real reach; };
	std::vector<Site> sites;
	std::vector<Guard> guards;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		const Relationship relation = player.getRelationship( obj->getTeam() );
		if( relation == ALLIES || obj->getControllingPlayer() == &player || !(isKnown( obj, me ) || (ownBase && relation == NEUTRAL)) )
			continue;
		if( obj->isKindOf( KINDOF_TECH_BUILDING ) && !obj->isKindOf( KINDOF_IMMUNE_TO_CAPTURE ) )
			sites.push_back( { obj, worthOf( obj ), FALSE } );
		if( relation == ENEMIES && obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
			if( const Weapon *weapon = obj->getCurrentWeapon() )
				guards.push_back( { *obj->getPosition(), weapon->getAttackRange( obj ) + (obj->isKindOf( KINDOF_STRUCTURE ) ? 30.0f : 100.0f) } );
	}

	const std::vector<Site> all = sites; // the guarded ones as well

	// 2. Who is on the way
	for( const Mission &mission : m_missions )
		if( const Object *soldier = TheGameLogic->findObjectByID( mission.soldier ); soldier == nullptr || soldier->isEffectivelyDead() )
			m_failures.push_back( { mission.target, now + AFTER_LOSS * LOGICFRAMES_PER_SECOND } );
	std::erase_if( m_failures, [now]( const Failure &failure ) { return failure.until <= now; } );
	std::erase_if( sites, [&]( const Site &site )
	{
		return std::any_of( m_failures.begin(), m_failures.end(), [&site]( const Failure &failure ) { return failure.target == site.obj->getID(); } ) ||
			std::any_of( guards.begin(), guards.end(), [&site]( const Guard &guard ) { return guard.pos.x != site.obj->getPosition()->x && distance( guard.pos, *site.obj->getPosition() ) < guard.reach; } );
	} );
	std::erase_if( m_missions, [&]( const Mission &mission )
	{
		const Object *soldier = TheGameLogic->findObjectByID( mission.soldier );
		const auto site = std::find_if( sites.begin(), sites.end(), [&mission]( const Site &s ) { return s.obj->getID() == mission.target; } );
		if( soldier == nullptr || soldier->isEffectivelyDead() || soldier->getControllingPlayer() != &player || site == sites.end() )
			return true; // back to the army
		site->taken = TRUE;
		return false;
	} );

	// 3. The best building that is free, and the nearest soldier for it
	std::vector<Object *> soldiers;
	for( DLINK_ITERATOR<Object> it = player.getDefaultTeam()->iterate_TeamMemberList(); !it.done(); it.advance() )
	{
		Object *obj = it.cur();
		if( !obj->isEffectivelyDead() && !obj->isContained() && obj->getAI() && (obj->getAI()->getMoodMatrixValue() & MM_Mood_Sleep) == 0 && obj->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING ) &&
			std::find( others.begin(), others.end(), obj->getID() ) == others.end() &&
			std::none_of( m_missions.begin(), m_missions.end(), [obj]( const Mission &mission ) { return mission.soldier == obj->getID(); } ) )
			soldiers.push_back( obj );
	}
	Coord3D enemy;
	const Bool haveEnemy = findEnemyBase( player, enemy );
	Real open = 0.0f;
	for( const Site &site : sites )
		open += site.worth;
	Int missing = 0;
	while( (Int)m_missions.size() + missing < (ownBase ? AT_ONCE : 1) )
	{
		Site *best = nullptr;
		Object *soldier = nullptr;
		Real most = 0.0f;
		for( Site &site : sites )
		{
			if( site.taken )
				continue;
			const Coord3D &pos = *site.obj->getPosition();
			Object *nearest = nullptr;
			for( Object *obj : soldiers )
				if( nearest == nullptr || distance( *obj->getPosition(), pos ) < distance( *nearest->getPosition(), pos ) )
					nearest = obj;
			const Real side = haveEnemy && distance( enemy, pos ) < distance( home, pos ) ? THEIR_SIDE : 1.0f;
			if( const Real value = site.worth * side / (FAR_AWAY + distance( nearest ? *nearest->getPosition() : home, pos )); value > most )
			{
				most = value;
				best = &site;
				soldier = nearest;
			}
		}
		if( best == nullptr )
			break;
		best->taken = TRUE;
		if( soldier == nullptr )
		{
			++missing;
			continue;
		}
		m_missions.push_back( { soldier->getID(), best->obj->getID() } );
		std::erase( soldiers, soldier );
	}
	if( missing > 0 && ownBase )
		orderSoldiers( player, missing );

	// 4. They have to learn it first. The first derrick brings back what that costs.
	static const AsciiString upgradeName( "Upgrade_InfantryCaptureBuilding" );
	if( const UpgradeTemplate *upgrade = TheUpgradeCenter->findUpgrade( upgradeName ); upgrade && open > 0.0f && !player.hasUpgradeComplete( upgrade ) && !player.hasUpgradeInProduction( upgrade ) && (ownBase || !m_missions.empty()) )
	{
		const Int price = upgrade->calcCostToBuild( &player );
		if( !ownBase || spendable >= price )
			orderUpgrade( player, *upgrade );
		else if( player.hasAnyBuildFacility() )
			m_reserve = price;
	}

	// 5. What the troops leave alone. The guns shoot at everybody who comes near, they are destroyed.
	m_spared.clear();
	const UpgradeTemplate *const learned = TheUpgradeCenter->findUpgrade( upgradeName );
	Bool barracks = FALSE;
	forEachBuilding( player, [&barracks]( const Object &building ) { barracks |= building.isKindOf( KINDOF_FS_BARRACKS ); } );
	if( learned && player.hasUpgradeComplete( learned ) && (!soldiers.empty() || !m_missions.empty() || (ownBase && barracks)) )
		for( const Site &site : all )
			if( player.getRelationship( site.obj->getTeam() ) == ENEMIES && !site.obj->isKindOf( KINDOF_CAN_ATTACK ) && !(haveEnemy && distance( enemy, *site.obj->getPosition() ) < HIS_BASE) &&
				std::none_of( m_failures.begin(), m_failures.end(), [&site]( const Failure &failure ) { return failure.target == site.obj->getID(); } ) )
				m_spared.push_back( site.obj->getID() );

	// 6. The orders. They go there while the others still learn.
	for( const Mission &mission : m_missions )
	{
		Object *soldier = TheGameLogic->findObjectByID( mission.soldier ), *target = TheGameLogic->findObjectByID( mission.target );
		if( soldier->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) )
			continue;
		const Real away = distance( *soldier->getPosition(), *target->getPosition() ) - target->getGeometryInfo().getBoundingCircleRadius();
		const StateID state = soldier->getAI()->getCurrentStateID();
		if( state != AI_IDLE && state != AI_ATTACK_MOVE_TO && state != AI_HUNT && !(soldier->getAI()->isIdle()) )
			continue;
		SpecialPowerModuleInterface *power = soldier->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING );
		if( power && TheActionManager->canCaptureBuilding( soldier, target, CMD_FROM_AI ) )
			power->doSpecialPowerAtObject( target, 0 );
		else if( away > ARRIVED || state != AI_IDLE )
			soldier->getAI()->aiMoveToObject( target, CMD_FROM_AI );
	}
}

Bool MaverickCapture::spares( const Object &building ) const
{
	return std::find( m_spared.begin(), m_spared.end(), building.getID() ) != m_spared.end();
}

void MaverickCapture::addBusy( std::vector<ObjectID> &busy ) const
{
	for( const Mission &mission : m_missions )
		busy.push_back( mission.soldier );
}

void MaverickCapture::xfer( Xfer *xfer, Bool several )
{
	if( !several )
	{
		ObjectID soldier = INVALID_ID; // he goes back to the army and is sent again
		xfer->xferObjectID( &soldier );
		xfer->xferUnsignedInt( &m_next );
		return;
	}
	Int count = (Int)m_missions.size();
	xfer->xferInt( &count );
	m_missions.resize( count );
	for( Mission &mission : m_missions )
	{
		xfer->xferObjectID( &mission.soldier );
		xfer->xferObjectID( &mission.target );
	}
	count = (Int)m_failures.size();
	xfer->xferInt( &count );
	m_failures.resize( count );
	for( Failure &failure : m_failures )
	{
		xfer->xferObjectID( &failure.target );
		xfer->xferUnsignedInt( &failure.until );
	}
	count = (Int)m_spared.size();
	xfer->xferInt( &count );
	m_spared.resize( count );
	for( ObjectID &id : m_spared )
		xfer->xferObjectID( &id );
	xfer->xferUnsignedInt( &m_next );
	xfer->xferInt( &m_reserve );
}

} // namespace AI
} // namespace Definitive
