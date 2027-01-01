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
// What Maverick has learned about the units and the generals in matches against the hard computer of the mod
#pragma once

#include "Lib/BaseType.h"

class Player;
class ThingTemplate;

namespace Definitive
{
namespace AI
{

struct Strategy
{
	UnsignedInt ordersFrom; // frame, from then on money that lies around becomes more troops
	Bool teamsStay; // teams of the mod join the army only when it attacks. Until then the mod does not build the same team again
};

const Strategy &strategyOf( const Player &player );

// What a unit destroys for its price, 1 is average
Real experienceWith( const ThingTemplate &kind );

} // namespace AI
} // namespace Definitive
