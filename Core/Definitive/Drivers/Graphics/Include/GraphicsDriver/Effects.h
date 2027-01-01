/*
**	Definitive Edition: What the game hands over to the graphics driver to draw smoke, fire, dust, sparks and debris in one go.
**	W3DEffects.cpp fills it, D3D11Effects.cpp draws it. All positions are world coordinates.
*/
#pragma once

#include <cstddef>
#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace Effects
{

enum : uint32_t { MAX_MATERIALS = 128, MAX_LIGHTS = 48, MAX_CLOUDS = 64, MAX_SHAPES = 16 };

enum SpriteFlags : uint32_t // upper bits of Sprite::kind, the lower 8 are the material
{
	SPRITE_FLAT = 1u << 8,     ///< lies on the ground like the picture of a shock wave, size is half of the width
	SPRITE_CONFORM = 1u << 9,  ///< as before, but follows the hills
	SPRITE_MIRROR = 1u << 10,  ///< the picture is mirrored, for variety
};

struct Sprite
{
	float pos[3];
	float size;     ///< full width
	float color[4]; ///< color of the particle; the last one is the cover (smoke) or 0 (light that is only added)
	float spin[2];  ///< cosine and sine of the angle
	float frame;    ///< moment in the animation
	uint32_t kind;
	float stretch;  ///< height divided by width
	float soft;     ///< distance over which it fades out in front of a wall or the ground
	float cloud;    ///< 0 or the number of its cloud, beginning with 1
	float wear;     ///< 0 to 1: thin places are already gone
};
static_assert(sizeof(Sprite) == 64);

enum MaterialFlags : uint32_t
{
	MATERIAL_LIT = 1u,     ///< gas: two slices, first = light from right, left, top and the cover, second = light from below, behind, heat, light from the front
	MATERIAL_HEAT = 2u,    ///< like gas, but it only bends the picture behind it
	MATERIAL_LOOP = 4u,    ///< the first frame follows the last one
	MATERIAL_STRAIGHT = 8u, ///< the colors have not been multiplied by the cover yet
};                         ///< without LIT: one slice with the roots of the colors and the cover

struct Material // lies as it is in a constant buffer
{
	float rect[4];     ///< left, top, width and height of one frame in the texture
	float slice, columns, frames, motion;
	float tint[4];     ///< average color of the smoke, [3] = contrast between light and shadow side
	float glowLow[4], glowMid[4], glowHigh[4]; ///< colors of the fire at 1/8, 1/2 and full heat; low and mid [3] = brightness of the smoke where it is thin and where it is thick
	float mean[6];     ///< average of the six lights, right, left, top, below, front, behind
	float cover, bright;
	uint32_t flags; float pad[3];
};
static_assert(sizeof(Material) == 144);

struct Light { float pos[3], radius, color[3], unused; };

/// Many puffs that were born together. Each one covers the details of the others, so the whole cloud gets billows of its own that all of its puffs share.
struct Cloud { float center[3], scale /* 1 / width of the pattern */, strength, seed, moved /* how far the billows have rolled */, rise /* 1 / height */; };

/// One piece of debris. The transformation is stored in rows.
struct Piece { float row[3][4]; float color[3]; float shade; };
struct PieceVertex { float pos[3], normal[3]; };
struct Shape { uint32_t first, count; };

struct Sheets ///< all pictures: slices of the same size in BC7 and the speed of the gas in small (RG8 with sign)
{
	uint32_t width, slices, mips, motionWidth;
	const void *const *data; ///< [slice * (mips + 1)]: all mips, then the motion
	uint32_t billowWidth; const void *billows; ///< cube that repeats itself (RGBA8): slope in three directions and density
};

struct Frame
{
	float view[3][4], proj[4][4]; ///< column vectors; proj already for depths from 0 to 1
	float camera[3], time;
	float toSun[3], sunColor[3], ambient[3];
	float wind[2];
	const Material *materials; uint32_t materialCount;
	const Light *lights; uint32_t lightCount;
	const Cloud *clouds; uint32_t cloudCount;
	const Sprite *flat; uint32_t flatCount;       ///< on the ground, drawn first in the given order
	const Sprite *sprites; uint32_t spriteCount;  ///< sorted from far to near
	const Sprite *heat; uint32_t heatCount;
	const PieceVertex *shapeVertices; uint32_t shapeVertexCount; ///< never change
	const Shape *shapes; uint32_t shapeCount;
	const Piece *pieces; const uint32_t *pieceCounts; ///< sorted by shape
};

bool loadSheets(void *d3d8Device, const Sheets &sheets); ///< may be called from another thread
bool draw(void *d3d8Device, const Frame &frame);         ///< false: not possible with this graphics driver, nothing was drawn

struct Hook
{
	void *deviceToken = nullptr;
	bool (*loadSheets)(void *deviceToken, const Sheets &sheets) = nullptr;
	bool (*draw)(void *deviceToken, const Frame &frame) = nullptr;
};
void registerHook(const Hook &hook);
void unregisterHook(void *deviceToken);

} // namespace Effects
} // namespace Graphics
} // namespace Definitive
