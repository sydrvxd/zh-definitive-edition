/*
**	Definitive Edition: the bodies of vehicles on their springs, the side of the game.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// Takes the place of Drawable::calcPhysicsXformWheels() and calcPhysicsXformTreads(), which shake the picture of a vehicle by chance.
// Reads from the match, never writes.
#pragma once

#include "Common/GameType.h"
#include "Definitive/Physics/Ride.h"
#include "GameLogic/Damage.h"

#include <unordered_map>

class Drawable;
class Locomotor;
class Object;
struct TWheelInfo;

class W3DRides
{
public:
	struct Pose
	{
		Real pitch, roll, z;
	};

	void reset() { m_rides.clear(); }
	/// Forgets vehicles that were not drawn for a while.
	void clean();
	/// Once for each step of the match in which the vehicle is drawn. False: it is no vehicle on the ground.
	Bool move(const Drawable *draw, const Locomotor *locomotor, Bool treads, TWheelInfo &wheels, Pose &pose);
	void fired(const Drawable *draw, WeaponSlotType slot, const Coord3D *target);
	void hit(const Object *victim, const Object *source, Real damage, DamageType type);

	Int count() const { return static_cast<Int>(m_rides.size()); }
	UnsignedInt steps() const { return m_steps; }
	UnsignedInt pushes() const { return m_pushes; }
	double msPerStep() const { return m_steps ? m_ms / m_steps : 0.0; }
	Real mostLean() const { return m_mostLean; }

private:
	struct Vehicle
	{
		Definitive::Physics::Ride ride;
		Coord3D velocity;
		UnsignedInt frame = 0;
		Bool airborne = FALSE;
		Bool started = FALSE;
		Pose pose = {};
	};

	Vehicle *find(const Drawable *draw);
	void push(Vehicle &vehicle, const Object *object, Real x, Real y, Real up);

	std::unordered_map<DrawableID, Vehicle> m_rides;
	UnsignedInt m_steps = 0, m_pushes = 0;
	double m_ms = 0.0;
	Real m_mostLean = 0.0f;	///< against the ground, for tests
};
