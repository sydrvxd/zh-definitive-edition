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
#include <vector>
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/JetAIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickAir.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real FIT = 0.6f; // jets with less health stay on the airfield, which repairs them
constexpr Real NEAR_HOME = 700.0f;
constexpr Real EXPOSED = 3.0f; // seconds under fire for each attack
constexpr Int GROUP = 8; // not more against one target

} // namespace

// What destroying this is worth beyond its price
Real importanceOf( const Object *obj, Bool nearHome )
{
	Real worth = nearHome ? 1.6f : 1.0f;
	if( obj->isKindOf( KINDOF_FS_SUPERWEAPON ) )
		worth *= 2.0f;
	else if( obj->isKindOf( KINDOF_HARVESTER ) || obj->isKindOf( KINDOF_DOZER ) || obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) || obj->isKindOf( KINDOF_CASH_GENERATOR ) || obj->isKindOf( KINDOF_HERO ) )
		worth *= 1.6f;
	else if( obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_CAN_ATTACK ) )
		worth *= 0.8f;
	return worth;
}

void MaverickAir::update( Player &player, const Coord3D &home )
{
	if( !isTurn( m_next, 2 * LOGICFRAMES_PER_SECOND, player, Part::Air ) )
		return;

	std::vector<Object *> jets;
	for( DLINK_ITERATOR<Object> it = player.getDefaultTeam()->iterate_TeamMemberList(); !it.done(); it.advance() )
	{
		Object *obj = it.cur();
		const JetAIUpdate *jet = obj->isKindOf( KINDOF_AIRCRAFT ) && obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) && obj->getAI() ? obj->getAI()->getJetAIUpdate() : nullptr;
		if( jet && !obj->isEffectivelyDead() && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && jet->isIdle() && !jet->isReloading() && healthOf( obj ) > FIT )
			jets.push_back( obj );
	}
	if( jets.empty() )
		return;
	std::sort( jets.begin(), jets.end(), []( const Object *a, const Object *b ) { return a->getID() < b->getID(); } );

	// What is known of the enemies, and what of it shoots at aircraft
	struct Target { Object *obj; Coord3D pos; Real worth; };
	struct Guard { Coord3D pos; const ThingTemplate *kind; };
	std::vector<Target> targets;
	std::vector<Guard> guards;
	const Int me = player.getPlayerIndex();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || player.getRelationship( obj->getTeam() ) != ENEMIES || !isKnown( obj, me ) )
			continue;
		const Player *owner = obj->getControllingPlayer();
		if( owner == nullptr || !owner->isPlayableSide() || obj->isContained() )
			continue;
		const Coord3D &pos = *obj->getPosition();
		if( !obj->isKindOf( KINDOF_UNATTACKABLE ) && obj->getTemplate()->friend_getBuildCost() > 0 )
			targets.push_back( { obj, pos, obj->getTemplate()->friend_getBuildCost() * importanceOf( obj, distance( pos, home ) < NEAR_HOME ) } );
		if( obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isDisabled() && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
			guards.push_back( { pos, obj->getTemplate() } );
	}

	while( !jets.empty() )
	{
		const ThingTemplate &kind = *jets.front()->getTemplate();
		std::vector<Object *> group;
		for( Object *jet : jets )
			if( jet->getTemplate() == &kind )
				group.push_back( jet );
		jets.erase( std::remove_if( jets.begin(), jets.end(), [&kind]( const Object *jet ) { return jet->getTemplate() == &kind; } ), jets.end() );

		struct Fire { Coord3D pos; Real range, damage; };
		std::vector<Fire> fire;
		for( const Guard &guard : guards )
		{
			Real range;
			if( const Real damage = damagePerSecond( *guard.kind, kind, range ); damage > 0.0f )
				fire.push_back( { guard.pos, range, damage } );
		}
		const Real cost = kind.friend_getBuildCost(), health = group.front()->getBodyModule()->getMaxHealth();
		for( size_t used = 0; used < group.size(); )
		{
			const Int left = std::min<Int>( (Int)(group.size() - used), GROUP );
			Target *best = nullptr;
			Real most = 0.0f;
			Int send = 0;
			for( Target &target : targets )
			{
				const Real load = target.worth > 0.0f ? loadOfWeapons( kind, *target.obj->getTemplate() ) : 0.0f;
				if( load <= 0.0f )
					continue;
				const Real life = target.obj->getBodyModule()->getHealth();
				const Int needed = std::max( 1, (Int)WWMath::Ceil( life / load ) );
				const Int count = std::min( needed, left );
				Real under = 0.0f;
				for( const Fire &f : fire )
					if( distance( f.pos, target.pos ) < f.range + 80.0f )
						under += f.damage;
				const Real lost = std::min<Real>( count, under * EXPOSED / health );
				// Half of a building is worth little, it is repaired
				const Real part = std::min( 1.0f, count * load / life );
				const Real gain = (target.worth * part * part - 0.8f * lost * cost) / count;
				if( gain > most && target.obj->getTeam() && group[used]->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, target.obj, CMD_FROM_AI ) != ATTACKRESULT_NOT_POSSIBLE )
				{
					most = gain;
					best = &target;
					send = count;
				}
			}
			if( best == nullptr || most < 100.0f )
				break;
			for( Int i = 0; i < send; ++i )
				group[used++]->getAI()->aiAttackObject( best->obj, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			best->worth = 0.0f;
		}
	}
}

void MaverickAir::xfer( Xfer *xfer )
{
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
