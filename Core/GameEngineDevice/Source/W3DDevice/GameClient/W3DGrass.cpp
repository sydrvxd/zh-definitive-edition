/*
**	Definitive Edition: Blades of grass where the ground is grass, and loose stones, see W3DGrass.h.
**
**	The line in Options.ini:
**	  Grass = 0/1/2/3        none (like the original) / thin / normal / dense
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameLogic/Object.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/Landscape.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/W3DBibBuffer.h"
#include "W3DDevice/GameClient/W3DGrass.h"
#include "W3DDevice/GameClient/W3DLandscape.h"
#include "W3DDevice/GameClient/W3DMapState.h"
#include "W3DDevice/GameClient/W3DRoadBuffer.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/shader.h"
#include "WW3D2/ww3d.h"
#include "WWMath/matrix4.h"

namespace Gfx = Definitive::Graphics;

Int TheGrassTestLevel = -1;	///< For the tests: used instead of the options (ShowPlaces.cpp)

namespace
{

const Int kFine = 4;			// points of the cover for one cell of the map
const Real kPatch = 20.0f;		// units
const Int kBlock = 8;			// patches across that are looked at together first
const Int kPressed = Gfx::RHI::GfxGrass::kPressed;
const Real kPressedCell = 4.0f;

struct House
{
	Real x = 0.0f, y = 0.0f, angle = 0.0f, along = 0.0f, across = 0.0f;
	Bool round = FALSE, there = FALSE;
};

Int s_level = -1;
Bool s_failed = FALSE;
const WorldHeightMap *s_map = nullptr;
std::vector<UnsignedByte> s_roads, s_cover;		// kFine points for every cell
std::unordered_map<Int, House> s_houses;		// that this player has seen, by ObjectID
Int s_bibs = -1;
UnsignedInt s_lastLook = 0, s_lastPress = 0;
std::vector<UnsignedByte> s_grows;				// for every patch: is there grass at all
Int s_across = 0, s_up = 0;
std::vector<UnsignedByte> s_pressed;
Int s_window[2] = { 0, 0 };						// first cell of the pressed grass that is looked after
Bool s_windowValid = FALSE;
std::vector<Gfx::RHI::GfxGrassPatch> s_patches, s_far, s_stones, s_farStones;

void fillTriangle(std::vector<UnsignedByte> &to, Int width, Int height, const Vector2 &a, const Vector2 &b, const Vector2 &c) // points of the cover
{
	const Real area = (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X);
	if (fabsf(area) < 1.0e-4f)
		return;
	const Int x0 = std::max((Int)floorf(std::min({ a.X, b.X, c.X })), 0), x1 = std::min((Int)ceilf(std::max({ a.X, b.X, c.X })), width - 1);
	const Int y0 = std::max((Int)floorf(std::min({ a.Y, b.Y, c.Y })), 0), y1 = std::min((Int)ceilf(std::max({ a.Y, b.Y, c.Y })), height - 1);
	for (Int y = y0; y <= y1; ++y)
		for (Int x = x0; x <= x1; ++x)
		{
			const Real px = x + 0.5f, py = y + 0.5f;
			const Real u = ((b.X - a.X) * (py - a.Y) - (b.Y - a.Y) * (px - a.X)) / area, v = ((px - a.X) * (c.Y - a.Y) - (py - a.Y) * (c.X - a.X)) / area;
			if (u >= -0.02f && v >= -0.02f && u + v <= 1.02f)
				to[(size_t)y * width + x] = 255;
		}
}

/// Calls to(index) for every cell of a table that lies in the rectangle or circle. cell: units
template <typename F>
void forFootprint(const House &house, Real border, Real cell, F to)
{
	const Real along = house.along + border, across = (house.round ? house.along : house.across) + border;
	const Real reach = house.round ? along : sqrtf(along * along + across * across), c = cosf(house.angle), s = sinf(house.angle);
	const Int x0 = (Int)floorf((house.x - reach) / cell), x1 = (Int)floorf((house.x + reach) / cell), y0 = (Int)floorf((house.y - reach) / cell), y1 = (Int)floorf((house.y + reach) / cell);
	for (Int y = y0; y <= y1; ++y)
		for (Int x = x0; x <= x1; ++x)
		{
			const Real dx = (x + 0.5f) * cell - house.x, dy = (y + 0.5f) * cell - house.y;
			if (house.round ? dx * dx + dy * dy <= along * along : fabsf(dx * c + dy * s) <= along && fabsf(dy * c - dx * s) <= across)
				to(x, y);
		}
}

House footprint(const Drawable &drawable, const Object &object)
{
	House house;
	const Coord3D &at = *drawable.getPosition();
	const GeometryInfo &shape = object.getGeometryInfo();
	house.x = at.x;
	house.y = at.y;
	house.angle = drawable.getOrientation();
	house.along = shape.getMajorRadius();
	house.across = shape.getMinorRadius();
	house.round = shape.getGeomType() != GEOMETRY_BOX;
	return house;
}

} // namespace

/// Has access to the triangles of the roads and to the foundations.
class W3DGrassAccess
{
public:
	static void fillRoads(const W3DRoadBuffer &buffer, std::vector<UnsignedByte> &to, Int width, Int height, Int border)
	{
		std::vector<VertexFormatXYZDUV1> vertices;
		std::vector<UnsignedShort> indices;
		for (Int i = 0; i < buffer.m_numRoads; ++i)
		{
			RoadSegment &road = buffer.m_roads[i];
			vertices.resize(std::max(road.GetNumVertex(), 0));
			indices.resize(std::max(road.GetNumIndex(), 0));
			if (vertices.empty() || indices.empty() || !road.GetVertices(vertices.data(), (Int)vertices.size()) || !road.GetIndices(indices.data(), (Int)indices.size(), 0))
				continue;
			auto place = [&](UnsignedShort index) {
				const VertexFormatXYZDUV1 &v = vertices[std::min<size_t>(index, vertices.size() - 1)];
				return Vector2((v.x / MAP_XY_FACTOR + border) * kFine, (v.y / MAP_XY_FACTOR + border) * kFine);
			};
			for (size_t t = 0; t + 2 < indices.size(); t += 3)
				fillTriangle(to, width, height, place(indices[t]), place(indices[t + 1]), place(indices[t + 2]));
		}
	}

	static Int countBibs(const W3DBibBuffer &buffer)
	{
		Int stamp = buffer.m_numBibs;
		for (Int i = 0; i < buffer.m_numBibs; ++i)
			stamp = stamp * 31 + (buffer.m_bibs[i].m_unused || buffer.m_bibs[i].m_highlight ? 0 : (Int)buffer.m_bibs[i].m_corners[0].X + 7);
		return stamp;
	}

	static void fillBibs(const W3DBibBuffer &buffer, std::vector<UnsignedByte> &to, Int width, Int height, Int border)
	{
		for (Int i = 0; i < buffer.m_numBibs; ++i)
		{
			const TBib &bib = buffer.m_bibs[i];
			if (bib.m_unused || bib.m_highlight || !s_houses.count((Int)bib.m_objectID))
				continue;
			Vector2 p[4];
			for (Int k = 0; k < 4; ++k)
				p[k].Set((bib.m_corners[k].X / MAP_XY_FACTOR + border) * kFine, (bib.m_corners[k].Y / MAP_XY_FACTOR + border) * kFine);
			fillTriangle(to, width, height, p[0], p[1], p[2]);
			fillTriangle(to, width, height, p[0], p[2], p[3]);
		}
	}
};

namespace
{

void newMap(const W3DRoadBuffer *roads)
{
	s_map = W3DMapState::getMap();
	s_houses.clear();
	s_bibs = -1;
	s_lastLook = 0;
	s_windowValid = FALSE;
	s_pressed.assign((size_t)kPressed * kPressed, 0);
	const Int width = s_map->getXExtent(), height = s_map->getYExtent(), border = s_map->getBorderSizeInline();
	s_roads.assign((size_t)width * height * kFine * kFine, 0);
	if (roads)
		W3DGrassAccess::fillRoads(*roads, s_roads, width * kFine, height * kFine, border);
	s_cover.clear();

	const Int cells = (Int)(kPatch / MAP_XY_FACTOR);
	s_across = (width - 2 * border) / cells + 1;
	s_up = (height - 2 * border) / cells + 1;
	s_grows.assign((size_t)s_across * s_up, 0);
	const std::vector<W3DMapState::Nature> &nature = W3DMapState::getNature();
	for (Int y = 0; y < s_up; ++y)
		for (Int x = 0; x < s_across; ++x)
			for (Int j = 0; j <= cells; ++j)
				for (Int i = 0; i <= cells; ++i)
				{
					const Int px = std::min(x * cells + i + border, width - 1), py = std::min(y * cells + j + border, height - 1);
					if (nature[(size_t)py * width + px].grass > 25)
						s_grows[(size_t)y * s_across + x] = 1;
				}
}

/// Houses that this player has seen. One that disappears in the fog is still there for him.
void lookAtHouses(Gfx::RHI::ILandscape &to, const W3DBibBuffer *bibs)
{
	Bool changed = s_cover.empty();
	for (auto &known : s_houses)
		known.second.there = FALSE;
	for (Drawable *drawable = TheGameClient->firstDrawable(); drawable; drawable = drawable->getNextDrawable())
	{
		const Object *object = drawable->getObject();
		if (!object || !drawable->isKindOf(KINDOF_STRUCTURE))
			continue;
		const Bool seen = !drawable->getFullyObscuredByShroud() && !drawable->isDrawableEffectivelyHidden() && drawable->getStealthLook() != STEALTHLOOK_INVISIBLE;
		auto known = s_houses.find((Int)object->getID());
		if (known == s_houses.end())
		{
			if (!seen)
				continue;
			known = s_houses.emplace((Int)object->getID(), footprint(*drawable, *object)).first;
			changed = TRUE;
		}
		known->second.there = TRUE;
	}
	for (auto known = s_houses.begin(); known != s_houses.end();)
	{
		if (!known->second.there && W3DMapState::getFogAt(known->second.x, known->second.y) > 0.98f)
		{
			known = s_houses.erase(known);
			changed = TRUE;
		}
		else
			++known;
	}
	const Int stamp = bibs ? W3DGrassAccess::countBibs(*bibs) : 0;
	if (!changed && stamp == s_bibs)
		return;
	s_bibs = stamp;
	const Int width = s_map->getXExtent() * kFine, height = s_map->getYExtent() * kFine, border = s_map->getBorderSizeInline();
	s_cover = s_roads;
	for (const auto &known : s_houses)
		forFootprint(known.second, 3.0f, MAP_XY_FACTOR / kFine, [&](Int x, Int y) {
			x += border * kFine;
			y += border * kFine;
			if (x >= 0 && y >= 0 && x < width && y < height)
				s_cover[(size_t)y * width + x] = 255;
		});
	if (bibs)
		W3DGrassAccess::fillBibs(*bibs, s_cover, width, height, border);
	to.setGroundCover(s_cover.data(), (UnsignedInt)width, (UnsignedInt)height);
}

/// Vehicles and soldiers press the grass down, it gets up again within seconds. ticks: how much time has gone by, 30 for a second
void press(const Vector3 &middle, UnsignedInt ticks)
{
	const Int first[2] = { (Int)floorf(middle.X / kPressedCell) - kPressed / 2, (Int)floorf(middle.Y / kPressedCell) - kPressed / 2 };
	const Int movedX = first[0] - s_window[0], movedY = first[1] - s_window[1];
	if (!s_windowValid || abs(movedX) >= kPressed || abs(movedY) >= kPressed)
		std::fill(s_pressed.begin(), s_pressed.end(), 0);
	else
	{
		for (Int i = 0; i < abs(movedX); ++i)	// columns that come into the window
		{
			const Int x = (movedX > 0 ? s_window[0] + kPressed + i : first[0] + i) & (kPressed - 1);
			for (Int y = 0; y < kPressed; ++y)
				s_pressed[(size_t)y * kPressed + x] = 0;
		}
		for (Int i = 0; i < abs(movedY); ++i)
		{
			const Int y = (movedY > 0 ? s_window[1] + kPressed + i : first[1] + i) & (kPressed - 1);
			std::fill_n(s_pressed.begin() + (size_t)y * kPressed, kPressed, (UnsignedByte)0);
		}
	}
	s_window[0] = first[0];
	s_window[1] = first[1];
	s_windowValid = TRUE;
	if (ticks > 0)
	{
		const Int less = (Int)std::min(ticks, 255u);
		for (UnsignedByte &value : s_pressed)
			value = (UnsignedByte)std::max((Int)value - less, 0);
	}
	const Real reach = kPressed * kPressedCell * 0.5f - 20.0f;
	for (Drawable *drawable = TheGameClient->firstDrawable(); drawable; drawable = drawable->getNextDrawable())
	{
		const Bool vehicle = drawable->isKindOf(KINDOF_VEHICLE);
		const Object *object = drawable->getObject();
		if (!object || (!vehicle && !drawable->isKindOf(KINDOF_INFANTRY)) || drawable->isKindOf(KINDOF_AIRCRAFT))
			continue;
		const Coord3D &at = *drawable->getPosition();
		if (fabsf(at.x - middle.X) > reach || fabsf(at.y - middle.Y) > reach || drawable->getFullyObscuredByShroud() || drawable->isDrawableEffectivelyHidden() ||
			drawable->getStealthLook() == STEALTHLOOK_INVISIBLE || at.z > W3DMapState::getGroundAt(at.x, at.y) + 3.0f)
			continue;
		const Int value = vehicle ? 255 : 150;
		forFootprint(footprint(*drawable, *object), vehicle ? 0.5f : -1.0f, kPressedCell, [&](Int x, Int y) {
			UnsignedByte &to = s_pressed[(size_t)(y & (kPressed - 1)) * kPressed + (x & (kPressed - 1))];
			to = (UnsignedByte)std::max<Int>(to, value);
		});
	}
}

/// Which patches can be seen, near ones in s_patches and s_stones, the others in s_far and s_farStones
void collect(const CameraClass &camera, Real pixels)
{
	s_patches.clear();
	s_far.clear();
	s_stones.clear();
	s_farStones.clear();
	const Vector3 eye = camera.Get_Position();
	auto sphere = [](Real x, Real y, Real size) {
		const Real low = std::min({ W3DMapState::getGroundAt(x, y), W3DMapState::getGroundAt(x + size, y), W3DMapState::getGroundAt(x, y + size), W3DMapState::getGroundAt(x + size, y + size), W3DMapState::getGroundAt(x + size * 0.5f, y + size * 0.5f) });
		const Real high = std::max({ W3DMapState::getGroundAt(x, y), W3DMapState::getGroundAt(x + size, y), W3DMapState::getGroundAt(x, y + size), W3DMapState::getGroundAt(x + size, y + size), W3DMapState::getGroundAt(x + size * 0.5f, y + size * 0.5f) });
		return SphereClass(Vector3(x + size * 0.5f, y + size * 0.5f, (low + high) * 0.5f), size * 0.75f + (high - low) * 0.5f + (size > kPatch ? 30.0f : 3.0f));
	};
	for (Int by = 0; by < s_up; by += kBlock)
		for (Int bx = 0; bx < s_across; bx += kBlock)
		{
			if (camera.Cull_Sphere(sphere(bx * kPatch, by * kPatch, kBlock * kPatch)))
				continue;
			for (Int y = by; y < std::min(by + kBlock, s_up); ++y)
				for (Int x = bx; x < std::min(bx + kBlock, s_across); ++x)
				{
					const SphereClass bounds = sphere(x * kPatch, y * kPatch, kPatch);
					if (camera.Cull_Sphere(bounds))
						continue;
					const Real points = pixels / std::max((bounds.Center - eye).Length() - bounds.Radius * 0.5f, 1.0f); // of the picture for one unit
					const Bool isNear = points > 6.5f;
					Gfx::RHI::GfxGrassPatch patch;
					patch.points = points;
					patch.x = x * kPatch;
					patch.y = y * kPatch;
					patch.share = std::clamp((points - 0.8f) / 2.2f, 0.0f, 1.0f);
					if (patch.share <= 0.02f)
						continue;
					const Bool grows = s_grows[(size_t)y * s_across + x], lies = points > 1.0f;
					if (!grows && !lies)
						continue;
					patch.width = std::clamp(1.15f / (0.17f * points), 1.0f, 4.0f);
					for (Int k = 0; k < 5; ++k)
						patch.water = std::max(patch.water, W3DMapState::getWaterAt(patch.x + (k & 1) * kPatch * (k < 4 ? 1.0f : 0.5f), patch.y + (k >> 1) * kPatch * (k < 4 ? 1.0f : 0.25f)));
					if (grows)
						(isNear ? s_patches : s_far).push_back(patch);
					if (lies)
						(isNear ? s_stones : s_farStones).push_back(patch);
				}
		}
}

} // namespace

void W3DGrass::optionsChanged()
{
	s_level = -1;
	s_failed = FALSE;
}

void W3DGrass::mapGone()
{
	s_map = nullptr;
	s_houses.clear();
	s_cover.clear();
	s_roads.clear();
}

Int W3DGrass::getLevel()
{
	if (TheGrassTestLevel >= 0)
		return TheGrassTestLevel;
	if (s_level < 0)
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("Grass");
		s_level = it == pref.end() ? 3 : std::clamp(atoi(it->second.str()), 0, 3);
	}
	return s_level;
}

void W3DGrass::draw(const CameraClass &camera, const W3DRoadBuffer *roads, const W3DBibBuffer *bibs)
{
	const Int level = getLevel();
	Gfx::RHI::ILandscape *to = level > 0 && !s_failed && W3DLandscape::getGroundLevel() > 0 && W3DMapState::getMap() && TheGameClient ? Gfx::landscape(DX8Wrapper::_Get_D3D_Device8()) : nullptr;
	if (!to)
		return;
	if (s_map != W3DMapState::getMap())
		newMap(roads);
	DX8Wrapper::Apply_Render_State_Changes();
	Matrix4x4 view4, project4;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_VIEW, view4);
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION, project4);
	const float *v = (const float *)&view4, *p = (const float *)&project4;
	Gfx::RHI::GfxGrass grass;
	for (Int row = 0; row < 4; ++row)
		for (Int col = 0; col < 4; ++col)
			for (Int k = 0; k < 4; ++k)
				grass.clip[row][col] += v[col * 4 + k] * p[k * 4 + row]; // Direct3D 8 multiplies vectors from the left
	const Vector3 eye = camera.Get_Position(), back = camera.Get_Transform().Get_Z_Vector();
	grass.eye[0] = eye.X;
	grass.eye[1] = eye.Y;
	grass.eye[2] = eye.Z;
	const Gfx::RHI::GfxWind &wind = Gfx::currentWind();
	grass.wind[0] = wind.direction[0];
	grass.wind[1] = wind.direction[1];
	grass.wind[2] = wind.strength;
	grass.wind[3] = wind.seconds;

	const UnsignedInt now = WW3D::Get_Sync_Time();	// milliseconds
	if (s_cover.empty() || now - s_lastLook > 300)
	{
		s_lastLook = now;
		lookAtHouses(*to, bibs);
	}
	const Real height = std::max(eye.Z - W3DMapState::getGroundAt(eye.X, eye.Y), 10.0f), way = back.Z > 0.1f ? std::min(height / back.Z, 1500.0f) : 1500.0f;
	const UnsignedInt ticks = std::min((now - s_lastPress) / 66, 255u); // flat to upright in 17 seconds
	if (ticks > 0 || !s_windowValid)
	{
		press(eye - back * way, s_windowValid ? ticks : 0);
		s_lastPress = now;
	}
	grass.pressed = s_pressed.data();
	grass.pressedCell = kPressedCell;

	Int width = 0, screen = 0, bits = 0;
	bool windowed = false;
	WW3D::Get_Render_Target_Resolution(width, screen, bits, windowed);
	collect(camera, fabsf(p[5]) * screen * 0.5f);
	grass.numNear = (UnsignedInt)s_patches.size();
	grass.numFar = (UnsignedInt)s_far.size();
	grass.numNearStones = (UnsignedInt)s_stones.size();
	grass.numFarStones = (UnsignedInt)s_farStones.size();
	for (const auto *more : { &s_far, &s_stones, &s_farStones })
		s_patches.insert(s_patches.end(), more->begin(), more->end());
	if (s_patches.empty())
		return;
	grass.patchSize = kPatch;
	grass.tufts = level == 1 ? 90 : level == 2 ? 160 : 260;
	grass.tallest = 1.5f;
	grass.stones = level * 8;
	grass.pebbles = level * 40;
	W3DMapState::getFogScale(grass.fogScale);
	static Bool told = FALSE;
	if (!told)
	{
		told = TRUE;
		fprintf(stderr, "[Landscape] grass and stones of level %d, %d pieces of ground, %d of them near\n", level, (Int)s_patches.size(), (Int)(grass.numNear + grass.numNearStones));
	}
	if (!to->drawGrass(grass, s_patches.data(), (UnsignedInt)s_patches.size()))
	{
		s_failed = TRUE;
		fprintf(stderr, "[Landscape] the grass cannot be drawn\n");
	}
	ShaderClass::Invalidate();
}
