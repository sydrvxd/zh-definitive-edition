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

#pragma once

#include <algorithm>
#include <cmath>
#include "Lib/BaseType.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/TerrainLogic.h"

namespace Definitive
{
namespace AI
{

struct Gap { Coord3D pos; Real danger; Bool found; };

// The side from which a target is defended worst: looks at 16 places around it and adds up the danger on the way there and from there to the target.
// Both parts count, the way there with a quarter of its length. "worth" is how long a detour one unit of danger is worth.
template< typename Danger >
Gap findGap( const AIUpdateInterface &walker, const Coord3D &from, const Coord3D &target, Real radius, Real worth, const Danger &danger )
{
	enum { SIDES = 16, STEPS = 8 };
	struct Side { Real cost, danger; Coord3D pos; } sides[ SIDES ];
	Region3D map;
	TheTerrainLogic->getExtent( &map );
	const auto along = [&danger]( const Coord3D &a, const Coord3D &b )
	{
		Real sum = 0.0f;
		for( Int i = 0; i <= STEPS; ++i )
		{
			const Real t = (Real)i / STEPS;
			sum += danger( a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t );
		}
		return sum / (STEPS + 1);
	};
	for( Int i = 0; i < SIDES; ++i )
	{
		Side &side = sides[i];
		const Real angle = i * (2.0f * PI / SIDES);
		side.pos.x = target.x + WWMath::Cos( angle ) * radius;
		side.pos.y = target.y + WWMath::Sin( angle ) * radius;
		side.pos.x = std::clamp( side.pos.x, map.lo.x + 60.0f, map.hi.x - 60.0f );
		side.pos.y = std::clamp( side.pos.y, map.lo.y + 60.0f, map.hi.y - 60.0f );
		side.pos.z = TheTerrainLogic->getGroundHeight( side.pos.x, side.pos.y );
		side.danger = along( side.pos, target ) + 0.5f * along( from, side.pos );
		side.cost = WWMath::Sqrtf( sqr( side.pos.x - from.x ) + sqr( side.pos.y - from.y ) ) + worth * side.danger;
	}
	std::stable_sort( sides, sides + SIDES, []( const Side &a, const Side &b ) { return a.cost < b.cost; } );
	for( Int i = 0; i < 6; ++i )
		if( walker.isQuickPathAvailable( &sides[i].pos ) )
			return { sides[i].pos, sides[i].danger, TRUE };
	return { target, 0.0f, FALSE };
}

} // namespace AI
} // namespace Definitive
