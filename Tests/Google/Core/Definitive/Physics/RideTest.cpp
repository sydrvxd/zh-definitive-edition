// Definitive Edition: tests for the springs of vehicles, see Ride.h.

#include "Definitive/Physics/Ride.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace Definitive::Physics;

namespace
{

constexpr float STEP = 1.0f / 30.0f;

RideSettings car() { return { 10.0f, 5.0f, 8.0f, false, 0.1f, 1.0f, 0.6f }; }
RideSettings tank() { return { 16.0f, 10.0f, 12.0f, true, 0.9f, 1.0f, 0.6f }; }

/// Heights of a slope: x and y units up for each unit forward and to the left.
void slope(const Ride& ride, float x, float y, float base, float* ground)
{
	for (int i = 0; i < ride.contacts(); ++i)
		ground[i] = base + ride.contact(i).x * x + ride.contact(i).y * y;
}

TEST(Ride, StandsStillOnEvenGround)
{
	for (const RideSettings& set : { car(), tank() })
	{
		Ride ride(set);
		float ground[Ride::MOST_CONTACTS];
		slope(ride, 0, 0, 20.0f, ground);
		ride.rest(ground);
		for (int i = 0; i < 90; ++i)
			ride.step(ground, 0, 0, STEP, false, 20.0f);
		EXPECT_NEAR(ride.height(), 20.0f, 1e-3f);
		EXPECT_NEAR(ride.pitch(), 0.0f, 1e-4f);
		EXPECT_NEAR(ride.roll(), 0.0f, 1e-4f);
		EXPECT_NEAR(ride.wheel(0), 0.0f, 1e-3f);
	}
}

TEST(Ride, FollowsASlope)
{
	Ride ride(tank());
	float ground[Ride::MOST_CONTACTS];
	slope(ride, 0, 0, 0, ground);
	ride.rest(ground);
	slope(ride, 0.2f, -0.1f, 3.0f, ground); // uphill, the left side lower
	for (int i = 0; i < 120; ++i)
		ride.step(ground, 0, 0, STEP, false, 3.0f);
	EXPECT_NEAR(ride.pitch(), -0.2f, 0.005f); // front up
	EXPECT_NEAR(ride.roll(), 0.1f, 0.005f);	 // left side down
	EXPECT_NEAR(ride.height(), 3.0f, 0.02f);
}

TEST(Ride, BrakingAndTurningShiftTheWeight)
{
	Ride ride(car());
	float ground[Ride::MOST_CONTACTS];
	slope(ride, 0, 0, 0, ground);
	ride.rest(ground);
	float nod = 0.0f;
	for (int i = 0; i < 12; ++i)
	{
		ride.step(ground, -50.0f, 0, STEP, false, 0.0f);
		nod = std::max(nod, ride.pitch());
	}
	EXPECT_GT(nod, 0.015f); // front down
	EXPECT_LT(nod, 0.12f);
	for (int i = 0; i < 90; ++i)
		ride.step(ground, 0, 0, STEP, false, 0.0f);
	EXPECT_NEAR(ride.pitch(), 0.0f, 0.002f);
	for (int i = 0; i < 12; ++i)
		ride.step(ground, 0, 30.0f, STEP, false, 0.0f); // turns to the left
	EXPECT_LT(ride.roll(), -0.01f);					// leans to the right
	EXPECT_GT(ride.wheel(1), ride.wheel(0));		// the right spring is squeezed
}

TEST(Ride, AShotRocksALightVehicleMoreAndLongerThanATank)
{
	float most[2] = {}, later[2] = {};
	const RideSettings sets[2] = { car(), tank() };
	for (int k = 0; k < 2; ++k)
	{
		Ride ride(sets[k]);
		float ground[Ride::MOST_CONTACTS];
		slope(ride, 0, 0, 0, ground);
		ride.rest(ground);
		ride.push(-6.0f, 0, 0);
		for (int i = 0; i < 60; ++i)
		{
			ride.step(ground, 0, 0, STEP, false, 0.0f);
			float& value = i < 15 ? most[k] : later[k];
			if (i < 15 || i > 25)
				value = std::max(value, std::fabs(ride.pitch()));
		}
	}
	EXPECT_GT(most[0], most[1]);
	EXPECT_GT(most[1], 0.004f);
	EXPECT_LT(later[1], 0.25f * most[1]);
	EXPECT_LT(later[0], 0.5f * most[0]);
}

TEST(Ride, StaysCloseToTheGroundWhateverHappens)
{
	Ride ride(car());
	float ground[Ride::MOST_CONTACTS];
	slope(ride, 0, 0, 0, ground);
	ride.rest(ground);
	unsigned state = 1;
	for (int i = 0; i < 3000; ++i)
	{
		state = state * 1664525u + 1013904223u;
		const float a = static_cast<float>(state >> 24) - 128.0f;
		slope(ride, a * 0.004f, -a * 0.003f, a * 0.1f, ground);
		if (i % 40 == 0)
			ride.push(a, -a, a);
		ride.step(ground, a * 9.0f, -a * 7.0f, STEP, i % 97 > 90, a * 0.1f);
		ASSERT_TRUE(std::isfinite(ride.pitch()) && std::isfinite(ride.roll()) && std::isfinite(ride.height()));
		ASSERT_LT(std::fabs(ride.wheel(0)), 1.01f);
		if (i % 97 <= 90)
		{
			ASSERT_LT(std::fabs(ride.height() - a * 0.1f), 2.3f);
		}
	}
}

}
