// Definitive Edition: ground, plants and weather of the graphics driver.
//
// The game side (W3DLandscape.cpp) hands over what a map consists of, the driver draws it with its own shaders. Everything here is only for
// the picture. Get the object with Gfx::landscape(device); it is null if the driver cannot do it, then everything is drawn like in the original.
//
// Ground: the triangles still come from the terrain, road and scorch code of the game, so that depth and outline stay exactly the same.
// Between setGroundPass(Terrain) and setGroundPass(None) they are drawn with the ground shader, which finds out by itself from the position
// which materials lie there. Shadows and lamps (SceneShared.h) are already in it, because relief needs the light for every pixel:
// W3DRealLight::lightGround() must not be called for a picture whose ground was drawn like this.
#pragma once

#include "GraphicsDriver/Air.h"
#include "GraphicsDriver/Grass.h"
#include "GraphicsDriver/Plants.h"
#include "GraphicsDriver/Weather.h"

#include <cstddef>
#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

/// One kind of ground ("terrain type" of a map). Repeats every 1 / scale units; the picture lies with its upper edge to the north.
struct GfxGroundLayer
{
	float scale      = 1.0f / 80.0f;
	float offset[2]  = {};    // added to the coordinates of the picture
	float relief     = 1.0f;  // strength of the normals
	float depth      = 1.0f;  // height of the relief in the world, for the shadows in it
	float gloss      = 0.0f;
	int32_t detail   = -1;    // fine structure for the near view, -1: none
	bool madeByHand  = false; // plates, fields, asphalt: the pattern must not be shifted, edges stay straight
	float averageHeight = 0.5f; // 0 .. 1, decides who lies on top where two kinds of ground meet
	float ownShadow  = 1.0f;  // light that is left on average when the relief casts its shadows
	float soak       = 0.3f;  // how much darker it gets when it is wet
	float grass      = 0.0f;  // share of grass, blades take their colour only from such layers
};

/// Pictures with all levels, one after the other. color: BC7, RGB without light, A = height; relief: BC5, normal (x to the east, y to the north).
struct GfxGroundImage
{
	const uint8_t *color  = nullptr;
	const uint8_t *relief = nullptr;
};

struct GfxGroundMap
{
	uint32_t width = 0u, height = 0u;  // points, with the border
	uint32_t border = 0u;
	float cellSize = 10.0f;
	float heightScale = 0.625f;
	const uint8_t *heights = nullptr;
	/// For every cell: bits 0-7 layer, 8-15 second layer, 16-23 third layer (255: none), 24-27 corners with the second layer, 28-31 with the third.
	/// Corners in the order (0,0) (1,0) (1,1) (0,1).
	const uint32_t *cells = nullptr;
};

struct GfxGroundLight
{
	float ambient[3] = {};
	uint32_t count = 0u;
	float toLight[4][3] = {};
	float color[4][3] = {};
	float cloudScale = 0.0f;           // 0: no clouds. Texture 0 of the draws holds them
	float cloudOffset[2] = {};
	float lightMapScale = 0.0f;        // 0: none. Texture 1 of the draws holds it
	float waterFade[3] = { 1.0f, 1.0f, 1.0f }; // colour of the ground deep under water
	float waterLevel = -1.0e9f;        // below it the ground gets darker, like in the original
	float wetness = 0.0f;              // 0 .. 1, rain; the shores are wet by themselves (setWater)
};

struct GfxGroundQuality
{
	int32_t level = 3;                 // 1: one sample for each material, 2: no visible repetition, 3: shadows in the relief and fine structure
	float relief = 1.0f;
	float detail = 1.0f;
	float variation = 1.0f;
	bool sceneLight = false;           // the shadow map and the lamps of SceneShared.h are valid for this picture
};

enum class GfxGroundPass : uint32_t
{
	None = 0,
	Terrain, // texture 0: clouds, texture 1: light map
	Decal,   // roads, scorch marks, tracks: texture 0 with alpha, texture 1: clouds, texture 2: light map
	Surface  // things that keep their look and light of the corners (bridges, foundations), only shadows and lamps are added. Texture 1: clouds
};

class ILandscape
{
public:
	virtual ~ILandscape() = default;

	/// Another number after the graphics card was lost: ground, trees and all maps are gone then and have to be handed over again.
	virtual uint32_t generation() const = 0;

	/// size: width and height of the pictures, details have detailSize. Returns false if there is not enough memory.
	virtual bool setGroundLayers(const GfxGroundLayer *layers, const GfxGroundImage *images, uint32_t count, uint32_t size) = 0;
	virtual bool setGroundDetails(const GfxGroundImage *images, uint32_t count, uint32_t size) = 0;
	virtual bool setGroundMap(const GfxGroundMap &map) = 0;
	/// Call it for every picture: finds out by itself what has changed.
	virtual void updateGroundHeights(const uint8_t *heights) = 0;
	virtual void setGroundLight(const GfxGroundLight &light) = 0;
	virtual void setGroundQuality(const GfxGroundQuality &quality) = 0;
	virtual void releaseGround() = 0;
	/// Returns false if the pass cannot be drawn with the new shader.
	virtual bool setGroundPass(GfxGroundPass pass) = 0;

	/// What the ground of the map consists of, for every point: share of grass, of loose sand and dust, of snow, length of the grass / 4 units
	virtual bool setGroundNature(const uint8_t *rgba) = 0;
	/// Where no grass can stand (255): roads, houses. Any size, covers the same area as the cells of the map.
	virtual bool setGroundCover(const uint8_t *cover, uint32_t width, uint32_t height) = 0;
	/// Height of the water for every point of the map, far below the ground where there is none
	virtual bool setWater(const float *heights) = 0;
	/// Fog of war, 255 = everything can be seen
	virtual bool setFog(const uint8_t *fog, uint32_t width, uint32_t height) = 0;
	virtual bool drawGrass(const GfxGrass &grass, const GfxGrassPatch *patches, uint32_t count) = 0;

	/// Trees and bushes: arrays with the pictures of leaves and bark, all levels one after the other. color: BC7, A = shape of the leaves; relief: BC5
	virtual bool setPlantImages(const GfxGroundImage *images, uint32_t count, uint32_t size) = 0;
	virtual int32_t addPlant(const GfxPlantModel &model) = 0; // number for GfxPlantGroup, -1: not possible
	virtual bool drawPlants(const GfxPlantView &view, const GfxPlantInstance *instances, uint32_t numInstances, const GfxPlantGroup *groups, uint32_t numGroups) = 0;

	/// Snow or rain into the finished picture, behind it only what is nearer to the camera can be seen.
	virtual bool drawFall(const GfxFall &fall) = 0;

	/// Haze, dust and drifting snow over the finished picture, before smoke and fire.
	virtual bool drawAir(const GfxAir &air) = 0;
	/// Rings where drops of rain hit the ground and the water
	virtual bool drawSplashes(const GfxSplashes &splashes) = 0;

	virtual uint64_t usedMemory() const = 0; // bytes in graphics memory
};

} // namespace RHI

RHI::ILandscape *landscape(void *d3d8Device);

} // namespace Graphics
} // namespace Definitive
