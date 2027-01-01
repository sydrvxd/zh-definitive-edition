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

// Leads the helicopters. They load again in the air, so they stay together and hunt what nobody protects against aircraft. Damaged ones are repaired at the airfield.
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

Bool isHelicopter( const ThingTemplate &kind ); // one that fights

class MaverickHelicopters
{
public:
	void update( Player &player, const Coord3D &home, Int spendable );
	void xfer( Xfer *xfer );

private:
	enum Duty : Int { Guard, Raid, Repair };
	struct Unit { ObjectID id; Int duty; UnsignedInt until; }; // busy until this frame
	struct Friend { Coord3D pos; Real price; };
	struct Foe { Object *obj; Coord3D pos; Real worth, life, rate, damage, range; Bool isSeen; }; // rate: the damage one of ours does to it, damage: what it does to ours

	const Foe *findTarget( const std::vector<Object *> &group, std::vector<Foe> &foes, const std::vector<Friend> &friends, const Coord3D &home, Real reach, ObjectID current ) const;
	void attack( const std::vector<Object *> &group, const Foe &foe, UnsignedInt now );
	Unit &unitOf( const Object *obj );

	std::vector<Unit> m_units;
	ObjectID m_targets[2] = { INVALID_ID, INVALID_ID }; // of the guard and of the raid
	UnsignedInt m_next = 0;
};

} // namespace AI
} // namespace Definitive
