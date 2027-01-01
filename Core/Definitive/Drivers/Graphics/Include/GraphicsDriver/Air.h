// Definitive Edition: haze, wind-blown dust, drifting snow and splashes of the rain for the graphics driver, see GraphicsDriver/Landscape.h.
#pragma once

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

struct GfxAir
{
	float clip[4][4] = {};     // rows: position in the world -> screen
	float eye[3]     = {};
	float wind[4]    = {};     // direction, strength, seconds
	float haze[4]    = {};     // colour, most that it covers
	float hazeStart  = 400.0f, hazeLength = 900.0f; // units from the camera
	float dust[4]    = {};     // colour, strength; only over loose sand
	float snow[4]    = {};     // colour, strength; only over snow
	float drift[2]   = {};     // how far the wind has carried the air, in units; both patterns repeat after kRepeat
	float fogScale[2] = {};    // see setFog
	static constexpr float kRepeat = 2880.0f;
};

struct GfxSplashes
{
	float clip[4][4] = {};
	float middle[2]  = {};     // place in the world that the camera looks at
	float reach      = 400.0f; // half the side of the square with splashes
	uint32_t count   = 0u;
	float seconds    = 0.0f;
	float color[4]   = {};     // with strength
	float fogScale[2] = {};
	float pixels     = 1.0f;   // size of the picture of 1 unit at distance 1
	float eye[3]     = {};
};

} // namespace RHI
} // namespace Graphics
} // namespace Definitive
