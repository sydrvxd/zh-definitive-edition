// Definitive Edition: blades of grass and loose stones for the graphics driver, see GraphicsDriver/Landscape.h.
//
// Neither exists in the original as a body, they are off as long as nobody asks for it. The game side only says which patches of the map can be seen.
// Where blades grow, their colour and their light come from the ground below them (setGroundNature, setGroundCover), so that every map keeps its colours.
#pragma once

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

struct GfxGrassPatch
{
	float x = 0.0f, y = 0.0f; // corner
	float share = 1.0f;       // 0 .. 1, fewer blades far away
	float width = 1.0f;       // of the blades, more far away: they must not be smaller than a point of the picture
	float water = -1.0e9f;    // height of the water, nothing grows below it
	float points = 1.0f;      // of the picture for one unit, smaller stones are left out
};

struct GfxGrass
{
	static constexpr uint32_t kPressed = 256u;  // cells of the picture with the pressed grass

	float clip[4][4] = {};    // rows: position in the world -> screen
	float eye[3]     = {};
	float wind[4]    = {};    // direction, strength, seconds
	float patchSize  = 20.0f;
	uint32_t tufts   = 200u;  // for every patch
	float tallest    = 2.2f;  // units
	// The patches come in this order: grass near and far, stones near and far. Near ones are finer, small pebbles lie only there.
	uint32_t numNear = 0u, numFar = 0u, numNearStones = 0u, numFarStones = 0u;
	uint32_t stones = 24u, pebbles = 120u; // for every patch
	const uint8_t *pressed = nullptr; // kPressed * kPressed, 255 = lies flat; repeats, cell = floor(position / pressedCell) & (kPressed - 1)
	float pressedCell = 4.0f;
	float fogScale[2] = {};   // position in the world -> coordinates of the picture of the fog, see setFog
};

} // namespace RHI
} // namespace Graphics
} // namespace Definitive
