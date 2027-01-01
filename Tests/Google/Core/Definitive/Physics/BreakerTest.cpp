// Definitive Edition: tests for breaking models into pieces, see Breaker.h.

#include "Definitive/Physics/Breaker.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace Definitive::Physics;

namespace
{

void addSquare(BreakPart& part, const Vec& a, const Vec& b, const Vec& c, const Vec& d, const Vec& normal)
{
	const std::uint32_t first = static_cast<std::uint32_t>(part.vertices.size());
	for (const Vec& p : { a, b, c, d })
	{
		BreakVertex v;
		v.position = p;
		v.normal = normal;
		part.vertices.push_back(v);
	}
	for (const std::uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u })
		part.indices.push_back(first + i);
}

/// Four walls and a roof, seen from outside.
BreakPart house(float x, float y, float z, float height, int look = 0)
{
	BreakPart part;
	part.look = look;
	addSquare(part, { -x, -y, z }, { x, -y, z }, { x, -y, z + height }, { -x, -y, z + height }, { 0, -1, 0 });
	addSquare(part, { x, -y, z }, { x, y, z }, { x, y, z + height }, { x, -y, z + height }, { 1, 0, 0 });
	addSquare(part, { x, y, z }, { -x, y, z }, { -x, y, z + height }, { x, y, z + height }, { 0, 1, 0 });
	addSquare(part, { -x, y, z }, { -x, -y, z }, { -x, -y, z + height }, { -x, y, z + height }, { -1, 0, 0 });
	addSquare(part, { -x, -y, z + height }, { x, -y, z + height }, { x, y, z + height }, { -x, y, z + height }, { 0, 0, 1 });
	return part;
}

float areaOf(const Chunk& chunk, bool broken)
{
	double area = 0.0;
	for (const ChunkPart& part : chunk.parts)
	{
		if ((part.look == LOOK_BROKEN) != broken)
			continue;
		for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
		{
			const Vec a = part.vertices[part.indices[i]].position, b = part.vertices[part.indices[i + 1]].position, c = part.vertices[part.indices[i + 2]].position;
			const Vec p { b.x - a.x, b.y - a.y, b.z - a.z }, q { c.x - a.x, c.y - a.y, c.z - a.z };
			const Vec n { p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x };
			area += 0.5 * std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
		}
	}
	return static_cast<float>(area);
}

TEST(Breaker, NothingGivesNothing)
{
	EXPECT_TRUE(breakUp({}).empty());
	EXPECT_TRUE(breakUp({ BreakPart() }).empty());
	BreakPart flat; // a triangle without a surface
	flat.vertices.resize(3);
	flat.indices = { 0, 1, 2 };
	EXPECT_TRUE(breakUp({ flat }).empty());
}

TEST(Breaker, AHouseBreaksIntoPiecesOfTheWantedNumberWithTheWholeSurface)
{
	const std::vector<Chunk> chunks = breakUp({ house(40, 30, 0, 50) });
	EXPECT_GE(chunks.size(), 40u);
	EXPECT_LE(chunks.size(), 160u);
	float own = 0.0f, broken = 0.0f;
	for (const Chunk& chunk : chunks)
	{
		own += areaOf(chunk, false);
		broken += areaOf(chunk, true);
		EXPECT_GE(chunk.points.size(), 12u); // at least four corners
		EXPECT_GT(chunk.radius, 0.5f);
		EXPECT_LT(chunk.radius, 40.0f);
		EXPECT_GE(chunk.centre.z + chunk.high.z, 0.0f);
		EXPECT_LE(chunk.centre.z + chunk.high.z, 50.0f + 3.0f);
		for (const ChunkPart& part : chunk.parts)
			for (const std::uint16_t i : part.indices)
				ASSERT_LT(i, part.vertices.size());
	}
	const float whole = 2 * (80 + 60) * 50 + 80 * 60;
	EXPECT_NEAR(own, whole, whole * 0.01f);
	EXPECT_GT(broken, 0.8f * whole); // the inner sides
}

TEST(Breaker, AFenceBreaksButStaysThin)
{
	BreakPart fence = house(60, 60, 2, 10, 1);
	fence.thin = true;
	const std::vector<Chunk> chunks = breakUp({ house(20, 20, 2, 30, 0), fence });
	float wall = 0.0f, surface = 0.0f;
	for (const Chunk& chunk : chunks)
	{
		bool ofFence = false, ofHouse = false;
		for (const ChunkPart& part : chunk.parts)
		{
			ofFence |= part.look == 1;
			ofHouse |= part.look == 0;
		}
		if (ofFence && !ofHouse)
		{
			EXPECT_EQ(areaOf(chunk, true), 0.0f);
			surface += areaOf(chunk, false);
		}
		else
			wall += areaOf(chunk, true);
	}
	EXPECT_GT(surface, 1000.0f);
	EXPECT_GT(wall, 1000.0f);
}

TEST(Breaker, TheSameModelGivesTheSamePieces)
{
	const std::vector<BreakPart> model { house(25, 25, 0, 40, 3), house(10, 10, 40, 12, 7) };
	const std::vector<Chunk> a = breakUp(model), b = breakUp(model);
	ASSERT_EQ(a.size(), b.size());
	for (std::size_t i = 0; i < a.size(); ++i)
	{
		EXPECT_EQ(a[i].centre.x, b[i].centre.x);
		EXPECT_EQ(a[i].centre.z, b[i].centre.z);
		EXPECT_EQ(a[i].points, b[i].points);
		ASSERT_EQ(a[i].parts.size(), b[i].parts.size());
	}
}

TEST(Breaker, SmallThingsStayWholeAndWhatLiesOnTheGroundStays)
{
	BreakPart things = house(40, 40, 0, 40);
	BreakPart crate = house(1.5f, 1.5f, 41, 3, 5); // on the roof
	BreakPart plate;
	plate.look = 9;
	addSquare(plate, { -80, -80, 0.1f }, { 80, -80, 0.1f }, { 80, 80, 0.1f }, { -80, 80, 0.1f }, { 0, 0, 1 });
	int withCrate = 0;
	for (const Chunk& chunk : breakUp({ things, crate, plate }))
		for (const ChunkPart& part : chunk.parts)
		{
			EXPECT_NE(part.look, 9);
			withCrate += part.look == 5;
			if (part.look == 5)
				EXPECT_EQ(part.indices.size(), 30u);
		}
	EXPECT_EQ(withCrate, 1);
}

TEST(Breaker, LooksAndColoursComeBack)
{
	BreakPart part = house(20, 20, 0, 30, 4);
	for (BreakVertex& v : part.vertices)
	{
		v.colour = 0xff204060u;
		v.u = v.position.x;
		v.v2 = v.position.z;
	}
	for (const Chunk& chunk : breakUp({ part }))
		for (const ChunkPart& piece : chunk.parts)
			for (const BreakVertex& v : piece.vertices)
				if (piece.look == 4)
				{
					EXPECT_EQ(v.colour, 0xff204060u);
					EXPECT_NEAR(v.u, v.position.x + chunk.centre.x, 0.01f);
					EXPECT_NEAR(v.v2, v.position.z + chunk.centre.z, 0.01f);
				}
				else
					EXPECT_EQ(piece.look, LOOK_BROKEN);
}

}
