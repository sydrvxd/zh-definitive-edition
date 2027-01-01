// Definitive Edition: trees and bushes of the graphics driver, a part of ILandscape (Landscape.h).
//
// The game side (W3DPlants.cpp) knows where the plants stand, how they lean and how far they have fallen, and hands over one matrix for each.
// The driver draws many of the same kind at once and moves them in the wind. Everything here is only for the picture.
#pragma once

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

struct GfxPlantVertex // as in the files *.tre, see Tools/Landscape/trees.py
{
	float position[3];
	int8_t normal[4];
	uint16_t uv[2];      // half
	uint8_t wind[4];     // weight of the branch, weight of the leaf, phase, light that gets into the crown
	uint8_t look[4];     // place between the two colours, layer of the pictures, 255 = leaf / 0 = wood, free
};

struct GfxPlantModel
{
	static constexpr uint32_t kLods = 3u;
	const GfxPlantVertex *vertices = nullptr;
	uint32_t numVertices           = 0u;
	const uint32_t *indices        = nullptr;
	uint32_t numIndices            = 0u;
	uint32_t firstIndex[kLods]     = {}; // near, middle, far
	uint32_t countIndex[kLods]     = {};
	float height                   = 1.0f;
	float radius                   = 1.0f;
	float colors[3][3]             = {}; // two of the leaves, one of the bark
	float snow                     = 0.0f; // 0 to 1
	float through                  = 0.0f; // light that shines through the leaves
};

struct GfxPlantInstance
{
	float rows[3][4]; // place in the model -> place in the world
	float phase;      // 0 to 1, different for every plant
	float shade;      // brightness: fog of war, pushed aside
	float ground;     // height of the ground, it stands still there
	float wind;       // 0: does not move (fallen)
};

struct GfxPlantGroup // plants of one kind and level behind each other in the list of instances
{
	int32_t model    = -1;
	uint32_t lod     = 0u;
	uint32_t first   = 0u;
	uint32_t count   = 0u;
};

struct GfxPlantView
{
	float clip[4][4]     = {};   // rows: place in the world -> place in the picture
	float eye[3]         = {};
	bool shadowMap       = false; // between beginShadowMap() and endShadowMap(): only depth
	uint32_t shadowMarks = 0u;    // not 0: no plants but their shadows, thrown on the ground along the first light and only counted in the stencil buffer, once
	                              // for every point where these bits are 0; GfxPlantInstance::wind is then the slope of the ground in the direction of the shadow
	bool sceneLight      = false; // the shadow map and the lamps of SceneShared.h are valid
	bool relief          = true;
	float ambient[3]     = {};
	uint32_t lights      = 0u;
	float toLight[4][3]  = {};
	float color[4][3]    = {};
	float wind[4]        = {};    // direction, strength, seconds
};

} // namespace RHI
} // namespace Graphics
} // namespace Definitive
