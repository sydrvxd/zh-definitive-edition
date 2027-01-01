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

// Leads the jets when Maverick plays without the scripts of the game: from the airfield to the target that is worth most and where little shoots at them
#pragma once

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class Object;
class Player;
class Xfer;

namespace Definitive
{
namespace AI
{

Real importanceOf( const Object *obj, Bool nearHome ); // what destroying it is worth beyond its price

class MaverickAir
{
public:
	void update( Player &player, const Coord3D &home );
	void xfer( Xfer *xfer );

private:
	UnsignedInt m_next = 0;
};

} // namespace AI
} // namespace Definitive
