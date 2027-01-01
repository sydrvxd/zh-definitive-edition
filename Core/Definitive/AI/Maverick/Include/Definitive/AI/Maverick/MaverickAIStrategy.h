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

// GeneralsX @refactor fbraz3 17/12/2026 Modular Maverick AI Strategy extracted from AIPlayer/AISkirmishPlayer

#pragma once

#ifndef _DEFINITIVE_AI_MAVERICK_STRATEGY_H_
#define _DEFINITIVE_AI_MAVERICK_STRATEGY_H_

#include "Common/GameCommon.h"
#include "Common/GameType.h"
#include "Definitive/AI/AIStrategyRegistry.h"
#include "Definitive/AI/IAIStrategy.h"
#include "Definitive/AI/Maverick/MaverickArmy.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickHeroes.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"

namespace Definitive
{
namespace AI
{

class MaverickAIStrategy : public IAIStrategy
{
public:
	virtual AIStrategyType getType() const override { return AIStrategyType::Maverick; }
	virtual const char *getName() const override { return "Maverick"; }

	virtual void onUpdate( AIPlayer &ai ) override;
	virtual void onSkirmishUpdate( AISkirmishPlayer &skirmish ) override;

	virtual void adjustTeamTimer( Int &teamTimer ) const override;
	// GeneralsX @bugfix fbraz3 19/12/2026 Suppress Maverick offensive actions during cutscenes and General's Challenge grace period
	virtual Bool isOffenseSuppressed() const override;
	virtual Bool usesFogFilteredSuperweapons() const override { return TRUE; }

	virtual Bool computeVisibleEnemyBounds( const AIPlayer &ai, Int playerNdx, Region2D &outBounds ) const override;
	virtual Bool refineSuperweaponMilitaryTarget( const AIPlayer &ai, Int playerNdx, Real weaponRadius, Bool targetMilitaryUnits, Int &ioCash, Coord3D &ioBestPos ) const override;
	virtual Real scoreEnemyForAcquire( const AISkirmishPlayer &skirmish, Player *enemy, Real distSqr, Bool inBadShape ) const override;

	virtual void xferPlayerState( Xfer *xfer, XferVersion version ) override;
	virtual void xferSkirmishState( Xfer *xfer, XferVersion version ) override;

private:
	void doSurrender( AISkirmishPlayer &skirmish );

	MaverickArmy m_army;
	MaverickProduction m_production;
	MaverickHeroes m_heroes;
	MaverickCare m_care;
	MaverickCapture m_capture;
	// GeneralsX @bugfix fbraz3 19/12/2026 Frame when Maverick may begin offensive actions in General's Challenge
	UnsignedInt m_challengeOffenseReadyFrame = 0;
	UnsignedInt m_hopelessSinceFrame = 0;
	UnsignedInt m_surrenderFrame = 0;
};

const AIStrategyDescriptor &getMaverickDescriptor();

} // namespace AI
} // namespace Definitive

#endif // _DEFINITIVE_AI_MAVERICK_STRATEGY_H_
