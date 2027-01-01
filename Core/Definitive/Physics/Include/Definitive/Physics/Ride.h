/*
**	Definitive Edition: the body of a vehicle on its springs.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// A body that moves up and down, nods and rolls on four wheels or six track rollers. Everything that shakes a vehicle goes through its springs:
// the ground under each wheel, starting, braking and turning, its own shots, hits and explosions.
// Lengths are units of the game, times are seconds. Only for the picture.
#pragma once

#include "Definitive/Physics/PhysicsWorld.h"

namespace Definitive::Physics
{

struct RideSettings
{
	float halfLength = 10.0f, halfWidth = 5.0f, height = 8.0f;
	bool treads = false;
	float weight = 0.3f;		///< 0 buggy ... 1 the heaviest tank: slow and well damped
	float extension = 1.0f;	///< how far a wheel can go down below the body
	float compression = 0.6f;	///< and how far up
};

class Ride
{
public:
	static constexpr int MOST_CONTACTS = 6;

	explicit Ride(const RideSettings& settings = RideSettings());

	int contacts() const { return m_count; }
	/// Place of a wheel or roller: x forward, y to the left, from the middle of the vehicle.
	Vec contact(int index) const { return m_contact[index]; }

	/// Stands still on this ground.
	void rest(const float* ground);
	/// Goes on by one step of the match. ground: height under each contact. forward, left: acceleration of the vehicle in units per second squared.
	void step(const float* ground, float forward, float left, float seconds, bool airborne, float base);
	/// A push at the top of the body, in units per second. It points to where the body is pushed.
	void push(float forward, float left, float up);

	float pitch() const { return m_pitch; }		///< front down is positive
	float roll() const { return m_roll; }			///< left side down is positive
	float height() const { return m_z; }			///< of the middle, in the world
	float weight() const { return m_set.weight; }
	/// How far the wheel is away from its normal place in the body, upwards is positive.
	float wheel(int index) const { return m_wheel[index]; }

private:
	RideSettings m_set;
	int m_count = 4;
	Vec m_contact[MOST_CONTACTS];
	float m_ground[MOST_CONTACTS] = {};
	float m_wheel[MOST_CONTACTS] = {};
	float m_z = 0.0f, m_pitch = 0.0f, m_roll = 0.0f;
	float m_vz = 0.0f, m_vPitch = 0.0f, m_vRoll = 0.0f;
	float m_forward = 0.0f, m_left = 0.0f;	///< smoothed
	float m_lean = 1.0f;												///< how much weight shifts and pushes do
	float m_spring = 0.0f, m_damper = 0.0f, m_inertiaPitch = 1.0f, m_inertiaRoll = 1.0f;
};

}
