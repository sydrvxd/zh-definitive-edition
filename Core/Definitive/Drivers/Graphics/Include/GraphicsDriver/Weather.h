// Definitive Edition: falling snow and rain for the graphics driver, see GraphicsDriver/Landscape.h.
//
// The flakes or drops of a layer fill a cube around the camera. A cube is endless: what leaves it on one side comes in on the other, so nothing
// jumps when the camera moves. Three cubes of different size give depth: few big flakes near by, many tiny and pale ones far away.
// Everything is computed by the graphics card from the number of the flake, nothing is stored.
#pragma once

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

struct GfxFallLayer
{
	float box        = 100.0f; // length of the cube
	float ahead      = 0.0f;   // how far the middle of the cube lies in front of the camera
	uint32_t count   = 0u;
	float offset[3]  = {};     // what has fallen and drifted so far, 0 .. box
	float strength   = 1.0f;
	float size       = 1.0f;   // the flakes of this layer against GfxFall::size, clumps far away would be too small to be seen
};

struct GfxFall
{
	static constexpr uint32_t kLayers = 3u;

	float clip[4][4] = {};     // rows: position in the world -> screen
	float eye[3]     = {};
	float forward[3] = {};
	float right[3]   = {};     // of the camera, length 1
	float up[3]      = {};
	float wind[4]    = {};     // direction, strength, seconds
	float color[3]   = { 1.0f, 1.0f, 1.0f };
	bool rain        = false;
	float size       = 0.15f;  // diameter of a flake in the world
	float pixels     = 1000.0f;// size in points of the picture of something with the size 1 at the distance 1
	float mostPixels = 10.0f;
	float sway       = 4.0f;   // how far a flake swings to the side
	float frequency[2] = { 0.0533f, 0.0275f };
	float velocity[3]  = { 0.0f, 0.0f, -25.0f }; // direction and length of the streaks of rain
	GfxFallLayer layers[kLayers];
};

} // namespace RHI
} // namespace Graphics
} // namespace Definitive
