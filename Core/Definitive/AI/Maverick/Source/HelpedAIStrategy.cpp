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

#include "PreRTS.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/SpreadFrame.h"
#include "Common/Team.h"
#include "Common/Xfer.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "Definitive/AI/Maverick/HelpedAIStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

// Money that is not earned, in a minute: until minute 4 and later. The scripts give some as well, those of the hard level far more than those of the medium one.
struct Level { Int early, later, builders, income, mostIncome; };
constexpr Level MEDIUM = { 3300, 1200, 5, 4000, 8 }, HARD = { 3700, 500, 6, 5000, 10 };
constexpr UnsignedInt EARLY_MINUTES = 4; // and no income buildings of the program before that
constexpr Int WORKERS = 6; // of the GLA fetch supplies and do not build
constexpr Int FOR_BUILDERS = 1500; // more builders only with more money than this
constexpr Int KEEP = 1500; // this money stays for what the scripts have planned

} // namespace

void adjustSettings( TAiData &settings )
{
	settings.m_guardInnerModifierAI = 1.8f;
	settings.m_guardOuterModifierAI = 2.4f;
	settings.m_guardEnemyScanRate = LOGICFRAMES_PER_SECOND / 4;
	settings.m_guardEnemyReturnScanRate = LOGICFRAMES_PER_SECOND / 4;
	settings.m_attackIgnoreInsignificantBuildings = FALSE;
	settings.m_attackPriorityDistanceModifier = 60.0f;
}

// The scripts order a new one only when none is left
void HelpedAIStrategy::orderBuilders( AIPlayer &ai, Int wanted )
{
	const Player &player = *ai.m_player;
	if( !isTurn( m_nextBuilder, LOGICFRAMES_PER_SECOND / 2, player, Part::Base ) || player.getMoney()->countMoney() <= FOR_BUILDERS )
		return;
	if( player.getBaseSide().compareNoCase( "GLA" ) == 0 )
		wanted += WORKERS;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj && wanted > 0; obj = obj->getNextObject() )
		if( obj->getControllingPlayer() == &player && obj->isKindOf( KINDOF_DOZER ) && !obj->isEffectivelyDead() )
			--wanted;
	if( wanted > 0 )
		ai.queueDozer();
}

void HelpedAIStrategy::onUpdate( AIPlayer &ai )
{
	Player &player = *ai.m_player;
	const Level &level = ai.getAIDifficulty() == DIFFICULTY_HARD ? HARD : MEDIUM;
	const UnsignedInt now = TheGameLogic->getFrame(), early = EARLY_MINUTES * 60 * LOGICFRAMES_PER_SECOND;
	if( now % LOGICFRAMES_PER_SECOND == 0 )
		player.getMoney()->deposit( (now < early ? level.early : level.later) / 60, FALSE, FALSE );
	{
		SpreadFrame::Step step( "base" );
		orderBuilders( ai, level.builders );
		m_base.help( player, early, level.income, level.mostIncome );
		m_research.update( player, player.getMoney()->countMoney() - m_base.getReserve() );
	}
	m_production.update( player, m_base.getReserve() + m_research.getReserve() + m_heroes.getReserve(), KEEP, FALSE );
	if( !player.isPlayableSide() || !ai.m_baseCenterSet )
		return;
	m_care.update( player, ai.m_baseCenter );
	m_heroes.update( player, ai.m_baseCenter, m_care, FALSE );
	std::vector<ObjectID> busy;
	m_capture.update( player, ai.m_baseCenter, FALSE, 0, busy );
	m_capture.addBusy( busy );
	SpreadFrame::Step step( "army" );
	const std::vector<const Team *> assembling = ai.getAssemblingTeams();
	m_army.update( { &player, ai.m_baseCenter, ai.m_baseRadius, assembling.data(), (Int)assembling.size(), &busy, &m_capture, &m_care } );
}

void HelpedAIStrategy::xferPlayerState( Xfer *xfer, XferVersion version )
{
	m_army.xfer( xfer );
	m_production.xfer( xfer );
	m_heroes.xfer( xfer );
	m_heroes.xferReserve( xfer );
	m_care.xfer( xfer );
	m_capture.xfer( xfer, version >= 10 );
	m_base.xfer( xfer );
	m_research.xfer( xfer );
	xfer->xferUnsignedInt( &m_nextBuilder );
}

// In no menu: it belongs to the levels the game always had
const AIStrategyDescriptor &getHelpedDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = { AIStrategyType::Helped, "helped", nullptr, nullptr, kNoAISlotState, '\0', FALSE, FALSE, FALSE, FALSE, FALSE,
		[]() -> IAIStrategy * { return new HelpedAIStrategy; } };
	return kDescriptor;
}

} // namespace AI
} // namespace Definitive
