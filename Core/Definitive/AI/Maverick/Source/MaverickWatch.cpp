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
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/Damage.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/StealthDetectorUpdate.h"
#include "GameLogic/Object.h"
#include "Definitive/AI/Maverick/MaverickTools.h"
#include "Definitive/AI/Maverick/MaverickWatch.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Int REMEMBER = 25; // seconds: so long a clue counts
constexpr Real SAME_PLACE = 200.0f; // clues so near to each other are one
constexpr Real NEAR_BASE = 500.0f; // from a building
constexpr Real SNIPER = 450.0f; // who shoots from further away is no hidden soldier
constexpr Int WATCHERS = 1;
constexpr Int BATTLE = 4; // more enemies than this at a place are an attack, nobody has to search for them
constexpr Int MOST_PRICE = 1500; // for a unit that uncovers others
constexpr Int SPARE_MONEY = 1500; // without a clue it is ordered only with more money than this

// Can this kind uncover others and go where it is needed? The builders can do it as well, but have other work.
Bool isWatcherKind( const ThingTemplate &kind )
{
	if( kind.isKindOf( KINDOF_DOZER ) || kind.isKindOf( KINDOF_STRUCTURE ) || kind.isKindOf( KINDOF_HERO ) || kind.isKindOf( KINDOF_AIRCRAFT ) )
		return FALSE;
	const ModuleInfo &modules = kind.getBehaviorModuleInfo();
	for( Int m = 0; m < modules.getCount(); ++m )
		if( const StealthDetectorUpdateModuleData *data = dynamic_cast<const StealthDetectorUpdateModuleData *>( modules.getNthData( m ) ) )
			return !data->m_initiallyDisabled;
	return FALSE;
}

} // namespace

void MaverickWatch::notice( const Coord3D &pos, UnsignedInt now )
{
	const UnsignedInt until = now + REMEMBER * LOGICFRAMES_PER_SECOND;
	m_expected = TRUE;
	for( Clue &clue : m_clues )
		if( distance( clue.pos, pos ) < SAME_PLACE )
		{
			clue = { pos, until };
			return;
		}
	m_clues.push_back( { pos, until } );
}

void MaverickWatch::update( Player &player, const Coord3D &home, Int spendable, const std::vector<ObjectID> &others )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Watch ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int me = player.getPlayerIndex();
	static const NameKeyType detectorKey = NAMEKEY( "StealthDetectorUpdate" );
	struct Eye { Object *obj; Real range; };
	std::vector<Eye> eyes;
	std::vector<Object *> seen;
	std::vector<Coord3D> buildings, enemies, victims;
	std::vector<Own> own;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		const Coord3D &pos = *obj->getPosition();
		if( obj->getControllingPlayer() == &player )
		{
			const Bool building = obj->isKindOf( KINDOF_STRUCTURE );
			if( building )
				buildings.push_back( pos );
			if( (building || obj->isKindOf( KINDOF_VEHICLE )) && !obj->testStatus( OBJECT_STATUS_SOLD ) && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
				own.push_back( { obj->getID(), pos, building } );
			if( const StealthDetectorUpdate *detector = static_cast<const StealthDetectorUpdate *>( obj->findUpdateModule( detectorKey ) ); detector && detector->isSDEnabled() && !obj->isKindOf( KINDOF_DOZER ) && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
				eyes.push_back( { obj, detector->getDetectionRange() > 0.0f ? detector->getDetectionRange() : obj->getVisionRange() } );
			// Shot at a moment ago by somebody who is not to be seen
			const UnsignedInt *when = obj->getBodyModule() ? obj->getBodyModule()->getLastDamageTimestamp() : nullptr;
			if( when && *when != 0xffffffff && *when + LOGICFRAMES_PER_SECOND >= now )
				if( const Object *source = TheGameLogic->findObjectByID( obj->getBodyModule()->getLastDamageInfo()->in.m_sourceID ); source && player.getRelationship( source->getTeam() ) == ENEMIES &&
					source->testStatus( OBJECT_STATUS_STEALTHED ) && !source->testStatus( OBJECT_STATUS_DETECTED ) && distance( pos, *source->getPosition() ) < SNIPER )
					victims.push_back( pos );
		}
		else if( player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, me ) )
		{
			if( obj->testStatus( OBJECT_STATUS_CAN_STEALTH ) && obj->isKindOf( KINDOF_INFANTRY ) && (obj->isKindOf( KINDOF_HERO ) || !obj->isKindOf( KINDOF_CAN_ATTACK )) ) // a hero or a hijacker, hides again in a moment
				seen.push_back( obj );
			if( obj->isKindOf( KINDOF_CAN_ATTACK ) )
				enemies.push_back( pos );
		}
	}

	// 1. What there is to notice
	const auto isHome = [&]( const Coord3D &pos ) { return std::any_of( buildings.begin(), buildings.end(), [&pos]( const Coord3D &b ) { return distance( b, pos ) < NEAR_BASE; } ); };
	const auto isBattle = [&enemies]( const Coord3D &pos ) { return std::count_if( enemies.begin(), enemies.end(), [&pos]( const Coord3D &e ) { return distance( e, pos ) < 400.0f; } ) > BATTLE; };
	std::erase_if( m_clues, [&]( const Clue &clue ) { return clue.until <= now || isBattle( clue.pos ); } ); // the army is needed there
	for( const Object *obj : seen )
		if( isHome( *obj->getPosition() ) && !isBattle( *obj->getPosition() ) )
			notice( *obj->getPosition(), now );
	for( const Coord3D &pos : victims )
		if( !isBattle( pos ) )
			notice( pos, now );
	for( const Own &old : m_own )
	{
		if( std::any_of( own.begin(), own.end(), [&old]( const Own &o ) { return o.id == old.id; } ) )
			continue;
		const Object *obj = TheGameLogic->findObjectByID( old.id );
		const Bool taken = obj && !obj->isEffectivelyDead() && player.getRelationship( obj->getTeam() ) == ENEMIES; // by a hijacker
		const Bool empty = obj && !obj->isEffectivelyDead() && obj->isDisabledByType( DISABLED_UNMANNED ); // somebody has shot the driver
		const Bool gone = old.building && (obj == nullptr || obj->isEffectivelyDead()) &&
			std::none_of( enemies.begin(), enemies.end(), [&old]( const Coord3D &e ) { return distance( e, old.pos ) < 600.0f; } );
		if( (taken || empty || gone) && !isBattle( old.pos ) )
			notice( old.pos, now );
	}
	m_own.swap( own );

	// 2. Who uncovers others. One of them always stays at home, the others go with the army.
	std::erase_if( m_watchers, [&]( ObjectID id ) { return std::none_of( eyes.begin(), eyes.end(), [id]( const Eye &eye ) { return eye.obj->getID() == id; } ); } );
	for( const Eye &eye : eyes )
		if( m_watchers.size() < (size_t)WATCHERS && !eye.obj->isKindOf( KINDOF_STRUCTURE ) && !eye.obj->isContained() && eye.obj->getAI() && isWatcherKind( *eye.obj->getTemplate() ) &&
			std::find( m_watchers.begin(), m_watchers.end(), eye.obj->getID() ) == m_watchers.end() && std::find( others.begin(), others.end(), eye.obj->getID() ) == others.end() )
			m_watchers.push_back( eye.obj->getID() );
	m_reserve = 0;
	if( m_watchers.empty() && m_expected )
	{
		Object *from = nullptr;
		const ThingTemplate *kind = nullptr;
		Bool waiting = FALSE;
		forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
		{
			const CommandSet *commands = TheControlBar->findCommandSet( factory.getCommandSetString() );
			for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
			{
				const CommandButton *button = commands->getCommandButton( i );
				const ThingTemplate *t = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
				if( t == nullptr || t->friend_getBuildCost() > MOST_PRICE || !isWatcherKind( *t ) || !player.canBuild( t ) )
					continue;
				waiting |= production.countUnitTypeInQueue( t ) > 0;
				if( production.getProductionCount() < 2 && (kind == nullptr || t->friend_getBuildCost() < kind->friend_getBuildCost()) )
				{
					kind = t;
					from = &factory;
				}
			}
		} );
		if( kind && !waiting )
		{
			const Int price = kind->calcCostToBuild( &player );
			if( !m_clues.empty() && spendable < price )
				m_reserve = price;
			else if( spendable >= price + (m_clues.empty() ? SPARE_MONEY : 0) && TheBuildAssistant->canMakeUnit( from, kind ) == CANMAKE_OK )
			{
				from->getProductionUpdateInterface()->queueCreateUnit( kind, from->getProductionUpdateInterface()->requestUniqueUnitID() );
			}
		}
	}

	// 3. They go to the newest clue nobody looks at
	std::stable_sort( m_clues.begin(), m_clues.end(), []( const Clue &a, const Clue &b ) { return a.until > b.until; } );
	std::vector<Object *> free;
	for( ObjectID id : m_watchers )
		free.push_back( TheGameLogic->findObjectByID( id ) );
	Bool called = FALSE;
	for( const Clue &clue : m_clues )
	{
		if( !isHome( clue.pos ) )
			continue; // not worth it outside, the army has its own eyes
		Object *best = nullptr;
		for( Object *watcher : free )
			if( best == nullptr || distance( *watcher->getPosition(), clue.pos ) < distance( *best->getPosition(), clue.pos ) )
				best = watcher;
		if( best )
		{
			std::erase( free, best );
			if( distance( *best->getPosition(), clue.pos ) > 60.0f )
				best->getAI()->aiMoveToPosition( &clue.pos, CMD_FROM_AI );
		}
		if( called )
			continue;
		called = TRUE;
		m_blind = TRUE;
		m_blindPlace = clue.pos;
	}
	if( m_blind && std::any_of( eyes.begin(), eyes.end(), [this]( const Eye &eye ) { return eye.obj->isKindOf( KINDOF_STRUCTURE ) && distance( *eye.obj->getPosition(), m_blindPlace ) < eye.range; } ) )
		m_blind = FALSE;
	for( Object *watcher : free )
		if( distance( *watcher->getPosition(), home ) > 250.0f && watcher->getAI()->getCurrentStateID() == AI_IDLE )
			watcher->getAI()->aiMoveToPosition( &home, CMD_FROM_AI );
}

void MaverickWatch::addBusy( std::vector<ObjectID> &busy ) const
{
	busy.insert( busy.end(), m_watchers.begin(), m_watchers.end() );
}

void MaverickWatch::xfer( Xfer *xfer )
{
	Int count = (Int)m_clues.size();
	xfer->xferInt( &count );
	m_clues.resize( count );
	for( Clue &clue : m_clues )
	{
		xfer->xferCoord3D( &clue.pos );
		xfer->xferUnsignedInt( &clue.until );
	}
	count = (Int)m_own.size();
	xfer->xferInt( &count );
	m_own.resize( count );
	for( Own &own : m_own )
	{
		xfer->xferObjectID( &own.id );
		xfer->xferCoord3D( &own.pos );
		xfer->xferBool( &own.building );
	}
	count = (Int)m_watchers.size();
	xfer->xferInt( &count );
	m_watchers.resize( count );
	for( ObjectID &id : m_watchers )
		xfer->xferObjectID( &id );
	xfer->xferUnsignedInt( &m_next );
	xfer->xferInt( &m_reserve );
	xfer->xferCoord3D( &m_blindPlace );
	xfer->xferBool( &m_blind );
	xfer->xferBool( &m_expected );
}

} // namespace AI
} // namespace Definitive
