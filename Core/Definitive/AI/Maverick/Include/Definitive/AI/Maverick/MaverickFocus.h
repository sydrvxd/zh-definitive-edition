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

// Heroes and promoted units of the enemy are worth more than what stands next to them. Troops and defences that can hit one now leave their target for it when they
// destroy clearly more there for the same time. They do not run after it, and not more of them shoot than it takes.
class MaverickFocus
{
public:
	void update( Player &player, const MaverickCare &care );
	void xfer( Xfer *xfer );

private:
	struct Order { ObjectID shooter, target; };

	std::vector<Order> m_orders;
	UnsignedInt m_next = 0;
};

} // namespace AI
} // namespace Definitive
