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
#include "Common/BuildAssistant.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/TransportContain.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"
#include "Definitive/AI/Maverick/MaverickRaid.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Int CHANCE = 30; // of a hundred matches
constexpr Int SOLDIERS = 6, CARS = 2, BOMBERS = 5, CARRIERS = 1;
constexpr Int MOST_PRICE = 400, MOST_CAR = 700, MOST_CARRIER = 2500; // for one of them
constexpr Real TOO_FAR = 6000.0f; // they have to be there before the enemy has an army
constexpr Int TOO_LATE = 180, TOO_LATE_DRIVING = 300; // seconds: not begun any more
constexpr Real AROUND = 450.0f; // belongs to the supplies of the enemy
constexpr Real BASE_OF_SUPPLIES = 1100.0f; // these belong to the start of the enemy
constexpr Int TOO_MANY = 3; // so many known enemies that could shoot at the landing place are too many

Bool canCarrySoldiers( const Object *obj )
{
	return obj->isKindOf( KINDOF_HARVESTER ) && obj->isKindOf( KINDOF_AIRCRAFT ) && obj->isKindOf( KINDOF_TRANSPORT ) && obj->getContain() && !obj->isEffectivelyDead();
}

Bool isSoldierForIt( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_INFANTRY ) && kind.isKindOf( KINDOF_CAN_ATTACK ) && !kind.isKindOf( KINDOF_HERO ) && !kind.isKindOf( KINDOF_MONEY_HACKER ) && kind.friend_getBuildCost() <= MOST_PRICE;
}

Bool isCarForIt( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_VEHICLE ) && kind.isKindOf( KINDOF_CAN_ATTACK ) && kind.isKindOf( KINDOF_TRANSPORT ) && !kind.isKindOf( KINDOF_AIRCRAFT ) && kind.friend_getBuildCost() <= MOST_CAR;
}

// Blows itself up
Bool isBomber( const ThingTemplate &kind )
{
	const WeaponTemplateSetVector &sets = kind.getWeaponTemplateSets();
	const WeaponTemplate *weapon = sets.empty() || !kind.isKindOf( KINDOF_INFANTRY ) ? nullptr : sets[0].getNth( PRIMARY_WEAPON );
	return weapon && weapon->getDamageDealtAtSelfPosition();
}

// Comes out of the factory with a whole squad inside
Bool isCarrierForIt( const ThingTemplate &kind )
{
	if( !kind.isKindOf( KINDOF_VEHICLE ) || !kind.isKindOf( KINDOF_TRANSPORT ) || kind.isKindOf( KINDOF_AIRCRAFT ) || kind.friend_getBuildCost() > MOST_CARRIER )
		return FALSE;
	const ModuleInfo &modules = kind.getBehaviorModuleInfo();
	for( Int m = 0; m < modules.getCount(); ++m )
		if( const TransportContainModuleData *data = dynamic_cast<const TransportContainModuleData *>( modules.getNthData( m ) ) )
			return data->m_initialPayload.count >= 5;
	return FALSE;
}

// What is at the supplies of the enemy, and how much it matters for his money
struct Target { Object *obj; Real worth; };

std::vector<Target> findTargets( const Player &player, const Coord3D &supplies )
{
	std::vector<Target> targets;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || player.getRelationship( obj->getTeam() ) != ENEMIES || obj->isContained() || !isKnown( obj, player.getPlayerIndex() ) || distance( *obj->getPosition(), supplies ) > AROUND )
			continue;
		const Real worth = obj->isKindOf( KINDOF_HARVESTER ) ? 3.0f : obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) ? 2.0f : obj->isKindOf( KINDOF_DOZER ) ? 2.0f : obj->isKindOf( KINDOF_CAN_ATTACK ) ? 1.0f : 0.5f;
		targets.push_back( { obj, worth } );
	}
	return targets;
}

} // namespace

// Behind the supplies, seen from the base of the enemy, but away from what is known to shoot there
void MaverickRaid::findLanding( const Player &player, const Coord3D &from )
{
	std::vector<Coord3D> dangers;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isEffectivelyDead() && distance( *obj->getPosition(), m_supplies ) < 2.0f * AROUND && player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, player.getPlayerIndex() ) )
			dangers.push_back( *obj->getPosition() );
	Region3D map;
	TheTerrainLogic->getExtent( &map );
	const Real away = m_way == DRIVING ? 90.0f : 200.0f;
	Real least = 1.0e9f;
	m_dangers = 0;
	for( Int i = 0; i < 16; ++i )
	{
		const Real angle = i * (2.0f * PI / 16);
		Coord3D pos = m_supplies;
		pos.x = std::clamp( pos.x + WWMath::Cos( angle ) * away, map.lo.x + 60.0f, map.hi.x - 60.0f );
		pos.y = std::clamp( pos.y + WWMath::Sin( angle ) * away, map.lo.y + 60.0f, map.hi.y - 60.0f );
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
		if( TheTerrainLogic->isUnderwater( pos.x, pos.y ) || TheTerrainLogic->isCliffCell( pos.x, pos.y ) )
			continue;
		const Int shooting = (Int)std::count_if( dangers.begin(), dangers.end(), [&pos]( const Coord3D &d ) { return distance( d, pos ) < 300.0f; } );
		const Real cost = 200.0f * shooting - distance( pos, m_enemy ) + (m_way == BY_AIR ? 0.0f : 0.3f * distance( pos, from ) - 2.0f * std::min( 700.0f, distanceToWay( m_enemy, from, pos ) ));
		if( cost < least )
		{
			least = cost;
			m_landing = pos;
			m_dangers = shooting;
		}
	}
}

// Around the base of the enemy, not over it
void MaverickRaid::findWayHome( const Coord3D &from, const Coord3D &home )
{
	Region3D map;
	TheTerrainLogic->getExtent( &map );
	Real least = 1.0e9f;
	for( Int i = 0; i < 16; ++i )
	{
		const Real angle = i * (2.0f * PI / 16);
		Coord3D pos = m_enemy;
		pos.x = std::clamp( pos.x + WWMath::Cos( angle ) * 1300.0f, map.lo.x + 30.0f, map.hi.x - 30.0f );
		pos.y = std::clamp( pos.y + WWMath::Sin( angle ) * 1300.0f, map.lo.y + 30.0f, map.hi.y - 30.0f );
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
		const Real clear = std::min( distanceToWay( m_enemy, from, pos ), distanceToWay( m_enemy, pos, home ) ), cost = 0.3f * (distance( from, pos ) + distance( pos, home )) - 2.0f * std::min( 900.0f, clear );
		if( cost < least )
		{
			least = cost;
			m_landing = pos;
		}
	}
}

// Once, as soon as the units for it can be had
void MaverickRaid::decide( Player &player, const Coord3D &home )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	m_way = player.getBaseSide().compareNoCase( "USA" ) == 0 ? BY_AIR : player.getBaseSide().compareNoCase( "China" ) == 0 ? CARRIED : DRIVING;
	if( now > (UnsignedInt)(m_way == BY_AIR ? TOO_LATE : TOO_LATE_DRIVING) * LOGICFRAMES_PER_SECOND )
	{
		setState( DONE, now );
		return;
	}
	Bool ready = FALSE;
	forEachBuilding( player, [&]( const Object &building ) { ready |= building.isKindOf( m_way == BY_AIR ? KINDOF_FS_BARRACKS : KINDOF_FS_WARFACTORY ); } );
	if( !ready )
		return;
	setState( DONE, now );
	// The nearest human player. Computer players have an army so early that it does not pay, they are left alone.
	Player *human = nullptr;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player &other = *ThePlayerList->getNthPlayer( i );
		Coord3D start;
		if( other.getPlayerType() == PLAYER_HUMAN && other.isPlayerActive() && other.isPlayableSide() && player.getRelationship( other.getDefaultTeam() ) == ENEMIES && findStart( other, start ) && (human == nullptr || distance( start, home ) < distance( m_enemy, home )) )
		{
			human = &other;
			m_enemy = start;
		}
	}
	if( human == nullptr )
		return;
	// Several Mavericks against one human share the chance, or it would happen in nearly every match
	Int rivals = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		const Player &other = *ThePlayerList->getNthPlayer( i );
		rivals += other.isMaverickAIPlayer() && other.getRelationship( human->getDefaultTeam() ) == ENEMIES;
	}
	if( GameLogicRandomValue( 1, 100 * std::max( 1, rivals ) ) > CHANCE )
		return;
	// The supplies at the start of the enemy. Everybody knows from the map where they are.
	const Object *best = nullptr;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->isKindOf( KINDOF_SUPPLY_SOURCE ) && distance( *obj->getPosition(), m_enemy ) < BASE_OF_SUPPLIES && (best == nullptr || distance( *obj->getPosition(), m_enemy ) < distance( *best->getPosition(), m_enemy )) )
			best = obj;
	if( best == nullptr || distance( *best->getPosition(), home ) > TOO_FAR )
		return;
	m_supplies = *best->getPosition();
	findLanding( player, home );
	setState( GATHER, now );
}

void MaverickRaid::update( Player &player, const Coord3D &home, Int spendable, const std::vector<ObjectID> &others )
{
	if( m_state == DONE || !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Raid ) )
		return;
	m_reserve = 0;
	if( m_state == UNDECIDED )
	{
		decide( player, home );
		return;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	const auto seconds = [&]() { return (Int)((now - m_since) / LOGICFRAMES_PER_SECOND); };
	const auto giveUp = [&]()
	{
		m_soldiers.clear(); // back to the army
		setState( DONE, now );
	};
	std::erase_if( m_soldiers, [&player]( ObjectID id )
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		return obj == nullptr || obj->isEffectivelyDead() || obj->getControllingPlayer() != &player;
	} );
	Object *transport = TheGameLogic->findObjectByID( m_transport );
	if( transport && (transport->isEffectivelyDead() || transport->getControllingPlayer() != &player) )
		transport = nullptr;

	if( m_state == GATHER )
	{
		struct Wish { Bool (*fits)( const ThingTemplate & ); KindOfType factory; Int wanted, enough; };
		const Wish wishes[] =
		{
			m_way == BY_AIR ? Wish{ &isSoldierForIt, KINDOF_FS_BARRACKS, SOLDIERS, 4 } : m_way == CARRIED ? Wish{ &isCarrierForIt, KINDOF_FS_WARFACTORY, CARRIERS, 1 } : Wish{ &isCarForIt, KINDOF_FS_WARFACTORY, CARS, 1 },
			{ &isBomber, KINDOF_FS_BARRACKS, m_way == DRIVING ? BOMBERS : 0, 3 }
		};
		if( now > (UnsignedInt)((m_way == BY_AIR ? TOO_LATE : TOO_LATE_DRIVING) + 30) * LOGICFRAMES_PER_SECOND )
		{
			giveUp(); // too late
			return;
		}
		Bool complete = TRUE;
		Object *place = nullptr;
		for( const Wish &wish : wishes )
		{
			if( wish.wanted <= 0 )
				continue;
			// Every kind in turn
			Object *from = nullptr, *home = nullptr;
			const ThingTemplate *kind = nullptr;
			Int fewest = 0, waiting = 0;
			const auto countOf = [this]( const ThingTemplate *t )
			{
				return (Int)std::count_if( m_soldiers.begin(), m_soldiers.end(), [t]( ObjectID id ) { return TheGameLogic->findObjectByID( id )->getTemplate()->isEquivalentTo( t ); } );
			};
			forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
			{
				const CommandSet *commands = factory.isKindOf( wish.factory ) ? TheControlBar->findCommandSet( factory.getCommandSetString() ) : nullptr;
				if( commands && home == nullptr )
					home = &factory;
				for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
				{
					const CommandButton *button = commands->getCommandButton( i );
					const ThingTemplate *t = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
					if( t == nullptr || !wish.fits( *t ) || !player.canBuild( t ) )
						continue;
					const Int queued = production.countUnitTypeInQueue( t ), have = countOf( t ) + queued;
					waiting += queued;
					if( production.getProductionCount() < 2 && (kind == nullptr || have < fewest || (have == fewest && t->friend_getBuildCost() > kind->friend_getBuildCost())) )
					{
						fewest = have;
						kind = t;
						from = &factory;
					}
				}
			} );
			if( home == nullptr )
			{
				giveUp(); // no factory
				return;
			}
			if( place == nullptr )
				place = home;
			Int have = (Int)std::count_if( m_soldiers.begin(), m_soldiers.end(), [&wish]( ObjectID id ) { return wish.fits( *TheGameLogic->findObjectByID( id )->getTemplate() ); } );
			for( DLINK_ITERATOR<Object> it = player.getDefaultTeam()->iterate_TeamMemberList(); !it.done() && have < wish.wanted; it.advance() )
			{
				const Object *obj = it.cur();
				if( wish.fits( *obj->getTemplate() ) && !obj->isEffectivelyDead() && !obj->isContained() && !obj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) && distance( *obj->getPosition(), *home->getPosition() ) < 250.0f &&
					std::find( m_soldiers.begin(), m_soldiers.end(), obj->getID() ) == m_soldiers.end() && std::find( others.begin(), others.end(), obj->getID() ) == others.end() )
				{
					m_soldiers.push_back( obj->getID() );
					++have;
				}
			}
			if( have + waiting < wish.wanted && kind )
			{
				const Int price = kind->calcCostToBuild( &player );
				m_reserve += price * (wish.wanted - have - waiting);
				if( spendable >= price && TheBuildAssistant->canMakeUnit( from, kind ) == CANMAKE_OK )
				{
					from->getProductionUpdateInterface()->queueCreateUnit( kind, from->getProductionUpdateInterface()->requestUniqueUnitID() );
					spendable -= price;
				}
			}
			complete &= have >= wish.wanted || (have >= wish.enough && seconds() > (m_way == DRIVING ? 60 : 45));
		}
		if( !complete )
			return;
		findLanding( player, *TheGameLogic->findObjectByID( m_soldiers.front() )->getPosition() );
		if( m_dangers >= TOO_MANY )
		{
			giveUp(); // well defended
			return;
		}
		if( m_way == CARRIED )
		{
			for( ObjectID id : m_soldiers )
				TheGameLogic->findObjectByID( id )->getAI()->aiMoveToPosition( &m_landing, CMD_FROM_AI );
			setState( FLY, now );
			return;
		}
		// The nearest helicopter, or the first car
		transport = nullptr;
		if( m_way == DRIVING )
			for( ObjectID id : m_soldiers )
				if( Object *obj = TheGameLogic->findObjectByID( id ); obj->isKindOf( KINDOF_VEHICLE ) && transport == nullptr )
					transport = obj;
		for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
			if( m_way == BY_AIR && obj->getControllingPlayer() == &player && canCarrySoldiers( obj ) && obj->getContain()->getContainCount() == 0 && (transport == nullptr || distance( *obj->getPosition(), *place->getPosition() ) < distance( *transport->getPosition(), *place->getPosition() )) )
				transport = obj;
		if( transport == nullptr )
			return; // is being built
		m_transport = transport->getID();
		const auto passenger = std::find_if( m_soldiers.begin(), m_soldiers.end(), []( ObjectID id ) { return TheGameLogic->findObjectByID( id )->isKindOf( KINDOF_INFANTRY ); } );
		if( passenger != m_soldiers.end() )
		{
			const Coord3D meeting = *TheGameLogic->findObjectByID( *passenger )->getPosition();
			transport->getAI()->aiMoveToPosition( &meeting, CMD_FROM_PLAYER ); // only an order of a player makes a helicopter stop to fetch supplies
		}
		setState( LOAD, now );
		return;
	}
	if( m_state == FLY && m_way != BY_AIR )
	{
		if( m_soldiers.empty() )
		{
			giveUp(); // lost on the way
			return;
		}
		// Who brings men with dynamite drives right up to those who fetch supplies
		const std::vector<Target> targets = m_way == DRIVING ? findTargets( player, m_supplies ) : std::vector<Target>();
		Bool all = TRUE; // have got out
		const std::vector<ObjectID> going = m_soldiers;
		for( ObjectID id : going )
		{
			Object *unit = TheGameLogic->findObjectByID( id );
			if( unit->isContained() || !unit->isKindOf( KINDOF_VEHICLE ) )
				continue; // has got out
			ContainModuleInterface *contain = unit->getContain();
			const Object *gatherer = nullptr;
			for( const Target &target : targets )
				if( target.worth > 2.0f && distance( *target.obj->getPosition(), *unit->getPosition() ) < 600.0f && (gatherer == nullptr || distance( *target.obj->getPosition(), *unit->getPosition() ) < distance( *gatherer->getPosition(), *unit->getPosition() )) )
					gatherer = target.obj;
			const Bool there = gatherer ? distance( *gatherer->getPosition(), *unit->getPosition() ) < 80.0f : distance( *unit->getPosition(), m_landing ) < (m_way == DRIVING ? 60.0f : 150.0f), hurt = unit->getBodyModule()->getHealth() < 0.5f * unit->getBodyModule()->getMaxHealth();
			if( contain && contain->getContainCount() > 0 )
			{
				all = FALSE;
				if( !there && !hurt && seconds() < 120 )
				{
					if( gatherer )
						unit->getAI()->aiMoveToPosition( gatherer->getPosition(), CMD_FROM_AI );
					else if( unit->getAI()->getCurrentStateID() == AI_IDLE )
						unit->getAI()->aiMoveToPosition( &m_landing, CMD_FROM_AI );
					continue;
				}
				for( const Object *soldier : *contain->getContainedItemsList() )
					if( std::find( m_soldiers.begin(), m_soldiers.end(), soldier->getID() ) == m_soldiers.end() )
						m_soldiers.push_back( soldier->getID() );
				unit->getAI()->aiEvacuate( FALSE, CMD_FROM_AI );
			}
		}
		if( all )
			setState( FIGHT, now );
		return;
	}
	if( transport == nullptr && m_state != FIGHT )
	{
		if( m_state == FLY && !m_soldiers.empty() )
			setState( FIGHT, now ); // shot down, who has survived fights
		else
			giveUp(); // helicopter lost
		return;
	}

	if( m_state == LOAD )
	{
		Int inside = 0, outside = 0;
		for( ObjectID id : m_soldiers )
		{
			Object *soldier = TheGameLogic->findObjectByID( id );
			if( soldier->getContainedBy() == transport )
				++inside;
			else if( soldier->isKindOf( KINDOF_INFANTRY ) )
			{
				++outside;
				if( soldier->getAI()->getCurrentStateID() != AI_ENTER && distance( *transport->getPosition(), *soldier->getPosition() ) < 250.0f )
					soldier->getAI()->aiEnter( transport, CMD_FROM_AI );
			}
		}
		if( outside > 0 && seconds() < 40 )
			return;
		if( inside < 3 )
		{
			if( inside > 0 )
				transport->getAI()->aiEvacuate( FALSE, CMD_FROM_AI );
			giveUp(); // could not get in
			return;
		}
		std::erase_if( m_soldiers, [transport]( ObjectID id ) { const Object *obj = TheGameLogic->findObjectByID( id ); return obj->isKindOf( KINDOF_INFANTRY ) && obj->getContainedBy() != transport; } );
		if( m_way == BY_AIR )
			transport->getAI()->aiMoveToAndEvacuate( &m_landing, CMD_FROM_PLAYER );
		else
			for( ObjectID id : m_soldiers )
				if( Object *obj = TheGameLogic->findObjectByID( id ); !obj->isContained() )
					obj->getAI()->aiMoveToPosition( &m_landing, CMD_FROM_AI );
		setState( FLY, now );
		return;
	}
	if( m_state == FLY )
	{
		const Bool empty = transport->getContain()->getContainCount() == 0;
		if( !empty && seconds() < 120 )
		{
			if( transport->getAI()->getCurrentStateID() == AI_IDLE && seconds() > 3 )
				transport->getAI()->aiEvacuate( FALSE, CMD_FROM_PLAYER );
			return;
		}
		if( !empty )
		{
			giveUp(); // does not get there
			return;
		}
		setState( FIGHT, now );
		findWayHome( *transport->getPosition(), home );
		transport->getAI()->aiMoveToPosition( &m_landing, CMD_FROM_PLAYER );
		return;
	}

	if( m_way == BY_AIR && transport && distance( *transport->getPosition(), m_landing ) < 200.0f )
		m_transport = INVALID_ID; // goes back to work, see MaverickBase

	// What earns money first: who fetches it, then the building, then the builders
	if( m_soldiers.empty() )
	{
		giveUp(); // dead
		return;
	}
	const std::vector<Target> targets = findTargets( player, m_supplies );
	if( !targets.empty() )
		m_since = now;
	else if( seconds() > 30 )
	{
		giveUp(); // nothing left
		return;
	}
	for( ObjectID id : m_soldiers )
	{
		Object *soldier = TheGameLogic->findObjectByID( id );
		const Bool bomber = isBomber( *soldier->getTemplate() );
		const Object *goal = soldier->getAI()->getCurrentVictim();
		if( soldier->isContained() || (soldier->getAI()->isAttacking() && (!bomber || (goal && goal->isKindOf( KINDOF_HARVESTER )))) ) // by themselves the men with dynamite run to the next best thing
			continue;
		Object *best = nullptr;
		Real most = 0.0f;
		for( const Target &target : targets )
		{
			Real range;
			if( bomber ? target.worth < 2.0f : damagePerSecond( *soldier->getTemplate(), *target.obj->getTemplate(), range ) <= 0.0f )
				continue;
			const Int together = bomber ? (Int)std::count_if( targets.begin(), targets.end(), [&target]( const Target &t ) { return t.worth > 2.0f && distance( *t.obj->getPosition(), *target.obj->getPosition() ) < 50.0f; } ) : 1;
			if( const Real value = target.worth * std::max( 1, together ) / (100.0f + distance( *soldier->getPosition(), *target.obj->getPosition() )); value > most && soldier->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, target.obj, CMD_FROM_AI ) != ATTACKRESULT_NOT_POSSIBLE )
			{
				most = value;
				best = target.obj;
			}
		}
		if( best )
			soldier->getAI()->aiAttackObject( best, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		else if( soldier->getAI()->getCurrentStateID() == AI_IDLE && distance( *soldier->getPosition(), m_supplies ) > 130.0f )
			soldier->getAI()->aiMoveToPosition( &m_supplies, CMD_FROM_AI ); // they come by here
	}
}

void MaverickRaid::addBusy( std::vector<ObjectID> &busy ) const
{
	busy.insert( busy.end(), m_soldiers.begin(), m_soldiers.end() );
}

void MaverickRaid::xfer( Xfer *xfer )
{
	Int count = (Int)m_soldiers.size();
	xfer->xferInt( &count );
	m_soldiers.resize( count );
	for( ObjectID &id : m_soldiers )
		xfer->xferObjectID( &id );
	xfer->xferInt( &m_state );
	xfer->xferInt( &m_way );
	xfer->xferInt( &m_dangers );
	xfer->xferInt( &m_reserve );
	xfer->xferUnsignedInt( &m_since );
	xfer->xferUnsignedInt( &m_next );
	xfer->xferObjectID( &m_transport );
	xfer->xferCoord3D( &m_supplies );
	xfer->xferCoord3D( &m_landing );
	xfer->xferCoord3D( &m_enemy );
}

} // namespace AI
} // namespace Definitive
