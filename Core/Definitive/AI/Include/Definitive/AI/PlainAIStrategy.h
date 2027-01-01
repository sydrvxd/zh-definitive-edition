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

// A computer player that the scripts of the skirmish play, without any change. Others change what they need.

#pragma once

#include "Definitive/AI/AIStrategyFactory.h"
#include "Definitive/AI/IAIStrategy.h"

namespace Definitive
{
namespace AI
{

class PlainAIStrategy : public IAIStrategy
{
public:
	explicit PlainAIStrategy( AIStrategyType type ) : m_type( type ) {}

	virtual AIStrategyType getType() const override { return m_type; }
	virtual const char *getName() const override { return "Scripts"; }
	virtual Bool livesOnItsIncome() const override { return FALSE; }
	virtual Bool planItself() override { return FALSE; }
	virtual Bool plansItself() const override { return FALSE; }
	virtual void onNewMap( AISkirmishPlayer & ) override {}
	virtual void onUpdate( AIPlayer & ) override {}
	virtual void onSkirmishUpdate( AISkirmishPlayer & ) override {}
	virtual void adjustTeamTimer( Int & ) const override {}
	virtual Bool isOffenseSuppressed() const override { return FALSE; }
	virtual Bool usesFogFilteredSuperweapons() const override { return FALSE; }
	virtual Bool computeVisibleEnemyBounds( const AIPlayer &, Int, Region2D & ) const override { return FALSE; }
	virtual Bool refineSuperweaponMilitaryTarget( const AIPlayer &, const SpecialPowerTemplate &, Int, Real, Bool, Int &, Coord3D & ) const override { return FALSE; }
	virtual Bool scoresEnemies() const override { return FALSE; }
	virtual Real scoreEnemyForAcquire( const AISkirmishPlayer &, Player *, Real distSqr, Bool ) const override { return distSqr; }
	virtual void xferPlayerState( Xfer *xfer, XferVersion version ) override { xferDefaultPlayerState( xfer, version ); }
	virtual void xferSkirmishState( Xfer *xfer, XferVersion version ) override { xferDefaultSkirmishState( xfer, version ); }

private:
	const AIStrategyType m_type;
};

} // namespace AI
} // namespace Definitive
