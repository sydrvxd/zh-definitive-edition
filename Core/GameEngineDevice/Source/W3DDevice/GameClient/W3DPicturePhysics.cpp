/*
**	Definitive Edition: physics of the picture, the side of the game.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include "W3DDevice/GameClient/W3DPicturePhysics.h"

#include "Common/AudioEventRTS.h"
#include "Common/FramePacer.h"
#include "Common/GameAudio.h"
#include "Common/GameUtility.h"
#include "Common/Geometry.h"
#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/MapObject.h"
#include "Common/OptionPreferences.h"
#include "Common/Player.h"
#include "GameClient/Drawable.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Shadow.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DPieceCloud.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/dx8renderer.h"
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"
#include "WW3D2/meshmdl.h"
#include "WW3D2/shadowdepth.h"
#include "WWMath/quat.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

W3DPicturePhysics *TheW3DPicturePhysics = nullptr;
UnsignedInt W3DPicturePhysics::s_oldWay = 0;

using namespace Definitive::Physics;

namespace
{

constexpr Int MOST_PIECES = 900;
constexpr Int ROOM_FOR_DEBRIS = 250;				// places that pieces of buildings leave free
constexpr double EFFECTS_PER_SECOND = 14.0, EFFECTS_AT_ONCE = 8.0;	// every cloud costs time in all pictures until it is gone
constexpr Real PUFF_DISTANCE = 14.0f;
constexpr Real STRONG_WIND = 45.0f;						// units per second, for cloth
constexpr double PUFF_TIME = 0.5;
constexpr Int SOUNDS_PER_PIECE = 2;
constexpr double REST_BEFORE_SINKING = 1.0;	// as in the original
constexpr double SINKING = 1.6;							// seconds until it is completely gone
constexpr double LONGEST_WAY = 5.0;					// seconds a piece may go on after its object is gone
constexpr double RUBBLE_REST = 1.2;					// the same for the pieces of buildings, units must not stay hidden in a heap
constexpr double RUBBLE_WAY = 4.2;
constexpr double RUBBLE_SINKING = 2.2;
constexpr UnsignedInt SCAN_EVERY = 6;				// steps of the match between two looks at buildings and vehicles
constexpr Real FIELD = 60.0f;								// edge of the fields in which obstacles are collected around pieces

inline Vec toVec(const Coord3D &v) { return { v.x, v.y, v.z }; }
inline Vec toVec(const Vector3 &v) { return { v.X, v.Y, v.Z }; }
inline Coord3D toCoord(const Vec &v) { Coord3D c; c.x = v.x; c.y = v.y; c.z = v.z; return c; }

Pose toPose(const Matrix3D &m)
{
	Matrix3D straight = m;
	straight.Re_Orthogonalize();
	const Quaternion q = Build_Quaternion(straight);
	Pose p;
	p.position = toVec(m.Get_Translation());
	p.rotation = { q.X, q.Y, q.Z, q.W };
	return p;
}

Matrix3D toMatrix(const Pose &p)
{
	Matrix3D m;
	m.Set(Quaternion(p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w), Vector3(p.position.x, p.position.y, p.position.z));
	return m;
}

/// After some seconds of turning, spin in radians per second in the axes of the world.
Quat turned(const Quat &q, const Vec &spin, Real seconds)
{
	const Real rate = std::sqrt(spin.x * spin.x + spin.y * spin.y + spin.z * spin.z);
	if (rate * seconds < 0.0001f)
		return q;
	const Real s = std::sin(0.5f * rate * seconds) / rate, c = std::cos(0.5f * rate * seconds), x = spin.x * s, y = spin.y * s, z = spin.z * s;
	return { c * q.x + x * q.w + y * q.z - z * q.y, c * q.y + y * q.w + z * q.x - x * q.z, c * q.z + z * q.w + x * q.y - y * q.x, c * q.w - x * q.x - y * q.y - z * q.z };
}

/// What a piece of the original lists is made of, by the name of its model.
Material materialOf(const AsciiString &model, const AsciiString &sound, Bool wheel)
{
	if (wheel)
		return Material::Rubber;
	std::string name = model.str();
	for (char &c : name)
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	const auto has = [&](const char *part) { return name.find(part) != std::string::npos; };
	if (has("crate") || has("wood") || has("plank") || has("tree") || has("log"))
		return Material::Wood;
	if (has("cloth") || has("flag") || has("tarp"))
		return Material::Cloth;
	if (name.size() > 1 && name[0] == 'u' && name[1] == 'i')
		return Material::Flesh;
	if (sound.compareNoCase("BuildingDebris") == 0 || (name.size() > 1 && name[1] == 'b') || name.compare(0, 3, "cmt") == 0)
		return Material::Stone;
	return Material::Metal;
}

void collectPoints(RenderObjClass *model, std::vector<Vector3> &points)
{
	if (model == nullptr)
		return;
	if (model->Class_ID() == RenderObjClass::CLASSID_MESH)
	{
		MeshModelClass *mesh = static_cast<MeshClass *>(model)->Peek_Model();
		if (mesh == nullptr || mesh->Get_Vertex_Count() == 0)
			return;
		const Matrix3D &place = model->Get_Transform();
		const Vector3 *from = mesh->Get_Vertex_Array();
		const Int count = mesh->Get_Vertex_Count();
		points.reserve(points.size() + count);
		for (Int i = 0; i < count; ++i)
		{
			Vector3 point;
			Matrix3D::Transform_Vector(place, from[i], &point);
			points.push_back(point);
		}
	}
	else if (model->Class_ID() == RenderObjClass::CLASSID_HLOD)
	{
		HLodClass *lod = static_cast<HLodClass *>(model);
		const Int best = lod->Get_Lod_Count() - 1;
		for (Int i = 0; best >= 0 && i < lod->Get_Lod_Model_Count(best); ++i)
			collectPoints(lod->Peek_Lod_Model(best, i), points);
	}
}

// Debris that is a wheel: called tire01 or wheel inside the model, or round and flat (a box has corners outside of the circle).
Bool isWheel(RenderObjClass *model, const std::vector<Vector3> &points)
{
	for (Int i = 0; i < model->Get_Num_Sub_Objects(); ++i)
	{
		RenderObjClass *part = model->Get_Sub_Object(i);
		std::string name = part != nullptr && part->Get_Name() != nullptr ? part->Get_Name() : "";
		REF_PTR_RELEASE(part);
		for (char &c : name)
			c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		if (name.find("tire") != std::string::npos || name.find("wheel") != std::string::npos)
			return TRUE;
	}
	if (points.size() < 12)
		return FALSE;
	Vector3 low = points[0], high = points[0];
	for (const Vector3 &point : points)
	{
		low.Update_Min(point);
		high.Update_Max(point);
	}
	const Vector3 half = (high - low) * 0.5f, centre = (high + low) * 0.5f;
	Int axis = 0;
	for (Int i = 1; i < 3; ++i)
		if (half[i] < half[axis])
			axis = i;
	const Int u = (axis + 1) % 3, v = (axis + 2) % 3;
	const Real radius = 0.5f * (half[u] + half[v]);
	if (fabsf(half[u] - half[v]) > 0.08f * radius || half[axis] < 0.12f * radius || half[axis] > 0.7f * radius)
		return FALSE;
	UnsignedInt sides = 0;
	for (const Vector3 &point : points)
	{
		const Real x = point[u] - centre[u], y = point[v] - centre[v], r = sqrtf(x * x + y * y);
		if (r > 1.1f * radius)
			return FALSE;
		if (r > 0.85f * radius)
			sides |= 1u << (static_cast<Int>((atan2f(y, x) + PI) / (0.25f * PI)) & 7);
	}
	return sides == 0xff;
}

const char *statsFile()
{
	static const char *const file = getenv("DEFINITIVE_PHYSICS_STATS");
	return file;
}

}

//-------------------------------------------------------------------------------------------------
Bool W3DPicturePhysics::isWanted()
{
	if (const char *value = getenv("DEFINITIVE_PHYSICS"))
		return atoi(value) != 0;
	OptionPreferences options;
	return options.getPicturePhysics();
}

W3DPicturePhysics::W3DPicturePhysics()
{
	TheW3DPieceCloud = m_cloud = NEW_REF(W3DPieceCloud, ());
	m_pieces.resize(MOST_PIECES);
	reset();
}

W3DPicturePhysics::~W3DPicturePhysics()
{
	reset();
	m_collapse.reset();
	TheW3DPieceCloud = nullptr;
	REF_PTR_RELEASE(m_cloud);
	if (ThePicturePhysics == this)
		ThePicturePhysics = nullptr;
	if (TheW3DPicturePhysics == this)
		TheW3DPicturePhysics = nullptr;
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::reset()
{
	if (m_count > 0 && LanSelfTest_isActive())
	{
		// Pieces whose object lives on are taken up again by their new drawables, all others end here.
		Int objects = 0, rubble = 0;
		for (const Piece &piece : m_pieces)
			if (piece.handle != 0)
			{
				objects += piece.goneSince < 0.0;
				rubble += piece.rubble;
			}
		char text[128];
		snprintf(text, sizeof(text), "PHYSICS reset frame=%u pieces=%d with_object=%d of_buildings=%d falling=%d", m_lastFrame, m_count, objects, rubble, m_collapse ? m_collapse->count() : 0);
		LanSelfTest_log(text);
	}
	m_sinceReset = 0;
	writeStats();
	for (Piece &piece : m_pieces)
		if (piece.handle != 0)
			drop(piece);
	m_free.clear();
	for (Int i = MOST_PIECES; i-- > 0;)
		m_free.push_back(i);
	m_ofBody.clear();
	m_ofObject.clear();
	m_models.clear();
	m_solidShapes.clear();
	m_solids.clear();
	m_bridges.clear();
	m_bridgeStates.clear();
	m_heights.clear();
	m_count = 0;
	m_time = -1.0;
	m_effectsLeft = m_effectTime = 0.0;
	m_lastPuffs.clear();
	m_lastTerrainCheck = -1.0;
	m_lastPiece = -1.0;
	m_lastFrame = 0;
	m_lastScan = 0;
	m_dirty = m_scanNow = FALSE;
	if (m_collapse)
		m_collapse->reset();
	m_rides.reset();
	m_figures.reset();
	m_falling.clear();
	if (m_world)
		m_world->clear(0.0);
}

//-------------------------------------------------------------------------------------------------
W3DPicturePhysics::Piece *W3DPicturePhysics::find(UnsignedInt handle)
{
	const UnsignedInt place = (handle & 0xffff) - 1;
	return handle != 0 && place < m_pieces.size() && m_pieces[place].handle == handle ? &m_pieces[place] : nullptr;
}

void W3DPicturePhysics::drop(Piece &piece)
{
	if (piece.goneSince >= 0.0) // ours, otherwise the drawable has them
	{
		if (piece.shadow != nullptr && TheW3DShadowManager != nullptr)
			TheW3DShadowManager->removeShadow(piece.shadow);
		if (piece.model != nullptr)
		{
			if (piece.entry != nullptr)
				m_cloud->remove(piece.entry);
			if (piece.model->Peek_Scene() != nullptr)
				piece.model->Remove();
			REF_PTR_RELEASE(piece.model);
		}
	}
	if (piece.object != INVALID_ID)
		m_ofObject.erase(piece.object);
	if (piece.body != 0 && m_world)
		m_world->remove(piece.body);
	piece = Piece();
	m_free.push_back(static_cast<Int>(&piece - m_pieces.data()));
	--m_count;
}

//-------------------------------------------------------------------------------------------------
const W3DPicturePhysics::Model &W3DPicturePhysics::modelOf(RenderObjClass *model, const AsciiString &name, Real scale)
{
	char key[256];
	snprintf(key, sizeof(key), "%s %.3f", name.str(), scale);
	const auto known = m_models.find(key);
	if (known != m_models.end())
		return known->second;

	const Matrix3D before = model->Get_Transform();
	model->Set_Transform(Matrix3D(true));
	std::vector<Vector3> points;
	collectPoints(model, points);
	model->Set_Transform(before);

	Model result;
	Real most = 0.0f;
	for (Vector3 &point : points)
	{
		point *= scale;
		most = std::max(most, point.Length2());
	}
	if (!points.empty())
	{
		result.wheel = isWheel(model, points);
		result.shape = m_world->makeHull(&points[0].X, static_cast<int>(points.size()), sizeof(Vector3));
		result.radius = std::max(static_cast<Real>(std::sqrt(most)), 0.1f);
	}
	return m_models.emplace(key, result).first->second;
}

//-------------------------------------------------------------------------------------------------
UnsignedInt W3DPicturePhysics::refuse(const char *why)
{
	++m_refused;
	m_lastRefusal = why;
	return 0;
}

void W3DPicturePhysics::report()
{
	if (!LanSelfTest_isActive())
		return;
	static UnsignedInt last = 0;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame < last)
		last = 0;
	if (frame < last + 5 * LOGICFRAMES_PER_SECOND)
		return;
	last = frame;
	char text[448];
	if (const W3DPicturePhysics *me = TheW3DPicturePhysics)
	{
		const Stats stats = me->m_world ? me->m_world->stats() : Stats();
		snprintf(text, sizeof(text), "PHYSICS on frame=%u pieces=%u steps=%llu now=%d refused=%u %s old_way=%u own_ms=%.3f worst_ms=%.3f puffs=%u fallen=%d rides=%d steps=%u pushes=%u us=%.2f lean=%.3f figures=%u", frame, me->m_added,
			static_cast<unsigned long long>(stats.steps), me->m_count, me->m_refused, me->m_lastRefusal, s_oldWay, me->m_pictures ? me->m_msSum / me->m_pictures : 0.0, me->m_msWorst, me->m_puffs,
			me->m_collapse ? me->m_collapse->fallen() : 0, me->m_rides.count(), me->m_rides.steps(), me->m_rides.pushes(), 1000.0 * me->m_rides.msPerStep(), me->m_rides.mostLean(), me->m_figures.thrown());
	}
	else
		snprintf(text, sizeof(text), "PHYSICS off frame=%u pieces=0 steps=0 old_way=%u", frame, s_oldWay);
	LanSelfTest_log(text);
	if (const W3DPicturePhysics *me = TheW3DPicturePhysics)
	{
		const DX8MeshRendererClass::SolidStats &solid = DX8MeshRendererClass::Solid_Stats;
		const double part = 1.0 / std::max(me->m_pictures, 1u);
		snprintf(text, sizeof(text), "PHYSICS drawing: pictures=%u calls=%.1f parts=%.1f places=%.1f draw_ms=%.3f collect_ms=%.3f shadow_ms=%.3f all_pictures=%u own_all_ms=%.3f longest=%.2f/%.2f/%.2f/%.2f/%.2f singles=%.1f make=%.2f start=%.2f", me->m_pictures, solid.Calls * part, solid.Parts * part, solid.Places * part,
			solid.Ms * part, me->m_cloud->msRender * part, me->m_cloud->msCasters * part,
			me->m_picturesAll, me->m_msAll / std::max(me->m_picturesAll, 1u), me->m_msLongest[0], me->m_msLongest[1], me->m_msLongest[2], me->m_msLongest[3], me->m_msLongest[4],
			me->m_cloud->singles * part, me->m_collapse ? me->m_collapse->longestMake() : 0.0, me->m_collapse ? me->m_collapse->longestStart() : 0.0);
		LanSelfTest_log(text);
	}
}

UnsignedInt W3DPicturePhysics::addDebris(Drawable *draw, RenderObjClass *model, const AsciiString &modelName, const Matrix3D &pose)
{
	Object *object = draw->getObject();
	const PhysicsBehavior *flight = object != nullptr ? object->getPhysics() : nullptr;
	if (flight == nullptr)
		return refuse("no object");
	// (isEffectivelyDead() is no help: debris has no health and is dead from the beginning)
	const Coord3D speed = flight->getPictureVelocity();
	if (!object->isAboveTerrain() && speed.length() * LOGICFRAMES_PER_SECOND < 1.0f)
		return refuse("lies already"); // comes into view after it has landed, it sinks as before
	if (!m_world || m_time < 0.0 || m_heights.empty())
		return refuse("no world");

	if (m_free.empty())
	{
		// the oldest one that has lost its object makes room (pieces of buildings too)
		Piece *oldest = nullptr;
		for (Piece &piece : m_pieces)
			if (piece.goneSince >= 0.0 && (oldest == nullptr || piece.goneSince < oldest->goneSince))
				oldest = &piece;
		if (oldest == nullptr)
			return refuse("no room");
		drop(*oldest);
	}

	const Real scale = draw->getInstanceScale();
	const Model &shape = modelOf(model, modelName, scale);
	if (shape.shape == 0)
		return refuse("no points");

	const Real perSecond = static_cast<Real>(LOGICFRAMES_PER_SECOND);
	const Vector3 spin = Vector3(flight->getRollRate(), flight->getPitchRate(), flight->getYawRate()) * (flight->getPitchRollYawFactor() * perSecond);

	PieceDesc desc;
	desc.shape = shape.shape;
	desc.pose = toPose(pose);
	desc.velocity = { speed.x * perSecond, speed.y * perSecond, speed.z * perSecond };
	desc.spin = toVec(pose.Rotate_Vector(spin));
	desc.material = materialOf(modelName, flight->getBounceSoundName(), shape.wheel);
	desc.time = m_time;

	const BodyId body = m_world->addPiece(desc);
	if (body == 0)
		return refuse("no body");

	Piece &piece = *newPiece(body, desc, model);
	piece.object = object->getID();
	piece.bounceSound = flight->getBounceSoundName();
	piece.scale = scale;
	piece.radius = shape.radius;
	m_ofObject[piece.object] = piece.handle;
	show(piece, pose);
	return piece.handle;
}

/// Takes a free place, there has to be one.
W3DPicturePhysics::Piece *W3DPicturePhysics::newPiece(BodyId body, const PieceDesc &desc, RenderObjClass *model)
{
	const Int place = m_free.back();
	m_free.pop_back();
	Piece &piece = m_pieces[place];
	m_uses = (m_uses + 1) & 0x7fff;
	piece.handle = (m_uses << 16) | static_cast<UnsignedInt>(place + 1);
	piece.body = body;
	piece.material = desc.material;
	piece.model = model;
	piece.start = desc;
	const std::size_t slot = body & 0xffff;
	if (slot >= m_ofBody.size())
		m_ofBody.resize(slot + 1, -1);
	m_ofBody[slot] = place;
	++m_count;
	++m_added;
	m_most = std::max(m_most, m_count);
	m_lastPiece = m_time;
	m_scanNow = TRUE;
	return &piece;
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::buildingDamaged(Drawable *draw)
{
	if (m_collapse)
		m_collapse->prepare(draw);
}

void W3DPicturePhysics::buildingDestroyed(Drawable *draw)
{
	if (m_collapse)
		m_collapse->destroyed(draw);
}

Bool W3DPicturePhysics::moveVehicle(const Drawable *draw, const Locomotor *locomotor, Bool treads, TWheelInfo &wheels, Real &pitch, Real &roll, Real &z)
{
	W3DRides::Pose pose;
	if (!m_rides.move(draw, locomotor, treads, wheels, pose))
		return FALSE;
	pitch = pose.pitch;
	roll = pose.roll;
	z = pose.z;
	return TRUE;
}

void W3DPicturePhysics::showFigure(const Drawable *draw, RenderObjClass *model)
{
	if (m_world && !m_heights.empty())
	{
		const UnsignedInt before = m_figures.thrown();
		m_figures.show(draw, model, *m_world, m_time);
		m_scanNow |= m_figures.thrown() != before; // the buildings around have to be known
	}
}

Bool W3DPicturePhysics::buildingSinks(Drawable *draw)
{
	return m_collapse && m_collapse->sinks(draw);
}

/// The pieces of buildings that came loose since the last picture.
void W3DPicturePhysics::addRubble()
{
	m_falling.clear();
	m_collapse->update(m_time, *m_world, m_falling, static_cast<Int>(m_free.size()) - ROOM_FOR_DEBRIS);
	for (W3DCollapse::FallingPiece &falling : m_falling)
	{
		const BodyId body = m_free.empty() ? 0 : m_world->addPiece(falling.start);
		if (body == 0)
		{
			m_cloud->remove(falling.entry);
			REF_PTR_RELEASE(falling.model);
			continue;
		}
		Piece &piece = *newPiece(body, falling.start, falling.model);
		piece.entry = falling.entry;
		piece.radius = falling.radius;
		piece.goneSince = m_time;
		piece.rubble = TRUE;
		piece.building = falling.building;
		piece.reach = falling.reach;
		piece.cloudUntil = falling.cloudUntil;
		piece.pose = falling.model->Get_Transform();
	}
	m_falling.clear();
}

Bool W3DPicturePhysics::takeOver(UnsignedInt handle, RenderObjClass *model, Shadow *shadow)
{
	Piece *piece = find(handle);
	if (piece == nullptr || piece->model != model)
		return FALSE;
	m_ofObject.erase(piece->object);
	piece->object = INVALID_ID;
	piece->shadow = shadow;
	piece->goneSince = std::max(m_time, 0.0);
	model->Set_User_Data(nullptr); // it pointed to the drawable
	piece->entry = m_cloud->add(model);
	if (shadow != nullptr)
		m_cloud->setNoCaster(piece->entry);
	hideInFog(*piece);
	return TRUE;
}

void W3DPicturePhysics::collectCasters(ShadowDepthClass &depth) const
{
	for (const Piece &piece : m_pieces) // debris of living objects is still in the scene, its shadow may be off
		if (piece.handle != 0 && piece.object != INVALID_ID && piece.model != nullptr && piece.shadow == nullptr && !piece.hidden && piece.model->Is_Really_Visible())
			depth.Add(piece.model);
	m_cloud->collectCasters(depth);
	if (m_collapse)
		m_collapse->collectCasters(depth);
}

//-------------------------------------------------------------------------------------------------
Bool W3DPicturePhysics::getPictureTransform(ObjectID id, Matrix3D &transform) const
{
	const auto found = m_ofObject.find(id);
	if (found == m_ofObject.end())
		return FALSE;
	transform = m_pieces[(found->second & 0xffff) - 1].pose;
	return TRUE;
}

Bool W3DPicturePhysics::playsBounceSound(ObjectID id) const
{
	return m_ofObject.find(id) != m_ofObject.end();
}

void W3DPicturePhysics::explosion(const Coord3D &centre, Real radius, Real damage, DamageType type)
{
	if (m_count == 0 || radius < 3.0f || damage <= 0.0f)
		return;
	switch (type)
	{
		case DAMAGE_EXPLOSION:
		case DAMAGE_ARMOR_PIERCING:
		case DAMAGE_INFANTRY_MISSILE:
		case DAMAGE_AURORA_BOMB:
		case DAMAGE_LAND_MINE:
		case DAMAGE_JET_MISSILES:
		case DAMAGE_STEALTHJET_MISSILES:
			break;
		default:
			return;
	}
	const Real speed = std::min(12.0f + 5.0f * std::sqrt(damage), 110.0f);
	m_world->blast(toVec(centre), radius * 1.3f, speed);
}

//-------------------------------------------------------------------------------------------------
Bool W3DPicturePhysics::isVisible(const Coord3D &place) const
{
	if (ThePartitionManager == nullptr)
		return TRUE;
	return ThePartitionManager->getShroudStatusForPlayer(rts::getObservedOrLocalPlayer()->getPlayerIndex(), &place) == CELLSHROUD_CLEAR;
}

void W3DPicturePhysics::hideInFog(Piece &piece)
{
	Coord3D place;
	piece.pose.Get_Translation(reinterpret_cast<Vector3 *>(&place));
	const Bool hidden = !isVisible(place);
	if (hidden == piece.hidden)
		return;
	piece.hidden = hidden;
	if (piece.entry != nullptr)
		m_cloud->hide(piece.entry, hidden);
	else
		piece.model->Set_Hidden(hidden);
	if (piece.shadow != nullptr)
		piece.shadow->enableShadowInvisible(hidden);
}

void W3DPicturePhysics::show(Piece &piece, const Matrix3D &pose)
{
	piece.pose = pose;
	if (piece.entry != nullptr && piece.scale == 1.0f && piece.shadow == nullptr)
	{
		m_cloud->move(piece.entry, pose);
		return;
	}
	if (piece.scale != 1.0f)
	{
		Matrix3D scaled = pose;
		scaled.Scale(piece.scale);
		piece.model->Set_ObjectScale(piece.scale);
		piece.model->Set_Transform(scaled);
	}
	else
		piece.model->Set_Transform(pose);
	if (piece.entry != nullptr)
		m_cloud->move(piece.entry, piece.model->Get_Transform());
}

void W3DPicturePhysics::showPieces()
{
	const UnsignedInt turn = m_pictures & 7;
	for (std::size_t i = 0; i < m_pieces.size(); ++i)
	{
		Piece &piece = m_pieces[i];
		if (piece.handle == 0)
			continue;

		if (piece.goneSince >= 0.0 && (i & 7) == turn)
			hideInFog(piece);

		if (piece.sinkSince >= 0.0)
		{
			const Real part = static_cast<Real>((m_time - piece.sinkSince) / (piece.rubble ? RUBBLE_SINKING : SINKING));
			if (part >= 1.0f)
			{
				drop(piece);
				continue;
			}
			// slowly first, then faster, until nothing sticks out any more
			Matrix3D pose = toMatrix(piece.start.pose);
			pose.Adjust_Z_Translation(-piece.sinkDepth * part * part);
			show(piece, pose);
			continue;
		}

		PhysicsWorld::Shown now;
		if (m_world->shown(piece.body, now))
		{
			if (!now.sleeps || !piece.computed)
				show(piece, toMatrix(now.pose));
			piece.computed = TRUE;
		}
		else if (!piece.computed)
		{
			// Just born, the first step is still being computed: it flies on as it started.
			const Real t = static_cast<Real>(std::min(m_time - piece.start.time, 0.25));
			Pose pose = piece.start.pose;
			pose.rotation = turned(pose.rotation, piece.start.spin, t);
			const Vec &v = piece.start.velocity;
			const Real gravity = TheGlobalData->m_gravity * LOGICFRAMES_PER_SECOND * LOGICFRAMES_PER_SECOND;
			pose.position = { pose.position.x + v.x * t, pose.position.y + v.y * t, pose.position.z + v.z * t + 0.5f * gravity * t * t };
			show(piece, toMatrix(pose));
		}

		const Vec &speed = now.velocity;
		const Bool still = piece.computed && (now.sleeps || speed.x * speed.x + speed.y * speed.y + speed.z * speed.z < 4.0f);
		if (!still)
			piece.restSince = -1.0;
		else if (piece.restSince < 0.0)
			piece.restSince = m_time;

		if (piece.goneSince >= 0.0 && ((piece.restSince >= 0.0 && m_time - piece.restSince > (piece.rubble ? RUBBLE_REST : REST_BEFORE_SINKING)) || m_time - piece.goneSince > (piece.rubble ? RUBBLE_WAY : LONGEST_WAY)))
		{
			piece.sinkSince = m_time;
			piece.start.pose = toPose(piece.pose);
			piece.sinkDepth = 2.2f * piece.radius;
			if (piece.rubble && TheTerrainLogic != nullptr) // lies on other pieces, which sink too
			{
				const Vec &at = piece.start.pose.position;
				piece.sinkDepth = std::max(piece.sinkDepth, at.z - TheTerrainLogic->getGroundHeight(at.x, at.y) + 1.2f * piece.radius);
			}
			m_world->remove(piece.body);
			piece.body = 0;
		}
	}
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::updateWater()
{
	if (TheTerrainLogic == nullptr)
		return;
	for (Int i = 0; i < 48; ++i)
	{
		m_nextWater = (m_nextWater + 1) % MOST_PIECES;
		const Piece &piece = m_pieces[m_nextWater];
		if (piece.handle == 0 || piece.body == 0 || piece.restSince >= 0.0)
			continue;
		const Vector3 place = piece.pose.Get_Translation();
		Real water = 0.0f;
		m_world->setWater(piece.body, TheTerrainLogic->isUnderwater(place.X, place.Y, &water) ? water : -1.0e6f);
	}
}

void W3DPicturePhysics::updateTerrain(Bool now)
{
	if (!now && m_time - m_lastTerrainCheck < 1.0)
		return;
	m_lastTerrainCheck = m_time;
	WorldHeightMap *map = TheTerrainRenderObject != nullptr ? TheTerrainRenderObject->getMap() : nullptr;
	if (map == nullptr || map->getDataPtr() == nullptr)
		return;
	const Int width = map->getXExtent(), height = map->getYExtent();
	const std::size_t count = static_cast<std::size_t>(width) * height;
	if (m_heights.size() == count && memcmp(m_heights.data(), map->getDataPtr(), count) == 0)
		return;
	m_heights.assign(map->getDataPtr(), map->getDataPtr() + count); // new map, or the ground was flattened for a building

	Terrain terrain;
	terrain.width = width;
	terrain.height = height;
	terrain.cell = MAP_XY_FACTOR;
	terrain.originX = terrain.originY = -MAP_XY_FACTOR * map->getBorderSizeInline();
	terrain.samples.resize(count);
	for (std::size_t i = 0; i < count; ++i)
		terrain.samples[i] = m_heights[i] * MAP_HEIGHT_SCALE;
	m_world->setTerrain(std::move(terrain));
	m_dirty = TRUE;
}

void W3DPicturePhysics::updateBridges()
{
	if (TheTerrainLogic == nullptr)
		return;
	std::size_t index = 0;
	for (Bridge *bridge = TheTerrainLogic->getFirstBridge(); bridge != nullptr; bridge = bridge->getNext(), ++index)
	{
		const BridgeInfo *info = bridge->peekBridgeInfo();
		const UnsignedInt broken = info->curDamageState == BODY_RUBBLE;
		if (index >= m_bridges.size())
		{
			m_bridges.push_back(0);
			m_bridgeStates.push_back(2);
		}
		if (m_bridgeStates[index] == broken)
			continue;
		m_bridgeStates[index] = broken;
		if (m_bridges[index] != 0)
			m_world->remove(m_bridges[index]);
		m_bridges[index] = 0;
		if (broken)
			continue;
		const Coord3D *corners[4] = { &info->fromLeft, &info->fromRight, &info->toLeft, &info->toRight };
		Real points[8][3];
		for (Int i = 0; i < 4; ++i)
		{
			points[i][0] = points[i + 4][0] = corners[i]->x;
			points[i][1] = points[i + 4][1] = corners[i]->y;
			points[i][2] = corners[i]->z;
			points[i + 4][2] = corners[i]->z - 4.0f;
		}
		m_bridges[index] = m_world->addFixed(m_world->makeHull(&points[0][0], 8), Pose(), Layer::Ground);
	}
}

//-------------------------------------------------------------------------------------------------
ShapeId W3DPicturePhysics::solidShape(const Object *object, Bool vehicle)
{
	const GeometryInfo &geometry = object->getGeometryInfo();
	const Int type = static_cast<Int>(geometry.getGeomType()) * 2 + (vehicle ? 1 : 0);
	const Real major = geometry.getMajorRadius(), minor = geometry.getGeomType() == GEOMETRY_BOX ? geometry.getMinorRadius() : major;
	const Real top = std::max(geometry.getMaxHeightAbovePosition(), 1.0f), bottom = -geometry.getMaxHeightBelowPosition();
	ShapeId &shape = m_solidShapes[std::make_tuple(type, major, minor, top, bottom)];
	if (shape != 0)
		return shape;
	// vehicles go over what is small and push away what is larger
	const Real low = vehicle ? bottom + 0.22f * (top - bottom) : bottom - 2.0f;
	if (geometry.getGeomType() == GEOMETRY_BOX)
		return shape = m_world->makeBox({ -major, -minor, low }, { major, minor, top });
	Real points[24][3];
	for (Int i = 0; i < 12; ++i)
	{
		const Real angle = i * (PI / 6.0f);
		points[i][0] = points[i + 12][0] = major * std::cos(angle);
		points[i][1] = points[i + 12][1] = major * std::sin(angle);
		points[i][2] = low;
		points[i + 12][2] = top;
	}
	return shape = m_world->makeHull(&points[0][0], 24);
}

/// Buildings and vehicles near pieces become bodies, all others are left out.
void W3DPicturePhysics::scanSolids()
{
	m_scanNow = FALSE;
	m_lastScan = m_lastFrame;
	++m_scan;

	WorldHeightMap *map = TheTerrainRenderObject->getMap();
	const Int border = map->getBorderSizeInline();
	const Real originX = -border * MAP_XY_FACTOR, originY = originX;
	const Int fieldsX = static_cast<Int>(map->getXExtent() * MAP_XY_FACTOR / FIELD) + 1, fieldsY = static_cast<Int>(map->getYExtent() * MAP_XY_FACTOR / FIELD) + 1;
	static std::vector<UnsignedByte> near_;
	near_.assign(static_cast<std::size_t>(fieldsX) * fieldsY, 0);
	const auto field = [](Real value, Real origin, Int count) { return std::clamp(static_cast<Int>((value - origin) / FIELD), 0, count - 1); };
	for (const Piece &piece : m_pieces)
	{
		if (piece.handle == 0 || piece.body == 0)
			continue;
		const Vector3 place = piece.pose.Get_Translation();
		const Int x = field(place.X, originX, fieldsX), y = field(place.Y, originY, fieldsY);
		for (Int j = std::max(y - 1, 0); j <= std::min(y + 1, fieldsY - 1); ++j)
			for (Int i = std::max(x - 1, 0); i <= std::min(x + 1, fieldsX - 1); ++i)
				near_[static_cast<std::size_t>(j) * fieldsX + i] = 1;
	}

	for (const Object *object = TheGameLogic->getFirstObject(); object != nullptr; object = object->getNextObject())
	{
		const Bool vehicle = object->isKindOf(KINDOF_VEHICLE) || object->isKindOf(KINDOF_HULK);
		if (!vehicle && !object->isKindOf(KINDOF_STRUCTURE))
			continue;
		const Coord3D *place = object->getPosition();
		const Real radius = object->getGeometryInfo().getBoundingCircleRadius();
		Bool wanted = FALSE;
		for (Int j = field(place->y - radius, originY, fieldsY), jEnd = field(place->y + radius, originY, fieldsY); !wanted && j <= jEnd; ++j)
			for (Int i = field(place->x - radius, originX, fieldsX), iEnd = field(place->x + radius, originX, fieldsX); !wanted && i <= iEnd; ++i)
				wanted = near_[static_cast<std::size_t>(j) * fieldsX + i];
		if (!wanted || (object->isEffectivelyDead() && !object->isKindOf(KINDOF_HULK)) || object->isKindOf(KINDOF_BRIDGE) || object->isKindOf(KINDOF_LANDMARK_BRIDGE)
				|| object->isKindOf(KINDOF_NO_COLLIDE) || object->isKindOf(KINDOF_MINE) || object->getContainedBy() != nullptr
				|| object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) || object->getGeometryInfo().getMaxHeightAbovePosition() < 1.5f)
			continue;
		Solid &solid = m_solids[object->getID()];
		solid.seen = m_scan;
		if (solid.body != 0)
			continue;
		solid.vehicle = vehicle;
		solid.body = m_world->addFixed(solidShape(object, vehicle), toPose(*object->getTransformMatrix()), vehicle ? Layer::Vehicle : Layer::Building,
			vehicle ? Material::Metal : Material::Stone);
	}

	for (auto it = m_solids.begin(); it != m_solids.end();)
	{
		if (it->second.seen != m_scan)
		{
			m_world->remove(it->second.body);
			it = m_solids.erase(it);
		}
		else
			++it;
	}
}

void W3DPicturePhysics::moveVehicles()
{
	const Real ahead = static_cast<Real>(m_ahead) * LOGICFRAMES_PER_SECOND;
	for (auto &entry : m_solids)
	{
		if (!entry.second.vehicle || entry.second.body == 0)
			continue;
		const Object *object = TheGameLogic->findObjectByID(entry.first);
		if (object == nullptr)
			continue; // the next look removes it
		Pose pose = toPose(*object->getTransformMatrix());
		if (const PhysicsBehavior *motion = object->getPhysics())
		{
			const Coord3D *speed = motion->getVelocity();
			pose.position.x += speed->x * ahead;
			pose.position.y += speed->y * ahead;
			pose.position.z += speed->z * ahead;
		}
		m_world->moveFixed(entry.second.body, pose);
	}
}

void W3DPicturePhysics::dropSolids()
{
	for (auto &entry : m_solids)
		m_world->remove(entry.second.body);
	m_solids.clear();
	m_dirty = TRUE;
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::puff(const char *system, const Coord3D &place, Real count, Real size, UnsignedInt frames)
{
	if (TheParticleSystemManager == nullptr)
		return;
	const ParticleSystemTemplate *wanted = TheParticleSystemManager->findTemplate(system);
	ParticleSystem *made = wanted != nullptr ? TheParticleSystemManager->createParticleSystem(wanted) : nullptr;
	if (made == nullptr)
		return;
	if (made->isSystemForever()) // setSystemLifetime() would not end it, it would stay for the rest of the match
	{
		DEBUG_CRASH(("Particle system %s never ends, not usable for impacts", system));
		made->destroy();
		return;
	}
	made->setPosition(&place);
	made->setBurstCountMultiplier(count);
	made->setSizeMultiplier(size);
	made->setSystemLifetime(frames);
	m_effectsLeft -= 1.0;
	++m_puffs;
}

/// Sound, dust, sparks and splashes when something hits the ground or a building.
void W3DPicturePhysics::impacts()
{
	m_effectsLeft = std::min(m_effectsLeft + std::max(m_time - m_effectTime, 0.0) * EFFECTS_PER_SECOND, EFFECTS_AT_ONCE);
	m_effectTime = m_time;
	m_lastPuffs.erase(std::remove_if(m_lastPuffs.begin(), m_lastPuffs.end(), [&](const Puff &puff) { return m_time - puff.time > PUFF_TIME || puff.time > m_time; }), m_lastPuffs.end());
	for (const Contact &contact : m_world->contacts())
	{
		const std::size_t slot = contact.body & 0xffff;
		const Int place = slot < m_ofBody.size() ? m_ofBody[slot] : -1;
		if (place < 0 || m_pieces[place].body != contact.body)
			continue;
		Piece &piece = m_pieces[place];
		const Coord3D where = toCoord(contact.position);

		if (contact.speed > 12.0f && !contact.water && piece.bounceSound.isNotEmpty() && piece.sounds < SOUNDS_PER_PIECE && m_time - piece.lastSound > 0.2)
		{
			AudioEventRTS sound(piece.bounceSound, &where);
			TheAudio->addAudioEvent(&sound);
			piece.lastSound = m_time;
			++piece.sounds;
			++m_soundsPlayed;
		}

		if (m_effectsLeft < 1.0 || contact.speed < 16.0f || contact.other == Layer::Piece)
			continue;
		if (std::any_of(m_lastPuffs.begin(), m_lastPuffs.end(), [&](const Puff &puff) { return sqr(puff.place.x - where.x) + sqr(puff.place.y - where.y) < sqr(PUFF_DISTANCE); }) || !W3DCollapse::isSeen(where, 20.0f))
			continue;
		const Bool inCloud = m_time < piece.cloudUntil && sqr(where.x - piece.building.X) + sqr(where.y - piece.building.Y) < sqr(piece.reach);
		const UnsignedInt before = m_puffs;
		const Real size = std::clamp(piece.radius / 7.0f, 0.35f, 1.8f), force = std::clamp(contact.speed / 60.0f, 0.25f, 1.0f);
		if (contact.water)
			puff("RiverSplashLarge", where, 0.4f + force, size * 0.22f, 3);
		else if (piece.material == Material::Metal)
		{
			if (contact.speed > 25.0f || contact.slide > 30.0f)
				puff("SmallTankStruckSparks", where, 1.0f + 2.0f * force, 0.6f + 0.4f * size, 2);
			if (contact.other == Layer::Ground && !inCloud)
				puff("InfantryMortarDust", where, 0.3f + 0.4f * force, size * 0.3f, 1);
		}
		else if (!inCloud && (piece.material == Material::Stone || piece.material == Material::Wood))
			puff("InfantryMortarDust", where, 0.5f + 0.8f * force, size * (0.3f + 0.2f * force), 1);
		if (m_puffs != before)
			m_lastPuffs.push_back({ where, m_time });
	}
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::update()
{
	if (TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheTerrainRenderObject == nullptr || TheTerrainRenderObject->getMap() == nullptr)
		return;
	const auto begin = std::chrono::steady_clock::now();
	double parts[5] = {}, before = 0.0;
	const auto spent = [&]() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count(); };
	const auto lap = [&](Int part) { const double now = spent(); parts[part] += now - before; before = now; };
	const auto finish = [&]()
	{
		const double ms = spent();
		m_msAll += ms;
		++m_picturesAll;
		if (ms > m_msWorst)
		{
			m_msWorst = ms;
			std::copy(std::begin(parts), std::end(parts), m_msLongest);
		}
		return ms;
	};

	if (!m_world)
	{
		Settings settings;
		settings.gravity = -TheGlobalData->m_gravity * LOGICFRAMES_PER_SECOND * LOGICFRAMES_PER_SECOND;
		settings.maxPieces = MOST_PIECES + W3DFigures::MOST_FIGURES * W3DFigures::MOST_PARTS;
		m_world = std::make_unique<PhysicsWorld>(settings);
		m_collapse = std::make_unique<W3DCollapse>();
	}

	// The time of the match, so everything stands still in a pause and is fast if the match is fast.
	const UnsignedInt frame = TheGameLogic->getFrame();
	double time = (frame + static_cast<double>(TheFramePacer->getLogicFramePhase())) / LOGICFRAMES_PER_SECOND;
	if (time < m_time && m_time - time < 0.1)
		time = m_time;
	if (m_time >= 0.0 && time > m_time)
		m_ahead = std::max(std::min(time - m_time, 0.1), m_ahead * 0.95);
	m_time = time;

	const Bool newFrame = frame != m_lastFrame;
	m_lastFrame = frame;
	if (newFrame && m_sinceReset >= 0 && ++m_sinceReset == LOGICFRAMES_PER_SECOND)
	{
		m_sinceReset = -1;
		if (LanSelfTest_isActive())
		{
			char text[128];
			snprintf(text, sizeof(text), "PHYSICS second after reset frame=%u taken_up=%u refused=%u %s pieces=%d", frame, m_added, m_refused, m_lastRefusal, m_count);
			LanSelfTest_log(text);
		}
	}
	if (newFrame && frame % 128 == 0)
		m_rides.clean();

	// The ground has to be known before the first piece comes, with many of them there is no time.
	updateTerrain(m_heights.empty() || (m_count == 0 && newFrame && frame % (10 * LOGICFRAMES_PER_SECOND) == 0));

	if (newFrame && frame % 8 == 0)
		m_figures.clean(*m_world);
	const Bool figures = m_figures.moving() > 0;
	if (figures)
		m_lastPiece = m_time;
	if (m_count == 0 && !m_solids.empty() && m_time - m_lastPiece > 3.0)
		dropSolids();
	lap(0);
	addRubble();
	lap(1);
	if (m_count == 0 && !figures && !m_dirty)
	{
		finish();
		return;
	}

	if (m_count > 0 || figures)
	{
		if (newFrame)
			updateBridges();
		if (newFrame && (m_scanNow || frame - m_lastScan >= SCAN_EVERY)) // objects are only looked at when a step of the match is complete
			scanSolids();
		if (newFrame)
			moveVehicles();
		if (newFrame && TheTacticalView != nullptr)
		{
			const Coord3D middle = TheTacticalView->getPosition();
			const auto &wind = Definitive::Graphics::currentWind();
			const Real speed = STRONG_WIND * Definitive::Graphics::RHI::windAt(wind, middle.x, middle.y);
			m_world->setWind({ wind.direction[0] * speed, wind.direction[1] * speed, 0.0f });
		}
		updateWater();
	}
	lap(2);
	m_world->advance(m_time, m_ahead + 1.0 / 60.0);
	m_dirty = FALSE;
	lap(3);
	if (m_count > 0 || figures)
	{
		impacts();
		showPieces();
		lap(4);
		m_msSum += finish();
		++m_pictures;
	}
	else
		finish();
}

//-------------------------------------------------------------------------------------------------
void W3DPicturePhysics::writeStats()
{
	if (statsFile() != nullptr && m_world && m_added > 0)
	{
		const Stats stats = m_world->stats();
		if (FILE *file = fopen(statsFile(), "a"))
		{
			fprintf(file, "pieces %u refused %u most %d | pictures %u, own part %.3f ms, worst %.3f ms | steps %llu, skipped %llu, %.3f ms, worst %.3f ms | effects %u sounds %u | solids %u\n",
				m_added, m_refused, m_most, m_pictures, m_pictures ? m_msSum / m_pictures : 0.0, m_msWorst, static_cast<unsigned long long>(stats.steps),
				static_cast<unsigned long long>(stats.skipped), stats.stepMs, stats.worstStepMs, m_puffs, m_soundsPlayed, static_cast<UnsignedInt>(m_solids.size()));
			fclose(file);
		}
	}
	m_msAll = 0.0;
	m_cloud->singles = 0;
	m_picturesAll = 0;
	m_msSum = m_msWorst = m_cloud->msRender = m_cloud->msCasters = 0.0;
	DX8MeshRendererClass::Solid_Stats = {};
	m_pictures = m_added = m_refused = m_puffs = m_soundsPlayed = 0;
	m_most = 0;
}
