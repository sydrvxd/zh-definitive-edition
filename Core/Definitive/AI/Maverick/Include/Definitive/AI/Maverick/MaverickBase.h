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

// The base of a Maverick that plays without the scripts of the game: what is built where, who builds it and who fetches the supplies.
// Nothing here knows a building by its name. What a building is good for comes from its kinds, what can be built from the buttons of the builders.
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

enum class Role : Int { Command, Power, Supply, Barracks, Vehicles, Airfield, Technology, Income, Defense, Superweapon, Hacker, Count, None = Count };

Role roleOf( const ThingTemplate &kind );

class MaverickBase
{
public:
	void begin( Player &player );
	void setBlindPlace( const Coord3D *pos ) { m_blind = pos != nullptr; if( pos ) m_blindPlace = *pos; } // the next defence goes there
	void update( Player &player, ObjectID away ); // away: a gatherer that does something else
	void help( Player &player, UnsignedInt from, Int money, Int most ); // scripts build the base, only what earns something is added: when there is so much money, one building more each minute
	void addIncome( Int money ) { m_savings += money * m_share; }

	const Coord3D &getHome() const { return m_home; }
	Real getRadius() const { return m_radius; }
	Int getReserve() const { return m_reserve; } // what the troops must not spend
	Bool isOpen() const { return m_open; } // the first buildings stand
	void xfer( Xfer *xfer );

private:
	enum { ROLES = (Int)Role::Count };
	struct Center { Object *building; const Object *source; Int gatherers; };

	void look( Player &player, ObjectID away );
	void orderGatherers( Player &player );
	void orderBuilders( Player &player );
	void continueSites();
	void orderHackers();
	Bool isSafe( const Coord3D &pos ) const;
	Object *findBuilder( const Coord3D &pos ) const;
	const ThingTemplate *kindFor( Role role, const Player &player ) const;
	Role choose( Player &player, Bool &urgent );
	Role chooseIncome( Player &player, UnsignedInt from, Int money, Int most );
	Bool needsPower( Player &player );
	Bool takesPower( Role role, const Player &player ) const;
	Bool canHave( Role role, const Player &player ) const;
	void want( Role role );
	Bool build( Role role, Player &player );
	Bool findPlace( const ThingTemplate &kind, Role role, Player &player, Object &builder, Coord3D &place );
	const Object *findSource( Player &player ) const;
	void sellFor( Int missing, const Player &player );

	// Saved
	Coord3D m_home = { 0.0f, 0.0f, 0.0f };
	Coord3D m_blindPlace = { 0.0f, 0.0f, 0.0f }; // given anew before every turn, as m_blind
	Bool m_blind = FALSE;
	Real m_radius = 0.0f, m_savings = 0.0f, m_share = 0.0f;
	Int m_reserve = 0, m_earned = 0;
	Int m_wanted = (Int)Role::None, m_tried = 0; // where the search for a place goes on
	UnsignedInt m_blocked[ROLES] = {}; // no place for these until then
	UnsignedInt m_next = 0;
	Bool m_open = FALSE;

	// Only valid during an update
	std::vector<Object *> m_buildings, m_builders, m_gatherers, m_hackers;
	std::vector<const Object *> m_sources;
	std::vector<Center> m_centers;
	std::vector<Coord3D> m_threats;
	std::vector<Coord3D> m_taken; // supply centers of the allies
	std::vector<Object *> m_derricks; // captured, they earn money
	Int m_count[ROLES] = {}, m_ready[ROLES] = {};
	Int m_rescue = 0; // what the next gatherer costs when there are none
	Bool m_selling = FALSE;
};

} // namespace AI
} // namespace Definitive
