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

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class AIPlayer;
class Player;
class Xfer;

namespace Definitive
{
namespace AI
{

// Sends a soldier to the oil derricks and the other neutral buildings that are worth having, one after the other
class MaverickCapture
{
public:
	void update( AIPlayer &ai, Player &player, const Coord3D &home );
	void xfer( Xfer *xfer );
	ObjectID getSoldier() const { return m_soldier; }

private:
	ObjectID m_soldier = INVALID_ID;
	UnsignedInt m_next = 0;
};

} // namespace AI
} // namespace Definitive
