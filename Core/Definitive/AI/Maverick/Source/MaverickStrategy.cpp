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

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Definitive/AI/Maverick/MaverickStrategy.h"

namespace Definitive
{
namespace AI
{

namespace
{

// The first entry that is part of the name counts. Measured in 92 matches, both sides together.
struct Experience { const char *name; Real worth; };
const Experience s_experience[] =
{
	// Infantry
	{ "InfantryPathfinder", 1.6f }, { "InfantryRanger", 0.25f }, { "InfantryMissileDefender", 0.8f }, { "InfantryRedguard", 0.25f }, { "InfantryMiniGunner", 0.7f }, { "InfantryTankHunter", 1.0f },
	{ "Demo_GLAInfantryRebel", 1.6f }, { "Chem_GLAInfantryRebel", 0.6f }, { "InfantryRebel", 0.3f }, { "InfantryTunnelDefender", 0.8f }, { "InfantryTerrorist", 0.9f },
	// USA
	{ "SupW_AmericaVehicleHumvee", 0.8f }, { "AirF_AmericaVehicleHumvee", 0.5f }, { "VehicleHumvee", 1.1f }, { "SupW_AmericaVehicleTomahawk", 0.6f }, { "VehicleTomahawk", 1.3f },
	{ "Lazr_AmericaTankCrusader", 1.5f }, { "TankPaladin", 1.6f }, { "SentryDrone", 0.2f },
	// China
	{ "TankDragon", 0.9f }, { "Tank_ChinaTankBattleMaster", 1.3f }, { "TankGattling", 1.1f }, { "TankECM", 0.1f }, { "TankOverlord", 0.5f }, { "InfernoCannon", 0.2f }, { "NukeLauncher", 1.5f },
	{ "TroopCrawler", 0.1f }, { "ListeningOutpost", 0.1f },
	// GLA
	{ "VehicleQuadCannon", 1.3f }, { "TankScorpion", 1.1f }, { "VehicleRocketBuggy", 0.6f }, { "VehicleScudLauncher", 0.9f }, { "VehicleCombatBike", 0.9f }, { "RadarVan", 0.1f },
};

} // namespace

const Strategy &strategyOf( const Player &player )
{
	static const Strategy usa = { 0, FALSE, 2, 3, 0.25f, 4, {
		{ Role::Power, 1 }, { Role::Supply, 1 }, { Role::Barracks, 1 }, { Role::Vehicles, 1 },
		{ Role::Defense, 1 }, { Role::Supply, 2 }, { Role::Vehicles, 2 }, { Role::Defense, 2 }, { Role::Technology, 1 }, { Role::Income, 1 }, { Role::Defense, 4 }, { Role::Supply, 3 },
		{ Role::Income, 3 }, { Role::Airfield, 1 }, { Role::Vehicles, 3 }, { Role::Defense, 6 }, { Role::Superweapon, 1 }, { Role::Income, 5 }, { Role::Defense, 9 }, { Role::Superweapon, 2 }, { Role::Income, 7 }, { Role::Defense, 12 } } };
	static const Strategy china = { 0, FALSE, 2, 4, 0.25f, 4, {
		{ Role::Power, 1 }, { Role::Supply, 1 }, { Role::Barracks, 1 }, { Role::Vehicles, 1 },
		{ Role::Defense, 1 }, { Role::Supply, 2 }, { Role::Vehicles, 2 }, { Role::Defense, 2 }, { Role::Technology, 1 }, { Role::Supply, 3 }, { Role::Defense, 4 }, { Role::Vehicles, 3 },
		{ Role::Income, 1 }, { Role::Hacker, 4 }, { Role::Defense, 6 }, { Role::Superweapon, 1 }, { Role::Hacker, 8 }, { Role::Airfield, 1 }, { Role::Vehicles, 4 }, { Role::Defense, 9 }, { Role::Hacker, 12 }, { Role::Superweapon, 2 }, { Role::Hacker, 16 }, { Role::Defense, 12 } } };
	static const Strategy gla = { 0, FALSE, 2, 7, 0.25f, 3, {
		{ Role::Supply, 1 }, { Role::Barracks, 1 }, { Role::Vehicles, 1 },
		{ Role::Defense, 1 }, { Role::Supply, 2 }, { Role::Vehicles, 2 }, { Role::Defense, 2 }, { Role::Technology, 1 }, { Role::Income, 1 }, { Role::Defense, 4 }, { Role::Supply, 3 },
		{ Role::Income, 3 }, { Role::Vehicles, 3 }, { Role::Defense, 6 }, { Role::Superweapon, 1 }, { Role::Income, 5 }, { Role::Defense, 9 }, { Role::Superweapon, 2 }, { Role::Income, 7 }, { Role::Defense, 12 } } };
	// Lives from its jets: with the scripts early ground troops only take the money from their teams
	static const Strategy airForce = { 480u * LOGICFRAMES_PER_SECOND, TRUE, 2, 3, 0.25f, 4, {
		{ Role::Power, 1 }, { Role::Supply, 1 }, { Role::Barracks, 1 }, { Role::Airfield, 1 },
		{ Role::Vehicles, 1 }, { Role::Defense, 1 }, { Role::Supply, 2 }, { Role::Airfield, 2 }, { Role::Defense, 2 }, { Role::Technology, 1 }, { Role::Income, 1 }, { Role::Defense, 4 }, { Role::Supply, 3 },
		{ Role::Income, 3 }, { Role::Vehicles, 2 }, { Role::Defense, 6 }, { Role::Superweapon, 1 }, { Role::Income, 5 }, { Role::Defense, 9 }, { Role::Superweapon, 2 }, { Role::Income, 7 }, { Role::Defense, 12 } } };
	const AsciiString side = player.getBaseSide();
	if( player.getSide().compareNoCase( "AmericaAirForceGeneral" ) == 0 )
		return airForce;
	return strstr( side.str(), "China" ) ? china : strstr( side.str(), "GLA" ) ? gla : usa;
}

const Storm *stormAgainst( const Player &player )
{
	static const Storm storm = { 0.6f, 10.0f, 0.3f, 0.5f, 10.0f, 6.0f, 8000, 5000 }; // confirmed with 110 pairs of matches
	if( !player.livesOnItsIncome() )
		return nullptr;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		const Player *other = ThePlayerList->getNthPlayer( i );
		if( other != &player && other->getSide().compareNoCase( "AmericaAirForceGeneral" ) == 0 && player.getRelationship( other->getDefaultTeam() ) == ENEMIES )
			return &storm;
	}
	return nullptr;
}

Real experienceWith( const ThingTemplate &kind )
{
	const char *name = kind.getName().str();
	for( const Experience &e : s_experience )
		if( strstr( name, e.name ) )
			return e.worth;
	return 1.0f;
}

} // namespace AI
} // namespace Definitive
