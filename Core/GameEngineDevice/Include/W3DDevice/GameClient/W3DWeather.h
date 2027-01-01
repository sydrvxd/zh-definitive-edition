/*
**	Definitive Edition: Snow and rain with depth, wind and light. Only for the picture, nothing of the match depends on it.
**
**	When and where it snows or rains, how fast and how dense is still decided by the settings of the map (Weather in map.ini, see Snow.h).
*/
#pragma once

#include "Lib/BaseType.h"

class CameraClass;
class WeatherSetting;

class W3DWeather
{
public:
	/// Setting from Options.ini. 0: like the original, 1: few flakes, 2: normal, 3: everything
	static Int getLevel();
	static void optionsChanged();	///< Reads the setting again.

	static void advance(Real seconds);	///< Time that has passed in the game. It stands still when the game is paused.
	/// Draws what the map asks for. FALSE: not possible or switched off, the original draws it
	/// How wet the ground is by rain, 0 to 1
	static Real getWetness();
	/// Haze in the distance, dust over sand, drifting snow over snow. Before smoke and fire are drawn.
	static void drawAir(const CameraClass &camera);
	static Bool drawFall(const CameraClass &camera, const WeatherSetting &setting);
	/// Snow or showers on maps that have no weather of their own. Off unless ExtraWeather = yes stands in Options.ini, the original has none there.
	static void drawExtra(const CameraClass &camera);
};
