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

// Finds hidden enemies at the own base: heroes, hijackers and everybody who shoots and is not to be seen. It only knows what a player can notice: something was seen for a moment, somebody is shot at
// and nobody is there, a building is gone, a vehicle has changed sides. Then a unit that uncovers others goes there. Whoever it uncovers is shot by everything that is near.
class MaverickWatch
{
public:
	void update( Player &player, const Coord3D &home, Int spendable, const std::vector<ObjectID> &others );
	void xfer( Xfer *xfer );
	void addBusy( std::vector<ObjectID> &busy ) const; // these have orders of their own
	const Coord3D *getBlindPlace() const { return m_blind ? &m_blindPlace : nullptr; } // at home, somebody hidden was there and no building uncovers him
	Int getReserve() const { return m_reserve; } // what the troops must not spend

private:
	struct Clue { Coord3D pos; UnsignedInt until; };
	struct Own { ObjectID id; Coord3D pos; Bool building; }; // buildings and vehicles in the turn before

	void notice( const Coord3D &pos, UnsignedInt now );

	std::vector<Clue> m_clues;
	std::vector<Own> m_own;
	std::vector<ObjectID> m_watchers; // uncover others
	UnsignedInt m_next = 0;
	Int m_reserve = 0;
	Coord3D m_blindPlace = { 0.0f, 0.0f, 0.0f };
	Bool m_blind = FALSE, m_expected = FALSE; // there are hidden enemies in this match
};

} // namespace AI
} // namespace Definitive
