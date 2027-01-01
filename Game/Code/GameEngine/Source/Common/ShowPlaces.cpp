// Definitive Edition: Takes pictures of places of a map with different settings of the landscape, always with the same camera, to compare them.
// Option "places" of -lanSelfTest, what to show is in the environment variable DEFINITIVE_PLACES:
//   x:y:angle:zoom[:pitch],...;level,level,...[;step]     level: Ground, Trees, Weather in Options.ini, 0 = like the original
//   step: frames of the match between two pictures, 50 if it is not given. Small numbers show how something moves.
// Every picture is also measured: average time of a picture while the camera stands still.
// Called by Tests/Lan/places.ps1.

#include "PreRTS.h"

#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameClient/Display.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

extern Int TheLandscapeTestLevel; // W3DLandscape.cpp
extern Int TheGrassTestLevel; // W3DGrass.cpp

namespace
{
struct Place { Real x = 0.0f, y = 0.0f, angle = 0.0f, zoom = 1.0f, pitch = 0.0f; };

/// Pictures are packed and written by a thread of their own, on a busy computer that takes a long time.
size_t countPictures()
{
	std::error_code problem;
	size_t n = 0;
	for (std::filesystem::directory_iterator it(std::string(TheGlobalData->getPath_UserData().str()) + "Screenshots", problem), end; !problem && it != end; it.increment(problem))
		if (it->path().extension() == ".png" && it->file_size(problem) > 0)
			++n;
	return n;
}
}

/// Called for every picture. Returns false as soon as everything was shown.
bool ShowPlaces_update(UnsignedInt frame)
{
	using Clock = std::chrono::steady_clock;
	const UnsignedInt first = 60;
	static UnsignedInt step = 50, settle = 20;
	static std::vector<Place> places;
	static std::vector<Int> levels;
	static size_t shot = 0, before = 0;
	static UnsignedInt begin = first, last = 0, pictures = 0;
	static Clock::time_point from;
	char text[256];

	if (frame < first)
		return true;
	if (places.empty())
	{
		const char *wanted = getenv("DEFINITIVE_PLACES");
		std::string all = wanted ? wanted : "", list = all.substr(0, all.find(';')), rest = all.find(';') == std::string::npos ? "3" : all.substr(all.find(';') + 1);
		if (rest.find(';') != std::string::npos)
		{
			step = std::max(2, atoi(rest.c_str() + rest.find(';') + 1));
			settle = std::min(settle, step / 2);
			rest.erase(rest.find(';'));
		}
		for (size_t at = 0; at != std::string::npos; at = list.find(',', at) == std::string::npos ? std::string::npos : list.find(',', at) + 1)
		{
			places.emplace_back();
			Place &p = places.back();
			sscanf(list.c_str() + at, "%f:%f:%f:%f:%f", &p.x, &p.y, &p.angle, &p.zoom, &p.pitch);
		}
		for (size_t at = 0; at != std::string::npos; at = rest.find(',', at) == std::string::npos ? std::string::npos : rest.find(',', at) + 1)
			levels.push_back(atoi(rest.c_str() + at));
		before = countPictures();
		ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getLocalPlayer()->getPlayerIndex());
	}
	if (frame >= begin + settle)
	{
		if (pictures++ == 0)
			from = Clock::now();
	}
	if (frame == last)
		return true;
	last = frame;
	if (shot >= places.size() * levels.size())
	{
		for (Int i = 0; i < 600 && countPictures() < before + shot; ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		return frame < begin + 10;
	}

	const Place &place = places[shot / levels.size()];
	if (frame == begin)
	{
		TheLandscapeTestLevel = levels[shot % levels.size()] % 10;	// 23: level 3 with grass of level 2
		TheGrassTestLevel = levels[shot % levels.size()] / 10;
		TheInGameUI->deselectAllDrawables();
		TheTacticalView->setAngle(place.angle * PI / 180.0f);
		if (place.pitch != 0.0f)
			TheTacticalView->setPitch(place.pitch * PI / 180.0f);
		TheTacticalView->setZoom(place.zoom);
		Coord3D at = { place.x, place.y, 0.0f };
		at.z = TheTerrainLogic->getGroundHeight(at.x, at.y);
		TheTacticalView->lookAt(&at);
		pictures = 0;
	}
	if (frame == begin + step - std::min(6u, step / 2))
	{
		const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count() / (std::max)(pictures - 1, 1u);
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		snprintf(text, ARRAY_SIZE(text), "PLACE %u level=%d x=%.0f y=%.0f angle=%.0f zoom=%.2f ms=%.3f", (UnsignedInt)shot, TheLandscapeTestLevel, place.x, place.y, place.angle, place.zoom, ms);
		LanSelfTest_log(text);
	}
	if (frame >= begin + step)
	{
		begin = frame + 1;
		++shot;
	}
	return true;
}
