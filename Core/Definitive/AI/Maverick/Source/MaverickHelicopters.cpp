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

#include <algorithm>
#include <vector>
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/Weapon.h"
#include "Definitive/AI/Maverick/MaverickAir.h"
#include "Definitive/AI/Maverick/MaverickHelicopters.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real WEAK = 0.65f, REPAIRED = 0.95f; // health
constexpr Real NEAR_HOME = 700.0f;
constexpr Real FAR_AWAY = 100000.0f;
constexpr size_t RAID = 2; // so many at least fly out together
constexpr Real MOST_LOSS = 0.12f; // part of its health a group risks for one target
constexpr Real PRICE_OF_LOSS = 1.5f;
constexpr Real UNKNOWN_FIRE = 20.0f; // damage per second that is expected where nobody looks
constexpr Real BOMB_RATE = 15.0f; // damage per second of the bombs of a Helix

// What only the button of a unit does, the rocket pods of the Comanche and the bomb of the Helix. nullptr: it has none that is ready
const CommandButton *findReadyButton( const Player &player, const Object &unit )
{
	const CommandSet *commands = TheControlBar->findCommandSet( unit.getCommandSetString() );
	for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
	{
		const CommandButton *button = commands->getCommandButton( i );
		if( button == nullptr || !BitIsSet( button->getOptions(), NEED_TARGET_POS ) )
			continue;
		if( BitIsSet( button->getOptions(), NEED_UPGRADE ) && !(button->getUpgradeTemplate() && player.hasUpgradeComplete( button->getUpgradeTemplate() )) )
			continue;
		if( button->getCommandType() == GUI_COMMAND_FIRE_WEAPON )
		{
			const Weapon *weapon = unit.getWeaponInWeaponSlot( button->getWeaponSlot() );
			if( weapon && weapon->getStatus() == READY_TO_FIRE && weapon->getRemainingAmmo() > 1 )
				return button;
		}
		else if( button->getCommandType() == GUI_COMMAND_SPECIAL_POWER && button->getSpecialPowerTemplate() )
		{
			const SpecialPowerModuleInterface *power = unit.findSpecialPowerModuleInterface( button->getSpecialPowerTemplate()->getSpecialPowerType() );
			if( power && power->isReady() )
				return button;
		}
	}
	return nullptr;
}

} // namespace

Bool isHelicopter( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_CAN_ATTACK ) && kind.isKindOf( KINDOF_AIRCRAFT ) && kind.isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) && !kind.isKindOf( KINDOF_HARVESTER );
}

MaverickHelicopters::Unit &MaverickHelicopters::unitOf( const Object *obj )
{
	return *std::find_if( m_units.begin(), m_units.end(), [obj]( const Unit &u ) { return u.id == obj->getID(); } );
}

// What brings most for the time it takes and for what is lost there
const MaverickHelicopters::Foe *MaverickHelicopters::findTarget( const std::vector<Object *> &group, std::vector<Foe> &foes, const std::vector<Friend> &friends, const Coord3D &home, Real reach, ObjectID current ) const
{
	Coord3D middle = { 0.0f, 0.0f, 0.0f };
	Real health = 0.0f;
	for( const Object *unit : group )
	{
		middle.x += unit->getPosition()->x / group.size();
		middle.y += unit->getPosition()->y / group.size();
		health += unit->getBodyModule()->getHealth();
	}
	const Real count = group.size(), price = count * group.front()->getTemplate()->friend_getBuildCost();
	const Real speed = std::max( 30.0f, group.front()->getAI()->getCurLocomotorSpeed() * LOGICFRAMES_PER_SECOND );
	std::vector<const Foe *> guards;
	for( const Foe &foe : foes )
		if( foe.damage > 0.0f )
			guards.push_back( &foe );

	for( Int tries = 0; tries < 5; ++tries )
	{
		Foe *best = nullptr;
		Real most = 0.0f;
		Bool guardsFirst = FALSE;
		for( Foe &foe : foes )
		{
			if( foe.worth <= 0.0f || foe.rate <= 0.0f || distance( foe.pos, home ) > reach )
				continue;
			const Real far_ = distance( foe.pos, middle );
			const Real time = foe.life / (count * foe.rate);
			Real under = 0.0f, onTheWay = 0.0f, timeForGuards = 0.0f, worthOfGuards = 0.0f;
			for( const Foe *guard : guards )
			{
				if( distance( guard->pos, foe.pos ) < guard->range + 60.0f )
				{
					under += guard->damage;
					timeForGuards += guard->rate > 0.0f ? guard->life / (count * guard->rate) : 1000.0f;
					worthOfGuards += guard->worth;
				}
				else if( distanceToWay( guard->pos, middle, foe.pos ) < guard->range )
					onTheWay += guard->damage * guard->range / speed;
			}
			if( !foe.isSeen )
				under += UNKNOWN_FIRE;
			// Where our army fights it is shot at as well
			Real together = price;
			for( const Friend &troop : friends )
				if( distance( troop.pos, foe.pos ) < 350.0f )
					together += troop.price;
			under *= price / together;
			const Real straight = under * time, cleared = 0.6f * under * timeForGuards; // fewer of them shoot from one to the next
			const Bool first = cleared < straight;
			const Real lost = WWMath::Div_Safe( onTheWay + std::min( straight, cleared ), health, 1.0f );
			if( lost > MOST_LOSS )
				continue;
			const Real gain = (first ? worthOfGuards : foe.worth) - PRICE_OF_LOSS * lost * price;
			const Real value = gain / (8.0f + far_ / speed + (first ? timeForGuards : time)) * (foe.obj->getID() == current ? 1.4f : 1.0f);
			if( value > most )
			{
				most = value;
				best = &foe;
				guardsFirst = first;
			}
		}
		if( best == nullptr )
			return nullptr;
		if( guardsFirst )
		{
			const Foe *nearest = nullptr;
			for( const Foe *guard : guards )
				if( guard->rate > 0.0f && distance( guard->pos, best->pos ) < guard->range + 60.0f && (nearest == nullptr || distance( guard->pos, middle ) < distance( nearest->pos, middle )) )
					nearest = guard;
			if( nearest && group.front()->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, nearest->obj, CMD_FROM_AI ) != ATTACKRESULT_NOT_POSSIBLE )
				return nearest;
		}
		else if( group.front()->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, best->obj, CMD_FROM_AI ) != ATTACKRESULT_NOT_POSSIBLE )
			return best;
		best->worth = 0.0f;
	}
	return nullptr;
}

void MaverickHelicopters::attack( const std::vector<Object *> &group, const Foe &foe, UnsignedInt now )
{
	for( Object *obj : group )
	{
		Unit &unit = unitOf( obj );
		if( now < unit.until )
			continue; // shoots rockets or drops its bomb
		const Real far_ = distance( *obj->getPosition(), foe.pos );
		if( const CommandButton *button = far_ < 400.0f ? findReadyButton( *obj->getControllingPlayer(), *obj ) : nullptr )
		{
			obj->doCommandButtonAtPosition( button, &foe.pos, CMD_FROM_AI );
			unit.until = now + (Int)((far_ / 75.0f + 3.0f) * LOGICFRAMES_PER_SECOND);
			continue;
		}
		if( obj->getAI()->getCurrentVictim() != foe.obj )
			obj->getAI()->aiAttackObject( foe.obj, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	}
}

void MaverickHelicopters::update( Player &player, const Coord3D &home, Int spendable )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Helicopters ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();

	std::vector<Object *> own;
	for( DLINK_ITERATOR<Object> it = player.getDefaultTeam()->iterate_TeamMemberList(); !it.done(); it.advance() )
	{
		Object *obj = it.cur();
		if( isHelicopter( *obj->getTemplate() ) && obj->getAI() && !obj->isEffectivelyDead() && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->isDisabled() )
			own.push_back( obj );
	}
	std::sort( own.begin(), own.end(), []( const Object *a, const Object *b ) { return a->getID() < b->getID(); } );
	std::vector<Unit> units;
	for( const Object *obj : own )
	{
		const auto old = std::find_if( m_units.begin(), m_units.end(), [obj]( const Unit &u ) { return u.id == obj->getID(); } );
		units.push_back( old != m_units.end() ? *old : Unit { obj->getID(), Guard, 0 } );
	}
	m_units.swap( units );
	if( own.empty() )
		return;

	// The damaged ones go to the airfield and stay there until they are repaired
	std::vector<Object *> airfields, groups[2];
	forEachBuilding( player, [&airfields]( Object &building )
	{
		if( building.isKindOf( KINDOF_FS_AIRFIELD ) )
			airfields.push_back( &building );
	} );
	for( Object *obj : own )
	{
		Unit &unit = unitOf( obj );
		const Real health = healthOf( obj );
		if( airfields.empty() || (unit.duty == Repair && health > REPAIRED) )
			unit.duty = unit.duty == Repair ? Guard : unit.duty;
		else if( unit.duty != Repair && health < WEAK )
		{
			unit.duty = Repair;
			unit.until = 0;
		}
		if( unit.duty == Repair )
		{
			if( now < unit.until )
				continue;
			const auto nearest = std::min_element( airfields.begin(), airfields.end(), [obj]( const Object *a, const Object *b ) { return distance( *a->getPosition(), *obj->getPosition() ) < distance( *b->getPosition(), *obj->getPosition() ); } );
			obj->getAI()->aiGetRepaired( *nearest, CMD_FROM_AI );
			unit.until = now + 60 * LOGICFRAMES_PER_SECOND;
			continue;
		}
		groups[unit.duty].push_back( obj );
		// The bomb makes a bomber of the Helix, the cannon helps against everything
		if( spendable > 800 )
			orderOwnUpgrade( player, *obj, "Bomb" );
		if( spendable > 3000 )
			orderOwnUpgrade( player, *obj, "HelixGattlingCannon" );
	}

	const Int me = player.getPlayerIndex();
	const ThingTemplate &kind = *own.front()->getTemplate();
	const Bool bomber = strstr( kind.getName().str(), "Helix" ) != nullptr;
	struct Known { const ThingTemplate *kind; Real rate, damage, range; };
	std::vector<Known> known;
	std::vector<Foe> foes;
	std::vector<Friend> friends;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->getControllingPlayer() == &player && obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->isEffectivelyDead() )
			friends.push_back( { *obj->getPosition(), (Real)obj->getTemplate()->friend_getBuildCost() } );
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || obj->isKindOf( KINDOF_UNATTACKABLE ) || player.getRelationship( obj->getTeam() ) != ENEMIES )
			continue;
		// Who shoots out of a vehicle or a building counts as a danger at its place, the turret of the Avenger as well
		const Object *inside = obj->getContainedBy();
		const Object &seen = inside ? *inside : *obj;
		if( !isKnown( &seen, me ) || (inside && !(inside->getContain() && inside->getContain()->isPassengerAllowedToFire( obj->getID() ))) )
			continue;
		const Player *owner = obj->getControllingPlayer();
		if( owner == nullptr || !owner->isPlayableSide() )
			continue;
		auto k = std::find_if( known.begin(), known.end(), [obj]( const Known &x ) { return x.kind == obj->getTemplate(); } );
		if( k == known.end() )
		{
			Known x = { obj->getTemplate() };
			Real reach;
			x.rate = damagePerSecond( kind, *x.kind, reach ) + (bomber && !x.kind->isKindOf( KINDOF_AIRCRAFT ) ? BOMB_RATE : 0.0f);
			x.damage = damagePerSecond( *x.kind, kind, x.range );
			known.push_back( x );
			k = known.end() - 1;
		}
		const Bool armed = !seen.isDisabled() && !seen.testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION );
		const Coord3D &place = *seen.getPosition();
		const Real worth = inside ? 0.0f : obj->getTemplate()->friend_getBuildCost() * importanceOf( obj, distance( place, home ) < NEAR_HOME );
		foes.push_back( { obj, place, worth, obj->getBodyModule()->getHealth(), inside ? 0.0f : k->rate, armed ? k->damage : 0.0f, k->range, seen.getShroudedStatus( me ) <= OBJECTSHROUD_PARTIAL_CLEAR } );
	}

	// The raid goes on as long as it pays, then it comes home and waits with the others for the next one
	for( const Int duty : { (Int)Raid, (Int)Guard } )
	{
		const std::vector<Object *> &group = groups[duty];
		if( group.empty() )
		{
			m_targets[duty] = INVALID_ID;
			continue;
		}
		const Foe *target = findTarget( group, foes, friends, home, duty == Raid ? FAR_AWAY : NEAR_HOME, m_targets[duty] );
		if( target == nullptr && duty == Guard && groups[Raid].empty() && group.size() >= RAID )
		{
			target = findTarget( group, foes, friends, home, FAR_AWAY, INVALID_ID );
			if( target )
			{
				for( const Object *obj : group )
					unitOf( obj ).duty = Raid;
				m_targets[Raid] = target->obj->getID();
				m_targets[Guard] = INVALID_ID;
				attack( group, *target, now );
				continue;
			}
		}
		m_targets[duty] = target ? target->obj->getID() : INVALID_ID;
		if( target )
		{
			attack( group, *target, now );
			continue;
		}
		for( size_t i = 0; i < group.size(); ++i )
		{
			Object *obj = group[i];
			unitOf( obj ).duty = Guard;
			Coord3D place = home;
			place.x += WWMath::Cos( (Real)i ) * 200.0f;
			place.y += WWMath::Sin( (Real)i ) * 200.0f;
			if( distance( *obj->getPosition(), place ) > 250.0f && obj->getAI()->getCurrentStateID() != AI_MOVE_TO )
				obj->getAI()->aiMoveToPosition( &place, CMD_FROM_AI );
		}
	}
}

void MaverickHelicopters::xfer( Xfer *xfer )
{
	Int count = (Int)m_units.size();
	xfer->xferInt( &count );
	m_units.resize( count );
	for( Unit &unit : m_units )
	{
		xfer->xferObjectID( &unit.id );
		xfer->xferInt( &unit.duty );
		xfer->xferUnsignedInt( &unit.until );
	}
	for( ObjectID &target : m_targets )
		xfer->xferObjectID( &target );
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
