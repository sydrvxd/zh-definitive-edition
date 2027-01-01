// Definitive Edition: breaks the model of a building into pieces that can fall down.
//
// Works for every model without any preparation. Single stones, beams, crates and cloths of a model stay whole, big
// surfaces (walls, roofs, the one hull of an old model) are cut into irregular parts that hang together and get a
// thickness, so that they look like broken masonry from all sides. Knows nothing about the game and nothing about Jolt,
// needs no other thread to wait for it and gives the same pieces for the same model.
#pragma once

#include "Definitive/Physics/PhysicsWorld.h"

#include <cstdint>
#include <vector>

namespace Definitive::Physics
{

struct BreakVertex
{
	Vec position, normal;
	float u = 0.0f, v = 0.0f, u2 = 0.0f, v2 = 0.0f;
	std::uint32_t colour = 0xffffffffu;
};

/// One surface with one material, in the space of the building with z upwards.
struct BreakPart
{
	std::vector<BreakVertex> vertices;
	std::vector<std::uint32_t> indices; // three for each triangle
	int look = 0;						// number of the caller for the material, comes back in ChunkPart
	Material stuff = Material::Stone;
	bool thin = false;					// a fence or a net one can look through: it gets no inner side when it breaks
};

struct BreakSettings
{
	int fewest = 40, most = 120;	// pieces, depending on the size of the building
	float wall = 1.6f;				// thickness of broken walls
	float ground = 1.2f;			// what does not reach higher than this lies on the ground already and is left out
	int mostTriangles = 60000;		// more than this are not added by cutting
	float broken = 24.0f;			// size of the picture on the broken surfaces
	std::uint32_t seed = 1;
};

constexpr int LOOK_BROKEN = -1;		// the broken surfaces, which the model does not have

struct ChunkPart
{
	int look = 0;
	std::vector<BreakVertex> vertices; // around the centre of the chunk
	std::vector<std::uint16_t> indices;
};

struct Chunk
{
	Vec centre;						// in the space of the building
	Vec low, high;					// box around the centre
	float radius = 0.0f;
	float area = 0.0f;
	Material stuff = Material::Stone;
	std::vector<ChunkPart> parts;
	std::vector<float> points;		// for the hull, x y z around the centre
};

std::vector<Chunk> breakUp(const std::vector<BreakPart>& parts, const BreakSettings& settings = {});

}
