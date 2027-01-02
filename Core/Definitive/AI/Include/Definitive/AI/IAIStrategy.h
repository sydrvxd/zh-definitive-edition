/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

// GeneralsX @refactor fbraz3 17/12/2026 Pluggable AI Strategy interface for Definitive extensions

#pragma once

#ifndef _DEFINITIVE_AI_IAISTRATEGY_H_
#define _DEFINITIVE_AI_IAISTRATEGY_H_

#include "Lib/BaseType.h"
#include "Precompiled/CppMacros.h"

class AIPlayer;
class AISkirmishPlayer;
class Player;
class SpecialPowerTemplate;
class Xfer;
struct Coord3D;
struct Region2D;
typedef UnsignedByte XferVersion;

namespace Definitive
{
namespace AI
{

enum class AIStrategyType : Int
{
	Retail = 0,
	Maverick = 1, // with the money the scripts of the hard computer give it
	MaverickFair = 2, // only with the money it earns
	GuestEasy = 3, // with scripts that do not belong to this game
	GuestMedium = 4,
	GuestHard = 5,
	Helped = 6 // the medium and the hard level, see HelpedAIStrategy
};

constexpr Bool isGuest( AIStrategyType type )
{
	return type == AIStrategyType::GuestEasy || type == AIStrategyType::GuestMedium || type == AIStrategyType::GuestHard;
}

/**
 * Interface for modular AI behavior strategies layered onto AIPlayer/AISkirmishPlayer.
 * Returning nullptr for Retail keeps upstream GameLogic AI paths untouched for replay parity.
 */
class IAIStrategy
{
public:
	virtual ~IAIStrategy() {}

	virtual AIStrategyType getType() const = 0;
	virtual const char *getName() const = 0;
	virtual Bool livesOnItsIncome() const = 0; // the scripts give it no money

	// Asked at the start of a skirmish. TRUE: it builds the base and the troops itself, the player gets no scripts, no teams and no build list of the skirmish side
	virtual Bool planItself() = 0;
	virtual Bool plansItself() const = 0;
	virtual void onNewMap( AISkirmishPlayer &skirmish ) = 0; // only when it plans itself

	virtual void onUpdate( AIPlayer &ai ) = 0;
	virtual void onSkirmishUpdate( AISkirmishPlayer &skirmish ) = 0;

	virtual void adjustTeamTimer( Int &teamTimer ) const = 0;
	// GeneralsX @bugfix fbraz3 19/12/2026 Allow AIPlayer to defer team building/recruitment while strategy offense is suppressed
	virtual Bool isOffenseSuppressed() const = 0;
	virtual Bool usesFogFilteredSuperweapons() const = 0;

	virtual Bool computeVisibleEnemyBounds( const AIPlayer &ai, Int playerNdx, Region2D &outBounds ) const = 0;
	virtual Bool refineSuperweaponMilitaryTarget( const AIPlayer &ai, const SpecialPowerTemplate &power, Int playerNdx, Real weaponRadius, Bool targetMilitaryUnits, Int &ioCash, Coord3D &ioBestPos ) const = 0;
	virtual Bool scoresEnemies() const = 0; // FALSE: the enemy is chosen like in the original, the next one is not asked
	virtual Real scoreEnemyForAcquire( const AISkirmishPlayer &skirmish, Player *enemy, Real distSqr, Bool inBadShape ) const = 0;

	virtual Bool spares( const Object & ) const { return FALSE; } // a building of an enemy the troops do not destroy, because soldiers are going to take it

	virtual void xferPlayerState( Xfer *xfer, XferVersion version ) = 0;
	virtual void xferSkirmishState( Xfer *xfer, XferVersion version ) = 0;
};

} // namespace AI
} // namespace Definitive

#endif // _DEFINITIVE_AI_IAISTRATEGY_H_
