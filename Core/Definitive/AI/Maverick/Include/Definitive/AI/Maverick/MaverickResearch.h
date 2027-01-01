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

// What Maverick buys besides buildings and units when it plays without the scripts of the game: upgrades and the powers of the general
#pragma once

#include <vector>
#include "Lib/BaseType.h"

class Object;
class Player;
class UpgradeTemplate;
class Xfer;

namespace Definitive
{
namespace AI
{

class MaverickResearch
{
public:
	void update( Player &player, Int spendable );
	void addIncome( Int money );
	Int getReserve() const { return m_reserve; }
	void xfer( Xfer *xfer );

private:
	UnsignedInt m_next = 0;
	Real m_savings = 0.0f;
	Int m_reserve = 0, m_earned = 0;
};

// Lets the first building that can do it research an upgrade
Bool orderUpgrade( Player &player, const UpgradeTemplate &upgrade );

// Lets a building or a unit get an upgrade of its own whose name contains this. FALSE: it has it already or cannot have it now.
Bool orderOwnUpgrade( Player &player, Object &object, const char *part );

} // namespace AI
} // namespace Definitive
