/*
**	Definitive Edition: What the picture needs to know about the map: water, fog of war and what the ground consists of. For grass, shores and weather.
**
**	Only for the picture: GameLogic is asked for things that do not change by asking, nothing is told to it.
*/
#pragma once

#include <vector>

class WorldHeightMap;

class W3DMapState
{
public:
	struct Nature
	{
		UnsignedByte grass, dust, snow, length;	// shares, 255 = everything; length of the grass in units * 64
	};

	/// For a new map, one entry for every point of it
	static void setNature(const WorldHeightMap *map, std::vector<Nature> &&nature);
	static void mapGone();
	static const WorldHeightMap *getMap();

	/// Once for every picture: follows the water and hands the fog over to the driver.
	static void update();

	static const std::vector<Nature> &getNature();
	/// Height of the water for every point of the map, NoWater where there is none
	static const std::vector<Real> &getWater();
	static UnsignedInt getWaterChanges();	///< Counts up every time when the water is somewhere else.
	static Bool hasWater();
	static Real getWaterAt(Real x, Real y);
	static Real getGroundAt(Real x, Real y);	///< Height of the ground without bridges
	static void getFogScale(float scale[2]);	///< Place in the world -> coordinates of the picture of the fog
	static Real getFogAt(Real x, Real y);		///< 0: never seen, 1: seen at the moment

	static constexpr Real NoWater = -1.0e9f;
};
