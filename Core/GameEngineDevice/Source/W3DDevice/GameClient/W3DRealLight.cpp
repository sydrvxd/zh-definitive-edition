/*
**	Definitive Edition: Light for every pixel, shadows of the sun with a shadow map, light of explosions on the ground and
**	natural darkness in corners, see W3DRealLight.h.
**
**	Only the picture is changed here. The lines in Options.ini:
**	  AdvancedLighting = no  everything on this page off, like in the original
**	  AdvancedShadows = no   the shadows of the original
**	  SunShadows = 1/2       shadow map with 2048 / 4096 points
**	  CornerShade = no       no darkness in corners
**	  Reflections = no       no gloss
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "Definitive/Diagnostics/PerfStats.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/IGfxBackend.h"
#include "GraphicsDriver/SceneShared.h"
#include "GameLogic/ScriptEngine.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/W3DDynamicLight.h"
#include "W3DDevice/GameClient/W3DPlants.h"
#include "W3DDevice/GameClient/W3DPicturePhysics.h"
#include "W3DDevice/GameClient/W3DProjectedShadow.h"
#include "W3DDevice/GameClient/W3DRealLight.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/W3DVolumetricShadow.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/rinfo.h"
#include "WW3D2/shader.h"
#include "WW3D2/shadowdepth.h"
#include "WW3D2/ww3d.h"

namespace Gfx = Definitive::Graphics;

namespace
{

struct RealLightOptions
{
	unsigned version = 0;
	Bool pixelLight = TRUE;
	Int shadows = 2;
	Bool corners = TRUE;
	Bool shine = TRUE;
};

RealLightOptions s_options;
Gfx::RHI::GfxScene s_scene;
ShadowDepthClass s_depth;
Bool s_active = FALSE, s_sunShadows = FALSE;

const RealLightOptions &options()
{
	if (s_options.version != Gfx::pictureOptionsVersion())
	{
		OptionPreferences pref;
		auto isOn = [&pref](const char *key) {
			OptionPreferences::const_iterator it = pref.find(key);
			return it == pref.end() || it->second.compareNoCase("no") != 0;
		};
		s_options.version = Gfx::pictureOptionsVersion();
		s_options.pixelLight = isOn("AdvancedLighting");
		s_options.corners = isOn("CornerShade");
		s_options.shine = isOn("Reflections");
		OptionPreferences::const_iterator it = pref.find("SunShadows");
		s_options.shadows = !isOn("AdvancedShadows") ? 0 : it == pref.end() ? 2 : std::clamp(atoi(it->second.str()), 0, 2);
	}
	return s_options;
}

void *device()
{
	return DX8Wrapper::_Get_D3D_Device8();
}

void setColor(float *to, Real r, Real g, Real b)
{
	to[0] = std::clamp(r, 0.0f, 1.0f);
	to[1] = std::clamp(g, 0.0f, 1.0f);
	to[2] = std::clamp(b, 0.0f, 1.0f);
}

/// The colours of the surroundings that gloss reflects follow the light of the map: evening and night have another sky than noon.
void setSurroundings(const Vector3 &toSun)
{
	const GlobalData::TerrainLighting &sun = TheGlobalData->m_terrainObjectsLighting[TheGlobalData->m_timeOfDay][0];
	const RGBColor &d = sun.diffuse, &a = sun.ambient;
	const Real most = std::max({ d.red, d.green, d.blue, 0.05f });
	const Real level = std::min(1.0f, 0.55f * (d.red + d.green + d.blue) / 3.0f + 1.1f * (a.red + a.green + a.blue) / 3.0f);
	const Real tr = d.red / most, tg = d.green / most, tb = d.blue / most;
	setColor(s_scene.skyColor, level * (0.42f + 0.18f * tr), level * (0.55f + 0.18f * tg), level * (0.74f + 0.18f * tb));
	setColor(s_scene.horizonColor, level * (0.35f + 0.62f * tr), level * (0.38f + 0.58f * tg), level * (0.45f + 0.48f * tb));
	const Real flat = std::max(toSun.Z, 0.0f);
	setColor(s_scene.groundColor, 0.50f * (a.red + d.red * flat), 0.45f * (a.green + d.green * flat), 0.37f * (a.blue + d.blue * flat));
}

/// The breeze of the map (it also moves the trees) as the common wind, see SceneShared.h.
void setCommonWind()
{
	Gfx::RHI::GfxWind wind;
	if (TheScriptEngine)
	{
		const BreezeInfo &breeze = TheScriptEngine->getBreezeInfo();
		const Real length = sqrtf(breeze.m_directionVec.x * breeze.m_directionVec.x + breeze.m_directionVec.y * breeze.m_directionVec.y);
		if (length > 0.01f)
		{
			wind.direction[0] = breeze.m_directionVec.x / length;
			wind.direction[1] = breeze.m_directionVec.y / length;
		}
		const Real usual = 2.0f * 0.07f * PI / 4.0f; // what the original sets for maps without own values
		wind.strength = std::clamp(0.5f * sqrtf(std::max(breeze.m_intensity + breeze.m_lean, 0.0f) / usual), 0.15f, 1.0f);
	}
	wind.seconds = (float)fmod(WW3D::Get_Sync_Time() * 0.001, 628.318530718);
	Gfx::setWind(wind);
	s_scene.wind = wind;
}

Real brightnessOfFlatGround()
{
	Real sum = 0.0f;
	for (Int i = 0; i < TheGlobalData->m_numGlobalLights; ++i)
	{
		const Coord3D &p = TheGlobalData->m_terrainLightPos[i];
		const RGBColor &d = TheGlobalData->m_terrainDiffuse[i], &a = TheGlobalData->m_terrainAmbient[i];
		const Real length = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
		const Real angle = length > 0.0f ? std::max(-p.z / length, 0.0f) : 0.0f;
		sum += (d.red + d.green + d.blue) / 3.0f * angle;
		if (i == 0)
			sum += (a.red + a.green + a.blue) / 3.0f;
	}
	return std::clamp(sum, 0.15f, 1.0f);
}

void collectLights(RTS3DScene &scene, const CameraClass &camera)
{
	s_scene.numLights = 0;
	for (RefRenderObjListIterator it(scene.getDynamicLights()); !it.Is_Done() && s_scene.numLights < Gfx::RHI::GfxScene::kMaxLights; it.Next())
	{
		W3DDynamicLight *light = static_cast<W3DDynamicLight *>(it.Peek_Obj());
		if (!light->isEnabled() || light->Get_Type() != LightClass::POINT)
			continue;
		double inner = 0.0, outer = 0.0;
		light->Get_Far_Attenuation_Range(inner, outer);
		if (outer <= 0.1 || camera.Cull_Sphere(SphereClass(light->Get_Position(), (float)outer)))
			continue;
		Vector3 diffuse, ambient;
		light->Get_Diffuse(&diffuse);
		light->Get_Ambient(&ambient);
		const Vector3 color = (diffuse + ambient) * light->Get_Intensity();
		if (color.X + color.Y + color.Z < 0.02f)
			continue;
		Gfx::RHI::GfxSceneLight &to = s_scene.lights[s_scene.numLights++];
		const Vector3 position = light->Get_Position();
		to.position[0] = position.X;
		to.position[1] = position.Y;
		to.position[2] = position.Z;
		to.nearRadius = std::clamp((float)inner, 0.0f, (float)outer);
		to.farRadius = (float)outer;
		to.color[0] = color.X;
		to.color[1] = color.Y;
		to.color[2] = color.Z;
	}
}

/// The corners of the part of the view that lies between two heights.
void clipToHeights(const Vector3 corner[8], Real low, Real high, std::vector<Vector3> &points)
{
	static const Int edge[12][2] = { { 0, 1 }, { 2, 3 }, { 0, 2 }, { 1, 3 }, { 4, 5 }, { 6, 7 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
	for (const auto &e : edge)
	{
		const Vector3 &p = corner[e[0]], &q = corner[e[1]];
		if (p.Z >= low && p.Z <= high)
			points.push_back(p);
		if (q.Z >= low && q.Z <= high)
			points.push_back(q);
		for (const Real level : { low, high })
			if ((p.Z - level) * (q.Z - level) < 0.0f)
				points.push_back(p + (q - p) * ((level - p.Z) / (q.Z - p.Z)));
	}
}

/// Fits the camera of the sun to the visible part of the map. It moves only in whole points of the shadow map, otherwise the edges of the shadows would flicker.
Bool drawShadowMap(const CameraClass &camera, const Vector3 &toSun)
{
	Definitive::Diagnostics::PerfStats::ScopedNsTimer timer(&Definitive::Diagnostics::PerfStats::addShadowMapNs);
	const Int size = options().shadows >= 2 ? 4096 : 2048;
	Real low = TheTerrainRenderObject->getMinHeight() - 5.0f, high = TheTerrainRenderObject->getMaxHeight() + 60.0f;
	const Real kFarthest = 2400.0f;

	Vector3 corner[8];
	const FrustumClass &frustum = camera.Get_Frustum();
	for (Int i = 0; i < 4; ++i)
	{
		corner[i] = frustum.Corners[i];
		Vector3 ray = frustum.Corners[i + 4] - corner[i];
		const Real length = ray.Length();
		corner[i + 4] = corner[i] + ray * (length > kFarthest ? kFarthest / length : 1.0f);
	}
	std::vector<Vector3> points;
	clipToHeights(corner, low, high, points);
	if (points.empty())
		return FALSE;
	// Only the heights that can be seen count, a low sun would need a much bigger map otherwise.
	AABoxClass box(points.data(), (int)points.size());
	Real least_height = high, most_height = low;
	for (Int i = 0; i < 24 * 24; ++i)
	{
		const Real height = TheTerrainRenderObject->getHeightMapHeight(box.Center.X + box.Extent.X * ((i % 24) / 11.5f - 1.0f), box.Center.Y + box.Extent.Y * ((i / 24) / 11.5f - 1.0f), nullptr);
		least_height = std::min(least_height, height);
		most_height = std::max(most_height, height);
	}
	low = std::max(low, floorf(least_height / 10.0f) * 10.0f - 10.0f);
	high = std::min(high, ceilf(most_height / 10.0f) * 10.0f + 50.0f);
	points.clear();
	clipToHeights(corner, low, high, points);
	if (points.empty())
		return FALSE;

	// The map is turned like the camera so that little of it is wasted, in steps so that it stands still most of the time.
	const Vector3 right = camera.Get_Transform().Get_X_Vector();
	const Real step = WWMATH_PI / 12.0f;
	const Real yaw = floorf(atan2f(right.Y, right.X) / step + 0.5f) * step;
	const Vector3 z = toSun;
	Vector3 x(cosf(yaw), sinf(yaw), 0.0f);
	x -= z * Vector3::Dot_Product(x, z);
	x.Normalize();
	Vector3 y;
	Vector3::Cross_Product(z, x, &y);

	Vector3 least(1e9f, 1e9f, 1e9f), most(-1e9f, -1e9f, -1e9f);
	for (const Vector3 &p : points)
	{
		const Vector3 at(Vector3::Dot_Product(p, x), Vector3::Dot_Product(p, y), Vector3::Dot_Product(p, z));
		least.Set(std::min(least.X, at.X), std::min(least.Y, at.Y), std::min(least.Z, at.Z));
		most.Set(std::max(most.X, at.X), std::max(most.Y, at.Y), std::max(most.Z, at.Z));
	}
	const Real wanted = std::max(most.X - least.X, most.Y - least.Y) * 0.5f * 1.03f;
	static Real half = 0.0f;	// changes only if it has to
	const Real rounded = ceilf(wanted / 48.0f) * 48.0f;
	if (rounded > half || rounded < half * 0.85f)
		half = rounded;
	const Real texel = 2.0f * half / size;
	const Real cx = floorf((least.X + most.X) * 0.5f / texel) * texel, cy = floorf((least.Y + most.Y) * 0.5f / texel) * texel;
	const Real top = ceilf((most.Z + 250.0f) / 50.0f) * 50.0f, range = ceilf((top - least.Z + 20.0f) / 100.0f) * 100.0f;

	Matrix3D sunCamera(x, y, z, x * cx + y * cy + z * top);
	s_depth.Begin(sunCamera, half, size);
	s_depth.Set_Visible(points.data(), (int)points.size());
	if (TheW3DVolumetricShadowManager)
		TheW3DVolumetricShadowManager->collectCasters(s_depth);
	if (TheW3DProjectedShadowManager)
		TheW3DProjectedShadowManager->collectCasters(s_depth);
	W3DPlants::collectOldTrees(s_depth);
	if (TheW3DPicturePhysics)
		TheW3DPicturePhysics->collectCasters(s_depth);
	if (!Gfx::beginShadowMap(device(), size))
		return FALSE;
	s_depth.Render(range);

	const Real scale = 0.5f / half, shift = 0.5f + 0.5f / size; // the picture of Direct3D 8 lies half a pixel away
	const Vector3 u = x * scale, v = y * -scale, d = z * (-1.0f / range);
	const float rows[3][4] = {
		{ u.X, u.Y, u.Z, shift - cx * scale },
		{ v.X, v.Y, v.Z, shift + cy * scale },
		{ d.X, d.Y, d.Z, top / range } };
	W3DPlants::drawShadows(camera, toSun, rows);
	Gfx::endShadowMap(device());
	memcpy(s_scene.toShadow, rows, sizeof(rows));
	s_scene.shadowTexel = texel;
	return TRUE;
}

/// Puts the camera of the picture into the graphics driver, the effects read it there.
void applyCamera(RenderInfoClass &rinfo)
{
	rinfo.Camera.Apply();
	Renderer::Set_World_Identity();
	Renderer::Apply_Render_State_Changes();
}

} // namespace

Bool W3DRealLight::isActive()
{
	return s_active;
}

Bool W3DRealLight::hasSunShadows()
{
	return s_active && s_sunShadows;
}

void W3DRealLight::beginScene(RTS3DScene &scene, RenderInfoClass &rinfo)
{
	s_active = s_sunShadows = FALSE;
	if (!ShaderClass::Is_Backface_Culling_Inverted())
		setCommonWind();
	if (!TheTerrainRenderObject || !TheW3DShadowManager || ShaderClass::Is_Backface_Culling_Inverted() || !options().pixelLight || !Gfx::supportsSceneEffects(device()))
		return;
	Vector3 toSun = TheW3DShadowManager->getLightPosWorld(0);
	toSun.Normalize();
	s_scene.toSun[0] = toSun.X;
	s_scene.toSun[1] = toSun.Y;
	s_scene.toSun[2] = toSun.Z;
	s_scene.groundLevel = brightnessOfFlatGround();
	const RGBColor &sunColor = TheGlobalData->m_terrainDiffuse[0], &ambientColor = TheGlobalData->m_terrainAmbient[0];
	setColor(s_scene.sunColor, sunColor.red, sunColor.green, sunColor.blue);
	setColor(s_scene.ambientColor, ambientColor.red, ambientColor.green, ambientColor.blue);
	s_scene.shine = options().shine ? 1.0f : 0.0f;
	s_scene.relief = 1.0f;
	setSurroundings(toSun);
	collectLights(scene, rinfo.Camera);

	s_scene.shadowStrength = 0.0f;
	if (options().shadows > 0 && TheGlobalData->m_useShadowVolumes && toSun.Z > 0.1f)
	{
		s_sunShadows = drawShadowMap(rinfo.Camera, toSun);
		applyCamera(rinfo);
		const UnsignedInt color = TheW3DShadowManager->getShadowColor();
		setColor(s_scene.shadowColor, ((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f);
		s_scene.shadowStrength = s_sunShadows ? 1.0f : 0.0f;
	}
	Gfx::setScene(device(), &s_scene);
	s_active = TRUE;
}

void W3DRealLight::lightGround(RenderInfoClass &rinfo)
{
	if (s_active && (s_sunShadows || s_scene.numLights > 0))
	{
		applyCamera(rinfo);
		Gfx::drawGroundLight(device());
	}
}

void W3DRealLight::shadeCorners(RenderInfoClass &rinfo)
{
	if (!s_active)
		return;
	applyCamera(rinfo);
	if (options().corners)
		Gfx::drawOcclusion(device(), Gfx::RHI::GfxOcclusionParams());
	Gfx::prepareWater(device());
}

void W3DRealLight::endScene()
{
	if (s_active)
		Gfx::setScene(device(), nullptr);
	s_active = s_sunShadows = FALSE;
	ShadowDepthClass::Forget_Deformed();
}
