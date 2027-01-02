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
class Team;
class Xfer;

namespace Definitive
{
namespace AI
{

class MaverickCapture;
class MaverickCare;

// Takes over the ground troops as soon as a script has sent them off, and gathers them in front of the base. They defend it together,
// and they attack together when they are strong enough or when an attack of the enemy has just been beaten back.
class MaverickArmy
{
public:
	struct Situation
	{
		Player *player;
		Coord3D home;
		Real homeRadius;
		const Team *const *assembling; // teams that are still being built
		Int numAssembling;
		const std::vector<ObjectID> *busy; // have orders of their own
		const MaverickCapture *capture; // and what it leaves for the soldiers that take buildings
		const MaverickCare *care; // so have those that are being healed
	};

	void update( const Situation &s );
	void xfer( Xfer *xfer );

private:
	enum State { GATHER, ADVANCE, ASSAULT };
	struct Soldier { ObjectID id; Bool wave; }; // belongs to the attack, otherwise to the reserve at home

	void setState( State state, UnsignedInt now ) { m_state = state; m_since = now; }

	std::vector<Soldier> m_soldiers;
	Int m_state = GATHER;
	UnsignedInt m_since = 0, m_next = 0;
	Coord3D m_target = { 0.0f, 0.0f, 0.0f };
	Coord3D m_gate = { 0.0f, 0.0f, 0.0f }; // the side from which the target is attacked
	Bool m_haveGate = FALSE;
	Real m_repelled = 0.0f; // strength of the last attack on our base while it was at its height, fades
	Real m_caution = 1.0f; // grows with every attack that was beaten back
};

} // namespace AI
} // namespace Definitive
