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
#include "Common/ActionManager.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BehaviorModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "Definitive/AI/Maverick/MaverickPowers.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

enum class Use { None, Strike, Troops, Repair, Cheer, Steal, Look, Hide, Self, Plan };

Use useOf( SpecialPowerType type )
{
	switch( type )
	{
		case SPECIAL_DAISY_CUTTER: case AIRF_SPECIAL_DAISY_CUTTER:
		case SPECIAL_CARPET_BOMB: case SPECIAL_CHINA_CARPET_BOMB: case EARLY_SPECIAL_CHINA_CARPET_BOMB: case AIRF_SPECIAL_CARPET_BOMB:
		case SPECIAL_ARTILLERY_BARRAGE: case SPECIAL_NAPALM_STRIKE: case SPECIAL_ANTHRAX_BOMB: case SPECIAL_EMP_PULSE:
		case SPECIAL_A10_THUNDERBOLT_STRIKE: case AIRF_SPECIAL_A10_THUNDERBOLT_STRIKE: case SPECIAL_SPECTRE_GUNSHIP: case AIRF_SPECIAL_SPECTRE_GUNSHIP:
		case SPECIAL_NEUTRON_MISSILE: case NUKE_SPECIAL_NEUTRON_MISSILE: case SUPW_SPECIAL_NEUTRON_MISSILE: case SPECIAL_SCUD_STORM: case SUPR_SPECIAL_CRUISE_MISSILE:
		case SPECIAL_PARTICLE_UPLINK_CANNON: case SUPW_SPECIAL_PARTICLE_UPLINK_CANNON: case LAZR_SPECIAL_PARTICLE_UPLINK_CANNON:
		case NUKE_SPECIAL_CLUSTER_MINES: case SPECIAL_CLUSTER_MINES:
			return Use::Strike;
		case SPECIAL_AMBUSH: case SPECIAL_TANK_PARADROP: case SPECIAL_PARADROP_AMERICA: case INFA_SPECIAL_PARADROP_AMERICA:
			return Use::Troops;
		case SPECIAL_REPAIR_VEHICLES: case EARLY_SPECIAL_REPAIR_VEHICLES:
			return Use::Repair;
		case SPECIAL_FRENZY: case EARLY_SPECIAL_FRENZY:
			return Use::Cheer;
		case SPECIAL_CASH_HACK:
			return Use::Steal;
		case SPECIAL_SPY_DRONE: case SPECIAL_SPY_SATELLITE:
			return Use::Look;
		case SPECIAL_GPS_SCRAMBLER: case SLTH_SPECIAL_GPS_SCRAMBLER:
			return Use::Hide;
		case SPECIAL_CIA_INTELLIGENCE:
			return Use::Self;
		case SPECIAL_CHANGE_BATTLE_PLANS:
			return Use::Plan;
		default:
			return Use::None;
	}
}

struct Thing { Object *obj; Coord3D pos; Real cost; };

// The place in the middle of one of these things around which most of them are
Bool findCrowd( const std::vector<Thing> &things, Real radius, Real atLeast, Coord3D &pos )
{
	Real most = 0.0f;
	for( const Thing &a : things )
	{
		Real sum = 0.0f;
		for( const Thing &b : things )
			if( distance( a.pos, b.pos ) < radius )
				sum += b.cost;
		if( sum > most )
		{
			most = sum;
			pos = a.pos;
		}
	}
	return most >= atLeast;
}

} // namespace

void MaverickPowers::update( Player &player )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Powers ) )
		return;
	struct Ready { Object *from; SpecialPowerModuleInterface *power; const CommandButton *button; Use use; };
	std::vector<Ready> ready;
	forEachBuilding( player, [&]( Object &building )
	{
		const CommandSet *commands = TheControlBar->findCommandSet( building.getCommandSetString() );
		for( BehaviorModule **module = commands && !building.isDisabled() ? building.getBehaviorModules() : nullptr; module && *module; ++module )
		{
			SpecialPowerModuleInterface *power = (*module)->getSpecialPower();
			if( power == nullptr || !power->isReady() || power->isScriptOnly() )
				continue;
			const SpecialPowerTemplate *kind = power->getSpecialPowerTemplate();
			const Use use = useOf( kind->getSpecialPowerType() );
			if( use == Use::None || (use == Use::Plan && m_planned == building.getID()) || (power->getRequiredScience() != SCIENCE_INVALID && !player.hasScience( power->getRequiredScience() )) )
				continue;
			for( Int i = 0; i < MAX_COMMANDS_PER_SET; ++i )
				if( const CommandButton *button = commands->getCommandButton( i ); button && button->getSpecialPowerTemplate() == kind &&
					(!BitIsSet( button->getOptions(), NEED_UPGRADE ) || (button->getUpgradeTemplate() && player.hasUpgradeComplete( button->getUpgradeTemplate() ))) )
				{
					ready.push_back( { &building, power, button, use } );
					break;
				}
		}
	} );
	if( ready.empty() )
		return;

	const Int me = player.getPlayerIndex();
	std::vector<Thing> troops, damaged, fighting, buildings, defenses;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		const Real cost = obj->getTemplate()->friend_getBuildCost();
		if( obj->getControllingPlayer() == &player )
		{
			if( obj->isKindOf( KINDOF_STRUCTURE ) || !obj->isKindOf( KINDOF_CAN_ATTACK ) || obj->isKindOf( KINDOF_AIRCRAFT ) )
				continue;
			troops.push_back( { obj, *obj->getPosition(), cost } );
			if( obj->isKindOf( KINDOF_VEHICLE ) && healthOf( obj ) < 0.8f )
				damaged.push_back( { obj, *obj->getPosition(), cost * (1.0f - healthOf( obj )) } );
			if( obj->getAI() && obj->getAI()->isAttacking() )
				fighting.push_back( { obj, *obj->getPosition(), cost } );
		}
		else if( obj->isKindOf( KINDOF_STRUCTURE ) && player.getRelationship( obj->getTeam() ) == ENEMIES && obj->getControllingPlayer() && obj->getControllingPlayer()->isPlayableSide() && isKnown( obj, me ) )
			(obj->isKindOf( KINDOF_CAN_ATTACK ) ? defenses : buildings).push_back( { obj, *obj->getPosition(), cost } );
	}
	Player *const shooter = findNextShooter( player );
	Player *enemy = shooter ? shooter : player.getCurrentEnemy();

	for( const Ready &r : ready )
	{
		const SpecialPowerTemplate *kind = r.power->getSpecialPowerTemplate();
		const Real radius = std::max( 50.0f, kind->getRadiusCursorRadius() );
		const UnsignedInt options = r.button->getOptions() | COMMAND_FIRED_BY_SCRIPT;
		Coord3D pos;
		switch( r.use )
		{
			case Use::Strike:
				if( enemy && player.computeSuperweaponTarget( kind, &pos, enemy->getPlayerIndex(), radius ) && pos.lengthSqr() > 0.0f )
				{
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
					return; // the next one sees what this one has hit
				}
				break;
			case Use::Troops:
			{
				// The best building that nothing defends
				Real best = 0.0f;
				for( const Thing &b : buildings )
				{
					const Int guards = (Int)std::count_if( defenses.begin(), defenses.end(), [&b]( const Thing &d ) { return distance( d.pos, b.pos ) < 300.0f; } );
					const Real worth = b.cost * (b.obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) || b.obj->isKindOf( KINDOF_FS_FACTORY ) ? 1.5f : 1.0f) / (1.0f + 2.0f * guards);
					if( worth > best )
					{
						best = worth;
						pos = b.pos;
						pos.x += b.obj->getGeometryInfo().getBoundingCircleRadius() + 40.0f;
					}
				}
				if( best > 0.0f )
				{
					pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
				}
				break;
			}
			case Use::Repair:
				if( findCrowd( damaged, radius, 1200.0f, pos ) )
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
				break;
			case Use::Cheer:
				if( findCrowd( fighting, radius, 3000.0f, pos ) )
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
				break;
			case Use::Hide:
				if( findCrowd( fighting, radius, 2500.0f, pos ) )
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
				break;
			case Use::Steal:
				for( const Thing &b : buildings )
					if( b.obj->getControllingPlayer()->getMoney()->countMoney() >= 1000 && TheActionManager->canDoSpecialPowerAtObject( r.from, b.obj, CMD_FROM_AI, kind, options, FALSE ) )
					{
						r.power->doSpecialPowerAtObject( b.obj, options );
						break;
					}
				break;
			case Use::Look:
				if( findEnemyBase( player, pos ) )
					r.power->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
				break;
			case Use::Self:
				r.power->doSpecialPower( options );
				break;
			case Use::Plan:
				r.power->doSpecialPower( options ); // the first of the three buttons: bombardment, all units do more damage
				m_planned = r.from->getID();
				break;
			default:
				break;
		}
	}
}

void MaverickPowers::xfer( Xfer *xfer )
{
	xfer->xferUnsignedInt( &m_next );
	xfer->xferObjectID( &m_planned );
}

} // namespace AI
} // namespace Definitive
