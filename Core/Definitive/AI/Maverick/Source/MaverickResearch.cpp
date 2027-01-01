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
#include "Common/Player.h"
#include "Common/PlayerTemplate.h"
#include "Common/Science.h"
#include "Common/ScoreKeeper.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

namespace
{

constexpr Real SHARE = 0.12f; // of the income goes into upgrades
constexpr Real FUTURE = 2.0f; // the units that are still to come count as well

// By so much an upgrade makes the units better whose name contains one of these parts
struct Gain { const char *upgrade; Real part; const char *units[5]; };
const Gain s_gains[] =
{
	{ "AmericaTOWMissile", 0.35f, { "VehicleHumvee" } },
	{ "AmericaCompositeArmor", 0.25f, { "TankCrusader", "TankPaladin" } },
	{ "AmericaLaserMissiles", 0.25f, { "JetRaptor", "JetStealthFighter" } },
	{ "AmericaCountermeasures", 0.25f, { "Jet", "Comanche" } },
	{ "AmericaBunkerBusters", 0.05f, { "JetStealthFighter" } },
	{ "ComancheRocketPods", 0.40f, { "Comanche" } },
	{ "AmericaAdvancedTraining", 0.10f, { "America" } },
	{ "AmericaRangerFlashBangGrenade", 0.30f, { "InfantryRanger" } },
	{ "AmericaSentryDroneGun", 0.60f, { "SentryDrone" } },
	{ "AmericaSupplyLines", 0.25f, { "Chinook" } },
	{ "ChinaChainGuns", 0.25f, { "TankGattling", "MiniGunner" } },
	{ "ChinaBlackNapalm", 0.25f, { "TankDragon", "InfernoCannon", "JetMIG" } },
	{ "ChinaTacticalNukeMig", 0.50f, { "JetMIG" } },
	{ "ChinaAircraftArmor", 0.25f, { "JetMIG", "Helix" } },
	{ "Nationalism", 0.20f, { "TankBattleMaster", "Redguard", "MiniGunner", "TankHunter" } },
	{ "Fanaticism", 0.20f, { "TankBattleMaster", "Redguard", "MiniGunner", "TankHunter" } },
	{ "UraniumShells", 0.25f, { "TankBattleMaster", "TankOverlord", "TankEmperor" } },
	{ "ChinaNuclearTanks", 0.20f, { "TankBattleMaster", "TankOverlord", "TankEmperor" } },
	{ "ChinaTankAutoLoader", 0.25f, { "TankBattleMaster" } },
	{ "ChinaIsotopeStability", 0.10f, { "TankBattleMaster", "TankOverlord" } },
	{ "GLAAPRockets", 0.25f, { "TunnelDefender", "RocketBuggy", "CombatBike" } },
	{ "GLAAPBullets", 0.25f, { "QuadCannon", "Technical", "Rebel", "CombatBike" } },
	{ "GLAJunkRepair", 0.12f, { "GLAVehicle", "GLATank" } },
	{ "GLAScorpionRocket", 0.35f, { "TankScorpion" } },
	{ "GLAToxinShells", 0.15f, { "TankScorpion", "TankMarauder" } },
	{ "GLAAnthrax", 0.25f, { "ToxinTruck", "ScudLauncher", "Chem_" } },
	{ "GLABuggyAmmo", 0.30f, { "RocketBuggy" } },
	{ "GLAArmTheMob", 0.40f, { "AngryMob" } },
	{ "GLACamouflage", 0.20f, { "InfantryRebel" } },
	{ "GLAWorkerShoes", 0.40f, { "Worker" } },
	{ "Demo_Upgrade_SuicideBomb", 0.10f, { "Demo_" } },
};

// What a power of the general is worth. The first entry that is part of the name counts, 0: never
struct Worth { const char *science; Int worth; };
const Worth s_sciences[] =
{
	// USA
	{ "AirF_CarpetBomb", 9 }, { "A10Thunderbolt", 7 }, { "SpectreGunship", 8 }, { "DaisyCutter", 9 }, { "PaladinTank", 6 }, { "Pathfinder", 5 }, { "StealthFighter", 3 }, { "Paradrop", 4 }, { "LeafletDrop", 0 }, { "SpyDrone", 1 },
	// China
	{ "NukeDrop", 7 }, { "TankParadrop", 9 }, { "InfantryParadrop", 7 }, { "ArtilleryBarrage", 8 }, { "ChinaCarpetBomb", 8 }, { "EMPPulse", 7 }, { "NukeLauncher", 6 }, { "Frenzy", 5 }, { "CashHack", 5 },
	{ "GattlingTankTraining", 4 }, { "OverlordTraining", 4 }, { "BattlemasterTraining", 4 }, { "ArtilleryTraining", 3 }, { "RedGuardTraining", 3 }, { "ClusterMines", 1 },
	// GLA
	{ "AnthraxBomb", 9 }, { "ScudLauncher", 6 }, { "MarauderTank", 5 }, { "RebelAmbush", 6 }, { "CashBounty", 7 }, { "TechnicalTraining", 2 }, { "SneakAttack", 0 }, { "GPSScrambler", 3 }, { "Hijacker", 0 },
	// All
	{ "EmergencyRepair", 4 },
};

void purchaseSciences( Player &player )
{
	while( player.getSciencePurchasePoints() > 0 )
	{
		const PlayerTemplate *side = player.getPlayerTemplate();
		ScienceType best = SCIENCE_INVALID;
		Int most = 0;
		for( const AsciiString &set : { side->getPurchaseScienceCommandSetRank1(), side->getPurchaseScienceCommandSetRank3(), side->getPurchaseScienceCommandSetRank8() } )
		{
			const CommandSet *commands = TheControlBar->findCommandSet( set );
			for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
			{
				const CommandButton *button = commands->getCommandButton( i );
				if( button == nullptr || button->getCommandType() != GUI_COMMAND_PURCHASE_SCIENCE )
					continue;
				for( const ScienceType science : button->getScienceVec() )
				{
					if( !player.isCapableOfPurchasingScience( science ) )
						continue;
					const AsciiString name = TheScienceStore->getInternalNameForScience( science );
					const auto known = std::find_if( std::begin( s_sciences ), std::end( s_sciences ), [&name]( const Worth &w ) { return strstr( name.str(), w.science ) != nullptr; } );
					const Int worth = known != std::end( s_sciences ) ? known->worth : 2;
					if( worth > most )
					{
						most = worth;
						best = science;
					}
				}
			}
		}
		if( best == SCIENCE_INVALID || !player.attemptToPurchaseScience( best ) )
			return;
	}
}

} // namespace

Bool orderUpgrade( Player &player, const UpgradeTemplate &upgrade )
{
	if( player.hasUpgradeComplete( &upgrade ) || player.hasUpgradeInProduction( &upgrade ) || !TheUpgradeCenter->canAffordUpgrade( &player, &upgrade ) )
		return FALSE;
	Object *best = nullptr;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
	{
		const CommandSet *commands = TheControlBar->findCommandSet( factory.getCommandSetString() );
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			if( button && button->getCommandType() == GUI_COMMAND_PLAYER_UPGRADE && button->getUpgradeTemplate() == &upgrade && production.canQueueUpgrade( &upgrade ) == CANMAKE_OK &&
				(best == nullptr || production.getProductionCount() < best->getProductionUpdateInterface()->getProductionCount()) )
				best = &factory;
		}
	} );
	return best && best->getProductionUpdateInterface()->queueUpgrade( &upgrade );
}

Bool orderOwnUpgrade( Player &player, Object &object, const char *part )
{
	ProductionUpdateInterface *production = object.getProductionUpdateInterface();
	const CommandSet *commands = production && production->getProductionCount() == 0 ? TheControlBar->findCommandSet( object.getCommandSetString() ) : nullptr;
	for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
	{
		const CommandButton *button = commands->getCommandButton( i );
		const UpgradeTemplate *upgrade = button && button->getCommandType() == GUI_COMMAND_OBJECT_UPGRADE ? button->getUpgradeTemplate() : nullptr;
		if( upgrade == nullptr || strstr( upgrade->getUpgradeName().str(), part ) == nullptr || object.hasUpgrade( upgrade ) || !object.affectedByUpgrade( upgrade ) )
			continue;
		if( TheUpgradeCenter->canAffordUpgrade( &player, upgrade ) && production->canQueueUpgrade( upgrade ) == CANMAKE_OK )
		{
			return production->queueUpgrade( upgrade );
		}
	}
	return FALSE;
}

void MaverickResearch::update( Player &player, Int spendable )
{
	if( !isTurn( m_next, 2 * LOGICFRAMES_PER_SECOND, player, Part::Research ) )
		return;
	purchaseSciences( player );

	const Int earned = player.getScoreKeeper()->getTotalMoneyEarned();
	addIncome( earned - m_earned );
	m_earned = earned;

	// The heaviest tanks shoot at infantry and aircraft as well with this
	if( spendable > 2500 )
		for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
			if( obj->getControllingPlayer() == &player && obj->isKindOf( KINDOF_VEHICLE ) && obj->getProductionUpdateInterface() && !obj->isEffectivelyDead() && orderOwnUpgrade( player, *obj, "OverlordGattlingCannon" ) )
				break;

	// The upgrades the finished buildings offer
	std::vector<const UpgradeTemplate *> offers;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface & )
	{
		const CommandSet *commands = TheControlBar->findCommandSet( factory.getCommandSetString() );
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const UpgradeTemplate *upgrade = button && button->getCommandType() == GUI_COMMAND_PLAYER_UPGRADE ? button->getUpgradeTemplate() : nullptr;
			if( upgrade && !player.hasUpgradeComplete( upgrade ) && !player.hasUpgradeInProduction( upgrade ) && std::find( offers.begin(), offers.end(), upgrade ) == offers.end() )
				offers.push_back( upgrade );
		}
	} );
	m_reserve = 0;
	if( offers.empty() )
		return;

	// The own units by kinds, and what each upgrade does for them
	std::vector<std::pair<const ThingTemplate *, Int>> kinds;
	for( const Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->getControllingPlayer() != &player || obj->isKindOf( KINDOF_STRUCTURE ) || obj->isEffectivelyDead() )
			continue;
		const auto known = std::find_if( kinds.begin(), kinds.end(), [obj]( const auto &k ) { return k.first == obj->getTemplate(); } );
		if( known == kinds.end() )
			kinds.push_back( { obj->getTemplate(), 1 } );
		else
			++known->second;
	}
	const UpgradeTemplate *best = nullptr;
	Real most = 1.0f; // it has to bring more than it costs
	for( const UpgradeTemplate *upgrade : offers )
	{
		Real gain = 0.0f;
		for( const Gain &g : s_gains )
			if( strstr( upgrade->getUpgradeName().str(), g.upgrade ) )
				for( const auto &[kind, count] : kinds )
					if( std::any_of( std::begin( g.units ), std::end( g.units ), [&]( const char *part ) { return part && strstr( kind->getName().str(), part ); } ) )
						gain += g.part * count * kind->friend_getBuildCost();
		const Real ratio = gain * FUTURE / std::max( 1, upgrade->calcCostToBuild( &player ) );
		if( ratio > most )
		{
			most = ratio;
			best = upgrade;
		}
	}
	if( best == nullptr )
		return;
	const Int price = best->calcCostToBuild( &player );
	m_savings = std::min<Real>( m_savings, price );
	m_reserve = (Int)m_savings;
	if( ((Int)m_savings >= price || spendable > price + 2000) && orderUpgrade( player, *best ) )
	{
		m_savings = std::max( 0.0f, m_savings - price );
		m_reserve = 0;
	}
}

void MaverickResearch::addIncome( Int money )
{
	m_savings += money * SHARE;
}

void MaverickResearch::xfer( Xfer *xfer )
{
	xfer->xferUnsignedInt( &m_next );
	xfer->xferReal( &m_savings );
	xfer->xferInt( &m_reserve );
	xfer->xferInt( &m_earned );
}

} // namespace AI
} // namespace Definitive
