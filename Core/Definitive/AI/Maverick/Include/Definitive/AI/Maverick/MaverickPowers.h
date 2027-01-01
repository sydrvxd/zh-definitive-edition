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

// Uses the special powers of the buildings when Maverick plays without the scripts of the game: bombs, superweapons, help for the own troops
#pragma once

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class Player;
class Xfer;

namespace Definitive
{
namespace AI
{

class MaverickPowers
{
public:
	void update( Player &player );
	void xfer( Xfer *xfer );

private:
	UnsignedInt m_next = 0;
	ObjectID m_planned = INVALID_ID; // this strategy center has its battle plan
};

} // namespace AI
} // namespace Definitive
