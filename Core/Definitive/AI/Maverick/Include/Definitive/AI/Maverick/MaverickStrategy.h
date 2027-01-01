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
// What Maverick has learned about the units and the generals in matches against hard computer players
#pragma once

#include "Lib/BaseType.h"
#include "Definitive/AI/Maverick/MaverickBase.h"

class Player;
class ThingTemplate;

namespace Definitive
{
namespace AI
{

// So many buildings of this kind
struct Step { Role role; Int count; };

struct Strategy
{
	// For the one that plays with the scripts of the general, in the Generals' Challenge
	UnsignedInt ordersFrom; // frame, from then on money that lies around becomes more troops
	Bool teamsStay; // their teams join the army only when it attacks. Until then the scripts do not build the same team again

	// For the one that plays without scripts
	Int builders, gatherers; // gatherers for each supply center
	Real shareOfBase; // part of the income that becomes buildings
	Int opening; // so many steps are built before the troops get any money
	Step steps[30]; // the first one that is missing is built next
};

const Strategy &strategyOf( const Player &player );

// Against the general of the Air Force, when nobody gets money from the scripts: his first Aurora then comes late. Until then an attack
// with less strength pays, on the strategy center it needs and on what earns his money. With that money it does harm, he is ready too early.
struct Storm
{
	Real need; // part of the strength an attack needs otherwise
	Real minutes; // so long
	Real toTechnology, toIncome; // part of the distance at which these buildings count as the nearest target
	Real heroTechnology, heroIncome; // what it is worth to a hero to destroy them
	Int powerTechnology, powerIncome; // what they count for the special powers
};

const Storm *stormAgainst( const Player &player ); // nullptr: none. "player" is the one that attacks

// What a unit destroys for its price, 1 is average
Real experienceWith( const ThingTemplate &kind );

} // namespace AI
} // namespace Definitive
