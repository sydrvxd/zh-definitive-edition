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
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"

namespace Definitive
{
namespace AI
{

inline Real distance( const Coord3D &a, const Coord3D &b )
{
	return WWMath::Sqrtf( sqr( a.x - b.x ) + sqr( a.y - b.y ) );
}

enum class Part : Int { Army, Production, Heroes, Care, Capture };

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

// Maverick plays with the fog: buildings stay known once they were seen, everything else only as long as it is seen
inline Bool isKnown( const Object *obj, Int observer )
{
	const ObjectShroudStatus shroud = obj->getShroudedStatus( observer );
	if( obj->isKindOf( KINDOF_STRUCTURE ) ? shroud == OBJECTSHROUD_SHROUDED : shroud > OBJECTSHROUD_PARTIAL_CLEAR )
		return FALSE;
	return !obj->testStatus( OBJECT_STATUS_STEALTHED ) || obj->testStatus( OBJECT_STATUS_DETECTED );
}

} // namespace AI
} // namespace Definitive
