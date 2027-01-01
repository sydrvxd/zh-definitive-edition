// Definitive Edition: what all parts of the picture share: sun, sky, shadow map, lamps, wind.
//
// For C++ (landscape, water, particles ...):
//   #include "GraphicsDriver/SceneShared.h"
//   const GfxScene *scene = Definitive::Graphics::currentScene();   // nullptr if the new light is switched off or not possible
//   const GfxWind &wind = Definitive::Graphics::currentWind();      // always valid
//   const float now = windAt(wind, x, y);                           // strength at this place, 0 = still ... 1 = strong, with gusts
//   W3DRealLight (W3DDevice/GameClient/W3DRealLight.h) fills both before anything of a picture is drawn. Only read them.
//
// For shaders of the Direct3D 11 driver: put getSceneSharedHlsl() (D3D11/Include/SceneSharedHlsl.h) in front of the source. It has the
//   same values and sunVisibleSoft(), sunVisible(), shadowFactor(), lampLight(), windAt(). The slots b3, t6 and s5 are always bound, for vertex shaders b3.
//
// Who does what, so that nothing is applied twice:
//   shadows and lamps on the ground   W3DRealLight::lightGround() multiplies them onto everything that is drawn before it (terrain, roads,
//                                     cliffs). Such a surface must not use shadowFactor() or lampLight() itself. What is drawn later
//                                     (trees, grass) has to do it on its own.
//   edges of shadows                  sunVisibleSoft() for every surface that receives shadows, sunVisible() only for leaves and vertex shaders.
//                                     A shadow must not change from soft to sharp where the ground meets a wall.
//   ambient occlusion                 W3DRealLight::shadeCorners() multiplies it onto everything that wrote depth before it. Nobody has to
//                                     read it; what must not get it (water, smoke, glass) is drawn afterwards.
//
// Only for pictures: nothing of this may ever reach GameLogic.
#pragma once

#include <cmath>
#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace RHI
{

struct GfxWind
{
	float direction[2] = { 0.8660254f, 0.5f }; // where the wind blows to, length 1
	float strength     = 0.5f;                 // average, 0 = still ... 1 = strong
	float seconds      = 0.0f;                 // stands still in the pause; jumps back after 628 s = 200 pi, use only factors with two digits behind the point
};

/// Strength of the wind at a place with the gusts that move over the map. The same formula as windAt() in SceneSharedHlsl.h.
inline float windAt(const GfxWind &wind, float x, float y)
{
	const float along = x * wind.direction[0] + y * wind.direction[1], across = y * wind.direction[0] - x * wind.direction[1], t = wind.seconds;
	return wind.strength * (0.70f + 0.20f * std::sin(0.011f * along - 0.9f * t) + 0.10f * std::sin(0.027f * along + 0.013f * across - 1.7f * t + 1.0f));
}

struct GfxSceneLight // lamp or explosion
{
	float position[3];
	float nearRadius;
	float color[3];
	float farRadius;
};

/// Colours are those of the map as the original uses them (not linear).
struct GfxScene
{
	static constexpr uint32_t kMaxLights = 24u;
	float toSun[3]           = { 0.0f, 0.0f, 1.0f };
	float sunColor[3]        = { 1.0f, 1.0f, 1.0f }; // of the light on the terrain
	float ambientColor[3]    = {};
	float shadowStrength     = 0.0f;  // 0: no shadow map
	float shadowColor[3]     = { 1.0f, 1.0f, 1.0f }; // what is in the shadow is multiplied by this, like in the original
	float groundLevel        = 1.0f;  // brightness of the light on flat ground
	float toShadow[3][4]     = {};    // rows: position in the world -> u, v, depth in the shadow map
	float shadowTexel        = 1.0f;  // size of one texel of the shadow map in the world
	float shine              = 0.0f;  // 0: no gloss and reflections
	float relief             = 1.0f;
	float skyColor[3]        = {};    // surroundings that are reflected
	float horizonColor[3]    = {};
	float groundColor[3]     = {};
	uint32_t numLights       = 0u;
	GfxSceneLight lights[kMaxLights] = {};
	GfxWind wind;
};

} // namespace RHI

const RHI::GfxScene *currentScene();
const RHI::GfxWind &currentWind();
void setWind(const RHI::GfxWind &wind); // only W3DRealLight

/// The options page calls the first one after it wrote Options.ini. Who keeps values of that file compares the number and reads them again.
void pictureOptionsChanged();
unsigned pictureOptionsVersion();

} // namespace Graphics
} // namespace Definitive
