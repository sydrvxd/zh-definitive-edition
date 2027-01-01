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
constexpr Int KEEP = 3000; // this money stays for what the mod has planned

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

Bool isSoldier( const ThingTemplate &kind )
{
	return kind.isKindOf( KINDOF_CAN_ATTACK ) && !kind.isKindOf( KINDOF_AIRCRAFT ) && !kind.isKindOf( KINDOF_DOZER ) && !kind.isKindOf( KINDOF_HARVESTER ) && !kind.isKindOf( KINDOF_HERO );
}

} // namespace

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

void MaverickProduction::update( Player &player )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if( isTurn( m_nextLook, 2 * LOGICFRAMES_PER_SECOND, player, Part::Production ) )
		look( player, now );
	if( now < m_next || !player.getCanBuildUnits() )
		return;
	m_next = now + LOGICFRAMES_PER_SECOND;
	if( (Int)player.getMoney()->countMoney() < KEEP || now < strategyOf( player ).ordersFrom )
		return;

	for( BuildListInfo *info = player.getBuildList(); info; info = info->getNext() )
	{
		Object *factory = TheGameLogic->findObjectByID( info->getObjectID() );
		if( factory == nullptr || factory->getControllingPlayer() != &player || factory->isKindOf( KINDOF_FS_AIRFIELD ) || factory->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || factory->testStatus( OBJECT_STATUS_SOLD ) )
			continue;
		ProductionUpdateInterface *production = factory->getProductionUpdateInterface();
		const CommandSet *commands = production && production->getProductionCount() == 0 ? TheControlBar->findCommandSet( factory->getCommandSetString() ) : nullptr;
		if( commands == nullptr )
			continue;
		const ThingTemplate *choice = nullptr;
		Real best = 0.0f;
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
			if( kind == nullptr || !isSoldier( *kind ) || production->canQueueCreateUnit( kind ) != CANMAKE_OK || TheBuildAssistant->canMakeUnit( factory, kind ) != CANMAKE_OK )
				continue;
			const Real v = value( *kind, player );
			if( v > best )
			{
				best = v;
				choice = kind;
			}
		}
		if( choice && production->queueCreateUnit( choice, production->requestUniqueUnitID() ) && (Int)player.getMoney()->countMoney() < KEEP )
			return;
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
