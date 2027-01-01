/*
**	Definitive Edition: Snow and rain with depth, wind and light, see W3DWeather.h.
**
**	The line in Options.ini:
**	  Weather = 0/1/2/3      like the original / few flakes / normal / everything
**	  ExtraWeather = yes/no  snow and showers on maps without weather of their own, normally no
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <cmath>

#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "GameClient/Snow.h"
#include "GameLogic/GameLogic.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/Landscape.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/W3DLandscape.h"
#include "W3DDevice/GameClient/W3DMapState.h"
#include "W3DDevice/GameClient/W3DWeather.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/shader.h"
#include "WW3D2/ww3d.h"
#include "WWMath/matrix3d.h"
#include "WWMath/matrix4.h"

namespace Gfx = Definitive::Graphics;

namespace
{

Int s_level = -1;
Int s_extra = -1;	// setting ExtraWeather
Int s_extraKind = -1;	// for this map: 0 nothing, 1 snow, 2 rain
double s_seconds = 0.0;	// how long it has been snowing
double s_drift[2] = { 0.0, 0.0 };	// how far the wind has carried the air
double s_carried = 0.0;	// the same for dust and drifting snow, along the wind
Bool s_failed = FALSE, s_airFailed = FALSE;

float wrapped(double value, double length)
{
	const double rest = fmod(value, length);
	return (float)(rest < 0.0 ? rest + length : rest);
}

void clipMatrix(float (&clip)[4][4], float &pixels) // pixels: points of the picture for 1 unit at distance 1
{
	DX8Wrapper::Apply_Render_State_Changes();
	Matrix4x4 view4, project4;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_VIEW, view4);
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION, project4);
	const float *v = (const float *)&view4, *p = (const float *)&project4;
	for (Int row = 0; row < 4; ++row)
		for (Int col = 0; col < 4; ++col)
			for (Int k = 0; k < 4; ++k)
				clip[row][col] += v[col * 4 + k] * p[k * 4 + row]; // Direct3D 8 multiplies vectors from the left
	Int width = 0, height = 0, bits = 0;
	bool windowed = false;
	WW3D::Get_Render_Target_Resolution(width, height, bits, windowed);
	pixels = fabsf(p[5]) * height * 0.5f;
}

/// Light on flat ground without shadows. sun: share of the lamps of the map
void groundLight(Real (&light)[3], Real sun)
{
	light[0] = TheGlobalData->m_terrainAmbient[0].red;
	light[1] = TheGlobalData->m_terrainAmbient[0].green;
	light[2] = TheGlobalData->m_terrainAmbient[0].blue;
	for (Int i = 0; i < TheGlobalData->m_numGlobalLights; ++i)
	{
		light[0] += TheGlobalData->m_terrainDiffuse[i].red * sun;
		light[1] += TheGlobalData->m_terrainDiffuse[i].green * sun;
		light[2] += TheGlobalData->m_terrainDiffuse[i].blue * sun;
	}
}

Bool isRain(const WeatherSetting &setting)
{
	AsciiString name = setting.m_snowTexture;
	name.toLower();
	return strstr(name.str(), "rain") != nullptr;	// rain is snow with another picture and more speed
}

/// What falls. The names and values are those of WeatherSetting.
struct Falling
{
	Real box, density, velocity, amplitude, frequency[2], size, mostSize;
	Real share;	// 1: as much as the settings say
	Bool rain;
};

/// Kind of the additional weather, share: how much falls at the moment
Int getExtra(Real &share)
{
	share = 0.0f;
	if (TheWeatherSetting->m_snowEnabled || !W3DMapState::getMap() || W3DWeather::getLevel() <= 0)
		return 0;
	if (s_extra < 0)
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("ExtraWeather");
		s_extra = it != pref.end() && it->second.compareNoCase("yes") == 0 ? 1 : 0;
	}
	if (!s_extra || !TheGameLogic || TheGameLogic->isInShellGame())
		return 0;
	if (s_extraKind < 0)
	{
		// lying snow gets more of it, green land gets rain, deserts and bare cities stay dry
		double grass = 0.0, dust = 0.0, snow = 0.0;
		const std::vector<W3DMapState::Nature> &nature = W3DMapState::getNature();
		for (const W3DMapState::Nature &point : nature)
		{
			grass += point.grass;
			dust += point.dust;
			snow += point.snow;
		}
		const double all = 255.0 * std::max<size_t>(nature.size(), 1);
		s_extraKind = snow > all * 0.25 ? 1 : grass > all * 0.20 && grass > dust ? 2 : 0;
	}
	// one shower in 7 minutes, the match begins dry
	const double wave = 0.5 - 0.5 * cos(s_seconds * (6.283185307 / 420.0));
	const Real step = (Real)std::clamp((wave - 0.35) / 0.35, 0.0, 1.0);
	share = step * step * (3.0f - 2.0f * step);
	if (s_extraKind == 1)
		share = 0.35f + 0.65f * share;
	return s_extraKind;
}

/// The place on the ground in the middle of the picture, and how far away it is
Real lookAt(const CameraClass &camera, Vector3 &place)
{
	const Vector3 eye = camera.Get_Position(), back = camera.Get_Transform().Get_Z_Vector();
	const Real height = std::max(eye.Z - W3DMapState::getGroundAt(eye.X, eye.Y), 10.0f), way = back.Z > 0.1f ? std::min(height / back.Z, 2000.0f) : 2000.0f;
	place = eye - back * way;
	return way;
}

} // namespace

void W3DWeather::optionsChanged()
{
	s_level = s_extra = s_extraKind = -1;
	s_failed = s_airFailed = FALSE;
	s_seconds = 0.0;
}

Int W3DWeather::getLevel()
{
	if (TheLandscapeTestLevel >= 0)
		return TheLandscapeTestLevel;
	if (s_level < 0)
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("Weather");
		s_level = it == pref.end() ? 3 : std::clamp(atoi(it->second.str()), 0, 3);
	}
	return s_level;
}

void W3DWeather::advance(Real seconds)
{
	const Gfx::RHI::GfxWind &wind = Gfx::currentWind();
	s_seconds += seconds;
	s_drift[0] += seconds * wind.direction[0] * wind.strength;
	s_drift[1] += seconds * wind.direction[1] * wind.strength;
	s_carried = fmod(s_carried + seconds * wind.strength * 30.0, (double)Gfx::RHI::GfxAir::kRepeat);
}

static Bool draw(const CameraClass &camera, const Falling &setting)
{
	const Int level = W3DWeather::getLevel();
	Gfx::RHI::ILandscape *to = level > 0 && !s_failed ? Gfx::landscape(DX8Wrapper::_Get_D3D_Device8()) : nullptr;
	if (!to || setting.box < 1.0f)
		return FALSE;

	Gfx::RHI::GfxFall fall;
	clipMatrix(fall.clip, fall.pixels);
	const Matrix3D &place = camera.Get_Transform();
	const Vector3 eye = camera.Get_Position(), right = place.Get_X_Vector(), up = place.Get_Y_Vector(), back = place.Get_Z_Vector();
	for (Int i = 0; i < 3; ++i)
	{
		fall.eye[i] = eye[i];
		fall.right[i] = right[i];
		fall.up[i] = up[i];
		fall.forward[i] = -back[i];
	}
	const Gfx::RHI::GfxWind &wind = Gfx::currentWind();
	fall.wind[0] = wind.direction[0];
	fall.wind[1] = wind.direction[1];
	fall.wind[2] = wind.strength;
	fall.wind[3] = wind.seconds;

	Int width = 0, height = 0, bits = 0;
	bool windowed = false;
	WW3D::Get_Render_Target_Resolution(width, height, bits, windowed);
	fall.mostPixels = std::max(setting.mostSize, 2.0f) * std::max(1.0f, height / 1080.0f);
	fall.sway = setting.amplitude;
	fall.frequency[0] = setting.frequency[0];
	fall.frequency[1] = setting.frequency[1];
	fall.rain = setting.rain;

	// The light of the map, half of its colour: white by day, grey blue at night. Nothing shines by itself.
	Real light[3];
	groundLight(light, 0.8f);
	const Real bright = 0.30f * light[0] + 0.59f * light[1] + 0.11f * light[2], own = fall.rain ? 0.15f : 0.10f + 0.15f * std::max(1.0f - bright, 0.0f), lit = fall.rain ? 0.60f : 0.95f;
	for (Int i = 0; i < 3; ++i)
		fall.color[i] = std::min(own + lit * 0.5f * (light[i] + bright), 1.0f);

	// The size of a point sprite of the original: points of the picture = height of the view * size / distance
	fall.size = setting.size * height / fall.pixels;
	const Real speed = setting.velocity * (fall.rain ? 1.8f : 1.0f), carry = fall.rain ? 9.0f : 4.5f;
	if (fall.rain)
		fall.size *= 0.22f;	// the picture of a drop is a thin line in a square
	fall.velocity[0] = wind.direction[0] * wind.strength * carry;
	fall.velocity[1] = wind.direction[1] * wind.strength * carry;
	fall.velocity[2] = -speed;

	const Real box = setting.box, perLength = setting.density * box;
	const Real first = std::min(perLength * perLength, 40000.0f);	// as many as in the original
	const Real boxes[3] = { box, box * 3.2f, box * 8.0f }, ahead[3] = { 0.0f, box * 1.3f, box * 3.8f }, share[3] = { 1.0f, fall.rain ? 1.3f : 2.6f, fall.rain ? 2.2f : 3.0f }, larger[3] = { 1.0f, fall.rain ? 1.0f : 1.7f, fall.rain ? 1.0f : 2.6f };
	const UnsignedInt used = level == 1 ? 1u : level == 2 ? 2u : 3u;
	for (UnsignedInt i = 0; i < used; ++i)
	{
		Gfx::RHI::GfxFallLayer &layer = fall.layers[i];
		layer.box = boxes[i];
		layer.ahead = ahead[i];
		layer.count = (UnsignedInt)(first * share[i] * setting.share);
		layer.offset[0] = wrapped(s_drift[0] * carry, layer.box);
		layer.offset[1] = wrapped(s_drift[1] * carry, layer.box);
		layer.offset[2] = wrapped(-s_seconds * speed, layer.box);
		layer.strength = fall.rain ? 0.42f : 0.95f;
		layer.size = larger[i];
	}
	if (fall.rain && level >= 2 && W3DMapState::getMap())
	{
		Gfx::RHI::GfxSplashes splashes;
		Vector3 middle;
		const Real way = lookAt(camera, middle);
		std::copy(&fall.clip[0][0], &fall.clip[0][0] + 16, &splashes.clip[0][0]);
		std::copy(fall.eye, fall.eye + 3, splashes.eye);
		std::copy(fall.color, fall.color + 3, splashes.color);
		splashes.color[3] = 0.40f;
		splashes.middle[0] = middle.X;
		splashes.middle[1] = middle.Y;
		splashes.reach = std::clamp(way * 0.9f, 150.0f, 450.0f);
		splashes.count = (UnsignedInt)std::min(splashes.reach * splashes.reach * 4.0f * (level >= 3 ? 0.012f : 0.006f) * setting.share, 9000.0f);
		splashes.seconds = (float)fmod(s_seconds, 4096.0);
		splashes.pixels = fall.pixels;
		W3DMapState::getFogScale(splashes.fogScale);
		to->drawSplashes(splashes);
	}
	static Bool told = FALSE;
	if (!told)
	{
		told = TRUE;
		fprintf(stderr, "[Landscape] %s of level %d, %d in the first layer\n", fall.rain ? "rain" : "snowfall", level, (Int)fall.layers[0].count);
	}
	if (!to->drawFall(fall))
	{
		s_failed = TRUE;
		return FALSE;
	}
	ShaderClass::Invalidate();
	return TRUE;
}

Bool W3DWeather::drawFall(const CameraClass &camera, const WeatherSetting &setting)
{
	return draw(camera, { setting.m_snowBoxDimensions, setting.m_snowBoxDensity, setting.m_snowVelocity, setting.m_snowAmplitude,
		{ setting.m_snowFrequencyScaleX, setting.m_snowFrequencyScaleY }, setting.m_snowPointSize, setting.m_snowMaxPointSize, 1.0f, isRain(setting) });
}

void W3DWeather::drawExtra(const CameraClass &camera)
{
	Real share;
	const Int kind = getExtra(share);
	if (kind == 0 || share < 0.02f)
		return;
	// the values of Bitter Winter and of Winding River
	const Falling snow = { 100.0f, 1.0f, 4.0f, 4.0f, { 0.0533f, 0.0275f }, 0.16f, 64.0f, share, FALSE };
	const Falling rain = { 100.0f, 1.0f, 25.0f, 0.1f, { 1.0f, 1.0f }, 0.3f, 64.0f, share, TRUE };
	draw(camera, kind == 1 ? snow : rain);
}

Real W3DWeather::getWetness()
{
	const Real wet = 0.65f; // damp, not flooded: the colours of the map stay
	Real share;
	if (getExtra(share) == 2)
		return wet * share;
	return getLevel() > 0 && TheWeatherSetting->m_snowEnabled && isRain(**TheWeatherSetting) ? wet : 0.0f;
}

void W3DWeather::drawAir(const CameraClass &camera)
{
	Gfx::RHI::ILandscape *to = getLevel() >= 2 && !s_airFailed && W3DMapState::getMap() ? Gfx::landscape(DX8Wrapper::_Get_D3D_Device8()) : nullptr;
	if (!to)
		return;
	Gfx::RHI::GfxAir air;
	float pixels = 1.0f;
	clipMatrix(air.clip, pixels);
	const Vector3 eye = camera.Get_Position();
	air.eye[0] = eye.X;
	air.eye[1] = eye.Y;
	air.eye[2] = eye.Z;
	const Gfx::RHI::GfxWind &wind = Gfx::currentWind();
	air.wind[0] = wind.direction[0];
	air.wind[1] = wind.direction[1];
	air.wind[2] = wind.strength;
	air.wind[3] = wind.seconds;
	air.drift[0] = (float)s_carried;
	W3DMapState::getFogScale(air.fogScale);

	// The haze has the light of the time of day with some blue of the sky. The middle of the picture always stays clear.
	Real light[3];
	groundLight(light, 0.7f);
	const Real bright = std::min(0.30f * light[0] + 0.59f * light[1] + 0.11f * light[2], 1.0f);
	const Real sky[3] = { 0.62f, 0.72f, 0.84f }, dust[3] = { 0.90f, 0.79f, 0.60f }, snow[3] = { 0.95f, 0.97f, 1.0f };
	for (Int i = 0; i < 3; ++i)
	{
		const Real here = std::min(light[i], 1.0f);
		air.haze[i] = 0.5f * here * 0.9f + 0.5f * bright * sky[i];
		air.dust[i] = dust[i] * here;
		air.snow[i] = snow[i] * here;
	}
	Vector3 middle;
	const Real way = lookAt(camera, middle);
	air.haze[3] = 0.15f;
	air.hazeStart = way * 1.05f;
	air.hazeLength = way * 1.6f;
	air.dust[3] = 0.30f;
	air.snow[3] = 0.40f;
	static Bool told = FALSE;
	if (!told)
	{
		told = TRUE;
		fprintf(stderr, "[Landscape] haze from %.0f units on\n", air.hazeStart);
	}
	if (!to->drawAir(air))
	{
		s_airFailed = TRUE;
		fprintf(stderr, "[Landscape] haze and dust cannot be drawn\n");
	}
	ShaderClass::Invalidate();
}
