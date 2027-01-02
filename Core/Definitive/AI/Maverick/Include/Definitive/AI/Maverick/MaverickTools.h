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

// What the parts of Maverick have in common

#pragma once

#include "Common/GameCommon.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/SpecialPower.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"

namespace Definitive
{
namespace AI
{

inline Real distance( const Coord3D &a, const Coord3D &b )
{
	return WWMath::Sqrtf( sqr( a.x - b.x ) + sqr( a.y - b.y ) );
}

// The distance of a place to the way between two others
inline Real distanceToWay( const Coord3D &p, const Coord3D &a, const Coord3D &b )
{
	const Real dx = b.x - a.x, dy = b.y - a.y;
	const Real t = std::clamp( WWMath::Div_Safe( (p.x - a.x) * dx + (p.y - a.y) * dy, dx * dx + dy * dy, 0.0f ), 0.0f, 1.0f );
	return WWMath::Sqrtf( sqr( a.x + dx * t - p.x ) + sqr( a.y + dy * t - p.y ) );
}

enum class Part : Int { Army, Production, Heroes, Care, Capture, Base, Research, Powers, Air, Helicopters, Focus, Raid, Watch };

// TRUE every so many frames. The players and their parts take turns, so that not all of them look at everything in the same frame.
inline Bool isTurn( UnsignedInt &next, UnsignedInt every, const Player &player, Part part )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if( next == 0 )
		next = now + 1 + (player.getPlayerIndex() * 5 + (Int)part) % every;
	if( now < next )
		return FALSE;
	next = now + every;
	return TRUE;
}

// 0 to 1
inline Real healthOf( const Object *obj )
{
	const BodyModuleInterface *body = obj->getBodyModule();
	return body && body->getMaxHealth() > 0.0f ? WWMath::Div_Safe( body->getHealth(), body->getMaxHealth(), 1.0f ) : 1.0f;
}

// The finished buildings of a player
template< typename Function >
void forEachBuilding( const Player &player, const Function &function )
{
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->getControllingPlayer() == &player && obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isEffectivelyDead() && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->testStatus( OBJECT_STATUS_SOLD ) )
			function( *obj );
}

// Those that produce units or research something
template< typename Function >
void forEachFactory( const Player &player, const Function &function )
{
	forEachBuilding( player, [&function]( Object &building )
	{
		if( ProductionUpdateInterface *production = building.getProductionUpdateInterface() )
			function( building, *production );
	} );
}

// Where a player has started. All players know these places from the map.
inline Bool findStart( Player &player, Coord3D &pos )
{
	AsciiString name;
	name.format( "Player_%d_Start", player.getMpStartIndex() + 1 );
	const Waypoint *way = TheTerrainLogic->getWaypointByName( name );
	if( way )
		pos = *way->getLocation();
	return way != nullptr;
}

inline Bool findEnemyBase( Player &player, Coord3D &pos )
{
	Player *enemy = player.getCurrentEnemy();
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *other = enemy ? enemy : ThePlayerList->getNthPlayer( i );
		if( other != &player && other->isPlayableSide() && player.getRelationship( other->getDefaultTeam() ) == ENEMIES && findStart( *other, pos ) )
			return TRUE;
		if( enemy )
			break;
	}
	return FALSE;
}

// Maverick plays with the fog: buildings stay known once they were seen, everything else only as long as it is seen
inline Bool isKnown( const Object *obj, Int observer )
{
	const ObjectShroudStatus shroud = obj->getShroudedStatus( observer );
	if( obj->isKindOf( KINDOF_STRUCTURE ) ? shroud == OBJECTSHROUD_SHROUDED : shroud > OBJECTSHROUD_PARTIAL_CLEAR )
		return FALSE;
	return !obj->testStatus( OBJECT_STATUS_STEALTHED ) || obj->testStatus( OBJECT_STATUS_DETECTED );
}

// An enemy with a super weapon that does not work without electricity, as far as it is known. Who destroys his power plants stops the countdown.
inline Player *findBlackout( const Player &player )
{
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->isKindOf( KINDOF_FS_SUPERWEAPON ) && obj->isKindOf( KINDOF_POWERED ) && !obj->isEffectivelyDead() && player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, player.getPlayerIndex() ) )
			return obj->getControllingPlayer();
	return nullptr;
}

constexpr Real SHOT_IS_NEAR = 150.0f; // seconds: as long as an army needs for its way and the fight

// Seconds until this can be used. The countdown of a super weapon is shown to all players.
inline Real secondsToShot( const Object &launcher )
{
	for( BehaviorModule **module = launcher.getBehaviorModules(); module && *module; ++module )
		if( SpecialPowerModuleInterface *power = (*module)->getSpecialPower(); power && power->getSpecialPowerTemplate() && power->getSpecialPowerTemplate()->hasPublicTimer() )
			return launcher.testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) ? 600.0f : (Real)power->getReadyFrame() > TheGameLogic->getFrame() ? (power->getReadyFrame() - TheGameLogic->getFrame()) / (Real)LOGICFRAMES_PER_SECOND : 0.0f;
	return 600.0f;
}

// Whose known super weapon can be used first, if that is soon
inline Player *findNextShooter( const Player &player )
{
	Player *shooter = nullptr;
	Real least = SHOT_IS_NEAR;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->isKindOf( KINDOF_FS_SUPERWEAPON ) && !obj->isEffectivelyDead() && player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, player.getPlayerIndex() ) )
			if( const Real seconds = secondsToShot( *obj ); seconds < least )
			{
				least = seconds;
				shooter = obj->getControllingPlayer();
			}
	return shooter;
}

} // namespace AI
} // namespace Definitive
