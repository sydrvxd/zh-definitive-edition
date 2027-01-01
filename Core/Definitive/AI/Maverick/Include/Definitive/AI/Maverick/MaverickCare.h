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

// Takes heroes and promoted troops out of a fight before they die: out of sight or into an empty building first, then home to be healed. Afterwards they fight again.
class MaverickCare
{
public:
	void update( Player &player, const Coord3D &home );
	void xfer( Xfer *xfer );
	Bool has( ObjectID id ) const;

private:
	enum Step { HIDE, WAIT, HEAL };
	struct Patient { ObjectID id; Int step; UnsignedInt since; ObjectID place; };

	std::vector<Patient> m_patients;
	UnsignedInt m_next = 0;
};

} // namespace AI
} // namespace Definitive
