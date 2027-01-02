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
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/StealthDetectorUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickGap.h"
#include "Definitive/AI/Maverick/MaverickHeroes.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real MOST_DANGER = 0.35f; // on the way: one place in three seen by a detector, more is not risked
constexpr Int SPARE_MONEY = 6000; // with the scripts: a hero is only ordered from what they do not need
constexpr Real STRIKE_DISTANCE = 420.0f;

// What it is worth to lose a building
Real worthOf( const Object *obj, const Storm *storm )
{
	if( storm && obj->isKindOf( KINDOF_FS_STRATEGY_CENTER ) )
		return storm->heroTechnology;
	if( storm && obj->isKindOf( KINDOF_FS_SUPPLY_DROPZONE ) )
		return storm->heroIncome;
	if( obj->isKindOf( KINDOF_FS_SUPERWEAPON ) )
		return 10.0f;
	if( obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) || obj->isKindOf( KINDOF_FS_FACTORY ) )
		return 3.0f;
	if( obj->isKindOf( KINDOF_FS_POWER ) || obj->isKindOf( KINDOF_FS_STRATEGY_CENTER ) || obj->isKindOf( KINDOF_CASH_GENERATOR ) )
		return 2.5f;
	return 1.0f;
}

// Where a hero is seen (counts fully) and where something could shoot at it (counts little as long as nobody sees it)
struct Watch { Coord3D pos; Real reach, weight; };

} // namespace

void MaverickHeroes::update( Player &player, const Coord3D &home, const MaverickCare &care, Bool ownBase )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Heroes ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int me = player.getPlayerIndex();
	const Storm *storm = stormAgainst( player );

	std::vector<Hero> heroes;
	std::vector<Object *> units, targets;
	std::vector<Watch> watches;
	static const NameKeyType detectorKey = NAMEKEY( "StealthDetectorUpdate" );
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		if( obj->getControllingPlayer() == &player )
		{
			if( !obj->isKindOf( KINDOF_HERO ) || !obj->isKindOf( KINDOF_INFANTRY ) || obj->isContained() || obj->getAI() == nullptr )
				continue;
			const auto old = std::find_if( m_heroes.begin(), m_heroes.end(), [obj]( const Hero &h ) { return h.id == obj->getID(); } );
			if( old != m_heroes.end() )
				heroes.push_back( *old );
			else
			{
				if( obj->getAI()->getCurrentStateID() == AI_FOLLOW_EXITPRODUCTION_PATH )
					continue;
				if( Team *team = obj->getTeam(); team && team != player.getDefaultTeam() )
				{
					TheScriptEngine->removeAllSequentialScripts( team );
					obj->setTeam( player.getDefaultTeam() );
				}
				obj->getAI()->setIsRecruitable( FALSE );
				obj->getAI()->aiIdle( CMD_FROM_AI );
				heroes.push_back( { obj->getID(), HOME, INVALID_ID, *obj->getPosition(), now } );
			}
			units.push_back( obj );
		}
		else if( player.getRelationship( obj->getTeam() ) == ENEMIES && obj->getControllingPlayer() && obj->getControllingPlayer()->isPlayableSide() && isKnown( obj, me ) )
		{
			targets.push_back( obj );
			if( const StealthDetectorUpdate *detector = (const StealthDetectorUpdate *)obj->findUpdateModule( detectorKey ); detector && detector->isSDEnabled() )
			{
				const Real range = detector->getDetectionRange();
				watches.push_back( { *obj->getPosition(), (range > 0.0f ? range : obj->getVisionRange()) + 30.0f, 1.0f } );
			}
			if( const Weapon *weapon = obj->getCurrentWeapon() )
				watches.push_back( { *obj->getPosition(), weapon->getAttackRange( obj ) + (obj->isKindOf( KINDOF_STRUCTURE ) ? 0.0f : 60.0f), 0.15f } );
		}
	}
	m_heroes.swap( heroes );
	order( player, now, ownBase );

	const auto danger = [&watches]( Real x, Real y )
	{
		Real sum = 0.0f;
		for( const Watch &w : watches )
			if( sqr( x - w.pos.x ) + sqr( y - w.pos.y ) < sqr( w.reach ) )
				sum += w.weight;
		return sum;
	};

	for( size_t i = 0; i < units.size(); ++i )
	{
		Hero &hero = m_heroes[i];
		Object *unit = units[i];
		AIUpdateInterface *ai = unit->getAI();
		const Coord3D pos = *unit->getPosition();
		if( care.has( hero.id ) )
		{
			hero.step = HOME;
			hero.since = now;
			hero.target = INVALID_ID;
			continue;
		}
		if( unit->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) )
			continue;
		SpecialPowerModuleInterface *charge = unit->findSpecialPowerModuleInterface( SPECIAL_TIMED_CHARGES );
		SpecialPowerModuleInterface *capture = unit->findSpecialPowerModuleInterface( SPECIAL_BLACKLOTUS_CAPTURE_BUILDING );
		SpecialPowerModuleInterface *cash = unit->findSpecialPowerModuleInterface( SPECIAL_BLACKLOTUS_STEAL_CASH_HACK );
		const Bool sniper = charge == nullptr && capture == nullptr;

		const auto powerFor = [&]( Object *target ) -> SpecialPowerModuleInterface *
		{
			for( SpecialPowerModuleInterface *power : { charge, cash, capture } )
				if( power && power->isReady() && (power != cash || target->getControllingPlayer()->getMoney()->countMoney() >= 1000) &&
					TheActionManager->canDoSpecialPowerAtObject( unit, target, CMD_FROM_AI, power->getSpecialPowerTemplate(), 0, FALSE ) )
					return power;
			return nullptr;
		};
		const auto goHome = [&]()
		{
			hero.step = HOME;
			hero.since = now;
			hero.target = INVALID_ID;
			ai->aiMoveToPosition( &home, CMD_FROM_AI );
		};

		Object *target = TheGameLogic->findObjectByID( hero.target );
		if( hero.step == LEAVE )
		{
			// The charge is set or the building is taken: away from here before anybody comes
			if( now - hero.since < 2 * LOGICFRAMES_PER_SECOND || (ai->getCurrentStateID() != AI_IDLE && now - hero.since < 60 * LOGICFRAMES_PER_SECOND && hero.target != INVALID_ID) )
				continue;
			if( hero.target != INVALID_ID )
			{
				if( target && target->getControllingPlayer() == &player && !target->isEffectivelyDead() )
					TheBuildAssistant->sellObject( target ); // it would not stand there for long
				hero.target = INVALID_ID;
				hero.since = now;
				ai->aiMoveToPosition( &hero.gap, CMD_FROM_AI );
				continue;
			}
			if( distance( pos, hero.gap ) > 80.0f && now - hero.since < 15 * LOGICFRAMES_PER_SECOND )
				continue;
			hero.step = SNEAK;
		}
		if( target && (target->isEffectivelyDead() || player.getRelationship( target->getTeam() ) != ENEMIES) )
			target = nullptr;

		if( hero.step != HOME && unit->testStatus( OBJECT_STATUS_DETECTED ) && healthOf( unit ) < 0.5f )
		{
			goHome();
			continue;
		}
		if( hero.step == HOME || target == nullptr )
		{
			if( hero.step == HOME && now - hero.since < 5 * LOGICFRAMES_PER_SECOND )
				continue;
			// The best target: worth something, near, and with a side that is badly watched
			Real best = 0.0f;
			Gap gap = { pos, 0.0f, FALSE };
			std::vector<std::pair<Real, Object *>> choice;
			for( Object *obj : targets )
			{
				Real worth;
				if( sniper )
				{
					if( !obj->isKindOf( KINDOF_VEHICLE ) || obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_DRONE ) )
						continue;
					worth = obj->isKindOf( KINDOF_HARVESTER ) || obj->isKindOf( KINDOF_DOZER ) ? 2.0f : obj->getTemplate()->friend_getBuildCost() / 700.0f;
				}
				else if( obj->isKindOf( KINDOF_STRUCTURE ) && worthOf( obj, storm ) > 1.0f && powerFor( obj ) )
					worth = worthOf( obj, storm );
				else
					continue;
				choice.push_back( { -worth / ((1.0f + danger( obj->getPosition()->x, obj->getPosition()->y )) * (1500.0f + distance( pos, *obj->getPosition() ))), obj } );
			}
			std::stable_sort( choice.begin(), choice.end(), []( const auto &a, const auto &b ) { return a.first < b.first; } );
			target = nullptr;
			for( size_t k = 0; k < choice.size() && k < 4; ++k )
			{
				const Gap g = findGap( *ai, pos, *choice[k].second->getPosition(), 380.0f, 1500.0f, danger );
				if( !g.found || g.danger > MOST_DANGER )
					continue;
				const Real v = -choice[k].first / (1.0f + g.danger);
				if( v > best )
				{
					best = v;
					gap = g;
					target = choice[k].second;
				}
			}
			if( target == nullptr )
			{
				if( hero.step != HOME )
					goHome();
				continue;
			}
			hero.target = target->getID();
			hero.gap = gap.pos;
			hero.since = now;
			hero.step = distance( pos, *target->getPosition() ) < STRIKE_DISTANCE ? STRIKE : SNEAK;
			if( hero.step == SNEAK )
				ai->aiMoveToPosition( &hero.gap, CMD_FROM_AI );
		}
		if( hero.step == SNEAK )
		{
			if( distance( pos, hero.gap ) < 80.0f || now - hero.since > 120 * LOGICFRAMES_PER_SECOND )
			{
				hero.step = STRIKE;
				hero.since = now;
			}
			else if( ai->getCurrentStateID() == AI_IDLE )
				ai->aiMoveToPosition( &hero.gap, CMD_FROM_AI );
		}
		if( hero.step == STRIKE )
		{
			if( now - hero.since > 60 * LOGICFRAMES_PER_SECOND )
			{
				hero.target = INVALID_ID; // does not work here
				hero.since = now;
				continue;
			}
			if( sniper )
			{
				if( ai->getGoalObject() != target )
				{
					unit->setWeaponLock( SECONDARY_WEAPON, LOCKED_TEMPORARILY );
					ai->aiAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
				}
			}
			else if( ai->getCurrentStateID() == AI_IDLE )
			{
				if( SpecialPowerModuleInterface *power = powerFor( target ) )
				{
					power->doSpecialPowerAtObject( target, 0 );
					hero.step = LEAVE;
					hero.since = now;
				}
			}
		}
	}
}

// One hero at a time. Jarmen Kell is used when the scripts have built him, but not ordered: he has no building to destroy.
void MaverickHeroes::order( Player &player, UnsignedInt now, Bool ownBase )
{
	if( now < m_nextOrder )
		return;
	m_nextOrder = now + 5 * LOGICFRAMES_PER_SECOND;
	m_reserve = 0;
	const Int money = player.getMoney()->countMoney();
	if( !m_heroes.empty() || !player.getCanBuildUnits() || (!ownBase && money < SPARE_MONEY) )
		return;
	Object *from = nullptr;
	const ThingTemplate *hero = nullptr;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
	{
		const CommandSet *commands = hero == nullptr && production.getProductionCount() < 2 ? TheControlBar->findCommandSet( factory.getCommandSetString() ) : nullptr;
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
			if( kind && kind->isKindOf( KINDOF_HERO ) && kind->isKindOf( KINDOF_INFANTRY ) && !strstr( kind->getName().str(), "JarmenKell" ) && player.canBuild( kind ) && production.canQueueCreateUnit( kind ) == CANMAKE_OK )
			{
				from = &factory;
				hero = kind;
			}
		}
	} );
	if( hero == nullptr )
		return;
	if( money < hero->calcCostToBuild( &player ) )
		m_reserve = hero->calcCostToBuild( &player ); // the troops wait until this one is paid
	else if( ProductionUpdateInterface *production = from->getProductionUpdateInterface(); TheBuildAssistant->canMakeUnit( from, hero ) == CANMAKE_OK && production->queueCreateUnit( hero, production->requestUniqueUnitID() ) )
		m_nextOrder = now + (ownBase && !stormAgainst( player ) ? 240 : 90) * LOGICFRAMES_PER_SECOND;
}

void MaverickHeroes::xferReserve( Xfer *xfer )
{
	xfer->xferInt( &m_reserve );
}

void MaverickHeroes::xfer( Xfer *xfer )
{
	Int count = (Int)m_heroes.size();
	xfer->xferInt( &count );
	m_heroes.resize( count );
	for( Hero &hero : m_heroes )
	{
		xfer->xferObjectID( &hero.id );
		xfer->xferInt( &hero.step );
		xfer->xferObjectID( &hero.target );
		xfer->xferCoord3D( &hero.gap );
		xfer->xferUnsignedInt( &hero.since );
	}
	xfer->xferUnsignedInt( &m_next );
	xfer->xferUnsignedInt( &m_nextOrder );
}

} // namespace AI
} // namespace Definitive
