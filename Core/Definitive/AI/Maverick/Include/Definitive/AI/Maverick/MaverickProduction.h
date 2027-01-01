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

// Troops that Maverick orders on its own, next to the teams of the scripts if there are any: money that lies around becomes the unit that does best against what the enemy was seen with.
#pragma once

#include <vector>
#include "Lib/BaseType.h"
#include "Common/GameType.h"

class Object;
class Player;
class ThingTemplate;
class Xfer;

namespace Definitive
{
namespace AI
{

// Lets factories without an order build what does best against the enemies that were seen, as soon as there is more money than the others need
class MaverickProduction
{
public:
	void update( Player &player, Int keep, Int from, Bool ownBase ); // so much money is not for the troops
	void xfer( Xfer *xfer );

private:
	struct Seen { ObjectID id; UnsignedInt frame; const ThingTemplate *kind; };

	void look( const Player &player, UnsignedInt now );
	Real value( const ThingTemplate &kind, const Player &player ) const;


	std::vector<Seen> m_seen; // enemies of the last minutes
	UnsignedInt m_nextLook = 0, m_next = 0;
};

// Damage that one load of the weapons of a unit does to another kind, and its damage per second with the distance from which it does it
Real loadOfWeapons( const ThingTemplate &from, const ThingTemplate &to );
Real damagePerSecond( const ThingTemplate &from, const ThingTemplate &to, Real &range );

} // namespace AI
} // namespace Definitive
