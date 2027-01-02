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
// Maverick plays skirmishes without the scripts of the game: it builds its base (MaverickBase), chooses its units (MaverickProduction), its upgrades and the powers of the
// general (MaverickResearch), uses them (MaverickPowers) and leads the troops (MaverickArmy, MaverickFocus, MaverickHeroes, MaverickCare, MaverickCapture).
// In the General's Challenge the scripts of the map build, it only leads the troops and orders more of them.

#include "PreRTS.h"
#include <algorithm>
#include <vector>
#include "Common/BuildAssistant.h"
#include "Common/GlobalData.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Recorder.h"
#include "Common/SpreadFrame.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#if RTS_ZEROHOUR
#include "Common/PlayerTemplate.h"
#include "GameClient/CampaignManager.h"
#endif
#include "GameClient/InGameUI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/AISkirmishPlayer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SupplyWarehouseDockUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"
#include "Definitive/AI/AIStrategyFactory.h"
#include "Common/SpecialPower.h"
#include "Definitive/AI/Maverick/MaverickAIStrategy.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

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

// What a strike against these is worth beyond the price of everything around. One strike seldom brings a super weapon down, several do. Without electricity
// most of them cannot be used.
constexpr Int STRIKE_LAUNCHER = 5000, STRIKE_POWER = 2500;

// The special powers that bring a building down
static Bool destroysBuildings( const SpecialPowerTemplate &power )
{
	switch( power.getSpecialPowerType() )
	{
		case SPECIAL_DAISY_CUTTER:
		case SPECIAL_CARPET_BOMB:
		case SPECIAL_CHINA_CARPET_BOMB:
		case EARLY_SPECIAL_CHINA_CARPET_BOMB:
		case SPECIAL_ARTILLERY_BARRAGE:
		case SPECIAL_A10_THUNDERBOLT_STRIKE:
		case SPECIAL_SPECTRE_GUNSHIP:
		case SPECIAL_NEUTRON_MISSILE:
		case SPECIAL_SCUD_STORM:
		case SPECIAL_PARTICLE_UPLINK_CANNON:
		case AIRF_SPECIAL_DAISY_CUTTER:
		case AIRF_SPECIAL_CARPET_BOMB:
		case AIRF_SPECIAL_A10_THUNDERBOLT_STRIKE:
		case AIRF_SPECIAL_SPECTRE_GUNSHIP:
		case NUKE_SPECIAL_NEUTRON_MISSILE:
		case SUPW_SPECIAL_NEUTRON_MISSILE:
		case SUPW_SPECIAL_PARTICLE_UPLINK_CANNON:
		case LAZR_SPECIAL_PARTICLE_UPLINK_CANNON:
		case SUPR_SPECIAL_CRUISE_MISSILE:
			return TRUE;
		default:
			return FALSE;
	}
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

// Maverick Hard gets money it has not earned, most of it at the start. The hard computer of the game gets presents from its scripts as well.
void MaverickAIStrategy::givePresents( Player &player )
{
	constexpr Int EARLY = 9000, LATER = 5000; // in a minute
	constexpr UnsignedInt EARLY_MINUTES = 4;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now % LOGICFRAMES_PER_SECOND != 0 )
		return;
	const Int money = (now < EARLY_MINUTES * 60 * LOGICFRAMES_PER_SECOND ? EARLY : LATER) / 60;
	player.getMoney()->deposit( money, FALSE, FALSE );
	m_base.addIncome( money );
	m_research.addIncome( money );
}

void MaverickAIStrategy::onNewMap( AISkirmishPlayer &skirmish )
{
	m_base.begin( *skirmish.m_player );
	skirmish.m_baseCenter = m_base.getHome();
	skirmish.m_baseRadius = m_base.getRadius();
	skirmish.m_baseCenterSet = TRUE;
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

	if( m_own )
	{
		SpreadFrame::Step step( "base" );
		if( !m_fair )
			givePresents( *aiPlayer.m_player );
		m_base.setBlindPlace( m_watch.getBlindPlace() );
		m_base.update( *aiPlayer.m_player, m_raid.getTransport() );
		const Int spendable = aiPlayer.m_player->getMoney()->countMoney() - m_base.getReserve();
		if( m_base.isOpen() )
			m_research.update( *aiPlayer.m_player, spendable );
		m_powers.update( *aiPlayer.m_player );
		m_air.update( *aiPlayer.m_player, aiPlayer.m_baseCenter );
		m_helicopters.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, spendable );
	}
	constexpr Int KEEP = 3000; // this money stays for what the scripts of a challenge have planned
	m_production.update( *aiPlayer.m_player, m_base.getReserve() + m_research.getReserve() + m_heroes.getReserve() + m_capture.getReserve() + m_raid.getReserve() + m_watch.getReserve(), m_own ? 0 : KEEP, m_own );
	if( !aiPlayer.m_player->isPlayableSide() || !aiPlayer.m_baseCenterSet )
		return;
	m_care.update( *aiPlayer.m_player, aiPlayer.m_baseCenter );
	if( isOffenseSuppressed() )
		return;
	m_heroes.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, m_care, m_own );
	const Int forThem = aiPlayer.m_player->getMoney()->countMoney() - m_base.getReserve();
	std::vector<ObjectID> busy;
	if( m_own )
	{
		m_capture.addBusy( busy );
		m_raid.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, forThem, busy );
		busy.clear();
	}
	m_raid.addBusy( busy );
	m_capture.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, m_own, forThem, busy );
	m_capture.addBusy( busy );
	if( m_own )
	{
		m_watch.update( *aiPlayer.m_player, aiPlayer.m_baseCenter, forThem, busy );
		m_watch.addBusy( busy );
	}
	{
		SpreadFrame::Step step( "army" );
		const std::vector<const Team *> assembling = aiPlayer.getAssemblingTeams();
		m_army.update( { aiPlayer.m_player, aiPlayer.m_baseCenter, aiPlayer.m_baseRadius, assembling.data(), (Int)assembling.size(), &busy, &m_capture, &m_care } );
	}
	m_focus.update( *aiPlayer.m_player, m_care );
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

Bool MaverickAIStrategy::refineSuperweaponMilitaryTarget( const AIPlayer &aiPlayer, const SpecialPowerTemplate &power, Int playerNdx, Real weaponRadius, Bool targetMilitaryUnits, Int &ioCash, Coord3D &ioBestPos ) const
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

		for( const Object *obj = destroysBuildings( power ) ? TheGameLogic->getFirstObject() : nullptr; obj; obj = obj->getNextObject() )
		{
			if( !obj->isKindOf( KINDOF_FS_SUPERWEAPON ) || obj->getControllingPlayer() != enemy || obj->isEffectivelyDead() || obj->getShroudedStatus( observerNdx ) == OBJECTSHROUD_SHROUDED )
				continue;
			const Coord3D pos = *obj->getPosition();
			Coord3D around = pos;
			const Int cash = STRIKE_LAUNCHER + AIPlayer::getPlayerSuperweaponValue( &around, playerNdx, 2 * weaponRadius, targetMilitaryUnits, TRUE, observerNdx );
			if( cash > ioCash )
			{
				ioCash = cash;
				ioBestPos = pos;
				improved = TRUE;
			}
		}
		if( destroysBuildings( power ) && findBlackout( *aiPlayer.m_player ) == enemy )
		{
			std::vector<Coord3D> plants;
			for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
				if( obj->isKindOf( KINDOF_FS_POWER ) && obj->getControllingPlayer() == enemy && !obj->isEffectivelyDead() && obj->getShroudedStatus( observerNdx ) != OBJECTSHROUD_SHROUDED )
					plants.push_back( *obj->getPosition() );
			for( const Coord3D &pos : plants )
			{
				Coord3D around = pos;
				const Int cash = STRIKE_POWER * (Int)std::count_if( plants.begin(), plants.end(), [&]( const Coord3D &p ) { return distance( p, pos ) < weaponRadius; } ) +
					AIPlayer::getPlayerSuperweaponValue( &around, playerNdx, 2 * weaponRadius, targetMilitaryUnits, TRUE, observerNdx );
				if( cash > ioCash )
				{
					ioCash = cash;
					ioBestPos = pos;
					improved = TRUE;
				}
			}
		}
		const Storm *storm = stormAgainst( *aiPlayer.m_player );
		for( const Object *obj = storm && destroysBuildings( power ) ? TheGameLogic->getFirstObject() : nullptr; obj; obj = obj->getNextObject() )
		{
			const Bool technology = obj->isKindOf( KINDOF_FS_STRATEGY_CENTER );
			if( (!technology && !obj->isKindOf( KINDOF_FS_SUPPLY_DROPZONE )) || obj->getControllingPlayer() != enemy || obj->isEffectivelyDead() || obj->getShroudedStatus( observerNdx ) == OBJECTSHROUD_SHROUDED )
				continue;
			const Coord3D pos = *obj->getPosition();
			Coord3D around = pos;
			const Int cash = (technology ? storm->powerTechnology : storm->powerIncome) + AIPlayer::getPlayerSuperweaponValue( &around, playerNdx, 2 * weaponRadius, targetMilitaryUnits, TRUE, observerNdx );
			if( cash > ioCash )
			{
				ioCash = cash;
				ioBestPos = pos;
				improved = TRUE;
			}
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
	m_capture.xfer( xfer, version >= 10 );
	if( version < 7 )
		return;
	xfer->xferBool( &m_own );
	m_heroes.xferReserve( xfer );
	m_base.xfer( xfer );
	m_research.xfer( xfer );
	m_powers.xfer( xfer );
	m_air.xfer( xfer );
	if( version >= 8 )
		m_helicopters.xfer( xfer );
	if( version >= 9 )
		m_focus.xfer( xfer );
	if( version >= 10 )
	{
		m_raid.xfer( xfer );
		m_watch.xfer( xfer );
	}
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
	return new MaverickAIStrategy( FALSE );
}

static IAIStrategy *createMaverickFairStrategy()
{
	return new MaverickAIStrategy( TRUE );
}

const AIStrategyDescriptor &getMaverickDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = {
		AIStrategyType::Maverick,
		"maverick",
		L"Maverick Hard",
		L"MAVERICK HARD",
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

// Not in the General's Challenge: what its opponents own is a part of those maps
const AIStrategyDescriptor &getMaverickFairDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = {
		AIStrategyType::MaverickFair,
		"maverick_fair",
		L"Maverick",
		L"MAVERICK",
		SLOT_MAVERICK_FAIR_AI,
		'F',
		TRUE,
		TRUE,
		TRUE,
		FALSE,
		FALSE,
		&createMaverickFairStrategy
	};
	return kDescriptor;
}

} // namespace AI
} // namespace Definitive
