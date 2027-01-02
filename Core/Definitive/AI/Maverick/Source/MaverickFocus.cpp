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
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickFocus.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real HERO = 2.0f, RANK = 0.5f; // a hero counts twice its price, every rank adds half of it
constexpr Real CLEARLY = 1.5f; // so much more must be destroyed there
constexpr Real LEAST = 0.01f; // part of the health in a second, less than that is a waste of time
constexpr Real ENOUGH = 3.0f; // seconds, when those who shoot already need no longer than that nobody else joins them
constexpr Real STEP = 60.0f, FOLLOW = 120.0f; // so far out of range it may be at the beginning, and later

struct Target { Object *obj; Real worth, perSecond; }; // the damage it gets already

Bool isPrime( const Object *obj )
{
	return !obj->isKindOf( KINDOF_STRUCTURE ) && (obj->isKindOf( KINDOF_HERO ) || (obj->getVeterancyLevel() >= LEVEL_VETERAN && obj->isKindOf( KINDOF_CAN_ATTACK )));
}

Real worthOf( const Object *obj )
{
	const Real price = std::max<Real>( 100.0f, obj->getTemplate()->friend_getBuildCost() );
	return price * (obj->isKindOf( KINDOF_HERO ) ? HERO : 1.0f) * (1.0f + RANK * (Real)(Int)obj->getVeterancyLevel());
}

// A turret or a soldier that has nothing better to do than what it does
Bool mayChange( const AIUpdateInterface &ai )
{
	switch( ai.getCurrentStateID() )
	{
		case AI_IDLE: case AI_HUNT: case AI_ATTACK_MOVE_TO: case AI_ATTACK_OBJECT: case AI_ATTACK_AREA: case AI_GUARD: case AI_GUARD_RETALIATE:
			return TRUE;
		default:
			return FALSE;
	}
}

// Damage per second with the best weapon that reaches it, 0 when there is none
Real damageTo( Object &shooter, const Object &target, Real further )
{
	Real best = 0.0f;
	const WeaponBonus none;
	for( Int slot = PRIMARY_WEAPON; slot < WEAPONSLOT_COUNT; ++slot )
	{
		Weapon *const weapon = shooter.getWeaponInWeaponSlot( (WeaponSlotType)slot );
		if( weapon == nullptr || (shooter.getWeaponInWeaponSlotCommandSourceMask( (WeaponSlotType)slot ) & (1 << CMD_FROM_AI)) == 0 )
			continue;
		const Real damage = weapon->estimateWeaponDamage( &shooter, &target );
		if( damage <= 0.0f || (!weapon->isWithinAttackRange( &shooter, &target ) && (further <= 0.0f || distance( *shooter.getPosition(), *target.getPosition() ) > weapon->getAttackDistance( &shooter, &target, nullptr ) + further)) )
			continue;
		const CanAttackResult can = shooter.getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, &target, CMD_FROM_AI, (WeaponSlotType)slot );
		if( can != ATTACKRESULT_POSSIBLE && can != ATTACKRESULT_POSSIBLE_AFTER_MOVING )
			continue;
		const WeaponTemplate &kind = *weapon->getTemplate();
		const Int shots = std::max( 1, kind.getClipSize() );
		const Real frames = (Real)((shots - 1) * kind.getDelayBetweenShots( none ) + std::max( kind.getDelayBetweenShots( none ), kind.getClipReloadTime( none ) )) / shots;
		best = std::max<Real>( best, damage * LOGICFRAMES_PER_SECOND / std::max( 1.0f, frames ) );
	}
	return best;
}

Real healthLeft( const Object *obj )
{
	const BodyModuleInterface *body = obj->getBodyModule();
	return body ? std::max( 1.0f, body->getHealth() ) : 1.0f;
}

} // namespace

void MaverickFocus::update( Player &player, const MaverickCare &care )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND / 2, player, Part::Focus ) )
		return;
	const Int me = player.getPlayerIndex();

	std::vector<Target> targets;
	std::vector<Object *> shooters;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isContained() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) )
			continue;
		if( obj->getControllingPlayer() == &player )
		{
			if( obj->isKindOf( KINDOF_CAN_ATTACK ) && obj->getAI() && !obj->isKindOf( KINDOF_HERO ) && !obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->isKindOf( KINDOF_DOZER ) && !obj->isKindOf( KINDOF_HARVESTER ) &&
				!obj->isKindOf( KINDOF_MONEY_HACKER ) && !obj->isDisabled() && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) && !care.has( obj->getID() ) )
				shooters.push_back( obj );
		}
		else if( isPrime( obj ) && player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, me ) )
			targets.push_back( { obj, worthOf( obj ), 0.0f } );
	}
	if( targets.empty() && m_orders.empty() )
		return;
	std::stable_sort( targets.begin(), targets.end(), []( const Target &a, const Target &b ) { return a.worth > b.worth; } );

	// Those that shoot at one already go on, as long as they reach it
	std::vector<Order> orders;
	for( const Order &order : m_orders )
	{
		const auto shooter = std::find_if( shooters.begin(), shooters.end(), [&order]( const Object *obj ) { return obj->getID() == order.shooter; } );
		if( shooter == shooters.end() )
			continue;
		AIUpdateInterface *const ai = (*shooter)->getAI();
		const Object *const victim = ai->getCurrentVictim();
		if( ai->getCurrentStateID() != AI_ATTACK_OBJECT || (victim && victim->getID() != order.target) )
			continue; // has another order now
		const auto target = std::find_if( targets.begin(), targets.end(), [&order]( const Target &t ) { return t.obj->getID() == order.target; } );
		const Real damage = target == targets.end() ? 0.0f : damageTo( **shooter, *target->obj, (*shooter)->isKindOf( KINDOF_STRUCTURE ) ? 0.0f : FOLLOW );
		if( damage <= 0.0f )
		{
			ai->aiIdle( CMD_FROM_AI ); // it got away, MaverickArmy has something else to do
			continue;
		}
		target->perSecond += damage;
		orders.push_back( order );
	}

	for( Object *shooter : shooters )
	{
		AIUpdateInterface *const ai = shooter->getAI();
		if( targets.empty() || !mayChange( *ai ) || std::any_of( orders.begin(), orders.end(), [shooter]( const Order &o ) { return o.shooter == shooter->getID(); } ) )
			continue;
		const Real view = shooter->getVisionRange() + 200.0f;
		Real best = 0.0f, bestDamage = 0.0f;
		Target *choice = nullptr;
		const Object *const victim = ai->getCurrentVictim();
		for( Target &t : targets )
		{
			if( distance( *shooter->getPosition(), *t.obj->getPosition() ) > view )
				continue;
			const Real health = healthLeft( t.obj );
			if( t.obj != victim && t.perSecond * ENOUGH > health )
				continue;
			const Real damage = damageTo( *shooter, *t.obj, shooter->isKindOf( KINDOF_STRUCTURE ) ? 0.0f : STEP );
			if( damage < health * LEAST )
				continue;
			const Real gain = t.worth * std::min( 1.0f, damage / health );
			if( gain > best )
			{
				best = gain;
				bestDamage = damage;
				choice = &t;
			}
		}
		if( choice == nullptr )
			continue;
		if( victim == choice->obj )
		{
			choice->perSecond += bestDamage;
			continue;
		}
		const Real now = victim ? worthOf( victim ) * std::min( 1.0f, damageTo( *shooter, *victim, FOLLOW ) / healthLeft( victim ) ) : 0.0f;
		if( best <= now * CLEARLY )
			continue;
		choice->perSecond += bestDamage;
		orders.push_back( { shooter->getID(), choice->obj->getID() } );
		ai->aiAttackObject( choice->obj, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	}
	m_orders.swap( orders );
}

void MaverickFocus::xfer( Xfer *xfer )
{
	Int count = (Int)m_orders.size();
	xfer->xferInt( &count );
	m_orders.resize( count );
	for( Order &order : m_orders )
	{
		xfer->xferObjectID( &order.shooter );
		xfer->xferObjectID( &order.target );
	}
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
