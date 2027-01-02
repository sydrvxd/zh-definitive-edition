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

// Sends soldiers to the oil derricks and the other neutral buildings that are worth having, as early as possible and to several at the same time.
// Nobody is sent where known enemies shoot, and where somebody has died nobody is sent for a while. What an enemy has taken is taken back: the troops
// only fight whoever guards it. It is destroyed when nobody can take it, when somebody has just died there, or when it lies at his base.
class MaverickCapture
{
public:
	void update( Player &player, const Coord3D &home, Bool ownBase, Int spendable, const std::vector<ObjectID> &others );
	void xfer( Xfer *xfer, Bool several );
	void addBusy( std::vector<ObjectID> &busy ) const; // these have orders of their own
	Bool spares( const Object &building ) const; // is to be taken back from an enemy, not destroyed
	Int getReserve() const { return m_reserve; } // what the troops must not spend

private:
	struct Mission { ObjectID soldier, target; };
	struct Failure { ObjectID target; UnsignedInt until; };

	std::vector<Mission> m_missions;
	std::vector<Failure> m_failures;
	std::vector<ObjectID> m_spared;
	UnsignedInt m_next = 0;
	Int m_reserve = 0;
};

} // namespace AI
} // namespace Definitive
