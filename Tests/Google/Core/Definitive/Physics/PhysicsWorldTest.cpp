// Definitive Edition: tests for the rigid bodies of the picture.

#include "Definitive/Physics/PhysicsWorld.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

using namespace Definitive::Physics;

namespace
{

constexpr float EDGE = 2.0f; // edge of the test cube

Terrain flat(float height = 0.0f, int n = 65)
{
	Terrain t;
	t.width = t.height = n;
	t.cell = 10.0f;
	t.originX = t.originY = -10.0f * (n / 2);
	t.samples.assign(static_cast<std::size_t>(n) * n, height);
	return t;
}

ShapeId cube(PhysicsWorld& world, float size = EDGE)
{
	std::vector<float> p;
	for (int i = 0; i < 8; ++i)
		for (int k = 0; k < 3; ++k)
			p.push_back((i >> k & 1 ? 0.5f : -0.5f) * size);
	return world.makeHull(p.data(), 8);
}

/// Shows pictures from one time to another and computes everything for each of them.
void play(PhysicsWorld& world, double from, double to, double picture = 1.0 / 60.0)
{
	for (double t = from; t < to + 1e-9; t += picture)
	{
		world.advance(t, picture + 1.0 / 60.0);
		world.finish();
	}
	world.advance(to, 1.0 / 60.0);
	world.finish();
	world.advance(to, 1.0 / 60.0);
}

PieceDesc falling(ShapeId shape, Vec at, Vec velocity = {}, Material material = Material::Stone)
{
	PieceDesc d;
	d.shape = shape;
	d.pose.position = at;
	d.velocity = velocity;
	d.material = material;
	return d;
}

float turnBetween(const Quat& a, const Quat& b)
{
	return 2.0f * std::acos(std::min(1.0f, std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w)));
}

}

TEST(PhysicsWorld, PieceComesToRestOnTheGround)
{
	PhysicsWorld world;
	world.setTerrain(flat(12.5f));
	const BodyId body = world.addPiece(falling(cube(world), { 3.0f, 4.0f, 40.0f }, { 5.0f, 0.0f, 0.0f }));
	ASSERT_NE(body, 0u);
	play(world, 0.0, 6.0);
	Pose p;
	ASSERT_TRUE(world.pose(body, p));
	EXPECT_NEAR(p.position.z, 12.5f + 0.5f * EDGE, 0.15f);
	EXPECT_GT(p.position.x, 4.0f); // it kept some of its way
	EXPECT_TRUE(world.sleeps(body));
}

// Every cell of the ground is two triangles, the game divides it from the lower left to the upper right corner.
TEST(PhysicsWorld, TheGroundHasTheSameDiagonalsAsInTheGame)
{
	for (const bool ridge : { true, false })
	{
		PhysicsWorld world;
		Terrain t = flat(0.0f, 9);
		t.width = 9;
		t.height = 6;
		t.samples.assign(9 * 6, 0.0f);
		const int x = 5, y = 2; // the cell in question, not the same place if the axes were changed
		const float high = 4.0f;
		if (ridge)
			t.samples[y * 9 + x] = t.samples[(y + 1) * 9 + x + 1] = high; // along the diagonal: the middle is high
		else
			t.samples[y * 9 + x + 1] = t.samples[(y + 1) * 9 + x] = high; // across: the middle is low
		world.setTerrain(t);
		std::vector<float> p;
		for (int i = 0; i < 8; ++i)
			for (int k = 0; k < 3; ++k)
				p.push_back((i >> k & 1 ? 0.2f : -0.2f));
		PieceDesc d = falling(world.makeHull(p.data(), 8), { t.originX + (x + 0.5f) * t.cell, t.originY + (y + 0.5f) * t.cell, 8.0f });
		const BodyId body = world.addPiece(d);
		float lowest = 100.0f;
		for (int picture = 0; picture < 60; ++picture)
		{
			world.advance(picture / 60.0, 1.0 / 30.0);
			world.finish();
			Pose at;
			if (world.pose(body, at) && std::fabs(at.position.x - d.pose.position.x) < 0.5f && std::fabs(at.position.y - d.pose.position.y) < 0.5f)
				lowest = std::min(lowest, at.position.z);
		}
		if (ridge)
			EXPECT_NEAR(lowest, high + 0.2f, 0.25f);
		else
			EXPECT_NEAR(lowest, 0.2f, 0.25f);
	}
}

TEST(PhysicsWorld, FreeFlightIsTheSameParabolaAsInTheGame)
{
	PhysicsWorld world;
	const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 100.0f }, { 30.0f, -10.0f, 60.0f }));
	play(world, 0.0, 1.5);
	Pose p;
	ASSERT_TRUE(world.pose(body, p));
	EXPECT_NEAR(p.position.x, 45.0f, 1.5f); // a little drag
	EXPECT_NEAR(p.position.y, -15.0f, 0.5f);
	EXPECT_NEAR(p.position.z, 100.0f + 60.0f * 1.5f - 32.0f * 2.25f, 2.0f);
}

// The game does not call advance() while there are no pieces, so the computed time is old when the next one comes.
TEST(PhysicsWorld, APieceAfterAPauseWithoutPiecesIsNotAhead)
{
	for (const double wait : { 0.03, 0.1, 0.25, 1.0, 5.0, 300.0 })
	{
		PhysicsWorld world;
		if (wait < 1.0 || wait > 100.0) // without ground the first piece is still falling when the other one comes
			world.setTerrain(flat());
		const ShapeId shape = cube(world);
		world.addPiece(falling(shape, { 200.0f, 0.0f, 0.5f * EDGE }));
		play(world, 0.0, 4.0); // lies still
		const double begin = 4.0 + wait;
		PieceDesc d = falling(shape, { 0.0f, 0.0f, 100.0f }, { 60.0f, 0.0f, 0.0f });
		d.time = begin;
		const BodyId body = world.addPiece(d);
		for (int picture = 0; picture <= 30; ++picture)
		{
			world.advance(begin + picture / 60.0, 1.0 / 30.0);
			world.finish();
			Pose p;
			if (world.pose(body, p))
				EXPECT_NEAR(p.position.x, picture * 1.0f, 0.5f) << "wait " << wait << " picture " << picture;
			else
				EXPECT_LE(picture, 2);
		}
	}
}

TEST(PhysicsWorld, TheFrameRateDoesNotMatter)
{
	Pose result[4];
	const double picture[4] = { 1.0 / 30.0, 1.0 / 60.0, 1.0 / 144.0, 0.0213 };
	for (int i = 0; i < 4; ++i)
	{
		PhysicsWorld world;
		world.setTerrain(flat());
		const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 20.0f }, { 20.0f, 3.0f, 30.0f }));
		play(world, 0.0, 5.0, picture[i]);
		ASSERT_TRUE(world.pose(body, result[i]));
	}
	for (int i = 1; i < 4; ++i)
	{
		EXPECT_NEAR(result[i].position.x, result[0].position.x, 0.02f);
		EXPECT_NEAR(result[i].position.y, result[0].position.y, 0.02f);
		EXPECT_NEAR(result[i].position.z, result[0].position.z, 0.02f);
		EXPECT_LT(turnBetween(result[i].rotation, result[0].rotation), 0.02f);
	}
}

TEST(PhysicsWorld, PicturesBetweenTwoStepsAreSmooth)
{
	PhysicsWorld world;
	const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 500.0f }, { 60.0f, 0.0f, 0.0f }));
	float last = -1.0f;
	int seen = 0;
	for (int i = 0; i < 240; ++i)
	{
		world.advance(i / 240.0, 1.0 / 30.0);
		world.finish();
		Pose p;
		if (!world.pose(body, p))
			continue;
		if (++seen > 1)
			EXPECT_NEAR(p.position.x - last, 0.25f, 0.02f);
		last = p.position.x;
	}
	EXPECT_GT(seen, 220);
}

TEST(PhysicsWorld, StandsStillInAPause)
{
	PhysicsWorld world;
	const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 50.0f }));
	play(world, 0.0, 0.5);
	Pose a, b;
	ASSERT_TRUE(world.pose(body, a));
	const auto steps = world.stats().steps;
	for (int i = 0; i < 100; ++i)
	{
		world.advance(0.5, 1.0 / 60.0);
		world.finish();
	}
	ASSERT_TRUE(world.pose(body, b));
	EXPECT_EQ(a.position.z, b.position.z);
	EXPECT_LE(world.stats().steps, steps + 1);
}

#if defined(_M_X64) || defined(__x86_64__)
TEST(PhysicsWorld, FloatingPointSettingsOfTheCallerStay)
{
	// The match is computed in the calling thread and must not notice anything: rounding, denormals and exception masks stay as they are.
	const unsigned int before = _mm_getcsr();
	const unsigned int modes[] = { 0x1f80, 0x1f80 | _MM_ROUND_UP, 0x1f80 | _MM_ROUND_DOWN, 0x1f80 | _MM_FLUSH_ZERO_ON };
	for (unsigned int mode : modes)
	{
		_mm_setcsr(mode);
		{
			PhysicsWorld world;
			world.setTerrain(flat());
			const ShapeId shape = cube(world);
			for (int i = 0; i < 50; ++i)
				world.addPiece(falling(shape, { i * 1.0f, 0.0f, 10.0f + i }));
			for (int i = 0; i < 60; ++i)
			{
				world.advance(i / 30.0, 1.0 / 30.0);
				EXPECT_EQ(_mm_getcsr() & ~0x3fu, mode & ~0x3fu);
				world.finish();
				EXPECT_EQ(_mm_getcsr() & ~0x3fu, mode & ~0x3fu);
			}
			world.clear(0.0);
		}
		EXPECT_EQ(_mm_getcsr() & ~0x3fu, mode & ~0x3fu);
	}
	_mm_setcsr(before);
}
#endif

TEST(PhysicsWorld, PiecesHitBuildingsButLeaveTheirOwn)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const ShapeId shape = cube(world), house = world.makeBox({ -20.0f, -20.0f, 0.0f }, { 20.0f, 20.0f, 30.0f });
	world.addFixed(house, {}, Layer::Building);
	const BodyId against = world.addPiece(falling(shape, { -80.0f, 0.0f, 10.0f }, { 80.0f, 0.0f, 20.0f }));
	const BodyId onto = world.addPiece(falling(shape, { 5.0f, 5.0f, 60.0f }));
	const BodyId outOf = world.addPiece(falling(shape, { 15.0f, 0.0f, 10.0f }, { 60.0f, 0.0f, 25.0f }));
	play(world, 0.0, 6.0);
	Pose p;
	ASSERT_TRUE(world.pose(against, p));
	EXPECT_LT(p.position.x, -20.0f);
	ASSERT_TRUE(world.pose(onto, p));
	EXPECT_NEAR(p.position.z, 31.0f, 0.2f);
	ASSERT_TRUE(world.pose(outOf, p));
	EXPECT_GT(p.position.x, 30.0f);
	EXPECT_NEAR(p.position.z, 1.0f, 0.2f);
}

TEST(PhysicsWorld, PiecesLieOnTopOfEachOther)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const ShapeId shape = cube(world, 4.0f);
	std::vector<BodyId> bodies;
	for (int i = 0; i < 5; ++i)
	{
		PieceDesc d = falling(shape, { 0.0f, 0.0f, 3.0f + 5.0f * i });
		d.freshTime = 0.0f;
		bodies.push_back(world.addPiece(d));
	}
	play(world, 0.0, 5.0);
	for (int i = 0; i < 5; ++i)
	{
		Pose p;
		ASSERT_TRUE(world.pose(bodies[i], p));
		EXPECT_NEAR(p.position.z, 2.0f + 4.0f * i, 0.4f);
	}
}

TEST(PhysicsWorld, VehiclesPushPieces)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const BodyId body = world.addPiece(falling(cube(world), { 20.0f, 0.0f, 1.2f }));
	const ShapeId hull = world.makeBox({ -8.0f, -4.0f, 0.5f }, { 8.0f, 4.0f, 7.0f });
	const BodyId tank = world.addFixed(hull, {}, Layer::Vehicle, Material::Metal);
	play(world, 0.0, 1.5);
	for (int i = 0; i <= 120; ++i)
	{
		Pose p;
		p.position.x = 0.5f * i; // 30 units per second
		world.moveFixed(tank, p);
		world.advance(1.5 + i / 60.0, 1.0 / 60.0);
		world.finish();
	}
	Pose p;
	ASSERT_TRUE(world.pose(body, p));
	EXPECT_GT(p.position.x, 55.0f);
	EXPECT_LT(p.position.z, 6.0f);
}

TEST(PhysicsWorld, ImpactsAreReportedOnce)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 33.0f }, {}, Material::Metal));
	int hard = 0;
	float fastest = 0.0f;
	for (int i = 0; i < 300; ++i)
	{
		world.advance(i / 100.0, 1.0 / 30.0);
		world.finish();
		for (const Contact& c : world.contacts())
		{
			EXPECT_EQ(c.body, body);
			EXPECT_EQ(static_cast<int>(c.material), static_cast<int>(Material::Metal));
			EXPECT_GT(c.normal.z, 0.9f);
			EXPECT_NEAR(c.position.z, 0.0f, 1.2f);
			hard += c.speed > 40.0f;
			fastest = std::max(fastest, c.speed);
		}
	}
	EXPECT_EQ(hard, 1);
	EXPECT_NEAR(fastest, std::sqrt(2.0f * 64.0f * 32.0f), 3.0f);
}

TEST(PhysicsWorld, NothingFallsThroughTheGround)
{
	PhysicsWorld world;
	Terrain t = flat();
	for (int y = 0; y < t.height; ++y)
		for (int x = 0; x < t.width; ++x)
			t.samples[y * t.width + x] = (x / 4 + y / 6) % 2 ? 60.0f : 5.0f + 3.0f * std::sin(x * 1.3f); // cliffs
	world.setTerrain(t);
	const float plate[] = { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 }; // no thickness at all
	const float rod[] = { -3, 0, 0, 3, 0, 0 };
	const float dot[] = { 0, 0, 0 };
	const ShapeId shapes[] = { world.makeHull(plate, 4), world.makeHull(rod, 2), world.makeHull(dot, 1), cube(world, 0.4f), cube(world, 9.0f) };
	std::vector<BodyId> bodies;
	for (int i = 0; i < 200; ++i)
		bodies.push_back(world.addPiece(falling(shapes[i % 5], { -250.0f + 2.5f * i, 200.0f * std::sin(i * 1.7f), 80.0f }, { 150.0f * std::cos(i * 2.1f), 150.0f * std::sin(i * 0.7f), -300.0f })));
	play(world, 0.0, 8.0);
	int lost = 0;
	for (BodyId body : bodies)
	{
		Pose p;
		ASSERT_TRUE(world.pose(body, p));
		EXPECT_TRUE(std::isfinite(p.position.x) && std::isfinite(p.rotation.w));
		const bool onMap = std::fabs(p.position.x) < 315.0f && std::fabs(p.position.y) < 315.0f;
		lost += onMap && p.position.z < 0.5f;
	}
	EXPECT_EQ(lost, 0);
}

TEST(PhysicsWorld, WoodFloatsAndStoneSinks)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const ShapeId shape = cube(world);
	const BodyId wood = world.addPiece(falling(shape, { 0.0f, 0.0f, 40.0f }, {}, Material::Wood));
	const BodyId stone = world.addPiece(falling(shape, { 20.0f, 0.0f, 40.0f }, {}, Material::Stone));
	world.setWater(wood, 20.0f);
	world.setWater(stone, 20.0f);
	int splashes = 0;
	for (int i = 0; i < 360; ++i)
	{
		world.advance(i / 60.0, 1.0 / 60.0);
		world.finish();
		for (const Contact& c : world.contacts())
			splashes += c.water;
	}
	Pose p;
	ASSERT_TRUE(world.pose(wood, p));
	EXPECT_NEAR(p.position.z, 20.0f, 1.5f);
	ASSERT_TRUE(world.pose(stone, p));
	EXPECT_LT(p.position.z, 2.0f);
	EXPECT_EQ(splashes, 2);
}

TEST(PhysicsWorld, WindCarriesOnlyLightPieces)
{
	PhysicsWorld world;
	const ShapeId shape = cube(world);
	const BodyId cloth = world.addPiece(falling(shape, { 0.0f, 0.0f, 500.0f }, {}, Material::Cloth));
	const BodyId stone = world.addPiece(falling(shape, { 0.0f, 50.0f, 500.0f }, {}, Material::Stone));
	world.setWind({ 30.0f, 0.0f, 0.0f });
	play(world, 0.0, 2.0);
	Pose p;
	ASSERT_TRUE(world.pose(cloth, p));
	EXPECT_GT(p.position.x, 25.0f);
	ASSERT_TRUE(world.pose(stone, p));
	EXPECT_NEAR(p.position.x, 0.0f, 0.1f);
}

TEST(PhysicsWorld, ABlastThrowsPiecesOutwards)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const ShapeId shape = cube(world);
	const BodyId left = world.addPiece(falling(shape, { -10.0f, 0.0f, 1.1f })), right = world.addPiece(falling(shape, { 10.0f, 0.0f, 1.1f })), distant = world.addPiece(falling(shape, { 100.0f, 0.0f, 1.1f }));
	play(world, 0.0, 2.0);
	EXPECT_TRUE(world.sleeps(left));
	world.blast({ 0.0f, 0.0f, 0.0f }, 40.0f, 80.0f);
	play(world, 2.0, 6.0);
	Pose p;
	ASSERT_TRUE(world.pose(left, p));
	EXPECT_LT(p.position.x, -14.0f);
	ASSERT_TRUE(world.pose(right, p));
	EXPECT_GT(p.position.x, 14.0f);
	ASSERT_TRUE(world.pose(distant, p));
	EXPECT_NEAR(p.position.x, 100.0f, 0.1f);
}

TEST(PhysicsWorld, LimitsAndNumbersOfBodies)
{
	Settings settings;
	settings.maxPieces = 16;
	settings.maxFixed = 4;
	PhysicsWorld world(settings);
	world.setTerrain(flat());
	const ShapeId shape = cube(world);
	std::vector<BodyId> bodies;
	for (int i = 0; i < 20; ++i)
		bodies.push_back(world.addPiece(falling(shape, { i * 5.0f, 0.0f, 5.0f })));
	EXPECT_NE(bodies[15], 0u);
	EXPECT_EQ(bodies[16], 0u);
	play(world, 0.0, 0.5);
	world.remove(bodies[3]);
	world.remove(bodies[3]); // twice does no harm
	const BodyId fresh = world.addPiece(falling(shape, { 0.0f, 50.0f, 5.0f }));
	EXPECT_NE(fresh, 0u);
	EXPECT_NE(fresh, bodies[3]);
	play(world, 0.5, 1.0);
	Pose p;
	EXPECT_FALSE(world.pose(bodies[3], p));
	EXPECT_FALSE(world.pose(0, p));
	ASSERT_TRUE(world.pose(fresh, p));
	EXPECT_NEAR(p.position.y, 50.0f, 1.0f);
	EXPECT_EQ(world.stats().pieces, 16);
}

TEST(PhysicsWorld, StartsAgainAfterClear)
{
	PhysicsWorld world;
	for (int match = 0; match < 3; ++match)
	{
		world.clear(match == 1 ? 5000.0 : 0.0); // a loaded game starts late, a new one at 0
		const double start = match == 1 ? 5000.0 : 0.0;
		world.setTerrain(flat(10.0f * match));
		PieceDesc d = falling(cube(world), { 0.0f, 0.0f, 50.0f });
		d.time = start;
		const BodyId body = world.addPiece(d);
		play(world, start, start + 4.0);
		Pose p;
		ASSERT_TRUE(world.pose(body, p));
		EXPECT_NEAR(p.position.z, 10.0f * match + 1.0f, 0.15f);
	}
}

TEST(PhysicsWorld, AJumpInTimeIsNotComputed)
{
	PhysicsWorld world;
	world.setTerrain(flat());
	const BodyId body = world.addPiece(falling(cube(world), { 0.0f, 0.0f, 5.0f }));
	play(world, 0.0, 1.0);
	const auto steps = world.stats().steps;
	world.advance(1000.0, 1.0 / 60.0);
	world.finish();
	const Stats stats = world.stats();
	EXPECT_LE(stats.steps, steps + 14);
	EXPECT_GT(stats.skipped, 50000u);
	Pose p;
	world.advance(1000.0, 1.0 / 60.0);
	EXPECT_TRUE(world.pose(body, p));
	play(world, 0.0, 0.5); // back again
	EXPECT_TRUE(world.pose(body, p));
}

TEST(PhysicsWorld, CostOf300MovingPieces)
{
	PhysicsWorld world;
	world.setTerrain(flat(0.0f, 257));
	std::vector<float> points;
	for (int i = 0; i < 400; ++i)
	{
		const float a = i * 2.39996f, z = 1.0f - 2.0f * (i + 0.5f) / 400.0f, r = std::sqrt(1.0f - z * z);
		points.insert(points.end(), { 2.0f * r * std::cos(a), 1.2f * r * std::sin(a), 0.8f * z });
	}
	const ShapeId shape = world.makeHull(points.data(), 400);
	std::vector<BodyId> bodies;
	double main = 0.0, worst = 0.0;
	int pictures = 0;
	for (int i = 0; i < 360; ++i)
	{
		if (i % 60 == 0) // always about 300 in the air
		{
			for (BodyId body : bodies)
				world.remove(body);
			bodies.clear();
			for (int k = 0; k < 300; ++k)
			{
				PieceDesc d = falling(shape, { (k % 20) * 5.0f, (k / 20) * 5.0f, 10.0f + (k % 7) }, { 20.0f * std::sin(k * 1.1f), 20.0f * std::cos(k * 1.7f), 40.0f });
				d.time = i / 60.0;
				bodies.push_back(world.addPiece(d));
			}
		}
		const auto begin = std::chrono::steady_clock::now();
		world.advance(i / 60.0, 1.0 / 60.0);
		Pose p;
		for (BodyId body : bodies)
			world.pose(body, p);
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
		main += ms;
		worst = std::max(worst, ms);
		++pictures;
		world.finish();
	}
	const Stats stats = world.stats();
	std::printf("300 pieces: drawing thread %.3f ms per picture (worst %.3f), own thread %.2f ms per step (worst %.2f)\n", main / pictures, worst, stats.stepMs, stats.worstStepMs);
	EXPECT_LT(main / pictures, 0.3);
	EXPECT_LT(stats.stepMs, 8.0f);
}

Vec turnedBy(const Quat& q, const Vec& v)
{
	const Vec t { 2 * (q.y * v.z - q.z * v.y), 2 * (q.z * v.x - q.x * v.z), 2 * (q.x * v.y - q.y * v.x) };
	return { v.x + q.w * t.x + q.y * t.z - q.z * t.y, v.y + q.w * t.y + q.z * t.x - q.x * t.z, v.z + q.w * t.z + q.x * t.y - q.y * t.x };
}

TEST(PhysicsWorld, JointsHoldAFigureTogetherAndItComesToRest)
{
	PhysicsWorld world;
	world.clear(0.0);
	world.setTerrain(flat());
	const ShapeId body = world.makeBox({ -1.2f, -1.6f, -2.5f }, { 1.2f, 1.6f, 2.5f }), limb = world.makeBox({ -0.6f, -0.6f, -5.0f }, { 0.6f, 0.6f, 0.0f });
	PieceDesc d;
	d.shape = body;
	d.pose.position = { 0, 0, 20 };
	d.velocity = { 40, 10, 45 };
	d.spin = { 1.0f, 4.0f, 0.5f };
	d.material = Material::Flesh;
	d.group = 1;
	BodyId id[5] = { world.addPiece(d) };
	JointDesc joints[4];
	d.shape = limb;
	for (int i = 0; i < 4; ++i)
	{
		joints[i].anchorA = { 0.0f, i % 2 ? 1.8f : -1.8f, i < 2 ? 2.2f : -2.5f };
		joints[i].alongA = joints[i].alongB = { 0, 0, -1 };
		joints[i].stiff = 0.2f;
		d.pose.position = { joints[i].anchorA.x, joints[i].anchorA.y, 20 + joints[i].anchorA.z };
		id[i + 1] = world.addPiece(d);
		world.join(id[0], id[i + 1], joints[i]);
	}
	float worst = 0.0f, bend = 0.0f;
	for (double t = 0.0; t < 9.0; t += 1.0 / 30.0)
	{
		world.advance(t, 1.0 / 60.0);
		world.finish();
		Pose p[5];
		bool all = true;
		for (int i = 0; i < 5; ++i)
			all &= world.pose(id[i], p[i]);
		for (int i = 0; i < 4 && all; ++i)
		{
			const Vec a = turnedBy(p[0].rotation, joints[i].anchorA);
			const Vec gap { p[0].position.x + a.x - p[i + 1].position.x, p[0].position.y + a.y - p[i + 1].position.y, p[0].position.z + a.z - p[i + 1].position.z };
			worst = std::max(worst, std::sqrt(gap.x * gap.x + gap.y * gap.y + gap.z * gap.z));
			const Vec u = turnedBy(p[0].rotation, { 0, 0, 1 }), v = turnedBy(p[i + 1].rotation, { 0, 0, 1 });
			bend = std::max(bend, std::acos(std::min(1.0f, u.x * v.x + u.y * v.y + u.z * v.z)));
		}
	}
	EXPECT_LT(worst, 0.6f);
	EXPECT_LT(bend, 1.1f); // may swing by 0.8
	EXPECT_GT(bend, 0.2f);
	for (int i = 0; i < 5; ++i)
		EXPECT_TRUE(world.sleeps(id[i])) << i;
	world.remove(id[0]);
	world.remove(id[2]);
	for (double t = 9.0; t < 9.3; t += 1.0 / 30.0)
	{
		world.advance(t, 1.0 / 60.0);
		world.finish();
	}
	Pose p;
	EXPECT_FALSE(world.pose(id[0], p));
	EXPECT_TRUE(world.pose(id[1], p));
}

TEST(PhysicsWorld, AForgottenShapeStaysWithItsBodies)
{
	PhysicsWorld world;
	world.clear(0.0);
	world.setTerrain(flat());
	const ShapeId shape = cube(world);
	const BodyId old = world.addPiece(falling(shape, { 0.0f, 0.0f, 20.0f }));
	play(world, 0.0, 0.5);
	world.forgetShape(shape);
	const BodyId late = world.addPiece(falling(shape, { 20.0f, 0.0f, 20.0f }));
	play(world, 0.5, 4.0);
	Pose p;
	ASSERT_TRUE(world.pose(old, p));
	EXPECT_NEAR(p.position.z, 0.5f * EDGE, 0.1f);
	EXPECT_FALSE(world.pose(late, p));
}

TEST(PhysicsWorld, OneQuestionGivesTheSameAsThree)
{
	PhysicsWorld world;
	world.clear(0.0);
	world.setTerrain(flat());
	const ShapeId shape = cube(world);
	std::vector<BodyId> bodies;
	for (int i = 0; i < 20; ++i)
		bodies.push_back(world.addPiece(falling(shape, { 4.0f * i, 0.0f, 2.0f + 3.0f * i }, { 1.0f, 2.0f, 0.0f })));
	int moving = 0, asleep = 0, unknown = 0;
	for (double t = 0.0; t < 8.0; t += 1.0 / 97.0) // between the steps
	{
		if (t > 1.0 && bodies[3])
		{
			world.remove(bodies[3]);
			bodies[3] = 0;
		}
		world.advance(t, 1.0 / 60.0);
		for (const BodyId body : bodies)
		{
			Pose p;
			PhysicsWorld::Shown s;
			ASSERT_EQ(world.pose(body, p), world.shown(body, s));
			const Vec v = world.velocity(body);
			ASSERT_EQ(world.sleeps(body), s.sleeps);
			ASSERT_TRUE(v.x == s.velocity.x && v.y == s.velocity.y && v.z == s.velocity.z);
			EXPECT_NEAR(p.position.x, s.pose.position.x, 1e-3f);
			EXPECT_NEAR(p.position.y, s.pose.position.y, 1e-3f);
			EXPECT_NEAR(p.position.z, s.pose.position.z, 1e-3f);
			ASSERT_LT(turnBetween(p.rotation, s.pose.rotation), 2e-3f);
			++(!world.pose(body, p) ? unknown : s.sleeps ? asleep : moving);
		}
		world.finish();
	}
	EXPECT_GT(moving, 1000);
	EXPECT_GT(asleep, 1000);
	EXPECT_GT(unknown, 100);
}

#ifdef _WIN32
TEST(PhysicsWorld, MemoryDoesNotGrow)
{
	const auto used = [] {
		PROCESS_MEMORY_COUNTERS_EX info = {};
		GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info), sizeof(info));
		return static_cast<double>(info.PrivateUsage) / (1024.0 * 1024.0);
	};
	PhysicsWorld world;
	double after3 = 0.0;
	for (int match = 0; match < 12; ++match)
	{
		world.clear(0.0);
		world.setTerrain(flat(0.0f, 257));
		const ShapeId shape = cube(world);
		for (int i = 0; i < 400; ++i)
			world.addPiece(falling(shape, { (i % 20) * 6.0f, (i / 20) * 6.0f, 20.0f }));
		play(world, 0.0, 1.0);
		if (match == 2)
			after3 = used();
	}
	const double end = used();
	std::printf("memory after 3 matches %.1f MB, after 12 matches %.1f MB\n", after3, end);
	EXPECT_LT(end - after3, 4.0);
}
#endif
