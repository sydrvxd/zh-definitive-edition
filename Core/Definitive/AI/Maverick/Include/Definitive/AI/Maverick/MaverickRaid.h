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

// Now and then a surprise at the start: a few units go to the supplies of the enemy and destroy what earns money there. The USA bring soldiers with one of
// the helicopters that fetch supplies, it goes back to work afterwards. China sends a vehicle that comes with its soldiers, the GLA fast cars with a gun,
// and with men who blow themselves up inside.
// Only against human players, and tried once in a match at the most.
class MaverickRaid
{
public:
	void update( Player &player, const Coord3D &home, Int spendable, const std::vector<ObjectID> &others );
	void xfer( Xfer *xfer );
	void addBusy( std::vector<ObjectID> &busy ) const; // these have orders of their own
	ObjectID getTransport() const { return m_state == LOAD || m_state == FLY || m_state == FIGHT ? m_transport : INVALID_ID; }
	Int getReserve() const { return m_reserve; } // what the troops must not spend

private:
	enum State { UNDECIDED, GATHER, LOAD, FLY, FIGHT, DONE }; // FLY: on the way, also those who drive
	enum Way { BY_AIR, CARRIED, DRIVING };

	void decide( Player &player, const Coord3D &home );
	void findLanding( const Player &player, const Coord3D &from );
	void findWayHome( const Coord3D &from, const Coord3D &home );
	void setState( State state, UnsignedInt now ) { m_state = state; m_since = now; }

	std::vector<ObjectID> m_soldiers;
	Int m_state = UNDECIDED, m_way = BY_AIR, m_reserve = 0, m_dangers = 0;
	UnsignedInt m_since = 0, m_next = 0;
	ObjectID m_transport = INVALID_ID;
	Coord3D m_supplies = { 0.0f, 0.0f, 0.0f }, m_landing = { 0.0f, 0.0f, 0.0f }, m_enemy = { 0.0f, 0.0f, 0.0f };
};

} // namespace AI
} // namespace Definitive
