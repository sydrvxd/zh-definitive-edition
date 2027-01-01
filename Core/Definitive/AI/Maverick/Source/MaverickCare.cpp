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
#include "Common/ActionManager.h"
#include "Common/Player.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickGap.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real HERO_FLEES = 0.8f, VETERAN_FLEES = 0.6f, HEALED = 0.9f; // health
constexpr Real HOME = 1200.0f; // nearer than this it goes straight home

Bool isPrecious( const Object *obj )
{
	if( obj->isKindOf( KINDOF_STRUCTURE ) || obj->isKindOf( KINDOF_AIRCRAFT ) )
		return FALSE;
	return obj->isKindOf( KINDOF_HERO ) || (obj->getVeterancyLevel() >= LEVEL_VETERAN && obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_DOZER ) && !obj->isKindOf( KINDOF_HARVESTER ));
}

} // namespace

Bool MaverickCare::has( ObjectID id ) const
{
	return std::any_of( m_patients.begin(), m_patients.end(), [id]( const Patient &p ) { return p.id == id; } );
}

void MaverickCare::update( Player &player, const Coord3D &home )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND / 2, player, Part::Care ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int me = player.getPlayerIndex();

	std::vector<Object *> own, healers, shelters;
	struct Enemy { Coord3D pos; Real reach; };
	std::vector<Enemy> enemies;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) )
			continue;
		if( obj->getControllingPlayer() == &player )
		{
			if( obj->isKindOf( KINDOF_REPAIR_PAD ) || obj->isKindOf( KINDOF_HEAL_PAD ) )
				healers.push_back( obj );
			else if( isPrecious( obj ) && obj->getAI() )
				own.push_back( obj );
		}
		else if( player.getRelationship( obj->getTeam() ) == ENEMIES )
		{
			if( obj->isKindOf( KINDOF_CAN_ATTACK ) && isKnown( obj, me ) )
				enemies.push_back( { *obj->getPosition(), std::max( 200.0f, obj->getVisionRange() ) } );
		}
		else if( obj->isKindOf( KINDOF_STRUCTURE ) && obj->getContain() && obj->getContain()->isGarrisonable() && obj->getContain()->getContainCount() == 0 )
			shelters.push_back( obj );
	}
	// How many of the known enemies see a place
	const auto seen = [&enemies]( Real x, Real y )
	{
		Real count = 0.0f;
		for( const Enemy &e : enemies )
			if( sqr( x - e.pos.x ) + sqr( y - e.pos.y ) < sqr( e.reach ) )
				count += 1.0f;
		return count;
	};

	std::vector<Patient> patients;
	for( Object *unit : own )
	{
		AIUpdateInterface *ai = unit->getAI();
		const Coord3D pos = *unit->getPosition();
		const auto old = std::find_if( m_patients.begin(), m_patients.end(), [unit]( const Patient &p ) { return p.id == unit->getID(); } );
		if( old == m_patients.end() )
		{
			if( unit->isContained() || healthOf( unit ) >= (unit->isKindOf( KINDOF_HERO ) ? HERO_FLEES : VETERAN_FLEES) || (ai->getMoodMatrixValue() & MM_Mood_Sleep) != 0 )
				continue;
			patients.push_back( { unit->getID(), HIDE, now, INVALID_ID } );
			Patient &p = patients.back();
			const Bool close = distance( pos, home ) < HOME;
			// Infantry far from home gets into the nearest empty building nobody looks at
			Object *shelter = nullptr;
			if( unit->isKindOf( KINDOF_INFANTRY ) && !close && seen( pos.x, pos.y ) > 0.0f )
				for( Object *place : shelters )
				{
					const Coord3D &at = *place->getPosition();
					if( distance( pos, at ) < 600.0f && (shelter == nullptr || distance( pos, at ) < distance( pos, *shelter->getPosition() )) && seen( at.x, at.y ) <= 0.0f && TheActionManager->canEnterObject( unit, place, CMD_FROM_AI, CHECK_CAPACITY ) )
						shelter = place;
				}
			if( shelter )
			{
				p.place = shelter->getID();
				ai->aiEnter( shelter, CMD_FROM_AI );
			}
			else if( !close && seen( pos.x, pos.y ) > 0.0f )
			{
				const Gap gap = findGap( *ai, pos, pos, 500.0f, 300.0f, seen );
				if( gap.found )
					ai->aiMoveToPosition( &gap.pos, CMD_FROM_AI );
				else
					p.step = HEAL;
			}
			else
				p.step = HEAL;
			if( p.step == HIDE )
				continue;
		}
		else
			patients.push_back( *old );

		Patient &p = patients.back();
		if( healthOf( unit ) > HEALED )
		{
			if( unit->isContained() )
				ai->aiExit( nullptr, CMD_FROM_AI );
			else
			{
				ai->aiIdle( CMD_FROM_AI ); // fights again
				patients.pop_back();
			}
			continue;
		}
		if( p.step == HIDE )
		{
			if( !unit->isContained() && ai->getCurrentStateID() != AI_IDLE && now - p.since < 20 * LOGICFRAMES_PER_SECOND )
				continue;
			p.step = WAIT;
			p.since = now;
		}
		if( p.step == WAIT )
		{
			if( now - p.since < (unit->isContained() ? 15 : 3) * LOGICFRAMES_PER_SECOND || (unit->isContained() && seen( pos.x, pos.y ) > 0.0f && now - p.since < 60 * LOGICFRAMES_PER_SECOND) )
				continue;
			if( unit->isContained() )
			{
				ai->aiExit( nullptr, CMD_FROM_AI );
				continue;
			}
			p.step = HEAL;
			p.place = INVALID_ID;
			p.since = now;
		}
		if( unit->isContained() )
			continue; // is being healed
		const StateID state = ai->getCurrentStateID();
		if( p.place != INVALID_ID && (state == AI_ENTER || state == AI_DOCK || state == AI_GET_REPAIRED || state == AI_BUSY) && now - p.since < 90 * LOGICFRAMES_PER_SECOND )
			continue;
		Object *healer = nullptr;
		for( Object *place : healers )
			if( (healer == nullptr || distance( pos, *place->getPosition() ) < distance( pos, *healer->getPosition() )) && seen( place->getPosition()->x, place->getPosition()->y ) <= 1.0f &&
				(unit->isKindOf( KINDOF_INFANTRY ) ? TheActionManager->canGetHealedAt( unit, place, CMD_FROM_AI ) : TheActionManager->canGetRepairedAt( unit, place, CMD_FROM_AI )) )
				healer = place;
		if( healer )
		{
			p.place = healer->getID();
			p.since = now;
			if( unit->isKindOf( KINDOF_INFANTRY ) )
				ai->aiGetHealed( healer, CMD_FROM_AI );
			else
				ai->aiGetRepaired( healer, CMD_FROM_AI );
		}
		else if( distance( pos, home ) > 400.0f )
		{
			if( state != AI_MOVE_TO )
				ai->aiMoveToPosition( &home, CMD_FROM_AI );
		}
		else if( now - p.since > 60 * LOGICFRAMES_PER_SECOND )
			patients.pop_back(); // nobody can heal it, it stays with the defenders
	}
	m_patients.swap( patients );
}

void MaverickCare::xfer( Xfer *xfer )
{
	Int count = (Int)m_patients.size();
	xfer->xferInt( &count );
	m_patients.resize( count );
	for( Patient &p : m_patients )
	{
		xfer->xferObjectID( &p.id );
		xfer->xferInt( &p.step );
		xfer->xferUnsignedInt( &p.since );
		xfer->xferObjectID( &p.place );
	}
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
