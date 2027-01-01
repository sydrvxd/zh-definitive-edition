/*
**	Definitive Edition: the bodies of vehicles on their springs, the side of the game.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include "W3DDevice/GameClient/W3DRides.h"

#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace Definitive::Physics;

namespace
{

constexpr Real STEEPEST = 1.2f;
constexpr Real FULL_SHOT = 60.0f;		// damage of a tank gun
constexpr Real SHOT = 2.4f;					// push of such a gun on its own vehicle, units per second
constexpr Real HIT = 2.2f;
constexpr UnsignedInt FORGET = 300;	// steps of the match

/// Bumps without any order, -1 to 1, one unit is one bump.
Real bumps(Real x, Real y)
{
	const Real fx = floorf(x), fy = floorf(y);
	const Int ix = static_cast<Int>(fx), iy = static_cast<Int>(fy);
	const auto at = [](Int a, Int b)
	{
		UnsignedInt h = static_cast<UnsignedInt>(a) * 0x9E3779B1u ^ static_cast<UnsignedInt>(b) * 0x85EBCA77u;
		h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
		h = (h ^ (h >> 12)) * 0x297A2D39u;
		return static_cast<Real>(h >> 16) / 32767.5f - 1.0f;
	};
	Real u = x - fx, v = y - fy;
	u *= u * (3.0f - 2.0f * u);
	v *= v * (3.0f - 2.0f * v);
	const Real below = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * u, above = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * u;
	return below + (above - below) * v;
}

/// The ground of the map is smooth, real ground is not. The same at the same place, so a vehicle that stands does not move.
/// (Waves would make it nod all the time like a boat.)
Real roughness(Real x, Real y)
{
	return 0.26f * bumps(x / 23.0f, y / 23.0f) + 0.17f * bumps(x / 8.0f + 31.7f, y / 8.0f - 12.3f);
}

/// Does this kind of damage push at all?
Real forceOf(DamageType type)
{
	switch (type)
	{
		case DAMAGE_EXPLOSION:
		case DAMAGE_ARMOR_PIERCING:
		case DAMAGE_JET_MISSILES:
		case DAMAGE_STEALTHJET_MISSILES:
		case DAMAGE_INFANTRY_MISSILE:
		case DAMAGE_AURORA_BOMB:
		case DAMAGE_LAND_MINE:
		case DAMAGE_CRUSH:
			return 1.0f;
		case DAMAGE_SMALL_ARMS:
		case DAMAGE_GATTLING:
		case DAMAGE_COMANCHE_VULCAN:
		case DAMAGE_SNIPER:
			return 0.35f;
		default:
			return 0.0f;
	}
}

RideSettings settingsOf(const Object *object, const Locomotor *locomotor, Bool treads)
{
	RideSettings set;
	const GeometryInfo &geometry = object->getGeometryInfo();
	set.halfLength = std::max(geometry.getMajorRadius(), 3.0f);
	set.halfWidth = std::max(geometry.getGeomType() == GEOMETRY_BOX ? geometry.getMinorRadius() : 0.6f * geometry.getMajorRadius(), 2.0f);
	set.height = std::clamp(geometry.getMaxHeightAbovePosition(), 4.0f, 18.0f);
	set.treads = treads;
	// The mass of the logic is the same for nearly all vehicles, their health says more: technical 180, tank 480, the heaviest 1100.
	const BodyModuleInterface *body = object->getBodyModule();
	const Real health = body != nullptr ? std::max(body->getMaxHealth(), 1.0f) : 300.0f;
	set.weight = std::clamp(log2f(health / 150.0f) / 3.0f, 0.0f, 1.0f);
	if (locomotor->hasSuspension() && locomotor->getMaxWheelExtension() < 0.0f)
	{
		set.extension = -locomotor->getMaxWheelExtension();
		set.compression = std::max(locomotor->getMaxWheelCompression(), 0.3f);
	}
	return set;
}

}

void W3DRides::clean()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	for (auto it = m_rides.begin(); it != m_rides.end();)
		it = it->second.frame + FORGET < now ? m_rides.erase(it) : std::next(it);
}

W3DRides::Vehicle *W3DRides::find(const Drawable *draw)
{
	if (draw == nullptr)
		return nullptr;
	const auto it = m_rides.find(draw->getID());
	// Not drawn at the moment: nobody sees it.
	return it != m_rides.end() && it->second.frame + 2 >= TheGameLogic->getFrame() ? &it->second : nullptr;
}

Bool W3DRides::move(const Drawable *draw, const Locomotor *locomotor, Bool treads, TWheelInfo &wheels, Pose &pose)
{
	const Object *object = draw->getObject();
	const PhysicsBehavior *physics = object != nullptr ? object->getPhysics() : nullptr;
	if (physics == nullptr || object->getAIUpdateInterface() == nullptr)
		return FALSE;

	const UnsignedInt frame = TheGameLogic->getFrame();
	auto found = m_rides.find(draw->getID());
	if (found == m_rides.end())
	{
		found = m_rides.emplace(draw->getID(), Vehicle()).first;
		found->second.ride = Ride(settingsOf(object, locomotor, treads));
	}
	Vehicle &vehicle = found->second;
	if (vehicle.started && vehicle.frame == frame)
	{
		pose = vehicle.pose;
		return TRUE;
	}
	const auto began = std::chrono::steady_clock::now();

	const Coord3D *pos = draw->getPosition();
	const Coord3D *dir = draw->getUnitDirectionVector2D();
	const PathfindLayerEnum layer = object->getLayer();
	const Real middle = TheTerrainLogic->getLayerHeight(pos->x, pos->y, layer);
	const Bool airborne = object->isSignificantlyAboveTerrain();
	const Real rough = layer == LAYER_GROUND ? (locomotor->getBounceKick() > 0.0f ? 1.5f : 1.0f) : 0.25f;

	// Something it drives over at the moment
	const Object *under = TheGameLogic->findObjectByID(physics->getCurrentOverlap());
	Real underRadius = 0.0f, underHeight = 0.0f;
	if (treads && under != nullptr && !under->isKindOf(KINDOF_SHRUBBERY))
	{
		const BodyModuleInterface *body = under->getBodyModule();
		const Bool flat = under->isKindOf(KINDOF_LOW_OVERLAPPABLE) || under->isKindOf(KINDOF_INFANTRY) || (body != nullptr && body->getFrontCrushed() && body->getBackCrushed());
		underRadius = 0.9f * under->getGeometryInfo().getBoundingCircleRadius();
		underHeight = flat ? 0.5f : 0.45f * under->getGeometryInfo().getMaxHeightAbovePosition();
	}

	float ground[Ride::MOST_CONTACTS];
	for (int i = 0; i < vehicle.ride.contacts(); ++i)
	{
		const Vec at = vehicle.ride.contact(i);
		const Real x = pos->x + dir->x * at.x - dir->y * at.y, y = pos->y + dir->y * at.x + dir->x * at.y;
		const Real most = STEEPEST * sqrtf(at.x * at.x + at.y * at.y);
		// The match knows where the middle of the vehicle is, the ground only gives the differences.
		ground[i] = pos->z + std::clamp(TheTerrainLogic->getLayerHeight(x, y, layer) - middle, -most, most) + rough * roughness(x, y);
		if (underRadius > 0.0f)
		{
			const Real dx = x - under->getPosition()->x, dy = y - under->getPosition()->y, away = sqrtf(dx * dx + dy * dy) / underRadius;
			if (away < 1.0f)
				ground[i] += underHeight * std::min(1.0f, 2.0f * (1.0f - away));
		}
	}

	const Coord3D *velocity = physics->getVelocity();
	const UnsignedInt passed = frame - vehicle.frame;
	if (!vehicle.started || passed > 3)
	{
		vehicle.ride.rest(ground);
		vehicle.started = TRUE;
	}
	else
	{
		const Real seconds = static_cast<Real>(passed) / LOGICFRAMES_PER_SECOND;
		const Real change = LOGICFRAMES_PER_SECOND / seconds;
		const Real ax = (velocity->x - vehicle.velocity.x) * change, ay = (velocity->y - vehicle.velocity.y) * change;
		if (vehicle.airborne && !airborne) // comes down
			vehicle.ride.push(0.0f, 0.0f, std::clamp(vehicle.velocity.z * LOGICFRAMES_PER_SECOND * 0.4f, -25.0f, 0.0f));
		vehicle.ride.step(ground, ax * dir->x + ay * dir->y, ay * dir->x - ax * dir->y, seconds, airborne, pos->z);
	}
	vehicle.velocity = *velocity;
	vehicle.frame = frame;
	vehicle.airborne = airborne;

	vehicle.pose.pitch = atanf(vehicle.ride.pitch());
	vehicle.pose.roll = atanf(vehicle.ride.roll());
	vehicle.pose.z = vehicle.ride.height() - pos->z;
	pose = vehicle.pose;

	if (!treads && locomotor->hasSuspension())
	{
		if (airborne)
		{
			wheels.m_framesAirborne = 0;
			wheels.m_framesAirborneCounter++;
		}
		else
		{
			wheels.m_framesAirborne = wheels.m_framesAirborneCounter;
			wheels.m_framesAirborneCounter = 0;
			// as in Drawable::calcPhysicsXformWheels()
			const PhysicsTurningType turning = physics->getTurning();
			Real angle = turning == TURN_NEGATIVE ? -locomotor->getWheelTurnAngle() : turning == TURN_POSITIVE ? locomotor->getWheelTurnAngle() : 0.0f;
			if (velocity->x * dir->x + velocity->y * dir->y < 0.0f)
				angle = -angle;
			wheels.m_wheelAngle += (angle - wheels.m_wheelAngle) / 10.0f;
		}
		wheels.m_frontLeftHeightOffset = vehicle.ride.wheel(0);
		wheels.m_frontRightHeightOffset = vehicle.ride.wheel(1);
		wheels.m_rearLeftHeightOffset = vehicle.ride.wheel(2);
		wheels.m_rearRightHeightOffset = vehicle.ride.wheel(3);
	}

	++m_steps;
	if (!airborne)
	{
		const int last = vehicle.ride.contacts() - 1;
		const Real slope = (ground[last] + ground[last - 1] - ground[0] - ground[1]) / (4.0f * vehicle.ride.contact(0).x);
		m_mostLean = std::max(m_mostLean, fabsf(vehicle.ride.pitch() - slope));
	}
	m_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
	return TRUE;
}

/// x and y: where the vehicle is pushed to, in the world
void W3DRides::push(Vehicle &vehicle, const Object *object, Real x, Real y, Real up)
{
	const Coord3D *dir = object->getUnitDirectionVector2D();
	vehicle.ride.push(x * dir->x + y * dir->y, y * dir->x - x * dir->y, up);
	++m_pushes;
}

void W3DRides::fired(const Drawable *draw, WeaponSlotType slot, const Coord3D *target)
{
	Vehicle *vehicle = find(draw);
	const Object *object = draw != nullptr ? draw->getObject() : nullptr;
	const Weapon *weapon = vehicle != nullptr && object != nullptr && target != nullptr ? object->getWeaponInWeaponSlot(slot) : nullptr;
	if (weapon == nullptr)
		return;
	const WeaponTemplate *kind = weapon->getTemplate();
	const Real damage = kind->getPrimaryDamage(WeaponBonus());
	Real strength = SHOT * forceOf(kind->getDamageType()) * sqrtf(std::clamp(damage / FULL_SHOT, 0.0f, 4.0f));
	const ThingTemplate *projectile = kind->getProjectileTemplate();
	if (projectile != nullptr && (projectile->isKindOf(KINDOF_SMALL_MISSILE) || projectile->isKindOf(KINDOF_BALLISTIC_MISSILE)))
		strength *= 0.3f; // drives itself
	const Real x = target->x - object->getPosition()->x, y = target->y - object->getPosition()->y, length = sqrtf(x * x + y * y);
	if (strength > 0.05f && length > 0.1f)
		push(*vehicle, object, -x / length * strength, -y / length * strength, 0.0f);
}

void W3DRides::hit(const Object *victim, const Object *source, Real damage, DamageType type)
{
	Vehicle *vehicle = victim != nullptr ? find(victim->getDrawable()) : nullptr;
	const Real force = forceOf(type);
	if (vehicle == nullptr || source == nullptr || source == victim || force <= 0.0f || damage < 4.0f)
		return;
	const Real strength = HIT * force * sqrtf(std::min(damage / FULL_SHOT, 5.0f));
	const Real x = victim->getPosition()->x - source->getPosition()->x, y = victim->getPosition()->y - source->getPosition()->y, length = std::max(sqrtf(x * x + y * y), 0.1f);
	push(*vehicle, victim, x / length * strength, y / length * strength, type == DAMAGE_EXPLOSION || type == DAMAGE_LAND_MINE ? strength : 0.2f * strength);
}
