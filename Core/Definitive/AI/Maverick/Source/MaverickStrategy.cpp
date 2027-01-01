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
	static const Strategy common = { 0, FALSE };
	// Lives from its jets: early ground troops only take the money from them
	static const Strategy airForce = { 480 * LOGICFRAMES_PER_SECOND, TRUE };
	return player.getSide().compareNoCase( "AmericaAirForceGeneral" ) == 0 ? airForce : common;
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
