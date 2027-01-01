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
// Maverick plays with the scripts of the hard computer of the mod and leads its troops itself: MaverickArmy, MaverickProduction, MaverickHeroes, MaverickCare, MaverickCapture.

#include "PreRTS.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Recorder.h"
#include "Common/SpreadFrame.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#if RTS_ZEROHOUR
#include "Common/PlayerTemplate.h"
#include "GameClient/CampaignManager.h"
#endif
#include "GameClient/InGameUI.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/AISkirmishPlayer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"
#include "Definitive/AI/AIStrategyFactory.h"
#include "Definitive/AI/Maverick/MaverickAIStrategy.h"

namespace Definitive
{
namespace AI
{

//-------------------------------------------------------------------------------------------------
// GeneralsX @bugfix fbraz3 19/12/2026 Cutscene pause, General's Challenge 2-minute offensive grace timer, and scripted defense/sleep guards
static const UnsignedInt kChallengeOffenseGraceFrames = 120 * LOGICFRAMES_PER_SECOND;
// GeneralsX @bugfix fbraz3 19/12/2026 Grant 4 minutes post-cutscene grace specifically against the Boss General
static const UnsignedInt kBossChallengeOffenseGraceFrames = 240 * LOGICFRAMES_PER_SECOND;

static Bool isBossGeneralPlayer( const Player *player )
{
#if RTS_ZEROHOUR
	if( player == nullptr )
		return FALSE;
	if( player->getSide().compareNoCase( "Boss" ) == 0 )
		return TRUE;
	const PlayerTemplate *pt = player->getPlayerTemplate();
	return (pt != nullptr && pt->getName().compareNoCase( "FactionBossGeneral" ) == 0) ? TRUE : FALSE;
#else
	(void)player;
	return FALSE;
#endif
}

static Bool isGeneralsChallengeMatch()
{
#if RTS_ZEROHOUR
	return TheGameLogic != nullptr &&
		TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER &&
		TheCampaignManager != nullptr &&
		TheCampaignManager->getCurrentCampaign() != nullptr &&
		TheCampaignManager->getCurrentCampaign()->m_isChallengeCampaign;
#else
	return FALSE;
#endif
}

static Bool isCutsceneActive()
{
	if( TheScriptEngine != nullptr && TheScriptEngine->isLetterBoxActive() )
		return TRUE;
	// Only inspect client input lock in singleplayer General's Challenge so multiplayer/skirmish remain deterministic
	if( isGeneralsChallengeMatch() && TheInGameUI != nullptr && !TheInGameUI->getInputEnabled() )
		return TRUE;
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
// GeneralsX @feature fbraz3 25/11/2026 Cooperative target selection cost helper for Maverick Army AI (from CnCGeneralsZH-Reforged)
static Real aiEnemyCost( Real distSqr, Bool crippled, Bool alreadyTargetedByAnotherAI,
						 Bool isAttackingMe, Bool joinAllysTarget )
{
	Real cost = distSqr;

	if( crippled )
		cost *= 0.4f;

	if( alreadyTargetedByAnotherAI )
		cost += joinAllysTarget ? -(250.0f * 250.0f) : (500.0f * 500.0f);
	if( isAttackingMe )
		cost -= 25.0f * 25.0f;

	return (cost < 0.0f) ? 0.0f : cost;
}

Bool MaverickAIStrategy::isOffenseSuppressed() const
{
	if( isCutsceneActive() )
		return TRUE;
	if( isGeneralsChallengeMatch() )
	{
		const UnsignedInt now = TheGameLogic ? TheGameLogic->getFrame() : 0;
		// Treat both uninitialized (0) and pending V2-V4 migration sentinel (1) as suppressed until onUpdate() resolves graceFrames
		if( m_challengeOffenseReadyFrame == 0 || m_challengeOffenseReadyFrame == 1 || now < m_challengeOffenseReadyFrame )
			return TRUE;
	}
	return FALSE;
}

void MaverickAIStrategy::onUpdate( AIPlayer &aiPlayer )
{
	// GeneralsX @bugfix fbraz3 19/12/2026 Pause Maverick during cutscenes and grant post-cutscene grace in General's Challenge (2m standard, 4m Boss)
	const Bool cutsceneActive = isCutsceneActive();
	if( isGeneralsChallengeMatch() && TheGameLogic != nullptr )
	{
		const UnsignedInt now = TheGameLogic->getFrame();
		const UnsignedInt graceFrames = isBossGeneralPlayer( aiPlayer.m_player )
			? kBossChallengeOffenseGraceFrames
			: kChallengeOffenseGraceFrames;
		if( m_challengeOffenseReadyFrame == 0 )
		{
			m_challengeOffenseReadyFrame = now + graceFrames;
		}
		else if( m_challengeOffenseReadyFrame == 1 )
		{
			// Legacy V2-V4 save migration: apply opponent-aware grace from map start while preserving completed grace periods
			m_challengeOffenseReadyFrame = graceFrames;
		}
		else if( cutsceneActive && now < m_challengeOffenseReadyFrame )
		{
			m_challengeOffenseReadyFrame = now + graceFrames;
		}
	}
	if( cutsceneActive )
		return;

	m_production.update( *aiPlayer.m_player );
	if( !aiPlayer.m_player->isPlayableSide() || !aiPlayer.m_baseCenterSet )
		return;
	m_care.update( *aiPlayer.m_player, aiPlayer.m_baseCenter );
	if( isOffenseSuppressed() )
		return;
	m_heroes.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, m_care );
	m_capture.update( aiPlayer, *aiPlayer.m_player, aiPlayer.m_baseCenter );
	{
		SpreadFrame::Step step( "army" );
		std::vector<const Team *> assembling;
		for( DLINK_ITERATOR<TeamInQueue> it = aiPlayer.iterate_TeamBuildQueue(); !it.done(); it.advance() )
			assembling.push_back( it.cur()->m_team );
		for( DLINK_ITERATOR<TeamInQueue> it = aiPlayer.iterate_TeamReadyQueue(); !it.done(); it.advance() )
			assembling.push_back( it.cur()->m_team );
		m_army.update( { aiPlayer.m_player, aiPlayer.m_baseCenter, aiPlayer.m_baseRadius, assembling.data(), (Int)assembling.size(), m_capture.getSoldier(), &m_care } );
	}
}

void MaverickAIStrategy::onSkirmishUpdate( AISkirmishPlayer &skirmish )
{
	doSurrender( skirmish );
}

void MaverickAIStrategy::adjustTeamTimer( Int &teamTimer ) const
{
	// GeneralsX @bugfix fbraz3 19/12/2026 Hold scripted Challenge team timer above zero while offense is suppressed so tryToRecruit cannot launch early attack teams
	if( isOffenseSuppressed() && teamTimer < 2 )
		teamTimer = 2;
}

Bool MaverickAIStrategy::computeVisibleEnemyBounds( const AIPlayer &aiPlayer, Int playerNdx, Region2D &outBounds ) const
{
	outBounds.zero();
	Bool hasVisibleBounds = FALSE;
	Player *enemy = ThePlayerList ? ThePlayerList->getNthPlayer( playerNdx ) : nullptr;
	if( enemy != nullptr )
	{
		const Int observerNdx = aiPlayer.m_player->getPlayerIndex();
		for( Player::PlayerTeamList::const_iterator teamIt = enemy->getPlayerTeams()->begin(); teamIt != enemy->getPlayerTeams()->end(); ++teamIt )
		{
			for( DLINK_ITERATOR<Team> instanceIt = (*teamIt)->iterate_TeamInstanceList(); !instanceIt.done(); instanceIt.advance() )
			{
				Team *team = instanceIt.cur();
				if( !team ) continue;
				for( DLINK_ITERATOR<Object> memberIt = team->iterate_TeamMemberList(); !memberIt.done(); memberIt.advance() )
				{
					Object *pObj = memberIt.cur();
					if( !pObj || pObj->isEffectivelyDead() )
						continue;
					const ObjectShroudStatus shroud = pObj->getShroudedStatus( observerNdx );
					if( pObj->isKindOf( KINDOF_STRUCTURE ) ? (shroud == OBJECTSHROUD_SHROUDED) : (shroud > OBJECTSHROUD_PARTIAL_CLEAR) )
						continue;
					if( pObj->testStatus( OBJECT_STATUS_STEALTHED ) && !pObj->testStatus( OBJECT_STATUS_DETECTED ) )
						continue;
					const Coord3D *p = pObj->getPosition();
					if( !hasVisibleBounds )
					{
						outBounds.lo.x = outBounds.hi.x = p->x;
						outBounds.lo.y = outBounds.hi.y = p->y;
						hasVisibleBounds = TRUE;
					}
					else
					{
						outBounds.uniteWith( p->asCoord2D() );
					}
				}
			}
		}
	}
	return hasVisibleBounds;
}

Bool MaverickAIStrategy::refineSuperweaponMilitaryTarget( const AIPlayer &aiPlayer, Int playerNdx, Real weaponRadius, Bool targetMilitaryUnits, Int &ioCash, Coord3D &ioBestPos ) const
{
	if( !targetMilitaryUnits )
		return FALSE;

	Bool improved = FALSE;
	Player *enemy = ThePlayerList ? ThePlayerList->getNthPlayer( playerNdx ) : nullptr;
	if( enemy != nullptr )
	{
		const Int observerNdx = aiPlayer.m_player->getPlayerIndex();
		std::vector<Int64> testedCells;
		for( Player::PlayerTeamList::const_iterator teamIt = enemy->getPlayerTeams()->begin(); teamIt != enemy->getPlayerTeams()->end(); ++teamIt )
		{
			for( DLINK_ITERATOR<Team> instanceIt = (*teamIt)->iterate_TeamInstanceList(); !instanceIt.done(); instanceIt.advance() )
			{
				Team *team = instanceIt.cur();
				if( !team ) continue;
				for( DLINK_ITERATOR<Object> memberIt = team->iterate_TeamMemberList(); !memberIt.done(); memberIt.advance() )
				{
					Object *pObj = memberIt.cur();
					if( !pObj || pObj->isKindOf( KINDOF_STRUCTURE ) || pObj->isEffectivelyDead() )
						continue;
					if( pObj->isKindOf( KINDOF_AIRCRAFT ) && pObj->isSignificantlyAboveTerrain() )
						continue;
					if( pObj->getShroudedStatus( observerNdx ) > OBJECTSHROUD_PARTIAL_CLEAR )
						continue;
					if( pObj->testStatus( OBJECT_STATUS_STEALTHED ) && !pObj->testStatus( OBJECT_STATUS_DETECTED ) )
						continue;
					Coord3D pos = *pObj->getPosition();
					if( weaponRadius <= 0.0f || !std::isfinite( weaponRadius ) || !std::isfinite( pos.x ) || !std::isfinite( pos.y ) )
						continue;
					const Real qx = WWMath::Div_Safe( pos.x, weaponRadius, 0.0f );
					const Real qy = WWMath::Div_Safe( pos.y, weaponRadius, 0.0f );
					if( !std::isfinite( qx ) || !std::isfinite( qy ) )
						continue;
					const Int gx = REAL_TO_INT_FLOOR( qx );
					const Int gy = REAL_TO_INT_FLOOR( qy );
					const Int64 cellKey = ((Int64)gx << 32) | (UnsignedInt)gy;
					if( std::find( testedCells.begin(), testedCells.end(), cellKey ) != testedCells.end() )
						continue;
					testedCells.push_back( cellKey );
#if RTS_ZEROHOUR
					Int curCash = AIPlayer::getPlayerSuperweaponValue( &pos, playerNdx, 2 * weaponRadius, targetMilitaryUnits, TRUE, observerNdx );
#else
					Int curCash = AIPlayer::getPlayerSuperweaponValue( &pos, playerNdx, 2 * weaponRadius, TRUE, observerNdx );
#endif
					if( curCash > ioCash && curCash > 0 )
					{
						ioCash = curCash;
						ioBestPos = pos;
						improved = TRUE;
					}
					if( testedCells.size() >= 24 )
						break;
				}
				if( testedCells.size() >= 24 )
					break;
			}
			if( testedCells.size() >= 24 )
				break;
		}
	}
	return improved;
}

Real MaverickAIStrategy::scoreEnemyForAcquire( const AISkirmishPlayer &skirmish, Player *enemy, Real distSqr, Bool inBadShape ) const
{
	Bool alreadyTargeted = FALSE;
	Player *mePlayer = skirmish.m_player;
	const Bool attackingMe = enemy->isSkirmishAIPlayer() && (enemy->getCurrentEnemy() == mePlayer);
	for( Int k = 0; k < ThePlayerList->getPlayerCount(); ++k )
	{
		Player *somePlayer = ThePlayerList->getNthPlayer( k );
		if( somePlayer == enemy )
			continue;
		if( somePlayer->isSkirmishAIPlayer() && (somePlayer->getCurrentEnemy() == enemy) )
		{
			if( mePlayer->getRelationship( somePlayer->getDefaultTeam() ) == ALLIES )
				alreadyTargeted = TRUE;
		}
	}
	// GeneralsX @feature fbraz3 25/11/2026 Maverick Army converges on allied targets and finishes crippled foes
	return aiEnemyCost( distSqr, inBadShape, alreadyTargeted, attackingMe, TRUE );
}

void MaverickAIStrategy::xferPlayerState( Xfer *xfer, XferVersion version )
{
	if( version < 6 )
	{
		m_challengeOffenseReadyFrame = xferOldPlayerState( xfer, version ); // the troops are found again by themselves
		return;
	}
	xfer->xferUnsignedInt( &m_challengeOffenseReadyFrame );
	m_army.xfer( xfer );
	m_production.xfer( xfer );
	m_heroes.xfer( xfer );
	m_care.xfer( xfer );
	m_capture.xfer( xfer );
}

void MaverickAIStrategy::xferSkirmishState( Xfer *xfer, XferVersion version )
{
	if( version >= 2 )
	{
		xfer->xferUnsignedInt( &m_hopelessSinceFrame );
		xfer->xferUnsignedInt( &m_surrenderFrame );
	}
}

struct MaverickSurrenderTally
{
	Int64 value;
	Int builders;
};

static void tallyMaverickSurrender( Object *obj, void *userData )
{
	if (!obj || obj->isEffectivelyDead())
		return;
	MaverickSurrenderTally *tally = (MaverickSurrenderTally *)userData;
	tally->value += obj->getTemplate()->friend_getBuildCost();
	if (obj->isKindOf(KINDOF_DOZER))
		++tally->builders;
}

static Int64 bankForMaverickSurrender( Player *player )
{
	const Money *money = player->getMoney();
	return money->countMoney();
}

static Bool isMaverickHopeless( Player *player )
{
	MaverickSurrenderTally mine = { 0, 0 };
	player->iterateObjects(tallyMaverickSurrender, &mine);
	mine.value += bankForMaverickSurrender(player);

	Int64 strongestEnemy = 0;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *other = ThePlayerList->getNthPlayer(i);
		if (other == player || !other->isPlayableSide() || other->isPlayerObserver())
			continue;
		if (player->getRelationship(other->getDefaultTeam()) != ENEMIES)
			continue;
		if (TheVictoryConditions->hasSinglePlayerBeenDefeated(other))
			continue;
		MaverickSurrenderTally theirs = { 0, 0 };
		other->iterateObjects(tallyMaverickSurrender, &theirs);
		theirs.value += bankForMaverickSurrender(other);
		if (theirs.value > strongestEnemy)
			strongestEnemy = theirs.value;
	}

	const Bool cannotRebuild = !player->hasAnyBuildFacility() && mine.builders == 0 && mine.value < strongestEnemy;
	const Bool outweighed = mine.value * 100 < strongestEnemy * 8;
	return cannotRebuild || outweighed;
}

//----------------------------------------------------------------------------------------------------------
/**
 * GeneralsX @feature fbraz3 25/11/2026 Maverick Army types GG and surrenders when hopeless in multiplayer,
 * handing remaining funds to a living ally (adapted from CnCGeneralsZH-Reforged).
 */
void MaverickAIStrategy::doSurrender( AISkirmishPlayer &skirmish )
{
	if (skirmish.m_player->isPlayerDead())
		return;

	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_surrenderFrame != 0)
	{
		if (now >= m_surrenderFrame)
		{
			if (!isMaverickHopeless(skirmish.m_player))
			{
				m_hopelessSinceFrame = 0;
				m_surrenderFrame = 0;
				return;
			}
			// Transfer remaining funds to a living ally before surrendering
			const UnsignedInt cash = skirmish.m_player->getMoney()->countMoney();
			if (cash > 0)
			{
				for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
				{
					Player *other = ThePlayerList->getNthPlayer(i);
					if (other != skirmish.m_player && other->isPlayableSide() && !other->isPlayerDead() &&
						skirmish.m_player->getRelationship(other->getDefaultTeam()) == ALLIES)
					{
						skirmish.m_player->getMoney()->withdraw(cash);
						other->getMoney()->deposit(cash);
						break;
					}
				}
			}
			skirmish.m_player->killPlayer();
		}
		return;
	}

	const UnsignedInt CHECK_FRAMES = 5 * LOGICFRAMES_PER_SECOND;
	if ((now + 7 * (UnsignedInt)skirmish.m_player->getPlayerIndex()) % CHECK_FRAMES != 0)
		return;
	if (!TheRecorder->isMultiplayer() || !skirmish.m_player->isPlayableSide())
		return;

	const UnsignedInt EARLIEST_FRAMES = 10 * 60 * LOGICFRAMES_PER_SECOND;
	if (now < EARLIEST_FRAMES)
		return;

	if (!isMaverickHopeless(skirmish.m_player))
	{
		m_hopelessSinceFrame = 0;
		return;
	}
	if (m_hopelessSinceFrame == 0)
	{
		m_hopelessSinceFrame = now;
		return;
	}
	if (now - m_hopelessSinceFrame < 60 * LOGICFRAMES_PER_SECOND)
		return;

	UnicodeString ggMsg;
	ggMsg.format(L"%s: GG", skirmish.m_player->getPlayerDisplayName().str());
	TheInGameUI->message(ggMsg);
	m_surrenderFrame = now + 2 * LOGICFRAMES_PER_SECOND;
}

static IAIStrategy *createMaverickStrategy()
{
	return new MaverickAIStrategy();
}

const AIStrategyDescriptor &getMaverickDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = {
		AIStrategyType::Maverick,
		"maverick",
		L"Maverick Army",
		L"Maverick",
		SLOT_MAVERICK_AI,
		'X',
		TRUE,
		TRUE,
		TRUE,
		TRUE,
		TRUE,
		&createMaverickStrategy
	};
	return kDescriptor;
}

} // namespace AI
} // namespace Definitive
