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
#include "Common/BuildAssistant.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/Armor.h"
#include "GameLogic/ArmorSet.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/ActiveBody.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/WeaponSet.h"
#include "Definitive/AI/Maverick/MaverickHelicopters.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr UnsignedInt MEMORY = 150; // seconds
constexpr Real POOR = 0.6f; // a unit that is so much worse than the best one that can be built
constexpr Int HELICOPTERS = 3; // that are built in turn with the jets
constexpr Real IN_TURN = 1000.0f; // comes before everything of the army
constexpr Real MIXTURE = 2.0f; // so much less the next unit of a kind is worth when the whole army already consists of it
constexpr Int PLENTY = 2500; // is only ordered with so much money

Real healthOf( const ThingTemplate &kind )
{
	const ModuleInfo &modules = kind.getBehaviorModuleInfo();
	for( Int i = 0; i < modules.getCount(); ++i )
		if( const ActiveBodyModuleData *body = dynamic_cast<const ActiveBodyModuleData *>( modules.getNthData( i ) ) )
			return std::max( 1.0f, body->m_maxHealth );
	return 100.0f;
}

Bool hurts( DamageType type )
{
	switch( type )
	{
		case DAMAGE_HEALING: case DAMAGE_WATER: case DAMAGE_DEPLOY: case DAMAGE_SURRENDER: case DAMAGE_HACK: case DAMAGE_KILLPILOT: case DAMAGE_PENALTY:
		case DAMAGE_DISARM: case DAMAGE_HAZARD_CLEANUP: case DAMAGE_SUBDUAL_MISSILE: case DAMAGE_SUBDUAL_VEHICLE: case DAMAGE_SUBDUAL_BUILDING:
		case DAMAGE_SUBDUAL_UNRESISTABLE: case DAMAGE_KILL_GARRISONED: case DAMAGE_STATUS:
			return FALSE;
		default:
			return TRUE;
	}
}

Bool isSoldier( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_CAN_ATTACK ) && !kind.isKindOf( KINDOF_AIRCRAFT ) && !kind.isKindOf( KINDOF_DOZER ) && !kind.isKindOf( KINDOF_HARVESTER ) && !kind.isKindOf( KINDOF_HERO );
}

Bool isJet( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_CAN_ATTACK ) && kind.isKindOf( KINDOF_AIRCRAFT ) && !kind.isKindOf( KINDOF_HARVESTER ) && !kind.isKindOf( KINDOF_PRODUCED_AT_HELIPAD );
}

// The own troops by kinds
struct Stock
{
	struct Kind { const ThingTemplate *kind; Int count; };
	std::vector<Kind> kinds;
	Real soldiers = 1000.0f; // what all of them have cost

	explicit Stock( const Player &player )
	{
		for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		{
			const ThingTemplate *kind = obj->getTemplate();
			if( obj->getControllingPlayer() != &player || obj->isEffectivelyDead() || !(isSoldier( *kind ) || isJet( *kind ) || isHelicopter( *kind )) )
				continue;
			if( !isJet( *kind ) )
				soldiers += kind->friend_getBuildCost();
			const auto known = std::find_if( kinds.begin(), kinds.end(), [kind]( const Kind &k ) { return k.kind->isEquivalentTo( kind ); } );
			if( known == kinds.end() )
				kinds.push_back( { kind, 1 } );
			else
				++known->count;
		}
	}
	Int count( const ThingTemplate &kind ) const
	{
		const auto known = std::find_if( kinds.begin(), kinds.end(), [&kind]( const Kind &k ) { return k.kind->isEquivalentTo( &kind ); } );
		return known == kinds.end() ? 0 : known->count;
	}
};

} // namespace

// Damage per second of the best weapon against the other kind, and how far it reaches
Real damagePerSecond( const ThingTemplate &from, const ThingTemplate &to, Real &range )
{
	range = 0.0f;
	const WeaponTemplateSetVector &sets = from.getWeaponTemplateSets();
	if( sets.empty() )
		return 0.0f;
	ArmorSetFlags none;
	none.clear();
	const ArmorTemplateSet *armorSet = to.findArmorTemplateSet( none );
	const ArmorTemplate *armor = armorSet ? armorSet->getArmorTemplate() : nullptr;
	const Int needed = to.isKindOf( KINDOF_AIRCRAFT ) ? WEAPON_ANTI_AIRBORNE_VEHICLE : WEAPON_ANTI_GROUND;
	WeaponBonus bonus;
	Real best = 0.0f;
	for( Int slot = 0; slot < WEAPONSLOT_COUNT; ++slot )
	{
		const WeaponTemplate *weapon = sets[0].getNth( (WeaponSlotType)slot );
		if( weapon == nullptr || (weapon->getAntiMask() & needed) == 0 || !hurts( weapon->getDamageType() ) || weapon->getDamageDealtAtSelfPosition() )
			continue;
		Real damage = weapon->getPrimaryDamage( bonus );
		if( armor )
			damage = armor->adjustDamage( weapon->getDamageType(), damage );
		damage = std::min( damage, healthOf( to ) );
		if( to.isKindOf( KINDOF_INFANTRY ) )
			damage *= std::min( 3.0f, 1.0f + weapon->getPrimaryDamageRadius( bonus ) / 25.0f ); // it stands close together
		const Int shots = std::max( 1, weapon->getClipSize() );
		const Int frames = std::max( (Int)LOGICFRAMES_PER_SECOND / 6, weapon->getDelayBetweenShots( bonus ) ) * shots + weapon->getClipReloadTime( bonus );
		const Real rate = damage * shots * LOGICFRAMES_PER_SECOND / std::max( 1, frames );
		if( rate > best )
		{
			best = rate;
			range = weapon->getUnmodifiedAttackRange();
		}
	}
	return best;
}

Real loadOfWeapons( const ThingTemplate &from, const ThingTemplate &to )
{
	const WeaponTemplateSetVector &sets = from.getWeaponTemplateSets();
	const WeaponTemplate *weapon = sets.empty() ? nullptr : sets[0].getNth( PRIMARY_WEAPON );
	if( weapon == nullptr || (weapon->getAntiMask() & (to.isKindOf( KINDOF_AIRCRAFT ) ? WEAPON_ANTI_AIRBORNE_VEHICLE : WEAPON_ANTI_GROUND)) == 0 )
		return 0.0f;
	ArmorSetFlags none;
	none.clear();
	const ArmorTemplateSet *armorSet = to.findArmorTemplateSet( none );
	const ArmorTemplate *armor = armorSet ? armorSet->getArmorTemplate() : nullptr;
	WeaponBonus bonus;
	Real damage = weapon->getPrimaryDamage( bonus );
	if( armor )
		damage = armor->adjustDamage( weapon->getDamageType(), damage );
	return damage * std::max( 1, weapon->getClipSize() );
}

void MaverickProduction::look( const Player &player, UnsignedInt now )
{
	const Int me = player.getPlayerIndex();
	m_seen.erase( std::remove_if( m_seen.begin(), m_seen.end(), [now]( const Seen &s )
	{
		const Object *obj = TheGameLogic->findObjectByID( s.id );
		return obj == nullptr || obj->isEffectivelyDead() || now - s.frame > MEMORY * LOGICFRAMES_PER_SECOND;
	} ), m_seen.end() );
	std::sort( m_seen.begin(), m_seen.end(), []( const Seen &a, const Seen &b ) { return a.id < b.id; } );
	const size_t old = m_seen.size();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( !obj->isKindOf( KINDOF_CAN_ATTACK ) || obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || player.getRelationship( obj->getTeam() ) != ENEMIES )
			continue;
		const Player *owner = obj->getControllingPlayer();
		if( owner == nullptr || !owner->isPlayableSide() || !isKnown( obj, me ) )
			continue;
		const auto known = std::lower_bound( m_seen.begin(), m_seen.begin() + old, obj->getID(), []( const Seen &s, ObjectID id ) { return s.id < id; } );
		if( known != m_seen.begin() + old && known->id == obj->getID() )
			known->frame = now;
		else
			m_seen.push_back( { obj->getID(), now, obj->getTemplate() } );
	}
}

// How well a unit does for its price against the mixture of enemies that was seen. An army of n units is worth n * sqrt( damage it does / damage it takes ).
Real MaverickProduction::value( const ThingTemplate &kind, const Player &player ) const
{
	std::vector<std::pair<const ThingTemplate *, Int>> kinds;
	for( const Seen &s : m_seen )
	{
		const auto it = std::find_if( kinds.begin(), kinds.end(), [&s]( const auto &k ) { return k.first == s.kind; } );
		if( it == kinds.end() )
			kinds.push_back( { s.kind, 1 } );
		else
			++it->second;
	}
	const Real health = healthOf( kind );
	const Real cost = std::max( 50, kind.calcCostToBuild( &player ) );
	Real done = 0.0f, taken = 0.0f, reach = 0.0f;
	for( const auto &[enemy, count] : kinds )
	{
		Real ours, theirs;
		const Real price = std::max( 100, enemy->friend_getBuildCost() );
		const Real attack = damagePerSecond( kind, *enemy, ours ), answer = damagePerSecond( *enemy, kind, theirs );
		done += count * price * attack / healthOf( *enemy );
		taken += count * answer * std::clamp( WWMath::Div_Safe( theirs, ours, 1.0f ), 0.4f, 1.5f ) / health;
		reach += count * 20.0f / health; // nothing is quite safe
	}
	if( kinds.empty() )
	{
		// Nothing seen yet: what is good against our own kind
		Real range;
		done = damagePerSecond( kind, kind, range );
		taken = 100.0f / health;
	}
	return done <= 0.0f ? 0.0f : WWMath::Sqrtf( done / std::max( taken, reach ) ) / cost * experienceWith( kind );
}

void MaverickProduction::update( Player &player, Int keep, Int from, Bool ownBase )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if( isTurn( m_nextLook, 2 * LOGICFRAMES_PER_SECOND, player, Part::Production ) )
		look( player, now );
	if( now < m_next || (!ownBase && now < strategyOf( player ).ordersFrom) || !player.getCanBuildUnits() )
		return;
	m_next = now + LOGICFRAMES_PER_SECOND;
	const Int money = player.getMoney()->countMoney();
	if( money < keep + from )
		return;

	const Stock stock( player );
	std::vector<std::pair<const ThingTemplate *, Real>> values;
	const auto valueOf = [&]( const ThingTemplate &kind )
	{
		const auto known = std::find_if( values.begin(), values.end(), [&kind]( const auto &v ) { return v.first == &kind; } );
		if( known != values.end() )
			return known->second;
		Real v = value( kind, player );
		if( isJet( kind ) ) // all kinds in turn, they are good at different targets
			v = 1.0f / (1.0f + stock.count( kind ));
		else if( ownBase ) // and the army is a mixture
			v /= 1.0f + MIXTURE * stock.count( kind ) * kind.friend_getBuildCost() / stock.soldiers;
		values.push_back( { &kind, v } );
		return v;
	};
	struct Order { Object *factory; const ThingTemplate *kind; Real value; };
	std::vector<Order> orders;
	Real most = 0.0f;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
	{
		const Bool airfield = factory.isKindOf( KINDOF_FS_AIRFIELD );
		if( airfield && !ownBase )
			return;
		const CommandSet *commands = production.getProductionCount() == 0 ? TheControlBar->findCommandSet( factory.getCommandSetString() ) : nullptr;
		Order order = { &factory, nullptr, 0.0f };
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
			if( kind == nullptr || !(airfield ? isJet( *kind ) || isHelicopter( *kind ) : isSoldier( *kind )) || production.canQueueCreateUnit( kind ) != CANMAKE_OK || !player.canBuild( kind ) )
				continue;
			Real v = valueOf( *kind );
			if( isJet( *kind ) )
				v *= IN_TURN; // the places for them are few
			else if( isHelicopter( *kind ) && stock.count( *kind ) < HELICOPTERS )
				v = IN_TURN / (1.0f + stock.count( *kind ));
			if( v > order.value )
			{
				order.value = v;
				order.kind = kind;
			}
		}
		if( order.value < 1.0f ) // one of the army
			most = std::max( most, order.value );
		if( order.kind )
			orders.push_back( order );
	} );
	std::stable_sort( orders.begin(), orders.end(), []( const Order &a, const Order &b ) { return a.value > b.value; } );
	for( const Order &order : orders )
	{
		const Int left = player.getMoney()->countMoney() - keep;
		// A factory with nothing good waits, so that the money goes to those that have
		if( left < order.kind->calcCostToBuild( &player ) || (order.value < most * POOR && left < PLENTY) )
			continue;
		ProductionUpdateInterface *production = order.factory->getProductionUpdateInterface();
		if( TheBuildAssistant->canMakeUnit( order.factory, order.kind ) == CANMAKE_OK )
			production->queueCreateUnit( order.kind, production->requestUniqueUnitID() );
	}
}

void MaverickProduction::xfer( Xfer *xfer )
{
	Int count = (Int)m_seen.size();
	xfer->xferInt( &count );
	m_seen.resize( count );
	for( Seen &s : m_seen )
	{
		AsciiString name = s.kind ? s.kind->getName() : AsciiString::TheEmptyString;
		xfer->xferObjectID( &s.id );
		xfer->xferUnsignedInt( &s.frame );
		xfer->xferAsciiString( &name );
		if( xfer->getXferMode() == XFER_LOAD )
			s.kind = TheThingFactory->findTemplate( name );
	}
	xfer->xferUnsignedInt( &m_nextLook );
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
