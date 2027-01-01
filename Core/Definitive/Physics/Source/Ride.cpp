/*
**	Definitive Edition: the body of a vehicle on its springs.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include "Definitive/Physics/Ride.h"

#include <algorithm>
#include <cmath>

namespace Definitive::Physics
{

namespace
{

constexpr float GRAVITY = 64.0f;
constexpr float SHOWN = 2.6f;				// weight shifts are seen from far above, so they are larger than in reality
constexpr float MOST_ACCELERATION = 60.0f;
constexpr float MOST_LEAN = 0.16f;		// radians away from the ground
constexpr int PARTS = 4;						// of a step

float mix(float a, float b, float t) { return a + (b - a) * t; }

}

Ride::Ride(const RideSettings& settings) : m_set(settings)
{
	const float x = 0.72f * std::max(m_set.halfLength, 1.0f), y = 0.75f * std::max(m_set.halfWidth, 1.0f);
	const float weight = std::clamp(m_set.weight, 0.0f, 1.0f);
	if (m_set.treads)
	{
		m_count = 6;
		const float along[3] = { 1.0f, 0.0f, -1.0f };
		for (int i = 0; i < 6; ++i)
			m_contact[i] = { along[i / 2] * x, i % 2 == 0 ? y : -y, 0.0f };
	}
	else
	{
		m_count = 4;
		for (int i = 0; i < 4; ++i)
			m_contact[i] = { i < 2 ? x : -x, i % 2 == 0 ? y : -y, 0.0f };
	}
	const float omega = 6.2832f * mix(2.1f, 1.15f, weight);
	m_spring = omega * omega / static_cast<float>(m_count);
	m_damper = 2.0f * mix(0.26f, 0.5f, weight) * omega / static_cast<float>(m_count);
	m_lean = mix(1.0f, 0.45f, weight);
	const float gyrationPitch = 0.62f * m_set.halfLength, gyrationRoll = 0.8f * m_set.halfWidth;
	m_inertiaPitch = 1.0f / std::max(gyrationPitch * gyrationPitch, 1.0f);
	m_inertiaRoll = 1.0f / std::max(gyrationRoll * gyrationRoll, 1.0f);
}

void Ride::rest(const float* ground)
{
	// the plane that fits best
	float sum = 0.0f, x = 0.0f, y = 0.0f, xx = 0.0f, yy = 0.0f;
	for (int i = 0; i < m_count; ++i)
	{
		m_ground[i] = ground[i];
		sum += ground[i];
		x += m_contact[i].x * ground[i];
		y += m_contact[i].y * ground[i];
		xx += m_contact[i].x * m_contact[i].x;
		yy += m_contact[i].y * m_contact[i].y;
	}
	m_z = sum / static_cast<float>(m_count);
	m_pitch = -x / xx;
	m_roll = -y / yy;
	m_vz = m_vPitch = m_vRoll = m_forward = m_left = 0.0f;
	for (int i = 0; i < m_count; ++i)
		m_wheel[i] = std::clamp(ground[i] - (m_z - m_contact[i].x * m_pitch - m_contact[i].y * m_roll), -m_set.extension, m_set.compression);
}

void Ride::push(float forward, float left, float up)
{
	const float arm = 0.6f * m_set.height * SHOWN * m_lean;
	m_vPitch += forward * arm * m_inertiaPitch;
	m_vRoll += left * arm * m_inertiaRoll;
	m_vz += up;
	m_vPitch = std::clamp(m_vPitch, -2.5f, 2.5f);
	m_vRoll = std::clamp(m_vRoll, -2.5f, 2.5f);
	m_vz = std::clamp(m_vz, -30.0f, 30.0f);
}

void Ride::step(const float* ground, float forward, float left, float seconds, bool airborne, float base)
{
	// Vehicles of the match change their speed at once, a real one needs a moment.
	const float follow = std::min(seconds * 12.0f, 1.0f);
	m_forward += (std::clamp(forward, -MOST_ACCELERATION, MOST_ACCELERATION) - m_forward) * follow;
	m_left += (std::clamp(left, -MOST_ACCELERATION, MOST_ACCELERATION) - m_left) * follow;

	const float dt = seconds / PARTS;
	const float arm = 0.32f * m_set.height * SHOWN * m_lean;
	float rise[MOST_CONTACTS];
	for (int i = 0; i < m_count; ++i)
		rise[i] = std::clamp((ground[i] - m_ground[i]) / seconds, -45.0f, 45.0f);

	for (int part = 1; part <= PARTS; ++part)
	{
		const float t = static_cast<float>(part) / PARTS;
		float up = 0.0f, nod = 0.0f, lean = 0.0f;
		for (int i = 0; i < m_count && !airborne; ++i)
		{
			const Vec& at = m_contact[i];
			const float floor = mix(m_ground[i], ground[i], t);
			const float body = m_z - at.x * m_pitch - at.y * m_roll, speed = m_vz - at.x * m_vPitch - at.y * m_vRoll;
			const float squeezed = floor - body;
			float force = m_spring * squeezed + m_damper * (rise[i] - speed);
			if (squeezed > m_set.compression)
				force += 5.0f * m_spring * (squeezed - m_set.compression); // hard stop
			force = std::max(force, -GRAVITY / static_cast<float>(m_count)); // the ground cannot pull
			up += force;
			nod -= at.x * force;
			lean -= at.y * force;
		}
		if (airborne) // keeps its attitude, only turns out slowly
		{
			m_z = base;
			m_vz = 0.0f;
			m_vPitch *= 1.0f - 1.5f * dt;
			m_vRoll *= 1.0f - 1.5f * dt;
		}
		else
		{
			m_vz += up * dt;
			m_vPitch += (nod - m_forward * arm) * m_inertiaPitch * dt;
			m_vRoll += (lean - m_left * arm) * m_inertiaRoll * dt;
			m_z += m_vz * dt;
		}
		m_pitch += m_vPitch * dt;
		m_roll += m_vRoll * dt;
	}

	// Never too far away from the ground, whatever happens.
	float sum = 0.0f, x = 0.0f, y = 0.0f, xx = 0.0f, yy = 0.0f;
	for (int i = 0; i < m_count; ++i)
	{
		sum += ground[i];
		x += m_contact[i].x * ground[i];
		y += m_contact[i].y * ground[i];
		xx += m_contact[i].x * m_contact[i].x;
		yy += m_contact[i].y * m_contact[i].y;
	}
	const auto hold = [](float& value, float& speed, float middle, float most)
	{
		if (value < middle - most)
		{
			value = middle - most;
			speed = std::max(speed, 0.0f);
		}
		else if (value > middle + most)
		{
			value = middle + most;
			speed = std::min(speed, 0.0f);
		}
	};
	if (!airborne)
	{
		hold(m_z, m_vz, sum / static_cast<float>(m_count), 1.0f + 0.12f * m_set.halfLength);
		hold(m_pitch, m_vPitch, -x / xx, MOST_LEAN);
		hold(m_roll, m_vRoll, -y / yy, MOST_LEAN);
	}
	for (int i = 0; i < m_count; ++i)
	{
		m_ground[i] = ground[i];
		const float wanted = airborne ? -m_set.extension : std::clamp(ground[i] - (m_z - m_contact[i].x * m_pitch - m_contact[i].y * m_roll), -m_set.extension, m_set.compression);
		m_wheel[i] += (wanted - m_wheel[i]) * (airborne ? 0.4f : 1.0f);
	}
}

}
