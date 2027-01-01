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

#include <vector>
#include "Lib/BaseType.h"
#include "Common/GameType.h"

class Object;
class Player;
class Xfer;

namespace Definitive
{
namespace AI
{

class MaverickCare;

// Leads Colonel Burton, Black Lotus and Jarmen Kell through the worst defended side of the enemy base to a target that is worth it
class MaverickHeroes
{
public:
	void update( Player &player, const Coord3D &home, const MaverickCare &care, Bool ownBase );
	Int getReserve() const { return m_reserve; } // the price of the hero that comes next
	void xferReserve( Xfer *xfer ); // since version 7
	void xfer( Xfer *xfer );

private:
	enum Step { HOME, SNEAK, STRIKE, LEAVE };
	struct Hero { ObjectID id; Int step; ObjectID target; Coord3D gap; UnsignedInt since; };

	void order( Player &player, UnsignedInt now, Bool ownBase );

	std::vector<Hero> m_heroes;
	UnsignedInt m_next = 0, m_nextOrder = 0;
	Int m_reserve = 0;
};

} // namespace AI
} // namespace Definitive
