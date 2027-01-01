/*
**	Definitive Edition: What the picture needs to know about the map, see W3DMapState.h.
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Common/GlobalData.h"
#include "GameLogic/PolygonTrigger.h"
#include "GraphicsDriver/Landscape.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/W3DMapState.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/dx8wrapper.h"

namespace Gfx = Definitive::Graphics;

namespace
{

const WorldHeightMap *s_map = nullptr;
std::vector<W3DMapState::Nature> s_nature;
std::vector<Real> s_water;
std::vector<UnsignedByte> s_fog;
UnsignedInt s_waterStamp = 0, s_waterChanges = 0, s_waterSent = 0;
Bool s_hasWater = FALSE;
float s_fogScale[2] = { 0.0f, 0.0f };
Int s_fogWidth = 0, s_fogHeight = 0;

/// Changes when a script raises or lowers a lake.
UnsignedInt waterStamp()
{
	UnsignedInt stamp = 17;
	for (const PolygonTrigger *area = PolygonTrigger::getFirstPolygonTrigger(); area; area = area->getNext())
		if (area->isWaterArea() && area->getNumPoints() > 2)
			stamp = (stamp * 31 + (UnsignedInt)area->getID()) * 31 + (UnsignedInt)area->getPoint(0)->z;
	return stamp;
}

/// The highest water at every point of the map, like TerrainLogic::getWaterHandle()
void fillWater()
{
	const Int width = s_map->getXExtent(), height = s_map->getYExtent(), border = s_map->getBorderSizeInline();
	s_water.assign((size_t)width * height, W3DMapState::NoWater);
	s_hasWater = FALSE;
	for (const PolygonTrigger *area = PolygonTrigger::getFirstPolygonTrigger(); area; area = area->getNext())
	{
		if (!area->isWaterArea() || area->getNumPoints() < 3)
			continue;
		const Real z = (Real)area->getPoint(0)->z;
		Int least[2] = { area->getPoint(0)->x, area->getPoint(0)->y }, most[2] = { least[0], least[1] };
		for (Int i = 1; i < area->getNumPoints(); ++i)
		{
			const ICoord3D &p = *area->getPoint(i);
			least[0] = std::min(least[0], p.x);
			least[1] = std::min(least[1], p.y);
			most[0] = std::max(most[0], p.x);
			most[1] = std::max(most[1], p.y);
		}
		const Int x0 = std::max((Int)floorf(least[0] / MAP_XY_FACTOR) + border, 0), x1 = std::min((Int)ceilf(most[0] / MAP_XY_FACTOR) + border, width - 1);
		const Int y0 = std::max((Int)floorf(least[1] / MAP_XY_FACTOR) + border, 0), y1 = std::min((Int)ceilf(most[1] / MAP_XY_FACTOR) + border, height - 1);
		for (Int y = y0; y <= y1; ++y)
			for (Int x = x0; x <= x1; ++x)
			{
				Real &to = s_water[(size_t)y * width + x];
				ICoord3D place = { REAL_TO_INT((x - border) * MAP_XY_FACTOR), REAL_TO_INT((y - border) * MAP_XY_FACTOR), 0 };
				if (z > to && area->pointInTrigger(place))
				{
					to = z;
					s_hasWater = TRUE;
				}
			}
	}
	++s_waterChanges;
}

/// The driver gets the water three cells wider: its height is needed on the shore as well.
void sendWater()
{
	const Int width = s_map->getXExtent(), height = s_map->getYExtent();
	std::vector<Real> wide = s_water, from;
	for (Int round = 0; round < 3 && s_hasWater; ++round)
	{
		from = wide;
		for (Int y = 0; y < height; ++y)
			for (Int x = 0; x < width; ++x)
			{
				Real &to = wide[(size_t)y * width + x];
				if (to != W3DMapState::NoWater)
					continue;
				for (Int k = 0; k < 4; ++k)
				{
					const Int i = x + (k == 0) - (k == 1), j = y + (k == 2) - (k == 3);
					if (i >= 0 && j >= 0 && i < width && j < height)
						to = std::max(to, from[(size_t)j * width + i]);
				}
			}
	}
	if (Gfx::RHI::ILandscape *to = Gfx::landscape(DX8Wrapper::_Get_D3D_Device8()))
		to->setWater(wide.data());
}

void updateFog()
{
	W3DShroud *shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
	const Int width = shroud ? shroud->getNumShroudCellsX() : 0, height = shroud ? shroud->getNumShroudCellsY() : 0;
	std::vector<UnsignedByte> now;
	if (width > 0 && height > 0 && shroud->getCellWidth() > 0.0f && shroud->getCellHeight() > 0.0f)
	{
		now.resize((size_t)width * height);
		for (Int y = 0; y < height; ++y)
			for (Int x = 0; x < width; ++x)
				now[(size_t)y * width + x] = (UnsignedByte)std::clamp((Int)shroud->getShroudLevel(x, y), 0, 255);
		s_fogScale[0] = 1.0f / (width * shroud->getCellWidth());
		s_fogScale[1] = 1.0f / (height * shroud->getCellHeight());
	}
	else
	{
		now.assign(1, 255);	// no fog: the menu, a finished match
		s_fogScale[0] = s_fogScale[1] = 0.0f;
	}
	const Int w = width > 0 && height > 0 ? width : 1, h = width > 0 && height > 0 ? height : 1;
	if (now == s_fog && w == s_fogWidth && h == s_fogHeight)
		return;
	s_fog.swap(now);
	s_fogWidth = w;
	s_fogHeight = h;
	if (Gfx::RHI::ILandscape *to = Gfx::landscape(DX8Wrapper::_Get_D3D_Device8()))
		to->setFog(s_fog.data(), (UnsignedInt)w, (UnsignedInt)h);
}

template <typename T>
Real between(const T *table, Real x, Real y) // four neighbours, x and y in points of the map
{
	const Int width = s_map->getXExtent(), height = s_map->getYExtent();
	x = std::clamp(x, 0.0f, width - 1.001f);
	y = std::clamp(y, 0.0f, height - 1.001f);
	const Int i = (Int)x, j = (Int)y;
	const Real fx = x - i, fy = y - j;
	const T *row = table + (size_t)j * width + i;
	return (row[0] * (1.0f - fx) + row[1] * fx) * (1.0f - fy) + (row[width] * (1.0f - fx) + row[width + 1] * fx) * fy;
}

} // namespace

void W3DMapState::setNature(const WorldHeightMap *map, std::vector<Nature> &&nature)
{
	s_map = map;
	s_nature = std::move(nature);
	s_fog.clear();
	s_waterStamp = waterStamp();
	fillWater();
}

void W3DMapState::mapGone()
{
	s_map = nullptr;
	s_nature.clear();
	s_water.clear();
	s_fog.clear();
	s_hasWater = FALSE;
}

const WorldHeightMap *W3DMapState::getMap()
{
	return s_map;
}

void W3DMapState::update()
{
	if (!s_map)
		return;
	const UnsignedInt stamp = waterStamp();
	if (stamp != s_waterStamp)
	{
		s_waterStamp = stamp;
		fillWater();
	}
	if (s_waterSent != s_waterChanges)
	{
		s_waterSent = s_waterChanges;
		sendWater();
	}
	updateFog();
}

const std::vector<W3DMapState::Nature> &W3DMapState::getNature()
{
	return s_nature;
}

const std::vector<Real> &W3DMapState::getWater()
{
	return s_water;
}

UnsignedInt W3DMapState::getWaterChanges()
{
	return s_waterChanges;
}

Bool W3DMapState::hasWater()
{
	return s_hasWater;
}

Real W3DMapState::getWaterAt(Real x, Real y)
{
	if (!s_map || s_water.empty())
		return NoWater;
	const Int width = s_map->getXExtent(), height = s_map->getYExtent(), border = s_map->getBorderSizeInline();
	const Int i = std::clamp((Int)floorf(x / MAP_XY_FACTOR + 0.5f) + border, 0, width - 1), j = std::clamp((Int)floorf(y / MAP_XY_FACTOR + 0.5f) + border, 0, height - 1);
	return s_water[(size_t)j * width + i];
}

Real W3DMapState::getGroundAt(Real x, Real y)
{
	if (!s_map)
		return 0.0f;
	const Int border = s_map->getBorderSizeInline();
	return between(const_cast<WorldHeightMap *>(s_map)->getDataPtr(), x / MAP_XY_FACTOR + border, y / MAP_XY_FACTOR + border) * MAP_HEIGHT_SCALE;
}

void W3DMapState::getFogScale(float scale[2])
{
	scale[0] = s_fogScale[0];
	scale[1] = s_fogScale[1];
}

Real W3DMapState::getFogAt(Real x, Real y)
{
	if (s_fog.empty())
		return 1.0f;
	const Int i = std::clamp((Int)(x * s_fogScale[0] * s_fogWidth), 0, s_fogWidth - 1), j = std::clamp((Int)(y * s_fogScale[1] * s_fogHeight), 0, s_fogHeight - 1);
	return s_fog[(size_t)j * s_fogWidth + i] / 255.0f;
}
