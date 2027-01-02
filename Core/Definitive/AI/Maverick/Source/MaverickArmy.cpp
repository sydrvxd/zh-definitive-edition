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

#include "PreRTS.h"

#include <algorithm>
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickArmy.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickGap.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

// All strengths are prices. The values were found with some thousand matches against hard computer players.
constexpr Real NEAR_RALLY = 450.0f; // belongs to the reserve
constexpr Real LOCAL = 650.0f; // takes part in a fight
constexpr Real APART = 350.0f; // so far ahead of the others a unit waits for them
constexpr Real ASSAULT_DISTANCE = 900.0f;
constexpr Real GATE_DISTANCE = 750.0f, DETOUR = 600.0f; // how far from the target the attack begins, how long a detour a defence of 1000 is worth
constexpr Real NEED = 5000.0f, NEED_PER_MINUTE = 500.0f, NEED_MOST = 15000.0f; // attacks with this strength
constexpr Real COUNTER_ATTACK = 0.5f; // of that is enough while the enemy is weak after an attack of its own
constexpr Real PATIENCE = 999.0f, PATIENCE_NEED = 0.6f; // seconds, afterwards less is enough
constexpr Real GUARDS_IT = 450.0f; // an enemy so near to a building
constexpr Real TO_LAUNCHER = 0.5f, LAUNCHER_NEED = 0.6f; // a super weapon that can soon be used: counts as so much nearer, so much less is enough for the attack
constexpr Real TOWERS = 1.5f; // so much stronger than the known defences around the target
constexpr Real REINFORCE = 0.6f; // of the need follows an attack that is on its way
constexpr Real RETREAT = 1.1f; // turns round when the enemy is so much stronger
constexpr Real LEARN = 1.25f, LEARN_MOST = 2.5f; // the next attack is so much stronger after one that failed

struct Enemy { Object *obj; Coord3D pos; Real power; Bool structure; };

// What an object is worth in a fight: its price, less when it is damaged
Real strength( const Object *obj )
{
	if( !obj->isKindOf( KINDOF_CAN_ATTACK ) || obj->isKindOf( KINDOF_DOZER ) || obj->isKindOf( KINDOF_HARVESTER ) || obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
		return 0.0f;
	return std::max<Int>( 100, obj->getTemplate()->friend_getBuildCost() ) * (0.3f + 0.7f * healthOf( obj ));
}

Real reachOf( const Object *tower )
{
	const Weapon *weapon = tower->getCurrentWeapon();
	return weapon ? std::max( 150.0f, weapon->getAttackRange( tower ) ) : 250.0f;
}

Bool isGroundTroop( const Object *obj )
{
	return obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_MONEY_HACKER ) && !obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->isKindOf( KINDOF_DOZER ) &&
		!obj->isKindOf( KINDOF_HARVESTER ) && !obj->isKindOf( KINDOF_HERO ) && !obj->isKindOf( KINDOF_PROJECTILE ) && !obj->isKindOf( KINDOF_MINE );
}

// Sent off by a script (or without any order), so it may be taken over
Bool isSentOff( StateID state )
{
	switch( state )
	{
		case AI_IDLE: case AI_HUNT: case AI_ATTACK_MOVE_TO: case AI_ATTACK_AREA:
		case AI_FOLLOW_WAYPOINT_PATH_AS_TEAM: case AI_FOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS: case AI_FOLLOW_WAYPOINT_PATH_AS_TEAM_EXACT:
		case AI_FOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS_EXACT: case AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS: case AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_TEAM:
			return TRUE;
		default:
			return FALSE;
	}
}

// Gets into something or cannot be ordered now
Bool isBusy( StateID state )
{
	return state == AI_ENTER || state == AI_DOCK || state == AI_DEAD || state == AI_BUSY || state == AI_FOLLOW_EXITPRODUCTION_PATH;
}

Bool isFighting( StateID state )
{
	return state == AI_ATTACK_OBJECT || state == AI_ATTACK_AND_FOLLOW_OBJECT || state == AI_ATTACK_POSITION || state == AI_ATTACK_SQUAD || state == AI_GUARD_RETALIATE;
}

} // namespace

void MaverickArmy::update( const Situation &s )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, *s.player, Part::Army ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int me = s.player->getPlayerIndex();

	// 1. What there is: known enemies, own buildings, troops that a script has sent off
	std::vector<Enemy> enemies;
	std::vector<Coord3D> buildings;
	std::vector<Object *> found;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		if( obj->getControllingPlayer() == s.player )
		{
			if( obj->isKindOf( KINDOF_STRUCTURE ) )
				buildings.push_back( *obj->getPosition() );
			else if( isGroundTroop( obj ) && !obj->isContained() && obj->getAI() )
				found.push_back( obj );
		}
		else if( s.player->getRelationship( obj->getTeam() ) == ENEMIES && obj->getControllingPlayer() && obj->getControllingPlayer()->isPlayableSide() && isKnown( obj, me ) )
			enemies.push_back( { obj, *obj->getPosition(), strength( obj ), obj->isKindOf( KINDOF_STRUCTURE ) } );
	}

	Team *const army = s.player->getDefaultTeam();
	const Bool teamsStay = strategyOf( *s.player ).teamsStay;
	std::vector<Soldier> soldiers;
	std::vector<Object *> units;
	for( Object *obj : found )
	{
		const ObjectID id = obj->getID();
		if( std::find( s.busy->begin(), s.busy->end(), id ) != s.busy->end() || (obj->getAI()->getMoodMatrixValue() & MM_Mood_Sleep) != 0 || s.care->has( id ) )
			continue;
		const auto old = std::find_if( m_soldiers.begin(), m_soldiers.end(), [id]( const Soldier &x ) { return x.id == id; } );
		if( old != m_soldiers.end() )
			soldiers.push_back( *old );
		else
		{
			Team *team = obj->getTeam();
			const TeamPrototype *kind = team ? team->getPrototype() : nullptr;
			const TeamTemplateInfo *info = kind ? kind->getTemplateInfo() : nullptr;
			if( !isSentOff( obj->getAI()->getCurrentStateID() ) || (info && (info->m_isBaseDefense || info->m_isPerimeterDefense)) ||
				std::find( s.assembling, s.assembling + s.numAssembling, team ) != s.assembling + s.numAssembling )
				continue;
			if( team && team != army )
			{
				const char *name = kind->getName().str();
				if( strstr( name, "Capture" ) || strstr( name, "Load" ) || strstr( name, "Hacker" ) )
					continue; // these have something else to do
				TheScriptEngine->removeAllSequentialScripts( team ); // the rest of the way is ours
			}
			// The scripts build a team only once at a time, so the next one can be ordered as soon as this one has joined the army
			if( team != army && !teamsStay )
				obj->setTeam( army );
			obj->getAI()->setIsRecruitable( FALSE );
			soldiers.push_back( { id, FALSE } );
		}
		units.push_back( obj );
	}
	m_soldiers.swap( soldiers );
	const size_t count = units.size();

	// 2. The enemy: where is it, does it stand at our buildings?
	Player *enemy = s.player->getCurrentEnemy();
	Coord3D enemyBase = s.home;
	Bool haveBase = FALSE;
	for( Int i = 0; i < ThePlayerList->getPlayerCount() && !haveBase; ++i )
	{
		Player *other = enemy ? enemy : ThePlayerList->getNthPlayer( i );
		if( other == s.player || !other->isPlayableSide() || s.player->getRelationship( other->getDefaultTeam() ) != ENEMIES )
			continue;
		AsciiString name;
		name.format( "Player_%d_Start", other->getMpStartIndex() + 1 );
		if( const Waypoint *way = TheTerrainLogic->getWaypointByName( name ) )
		{
			enemyBase = *way->getLocation();
			haveBase = TRUE;
		}
		if( enemy )
			break;
	}
	const Real way = std::max<Real>( 1.0f, distance( s.home, enemyBase ) );
	Coord3D rally = s.home;
	rally.x += (enemyBase.x - s.home.x) / way * std::min<Real>( s.homeRadius, way * 0.4f );
	rally.y += (enemyBase.y - s.home.y) / way * std::min<Real>( s.homeRadius, way * 0.4f );
	rally.z = TheTerrainLogic->getGroundHeight( rally.x, rally.y );

	const auto isGuarded = [&enemies]( const Coord3D &pos ) // within the reach of a known defence
	{
		return std::any_of( enemies.begin(), enemies.end(), [&pos]( const Enemy &e ) { return e.structure && e.power > 0.0f && distance( pos, e.pos ) < reachOf( e.obj ) + 50.0f; } );
	};
	const Bool isRallyGuarded = isGuarded( rally );

	Real threat = 0.0f, strongest = 0.0f;
	Coord3D threatAt = rally;
	for( const Enemy &e : enemies )
	{
		if( e.structure || e.power <= 0.0f || e.obj->isKindOf( KINDOF_AIRCRAFT ) )
			continue;
		if( std::none_of( buildings.begin(), buildings.end(), [&e]( const Coord3D &b ) { return distance( b, e.pos ) < 450.0f; } ) )
			continue;
		threat += e.power;
		if( e.power > strongest )
		{
			strongest = e.power;
			threatAt = e.pos;
		}
	}
	m_repelled = std::max( threat, m_repelled * 0.985f ); // half of it after 45 s

	// 3. The target: the nearest building of the enemy that is known, those that earn or produce something first
	const Storm *storm = stormAgainst( *s.player );
	Bool launcher = FALSE;
	const auto isLeft = [&]( const Enemy &e ) // soldiers take it, only who guards it is a target
	{
		return e.structure && s.capture->spares( *e.obj ) && std::none_of( enemies.begin(), enemies.end(), [&e]( const Enemy &x ) { return x.power > 0.0f && distance( x.pos, e.pos ) < GUARDS_IT; } );
	};
	const auto findTarget = [&]( const Coord3D &from )
	{
		launcher = FALSE;
		Real best = 0.0f;
		Bool any = FALSE;
		for( const Enemy &e : enemies )
		{
			const Bool isLauncher = e.structure && e.obj->isKindOf( KINDOF_FS_SUPERWEAPON ) && secondsToShot( *e.obj ) < SHOT_IS_NEAR;
			if( !e.structure || (enemy && e.obj->getControllingPlayer() != enemy && !isLauncher) || isLeft( e ) )
				continue;
			Real d = distance( from, e.pos );
			if( e.obj->isKindOf( KINDOF_CASH_GENERATOR ) || e.obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) || e.obj->isKindOf( KINDOF_FS_FACTORY ) || e.obj->isKindOf( KINDOF_FS_POWER ) )
				d *= 0.7f;
			if( storm && e.obj->isKindOf( KINDOF_FS_STRATEGY_CENTER ) )
				d *= storm->toTechnology;
			if( storm && (e.obj->isKindOf( KINDOF_FS_SUPPLY_DROPZONE ) || e.obj->isKindOf( KINDOF_FS_SUPPLY_CENTER )) )
				d *= storm->toIncome;
			if( isLauncher )
				d *= TO_LAUNCHER;
			if( !any || d < best )
			{
				any = TRUE;
				best = d;
				m_target = e.pos;
				launcher = isLauncher;
			}
		}
		if( !any )
			m_target = enemyBase;
	};

	// 4. The wave and the reserve
	Real reserve = 0.0f, wave = 0.0f;
	std::vector<Real> away;
	for( size_t i = 0; i < count; ++i )
	{
		if( m_soldiers[i].wave )
		{
			wave += strength( units[i] );
			away.push_back( distance( *units[i]->getPosition(), m_target ) );
		}
		else if( distance( *units[i]->getPosition(), rally ) < NEAR_RALLY )
			reserve += strength( units[i] );
	}
	Real middle = 0.0f; // half of the wave is nearer to the target than this
	Coord3D front = { 0.0f, 0.0f, 0.0f }; // the middle of that half
	if( !away.empty() )
	{
		std::nth_element( away.begin(), away.begin() + away.size() / 2, away.end() );
		middle = away[ away.size() / 2 ];
		Int n = 0;
		for( size_t i = 0; i < count; ++i )
			if( m_soldiers[i].wave && distance( *units[i]->getPosition(), m_target ) <= middle )
			{
				front.x += units[i]->getPosition()->x;
				front.y += units[i]->getPosition()->y;
				++n;
			}
		front.x /= std::max( 1, n );
		front.y /= std::max( 1, n );
	}
	else if( m_state != GATHER )
	{
		m_caution = std::min<Real>( LEARN_MOST, m_caution * LEARN );
		setState( GATHER, now );
	}

	const Real minutes = now / (60.0f * LOGICFRAMES_PER_SECOND);
	const Real need = std::min<Real>( NEED_MOST, NEED + NEED_PER_MINUTE * minutes ) * m_caution * (storm && minutes < storm->minutes ? storm->need : 1.0f);
	const auto send = [&]()
	{
		for( size_t i = 0; i < count; ++i )
			if( !m_soldiers[i].wave && distance( *units[i]->getPosition(), rally ) < NEAR_RALLY && healthOf( units[i] ) > 0.5f )
				m_soldiers[i].wave = TRUE;
	};
	const auto recall = [&]()
	{
		for( size_t i = 0; i < count; ++i )
			if( m_soldiers[i].wave )
			{
				m_soldiers[i].wave = FALSE;
				if( !isBusy( units[i]->getAI()->getCurrentStateID() ) )
					units[i]->getAI()->aiMoveToPosition( &rally, CMD_FROM_AI );
			}
		setState( GATHER, now );
	};

	if( m_state == GATHER )
	{
		findTarget( rally );
		Real towers = 0.0f; // what stands around the target and cannot move away
		for( const Enemy &e : enemies )
			if( e.structure && e.power > 0.0f && distance( e.pos, m_target ) < LOCAL )
				towers += e.power;
		const Bool waited = now - m_since > (UnsignedInt)(PATIENCE * LOGICFRAMES_PER_SECOND);
		if( threat < reserve * 0.25f && (reserve >= std::max( need * (waited ? PATIENCE_NEED : 1.0f) * (launcher ? LAUNCHER_NEED : 1.0f), towers * TOWERS ) || (m_repelled > 1500.0f && reserve > std::max( need * COUNTER_ATTACK, towers * TOWERS ))) )
		{
			send();
			setState( ADVANCE, now );
			m_haveGate = FALSE;
			const auto first = std::find_if( m_soldiers.begin(), m_soldiers.end(), []( const Soldier &x ) { return x.wave; } );
			if( towers > 0.0f && first != m_soldiers.end() )
			{
				// The danger of a place: what the defences are worth that reach it, in thousands
				const Gap gap = findGap( *units[ first - m_soldiers.begin() ]->getAI(), rally, m_target, GATE_DISTANCE, DETOUR, [&enemies]( Real x, Real y )
				{
					Real sum = 0.0f;
					for( const Enemy &e : enemies )
						if( e.structure && e.power > 0.0f && sqr( x - e.pos.x ) + sqr( y - e.pos.y ) < sqr( reachOf( e.obj ) + 40.0f ) )
							sum += e.power * 0.001f;
					return sum;
				} );
				m_haveGate = gap.found;
				m_gate = gap.pos;
			}
		}
	}
	else
	{
		Real theirs = 0.0f, ours = 0.0f;
		for( const Enemy &e : enemies )
			if( distance( e.pos, front ) < LOCAL )
				theirs += e.power;
		for( size_t i = 0; i < count; ++i )
			if( distance( *units[i]->getPosition(), front ) < LOCAL )
				ours += strength( units[i] );
		if( theirs > ours * RETREAT )
		{
			m_caution = std::min<Real>( LEARN_MOST, m_caution * LEARN );
			recall();
		}
		else if( m_state == ADVANCE && threat > reserve * 1.2f && threat > wave * 0.4f && middle > way * 0.5f )
			recall(); // the whole army is needed at home
		else
		{
			if( reserve >= need * REINFORCE && threat <= 0.0f )
				send();
			if( m_state == ADVANCE && (m_haveGate ? distance( front, m_gate ) < 350.0f || now - m_since > 120 * LOGICFRAMES_PER_SECOND : middle < ASSAULT_DISTANCE) )
				setState( ASSAULT, now );
			if( middle < ASSAULT_DISTANCE && std::none_of( enemies.begin(), enemies.end(), [&]( const Enemy &e ) { return e.structure && distance( e.pos, m_target ) < 10.0f && !isLeft( e ); } ) )
			{
				m_caution = std::max<Real>( 1.0f, m_caution * 0.95f ); // the target is gone, on to the next one
				findTarget( front );
			}
		}
	}

	// 5. The orders
	for( size_t i = 0; i < count; ++i )
	{
		if( m_soldiers[i].wave && units[i]->getTeam() != army )
			units[i]->setTeam( army );
		AIUpdateInterface *ai = units[i]->getAI();
		const StateID state = ai->getCurrentStateID();
		const Coord3D pos = *units[i]->getPosition();
		if( isBusy( state ) )
			continue;
		if( !m_soldiers[i].wave )
		{
			if( !isRallyGuarded && isGuarded( pos ) )
			{
				if( state != AI_MOVE_TO )
					ai->aiMoveToPosition( &rally, CMD_FROM_AI ); // away from there without a fight, the reserve is too weak for it
			}
			else if( threat > 0.0f && distance( pos, threatAt ) < 2.0f * s.homeRadius + 600.0f )
			{
				if( !isFighting( state ) && state != AI_ATTACK_MOVE_TO )
					ai->aiAttackMoveToPosition( &threatAt, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			}
			else if( distance( pos, rally ) > NEAR_RALLY * 0.8f )
			{
				if( state != AI_MOVE_TO && state != AI_ATTACK_MOVE_TO && !isFighting( state ) )
					ai->aiAttackMoveToPosition( &rally, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			}
			else if( state == AI_HUNT )
				ai->aiIdle( CMD_FROM_AI );
			continue;
		}
		if( isFighting( state ) )
			continue;
		const Real d = distance( pos, m_target );
		if( m_state == ADVANCE && m_haveGate )
		{
			if( distance( pos, m_gate ) > 200.0f && state != AI_ATTACK_MOVE_TO )
				ai->aiAttackMoveToPosition( &m_gate, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		}
		else if( m_state == ADVANCE && d < middle - APART )
		{
			if( state != AI_IDLE && std::none_of( enemies.begin(), enemies.end(), [&pos]( const Enemy &e ) { return distance( e.pos, pos ) < 450.0f; } ) )
				ai->aiIdle( CMD_FROM_AI ); // waits for the others
		}
		else if( d > LOCAL || m_state == ADVANCE )
		{
			if( state != AI_ATTACK_MOVE_TO )
				ai->aiAttackMoveToPosition( &m_target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		}
		else if( state != AI_HUNT )
			ai->aiHunt( CMD_FROM_AI );
	}
}

void MaverickArmy::xfer( Xfer *xfer )
{
	Int count = (Int)m_soldiers.size();
	xfer->xferInt( &count );
	m_soldiers.resize( count );
	for( Soldier &soldier : m_soldiers )
	{
		xfer->xferObjectID( &soldier.id );
		xfer->xferBool( &soldier.wave );
	}
	xfer->xferInt( &m_state );
	xfer->xferUnsignedInt( &m_since );
	xfer->xferUnsignedInt( &m_next );
	xfer->xferCoord3D( &m_target );
	xfer->xferCoord3D( &m_gate );
	xfer->xferBool( &m_haveGate );
	xfer->xferReal( &m_repelled );
	xfer->xferReal( &m_caution );
}

} // namespace AI
} // namespace Definitive
