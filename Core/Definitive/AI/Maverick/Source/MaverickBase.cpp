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
#include "Common/Energy.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/ScoreKeeper.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"
#include "GameLogic/Module/SupplyWarehouseDockUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "Definitive/AI/Maverick/MaverickBase.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real RADIUS = 500.0f; // the base without the supply centers further away
constexpr Real DANGER = 350.0f; // nobody builds so near to an armed enemy
constexpr Real LANE = 30.0f; // stays free between two buildings
constexpr Real SUPPLY_NEAR = 250.0f; // a center so near to a source fetches from it
constexpr Real POWER_APART = 330.0f; // between two power plants, so one strike does not take all of them
constexpr Int SPARE_POWER = 360; // from this second on there is one power plant more than needed
constexpr Real GUARDED = 1300.0f; // derricks so near get defences as well
constexpr Int TRIES = 40; // places that are looked at in one turn
constexpr Int PER_BUILDER = 5000; // one builder more for so much money that lies around
constexpr Int RICH = 3000; // so much more than the price: nobody needs to save for it any more

UnsignedInt seconds( Int s ) { return s * LOGICFRAMES_PER_SECOND; }

Int stockOf( const Object *source )
{
	static const NameKeyType key = NAMEKEY( "SupplyWarehouseDockUpdate" );
	const SupplyWarehouseDockUpdate *stock = static_cast<const SupplyWarehouseDockUpdate *>( source->findUpdateModule( key ) );
	return stock ? stock->getBoxesStored() : 0;
}

// Fetches supplies or is on the way to do so. The workers of the GLA can be both.
Bool isGathering( const Object *obj )
{
	const SupplyTruckAIInterface *truck = obj->getAI() ? obj->getAI()->getSupplyTruckAIInterface() : nullptr;
	return truck && (truck->isCurrentlyFerryingSupplies() || truck->isForcedIntoWantingState());
}

// The kind of unit with this ability that a building can order
const ThingTemplate *findUnit( const Object &factory, KindOfType kindOf )
{
	const CommandSet *commands = TheControlBar->findCommandSet( factory.getCommandSetString() );
	for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
	{
		const CommandButton *button = commands->getCommandButton( i );
		const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
		if( kind && kind->isKindOf( kindOf ) )
			return kind;
	}
	return nullptr;
}

Bool orderUnit( Object &factory, const ThingTemplate &kind )
{
	ProductionUpdateInterface *production = factory.getProductionUpdateInterface();
	return production && TheBuildAssistant->canMakeUnit( &factory, &kind ) == CANMAKE_OK && production->queueCreateUnit( &kind, production->requestUniqueUnitID() );
}

} // namespace

Role roleOf( const ThingTemplate &kind )
{
	if( kind.isKindOf( KINDOF_FS_FAKE ) )
		return Role::None;
	if( kind.isKindOf( KINDOF_COMMANDCENTER ) )
		return Role::Command;
	if( kind.isKindOf( KINDOF_FS_SUPPLY_CENTER ) )
		return Role::Supply;
	if( kind.isKindOf( KINDOF_FS_POWER ) )
		return Role::Power;
	if( kind.isKindOf( KINDOF_FS_BARRACKS ) )
		return Role::Barracks;
	if( kind.isKindOf( KINDOF_FS_WARFACTORY ) )
		return Role::Vehicles;
	if( kind.isKindOf( KINDOF_FS_AIRFIELD ) )
		return Role::Airfield;
	if( kind.isKindOf( KINDOF_FS_ADVANCED_TECH ) )
		return Role::Technology;
	if( kind.isKindOf( KINDOF_FS_SUPPLY_DROPZONE ) || kind.isKindOf( KINDOF_FS_BLACK_MARKET ) || kind.isKindOf( KINDOF_FS_INTERNET_CENTER ) )
		return Role::Income;
	if( kind.isKindOf( KINDOF_FS_SUPERWEAPON ) )
		return Role::Superweapon;
	if( kind.isKindOf( KINDOF_FS_BASE_DEFENSE ) )
		return Role::Defense;
	return Role::None;
}

void MaverickBase::begin( Player &player )
{
	m_radius = RADIUS;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->getControllingPlayer() == &player && obj->isKindOf( KINDOF_COMMANDCENTER ) )
			m_home = *obj->getPosition();
	if( m_home.x == 0.0f && m_home.y == 0.0f )
	{
		AsciiString name;
		name.format( "Player_%d_Start", player.getMpStartIndex() + 1 );
		if( const Waypoint *way = TheTerrainLogic->getWaypointByName( name ) )
			m_home = *way->getLocation();
	}
}

// Everything the base has, and what is known about the others
void MaverickBase::look( Player &player, ObjectID away )
{
	const Int me = player.getPlayerIndex();
	m_buildings.clear();
	m_builders.clear();
	m_gatherers.clear();
	m_hackers.clear();
	m_sources.clear();
	m_centers.clear();
	m_threats.clear();
	m_taken.clear();
	m_derricks.clear();
	std::fill( m_count, m_count + ROLES, 0 );
	std::fill( m_ready, m_ready + ROLES, 0 );
	m_selling = FALSE;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		if( obj->isKindOf( KINDOF_SUPPLY_SOURCE ) )
		{
			if( stockOf( obj ) > 0 && player.getRelationship( obj->getTeam() ) != ENEMIES )
				m_sources.push_back( obj );
		}
		else if( obj->getControllingPlayer() == &player )
		{
			if( obj->isKindOf( KINDOF_STRUCTURE ) )
			{
				if( obj->testStatus( OBJECT_STATUS_SOLD ) )
				{
					m_selling = TRUE;
					continue;
				}
				m_buildings.push_back( obj );
				if( obj->isKindOf( KINDOF_TECH_BUILDING ) && obj->findUpdateModule( NAMEKEY( "AutoDepositUpdate" ) ) )
					m_derricks.push_back( obj );
				if( obj->isKindOf( KINDOF_FS_INTERNET_CENTER ) && obj->getContain() )
					m_count[ (Int)Role::Hacker ] += obj->getContain()->getContainCount();
				if( ProductionUpdateInterface *production = obj->isKindOf( KINDOF_FS_BARRACKS ) ? obj->getProductionUpdateInterface() : nullptr )
					for( const ProductionEntry *entry = production->firstProduction(); entry; entry = production->nextProduction( entry ) )
						m_count[ (Int)Role::Hacker ] += entry->getProductionObject() && entry->getProductionObject()->isKindOf( KINDOF_MONEY_HACKER );
			}
			else if( obj->getAI() && !obj->isContained() && obj->getID() != away )
			{
				m_count[ (Int)Role::Hacker ] += obj->isKindOf( KINDOF_MONEY_HACKER );
				if( obj->isKindOf( KINDOF_DOZER ) && !isGathering( obj ) )
					m_builders.push_back( obj );
				else if( obj->isKindOf( KINDOF_HARVESTER ) )
					m_gatherers.push_back( obj );
				else if( obj->isKindOf( KINDOF_MONEY_HACKER ) )
					m_hackers.push_back( obj );
			}
		}
		else if( obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) && player.getRelationship( obj->getTeam() ) == ALLIES )
			m_taken.push_back( *obj->getPosition() );
		else if( obj->isKindOf( KINDOF_CAN_ATTACK ) && player.getRelationship( obj->getTeam() ) == ENEMIES && isKnown( obj, me ) && obj->getControllingPlayer() && obj->getControllingPlayer()->isPlayableSide() )
			m_threats.push_back( *obj->getPosition() );
	}
	// A center without supplies around it counts for nothing any more
	for( Object *building : m_buildings )
	{
		const Role role = roleOf( *building->getTemplate() );
		if( role == Role::None )
			continue;
		if( role == Role::Supply )
		{
			const Object *best = nullptr;
			for( const Object *source : m_sources )
				if( const Real d = distance( *source->getPosition(), *building->getPosition() ); d < SUPPLY_NEAR + building->getGeometryInfo().getBoundingCircleRadius() &&
					(best == nullptr || d < distance( *best->getPosition(), *building->getPosition() )) )
					best = source;
			if( best == nullptr )
				continue;
			m_centers.push_back( { building, best, 0 } );
		}
		++m_count[ (Int)role ];
		m_ready[ (Int)role ] += !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION );
	}
	for( const Object *unit : m_gatherers )
	{
		Center *best = nullptr;
		for( Center &center : m_centers )
			if( best == nullptr || distance( *unit->getPosition(), *center.source->getPosition() ) < distance( *unit->getPosition(), *best->source->getPosition() ) )
				best = &center;
		if( best )
			++best->gatherers;
	}
}

Bool MaverickBase::isSafe( const Coord3D &pos ) const
{
	return std::none_of( m_threats.begin(), m_threats.end(), [&pos]( const Coord3D &threat ) { return distance( threat, pos ) < DANGER; } );
}

void MaverickBase::orderGatherers( Player &player )
{
	for( Object *unit : m_gatherers )
		if( !isGathering( unit ) && !m_centers.empty() && unit->getAI()->getCurrentStateID() == AI_IDLE )
		{
			const auto nearest = std::min_element( m_centers.begin(), m_centers.end(), []( const Center &a, const Center &b ) { return a.gatherers < b.gatherers; } );
			if( !nearest->building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
				unit->getAI()->aiDock( nearest->building, CMD_FROM_PLAYER ); // only an order of a player is remembered by the gatherer
		}
	const Strategy &strategy = strategyOf( player );
	m_rescue = 0;
	// Where supplies lie side by side all gatherers count for one of the centers and the other one seems to have none. So there is a limit for all of them together.
	Int missing = (Int)m_centers.size() * strategy.gatherers - (Int)m_gatherers.size();
	for( const Center &center : m_centers )
		if( const ProductionUpdateInterface *production = center.building->getProductionUpdateInterface() )
			missing -= (Int)production->getProductionCount();
	for( Center &center : m_centers )
	{
		ProductionUpdateInterface *production = center.building->getProductionUpdateInterface();
		if( production == nullptr || center.building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || !isSafe( *center.building->getPosition() ) )
			continue;
		const ThingTemplate *kind = findUnit( *center.building, KINDOF_HARVESTER );
		if( kind && missing > 0 && center.gatherers + (Int)production->getProductionCount() < strategy.gatherers && production->getProductionCount() < 2 && orderUnit( *center.building, *kind ) )
			--missing;
		if( kind && m_gatherers.size() < 2 && production->getProductionCount() == 0 )
			m_rescue = kind->calcCostToBuild( &player ); // the troops must not take the money for this one
	}
}

void MaverickBase::orderBuilders( Player &player )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Int wanted = strategyOf( player ).builders;
	wanted += std::min<Int>( 2, player.getMoney()->countMoney() / PER_BUILDER );
	Int have = (Int)m_builders.size();
	Object *factory = nullptr;
	const ThingTemplate *kind = nullptr;
	for( Object *building : m_buildings )
	{
		ProductionUpdateInterface *production = building->getProductionUpdateInterface();
		if( production == nullptr || building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || roleOf( *building->getTemplate() ) != Role::Command )
			continue;
		const ThingTemplate *builder = findUnit( *building, KINDOF_DOZER );
		if( builder == nullptr )
			continue;
		have += production->countUnitTypeInQueue( builder );
		if( factory == nullptr && production->getProductionCount() == 0 )
		{
			factory = building;
			kind = builder;
		}
	}
	if( have >= wanted )
		return;
	if( factory )
		orderUnit( *factory, *kind );
	else if( m_builders.empty() )
		for( Object *unit : m_gatherers ) // a worker of the GLA can do both
			if( unit->isKindOf( KINDOF_DOZER ) )
			{
				unit->getAI()->aiIdle( CMD_FROM_PLAYER );
				m_builders.push_back( unit );
				break;
			}
}

Object *MaverickBase::findBuilder( const Coord3D &pos ) const
{
	Object *best = nullptr;
	for( Object *unit : m_builders )
	{
		DozerAIInterface *dozer = unit->getAI()->getDozerAIInterface();
		if( dozer == nullptr || dozer->isTaskPending( DOZER_TASK_BUILD ) )
			continue;
		if( best == nullptr || distance( pos, *unit->getPosition() ) < distance( pos, *best->getPosition() ) )
			best = unit;
	}
	return best;
}

// Who was to build it is dead, captured or was called away
void MaverickBase::continueSites()
{
	for( Object *site : m_buildings )
	{
		if( !site->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || site->testStatus( OBJECT_STATUS_RECONSTRUCTING ) )
			continue;
		const Object *builder = TheGameLogic->findObjectByID( site->getBuilderID() );
		if( builder && std::find( m_builders.begin(), m_builders.end(), builder ) != m_builders.end() )
		{
			DozerAIInterface *dozer = const_cast<Object *>( builder )->getAI()->getDozerAIInterface();
			if( dozer && dozer->isTaskPending( DOZER_TASK_BUILD ) )
				continue;
		}
		if( Object *other = isSafe( *site->getPosition() ) ? findBuilder( *site->getPosition() ) : nullptr )
			other->getAI()->aiResumeConstruction( site, CMD_FROM_AI );
	}
}

// They earn money where they stand, best in an internet center
void MaverickBase::orderHackers()
{
	for( Object *unit : m_hackers )
	{
		if( !unit->getAI()->isIdle() )
			continue;
		Object *center = nullptr;
		for( Object *building : m_buildings )
			if( building->isKindOf( KINDOF_FS_INTERNET_CENTER ) && !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && building->getContain() && building->getContain()->isValidContainerFor( unit, TRUE ) )
				center = building;
		if( center )
			unit->getAI()->aiEnter( center, CMD_FROM_AI );
		else
			unit->getAI()->aiHackInternet( CMD_FROM_AI );
	}
}

// What the builders have for this. nullptr: they do not know it or something else has to stand first
const ThingTemplate *MaverickBase::kindFor( Role role, const Player &player ) const
{
	if( role == Role::Hacker )
	{
		for( const Object *building : m_buildings )
			if( building->isKindOf( KINDOF_FS_BARRACKS ) && !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
				if( const ThingTemplate *kind = findUnit( *building, KINDOF_MONEY_HACKER ); kind && player.canBuild( kind ) )
					return kind;
		return nullptr;
	}
	const CommandSet *commands = m_builders.empty() ? nullptr : TheControlBar->findCommandSet( m_builders.front()->getCommandSetString() );
	const ThingTemplate *best = nullptr;
	for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
	{
		const CommandButton *button = commands->getCommandButton( i );
		const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT ? button->getThingTemplate() : nullptr;
		if( kind && roleOf( *kind ) == role && player.canBuild( kind ) && player.canBuildMoreOfType( kind ) && (best == nullptr || kind->friend_getBuildCost() > best->friend_getBuildCost()) )
			best = kind; // of several defences the one that costs most can shoot at everything
	}
	return best;
}

Bool MaverickBase::canHave( Role role, const Player &player ) const
{
	return TheGameLogic->getFrame() >= m_blocked[ (Int)role ] && kindFor( role, player ) != nullptr;
}

Bool MaverickBase::needsPower( Player &player )
{
	const Energy *energy = player.getEnergy();
	if( energy->getProduction() < energy->getConsumption() + 3 )
		for( Object *building : m_buildings )
			if( building->isKindOf( KINDOF_FS_POWER ) && !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && orderOwnUpgrade( player, *building, "ControlRods" ) ) // cheaper than a new one
				break;
	return energy->getProduction() < energy->getConsumption() && m_count[ (Int)Role::Power ] == m_ready[ (Int)Role::Power ] && canHave( Role::Power, player );
}

// It would take the current away from the others, so a power plant has to come first
Bool MaverickBase::takesPower( Role role, const Player &player ) const
{
	const Int energy = kindFor( role, player )->getEnergyProduction();
	return role != Role::Power && energy < 0 && player.getEnergy()->getProduction() < player.getEnergy()->getConsumption() - energy &&
		m_count[ (Int)Role::Power ] == m_ready[ (Int)Role::Power ] && canHave( Role::Power, player );
}

// What earns something, one more each minute
Role MaverickBase::chooseIncome( Player &player, UnsignedInt from, Int money, Int most )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if( needsPower( player ) )
		return Role::Power;
	if( now < from || player.getMoney()->countMoney() < money )
		return Role::None;
	most = std::min<Int>( most, 1 + (now - from) / seconds( 60 ) );
	const Bool hackers = player.getBaseSide().compareNoCase( "China" ) == 0;
	const Step steps[] = { { Role::Supply, std::min( 3, 1 + most ) }, { Role::Income, hackers ? 1 : most }, { Role::Hacker, hackers ? 2 * most : 0 } };
	for( const Step &step : steps )
		if( m_count[ (Int)step.role ] < step.count && canHave( step.role, player ) && (step.role != Role::Supply || findSource( player )) )
			return takesPower( step.role, player ) ? Role::Power : step.role;
	return Role::None;
}

// The next building. Urgent: nothing else gets money before it stands.
Role MaverickBase::choose( Player &player, Bool &urgent )
{
	const auto count = [this]( Role role ) { return m_count[ (Int)role ]; };

	urgent = TRUE;
	m_open = TRUE;
	if( needsPower( player ) )
		return Role::Power;
	if( count( Role::Supply ) == 0 && canHave( Role::Supply, player ) && findSource( player ) )
		return Role::Supply;
	if( count( Role::Command ) == 0 && canHave( Role::Command, player ) )
		return Role::Command;

	const Strategy &strategy = strategyOf( player );
	if( TheGameLogic->getFrame() > seconds( SPARE_POWER ) && canHave( Role::Power, player ) && m_count[ (Int)Role::Power ] == m_ready[ (Int)Role::Power ] )
	{
		Int most = 0;
		for( const Object *b : m_buildings )
			if( b->isKindOf( KINDOF_FS_POWER ) )
				most = std::max( most, b->getTemplate()->getEnergyProduction() );
		if( player.getEnergy()->getProduction() < player.getEnergy()->getConsumption() + most )
		{
			urgent = FALSE;
			return Role::Power; // one may be lost
		}
	}
	Int number = 0;
	for( const Step &step : strategy.steps )
	{
		if( step.count == 0 )
			break;
		const Bool opening = number++ < strategy.opening;
		if( count( step.role ) >= step.count )
			continue;
		if( step.role == Role::Supply && findSource( player ) == nullptr )
			continue;
		if( !canHave( step.role, player ) )
			continue;
		urgent = opening;
		m_open = !opening;
		return takesPower( step.role, player ) ? Role::Power : step.role;
	}
	// More factories when those that are there cannot spend the money
	urgent = FALSE;
	const Int money = player.getMoney()->countMoney();
	if( m_open && money > RICH + 2000 && count( Role::Vehicles ) < 6 && m_ready[ (Int)Role::Vehicles ] == count( Role::Vehicles ) && canHave( Role::Vehicles, player ) )
		return Role::Vehicles;
	return Role::None;
}

// Supplies for another center: near to the base, not nearer to the enemy, and nobody is there yet
const Object *MaverickBase::findSource( Player &player ) const
{
	const Object *best = nullptr;
	Coord3D enemy;
	const Bool haveEnemy = findEnemyBase( player, enemy );
	for( const Object *source : m_sources )
	{
		const Coord3D &pos = *source->getPosition();
		if( std::any_of( m_centers.begin(), m_centers.end(), [&pos]( const Center &c ) { return distance( *c.source->getPosition(), pos ) < SUPPLY_NEAR; } ) )
			continue;
		if( std::any_of( m_taken.begin(), m_taken.end(), [&pos]( const Coord3D &center ) { return distance( center, pos ) < SUPPLY_NEAR + 50.0f; } ) )
			continue; // an ally is there
		const Real d = distance( m_home, pos );
		if( (haveEnemy && d > distance( enemy, pos ) * 1.2f) || !isSafe( pos ) )
			continue;
		if( best == nullptr || d < distance( m_home, *best->getPosition() ) )
			best = source;
	}
	return best;
}

Bool MaverickBase::findPlace( const ThingTemplate &kind, Role role, Player &player, Object &builder, Coord3D &place )
{
	struct Spot { Real cost; Coord3D pos; };
	std::vector<Spot> spots;
	const Real radius = kind.getTemplateGeometryInfo().getBoundingCircleRadius();
	Coord3D enemy = m_home, toEnemy = { 0.0f, 0.0f, 0.0f };
	if( findEnemyBase( player, enemy ) )
	{
		const Real d = std::max( 1.0f, distance( m_home, enemy ) );
		toEnemy.x = (enemy.x - m_home.x) / d;
		toEnemy.y = (enemy.y - m_home.y) / d;
	}

	// The middle of the search, how far around it, and what makes a place better than another
	Coord3D middle = m_home;
	Real from = 60.0f, to = 700.0f, step = 40.0f;
	Real forward = 0.0f; // so much better is a place on the side of the enemy
	if( role == Role::Supply )
	{
		const Object *source = findSource( player );
		if( source == nullptr )
			return FALSE;
		middle = *source->getPosition();
		from = source->getGeometryInfo().getBoundingCircleRadius() + radius * 0.7f;
		to = from + 200.0f;
		step = 15.0f;
	}
	else if( role == Role::Defense )
	{
		// The place with the fewest defences around it
		Int fewest = INT_MAX;
		const auto look = [&]( const Coord3D &pos )
		{
			const Int around = (Int)std::count_if( m_buildings.begin(), m_buildings.end(), [&pos]( const Object *b ) { return roleOf( *b->getTemplate() ) == Role::Defense && distance( *b->getPosition(), pos ) < 320.0f; } );
			if( around < fewest )
			{
				fewest = around;
				middle = pos;
			}
		};
		look( m_home );
		for( const Center &center : m_centers )
			look( *center.building->getPosition() );
		for( const Object *derrick : m_derricks )
			if( distance( *derrick->getPosition(), m_home ) < GUARDED && distance( *derrick->getPosition(), m_home ) < distance( *derrick->getPosition(), enemy ) )
				look( *derrick->getPosition() );
		if( m_blind )
			middle = m_blindPlace;
		from = 80.0f;
		to = 260.0f;
		step = 30.0f;
		forward = 1.5f;
	}
	else if( role == Role::Barracks || role == Role::Vehicles )
		forward = 0.4f;
	else
		forward = -0.4f;

	for( Real r = from; r <= to; r += step )
	{
		const Int sides = std::max( 8, (Int)(2.0f * PI * r / std::max( step, 30.0f )) );
		for( Int i = 0; i < sides; ++i )
		{
			const Real angle = i * (2.0f * PI / sides);
			Spot spot = { r, middle };
			const Real x = WWMath::Cos( angle ) * r, y = WWMath::Sin( angle ) * r;
			spot.pos.x += x;
			spot.pos.y += y;
			spot.pos.z = 0.0f;
			spot.cost -= forward * (x * toEnemy.x + y * toEnemy.y);
			if( role == Role::Supply )
				spot.cost += 0.15f * distance( spot.pos, m_home );
			if( role == Role::Power )
				for( const Object *b : m_buildings )
					if( b->isKindOf( KINDOF_FS_POWER ) )
						spot.cost += 2.0f * std::max( 0.0f, POWER_APART - distance( *b->getPosition(), spot.pos ) );
			spots.push_back( spot );
		}
	}
	std::stable_sort( spots.begin(), spots.end(), []( const Spot &a, const Spot &b ) { return a.cost < b.cost; } );

	const Real lane = role == Role::Defense || role == Role::Supply ? 10.0f : LANE;
	const Real angle = kind.getPlacementViewAngle();
	Int looked = 0;
	Bool found = FALSE;
	for( ; m_tried < (Int)spots.size() && looked < TRIES && !found; ++m_tried )
	{
		Coord3D &pos = spots[m_tried].pos;
		if( std::any_of( m_buildings.begin(), m_buildings.end(), [&]( const Object *b ) { return distance( *b->getPosition(), pos ) < radius + b->getGeometryInfo().getBoundingCircleRadius() + lane; } ) )
			continue;
		if( role != Role::Supply && std::any_of( m_centers.begin(), m_centers.end(), [&]( const Center &c ) { return distanceToWay( pos, *c.building->getPosition(), *c.source->getPosition() ) < radius + 40.0f; } ) )
			continue;
		if( role != Role::Supply && std::any_of( m_sources.begin(), m_sources.end(), [&]( const Object *s ) { return distance( *s->getPosition(), pos ) < radius + 120.0f; } ) )
			continue; // a supply center belongs there
		++looked;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
		if( isSafe( pos ) && TheBuildAssistant->isLocationLegalToBuild( &pos, &kind, angle, BuildAssistant::CLEAR_PATH | BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP, &builder, &player ) == LBC_OK )
		{
			place = pos;
			found = TRUE;
		}
	}
	TheTerrainVisual->removeAllBibs(); // the search paints them onto the ground
	if( !found && m_tried >= (Int)spots.size() )
	{
		m_tried = 0;
		m_blocked[ (Int)role ] = TheGameLogic->getFrame() + seconds( role == Role::Supply ? 120 : 60 );
	}
	return found;
}

// Who has lost the last supply center or the command center and cannot pay for a new one sells what is missed least, before nothing comes in any more
void MaverickBase::sellFor( Int missing, const Player &player )
{
	struct Offer { Int rank, value; Object *building; };
	std::vector<Offer> offers;
	Int seen[ROLES] = {};
	for( Object *building : m_buildings )
	{
		const Role role = roleOf( *building->getTemplate() );
		const ThingTemplate &kind = *building->getTemplate();
		if( role == Role::None || building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || building->isKindOf( KINDOF_REBUILD_HOLE ) )
			continue;
		const Bool isFirst = seen[ (Int)role ]++ == 0;
		Int rank = -1;
		switch( role )
		{
			case Role::Superweapon: case Role::Technology: case Role::Airfield: rank = 0; break;
			case Role::Barracks: case Role::Vehicles: rank = isFirst ? 4 : 1; break;
			case Role::Power: rank = isFirst ? -1 : 2; break;
			case Role::Defense: rank = 3; break;
			default: break;
		}
		if( rank >= 0 )
			offers.push_back( { rank, kind.getRefundValue() ? kind.getRefundValue() : REAL_TO_INT( kind.calcCostToBuild( &player ) * TheGlobalData->m_sellPercentage ), building } );
	}
	std::stable_sort( offers.begin(), offers.end(), []( const Offer &a, const Offer &b ) { return a.rank < b.rank; } );
	size_t count = 0;
	for( ; count < offers.size() && missing > 0; ++count )
		missing -= offers[count].value;
	if( missing > 0 )
		return;
	// What is not needed after all stays, the more important buildings first
	for( size_t i = count; i-- > 0; )
	{
		if( missing + offers[i].value <= 0 )
			missing += offers[i].value;
		else
			TheBuildAssistant->sellObject( offers[i].building );
	}
}

void MaverickBase::update( Player &player, ObjectID away )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Base ) )
		return;
	look( player, away );
	m_share = strategyOf( player ).shareOfBase;
	const Int earned = player.getScoreKeeper()->getTotalMoneyEarned();
	addIncome( earned - m_earned );
	m_earned = earned;
	m_reserve = 0;
	if( !player.getCanBuildBase() )
		return;
	continueSites();
	orderHackers();
	orderBuilders( player );
	Bool urgent = FALSE;
	const Role role = choose( player, urgent );
	orderGatherers( player );
	// Supplies are used up there, the building still brings something
	for( Object *building : m_buildings )
		if( roleOf( *building->getTemplate() ) == Role::Supply && !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !m_centers.empty() && m_ready[ (Int)Role::Supply ] > 0 && m_gatherers.size() > 0 &&
			std::none_of( m_centers.begin(), m_centers.end(), [building]( const Center &c ) { return c.building == building; } ) )
		{
			TheBuildAssistant->sellObject( building );
			break;
		}

	want( role );
	const Int money = player.getMoney()->countMoney();
	m_reserve = m_rescue;
	if( m_rescue > money )
	{
		if( m_gatherers.empty() && m_count[ (Int)Role::Income ] == 0 && !m_selling )
			sellFor( m_rescue - money, player );
		return;
	}
	const ThingTemplate *kind = role == Role::None ? nullptr : kindFor( role, player );
	if( kind == nullptr )
	{
		m_savings = std::min<Real>( m_savings, 2000.0f );
		return;
	}
	const Int price = kind->calcCostToBuild( &player );
	m_savings = std::min<Real>( m_savings, price );
	m_reserve += urgent ? price : (Int)m_savings;
	if( money < price )
	{
		if( urgent && m_open && m_count[ (Int)Role::Income ] == 0 && !m_selling && (role == Role::Supply || role == Role::Command) )
			sellFor( price - money, player );
		return;
	}
	if( !urgent && (Int)m_savings < price && money < price + RICH )
		return;
	if( build( role, player ) )
	{
		m_savings = std::max( 0.0f, m_savings - price );
		if( role != Role::Hacker )
			m_reserve = m_rescue;
	}
}

// Another building than before: the search for a place begins anew
void MaverickBase::want( Role role )
{
	if( m_wanted == (Int)role )
		return;
	m_wanted = (Int)role;
	m_tried = 0;
}

void MaverickBase::help( Player &player, UnsignedInt from, Int money, Int most )
{
	if( !isTurn( m_next, LOGICFRAMES_PER_SECOND, player, Part::Base ) )
		return;
	if( m_radius == 0.0f )
		begin( player );
	look( player, INVALID_ID );
	m_reserve = 0;
	if( !player.getCanBuildBase() )
		return;
	orderHackers();
	const Role role = chooseIncome( player, from, money, most );
	orderGatherers( player );
	want( role );
	m_reserve = m_rescue;
	const ThingTemplate *kind = role == Role::None ? nullptr : kindFor( role, player );
	if( kind && player.getMoney()->countMoney() >= std::max( m_rescue, kind->calcCostToBuild( &player ) ) )
		build( role, player );
}

// Sends a builder, or orders a hacker. The search for a place goes on in the next turn.
Bool MaverickBase::build( Role role, Player &player )
{
	const ThingTemplate *kind = kindFor( role, player );
	if( role == Role::Hacker )
	{
		for( Object *building : m_buildings )
			if( building->isKindOf( KINDOF_FS_BARRACKS ) && !building->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && building->getProductionUpdateInterface()->getProductionCount() < 2 && orderUnit( *building, *kind ) )
				return TRUE;
		return FALSE;
	}
	Object *builder = findBuilder( m_home );
	Coord3D place;
	if( builder == nullptr || !findPlace( *kind, role, player, *builder, place ) )
		return FALSE;
	builder = findBuilder( place );
	const Bool begun = TheBuildAssistant->canMakeUnit( builder, kind ) == CANMAKE_OK && TheBuildAssistant->buildObjectNow( builder, kind, &place, kind->getPlacementViewAngle(), &player );
	if( !begun )
		m_blocked[ (Int)role ] = TheGameLogic->getFrame() + seconds( 10 );
	m_tried = 0;
	return begun;
}

void MaverickBase::xfer( Xfer *xfer )
{
	xfer->xferCoord3D( &m_home );
	xfer->xferReal( &m_radius );
	xfer->xferReal( &m_savings );
	xfer->xferReal( &m_share );
	xfer->xferInt( &m_reserve );
	xfer->xferInt( &m_earned );
	xfer->xferInt( &m_wanted );
	xfer->xferInt( &m_tried );
	for( UnsignedInt &until : m_blocked )
		xfer->xferUnsignedInt( &until );
	xfer->xferUnsignedInt( &m_next );
	xfer->xferBool( &m_open );
}

} // namespace AI
} // namespace Definitive
