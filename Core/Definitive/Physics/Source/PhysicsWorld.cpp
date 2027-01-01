/*
**	Definitive Edition: rigid bodies for the picture.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/FPFlushDenormals.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/CollidePointResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include "Definitive/Physics/PhysicsWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace Definitive::Physics
{
namespace
{

constexpr int MOST_STEPS = 12;					// per order; whatever is missing after that is left out
constexpr double MOST_EXTRAPOLATION = 0.2;	// seconds a new piece may be older than the computed time

struct Stuff { float density, friction, bounce, turning, buoyancy; };
constexpr Stuff STUFF[] = {
	{ 2400.0f, 0.55f, 0.30f, 0.25f, 0.30f },	// metal, mostly hollow
	{ 2200.0f, 0.80f, 0.14f, 0.20f, 0.45f },	// stone
	{ 600.0f, 0.65f, 0.22f, 0.30f, 1.60f },		// wood
	{ 900.0f, 0.95f, 0.50f, 0.45f, 0.95f },		// rubber
	{ 250.0f, 0.95f, 0.00f, 2.00f, 1.05f },		// cloth
	{ 1000.0f, 0.90f, 0.04f, 1.00f, 0.98f },	// flesh
};
static_assert(std::size(STUFF) == static_cast<std::size_t>(Material::Count));

namespace BroadLayers
{
constexpr JPH::BroadPhaseLayer STILL(0);
constexpr JPH::BroadPhaseLayer MOVING(1);
}

constexpr JPH::ObjectLayer objectLayer(Layer layer) { return static_cast<JPH::ObjectLayer>(layer); }

void startLibrary()
{
	static std::once_flag once;
	std::call_once(once, [] {
		JPH::RegisterDefaultAllocator();
		JPH::Factory::sInstance = new JPH::Factory();
		JPH::RegisterTypes();
	});
}

/// Buildings and vehicles: a piece starts inside of them and meets them only once it is out.
class SolidLayers final : public JPH::ObjectLayerFilter
{
public:
	bool ShouldCollide(JPH::ObjectLayer layer) const override { return layer == objectLayer(Layer::Building) || layer == objectLayer(Layer::Vehicle); }
};

class SameGroupFilter final : public JPH::GroupFilter
{
public:
	bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override { return a.GetGroupID() != b.GetGroupID(); }
};

struct Command
{
	enum Type : std::uint8_t { HULL, BOX, TERRAIN, ADD_FIXED, MOVE_FIXED, ADD_PIECE, REMOVE, WATER, WIND, PUSH, BLAST, JOIN, CLEAR, FORGET_SHAPE } type;
	Layer layer = Layer::Ground;
	Material material = Material::Stone;
	std::uint32_t id = 0, other = 0;
	ShapeId shape = 0;
	Pose pose;
	Vec a, b;
	float f = 0.0f;
	double time = 0.0;
	PieceDesc piece;
	std::vector<Vec> points;
	std::unique_ptr<Terrain> terrain;
	std::unique_ptr<JointDesc> joint;
};

struct FramePiece
{
	std::uint32_t id = 0;
	bool active = false;
	Pose pose;
	Vec velocity;
};

struct Frame
{
	double time = 0.0;
	std::uint32_t epoch = 0;
	std::vector<FramePiece> pieces;	// by slot
	std::vector<Contact> contacts;
};

constexpr std::uint32_t SLOT_BITS = 16;
constexpr std::uint32_t SLOT_MASK = (1u << SLOT_BITS) - 1;

inline int slotOf(BodyId id) { return static_cast<int>(id & SLOT_MASK) - 1; }

/// Numbers of bodies: a slot and how often that slot was used.
class Slots
{
public:
	void init(int first, int count) { m_first = first; m_uses.assign(count, 0); m_used.assign(count, 0); clear(); }
	void clear()
	{
		m_free.clear();
		for (int i = static_cast<int>(m_uses.size()); i-- > 0;) { m_free.push_back(i); m_used[i] = 0; }
		m_count = 0;
	}
	BodyId take()
	{
		if (m_free.empty())
			return 0;
		const int i = m_free.back();
		m_free.pop_back();
		m_uses[i] = (m_uses[i] + 1) & 0x7fff;
		m_used[i] = 1;
		++m_count;
		return id(i);
	}
	bool give(BodyId body)
	{
		if (!has(body))
			return false;
		const int i = slotOf(body) - m_first;
		m_used[i] = 0;
		m_free.push_back(i);
		--m_count;
		return true;
	}
	bool has(BodyId body) const
	{
		const int i = slotOf(body) - m_first;
		return body != 0 && i >= 0 && i < static_cast<int>(m_uses.size()) && m_used[i] && id(i) == body;
	}
	int count() const { return m_count; }

private:
	BodyId id(int i) const { return (static_cast<std::uint32_t>(m_uses[i]) << SLOT_BITS) | static_cast<std::uint32_t>(i + m_first + 1); }

	int m_first = 0, m_count = 0;
	std::vector<std::uint16_t> m_uses;
	std::vector<std::uint8_t> m_used;
	std::vector<int> m_free;
};

Quat between(const Quat& a, const Quat& b, float t)
{
	const float sign = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0f ? -1.0f : 1.0f;
	Quat q { a.x + (b.x * sign - a.x) * t, a.y + (b.y * sign - a.y) * t, a.z + (b.z * sign - a.z) * t, a.w + (b.w * sign - a.w) * t };
	const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	if (length < 1e-6f)
		return b;
	const float f = 1.0f / length;
	return { q.x * f, q.y * f, q.z * f, q.w * f };
}

/// The members of the world below already need the library.
struct Library { Library() { startLibrary(); } };

}

struct PhysicsWorld::Impl final : private Library, public JPH::ContactListener
{
	// ---- both threads, under the lock
	std::mutex lock;
	std::condition_variable wake, idle;
	std::vector<Command> commands;
	double target = 0.0;
	bool started = false, quit = false, busy = false;
	std::vector<std::unique_ptr<Frame>> ready, spare;
	Stats counted;
	double stepSum = 0.0;
	int stepCount = 0;

	// ---- the thread that draws
	Settings settings;
	Slots pieceSlots, fixedSlots;
	ShapeId lastShape = 0;
	std::uint32_t epoch = 1;
	double shownTime = 0.0;
	std::deque<std::unique_ptr<Frame>> frames;
	std::vector<Contact> shownContacts;
	std::vector<Command> waiting;	// handed over by advance()
	std::thread thread;

	// ---- the thread that computes
	struct Piece
	{
		JPH::BodyID body;
		std::uint32_t id = 0;
		Material material = Material::Stone;
		double freshUntil = 0.0;
		float water = -1e30f;
		float radius = 0.0f;
		bool wet = false;
	};
	struct Fixed
	{
		JPH::BodyID body;
		std::uint32_t id = 0;
		JPH::Vec3 position;
		JPH::Quat rotation;
		int moves = 0;
	};
	float scale = 1.0f, unscale = 1.0f; // meters per unit and back
	double now = 0.0;
	bool running = false;
	std::uint32_t workEpoch = 1;
	struct Joint
	{
		BodyId a = 0, b = 0;
		JPH::Ref<JPH::Constraint> constraint;
	};
	std::vector<Piece> pieces;
	std::vector<Fixed> fixed;
	std::vector<Joint> joints;
	std::vector<int> moving; // slots of vehicles that got a new place
	int highest = 0; // slots in use reach up to here
	std::vector<JPH::ShapeRefC> shapes;
	std::unique_ptr<Terrain> terrain;
	JPH::BodyID terrainBody;
	JPH::Vec3 wind = JPH::Vec3::sZero();
	std::vector<Contact> stepContacts;
	std::vector<int> contactOfSlot;
	std::uint32_t random = 0x9E3779B9u;

	JPH::BroadPhaseLayerInterfaceTable broadLayers { static_cast<JPH::uint>(Layer::Count), 2 };
	JPH::ObjectLayerPairFilterTable layerPairs { static_cast<JPH::uint>(Layer::Count) };
	std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> layerVsBroad;
	JPH::Ref<SameGroupFilter> sameGroup;
	std::unique_ptr<JPH::PhysicsSystem> system;
	std::unique_ptr<JPH::TempAllocatorImplWithMallocFallback> memory;
	std::unique_ptr<JPH::JobSystemSingleThreaded> jobs;

	explicit Impl(const Settings& s) : settings(s)
	{
		scale = s.metersPerUnit;
		unscale = 1.0f / scale;
		pieceSlots.init(0, s.maxPieces);
		fixedSlots.init(s.maxPieces, s.maxFixed);
		pieces.resize(s.maxPieces);
		fixed.resize(s.maxFixed);
		contactOfSlot.assign(s.maxPieces, -1);

		for (Layer layer : { Layer::Ground, Layer::Building })
			broadLayers.MapObjectToBroadPhaseLayer(objectLayer(layer), BroadLayers::STILL);
		for (Layer layer : { Layer::Vehicle, Layer::Fresh, Layer::Piece })
			broadLayers.MapObjectToBroadPhaseLayer(objectLayer(layer), BroadLayers::MOVING);
		layerPairs.EnableCollision(objectLayer(Layer::Ground), objectLayer(Layer::Fresh));
		for (Layer layer : { Layer::Ground, Layer::Building, Layer::Vehicle, Layer::Piece })
			layerPairs.EnableCollision(objectLayer(layer), objectLayer(Layer::Piece));
	}

	JPH::Vec3 in(const Vec& v) const { return JPH::Vec3(v.x * scale, v.y * scale, v.z * scale); }
	Vec out(JPH::Vec3Arg v) const { return { v.GetX() * unscale, v.GetY() * unscale, v.GetZ() * unscale }; }
	static JPH::Quat in(const Quat& q)
	{
		const JPH::Quat r(q.x, q.y, q.z, q.w);
		return r.LengthSq() > 1e-6f ? r.Normalized() : JPH::Quat::sIdentity();
	}
	static Quat out(JPH::QuatArg q) { return { q.GetX(), q.GetY(), q.GetZ(), q.GetW() }; }

	float nextRandom() // -1 to 1
	{
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		return static_cast<float>(random & 0xffffff) / static_cast<float>(0x7fffff) - 1.0f;
	}

	void makeSystem()
	{
		system = std::make_unique<JPH::PhysicsSystem>();
		system->Init(static_cast<JPH::uint>(settings.maxPieces + settings.maxFixed + 8), 1, 16384, 8192, broadLayers, *layerVsBroad, layerPairs);
		system->SetGravity(JPH::Vec3(0.0f, 0.0f, -settings.gravity * scale));
		system->SetContactListener(this);
		JPH::PhysicsSettings p = system->GetPhysicsSettings();
		p.mNumVelocitySteps = 6;
		p.mTimeBeforeSleep = 0.35f;
		p.mPointVelocitySleepThreshold = 0.12f;
		p.mMinVelocityForRestitution = 1.0f;
		p.mPenetrationSlop = 0.005f; // doors and plates are thin and must not sink in
		system->SetPhysicsSettings(p);
	}

	JPH::BodyInterface& bodies() { return system->GetBodyInterfaceNoLock(); }

	// ---------------------------------------------------------------------------------------------- shapes

	JPH::ShapeRefC boxAround(const std::vector<JPH::Vec3>& points)
	{
		JPH::AABox box;
		for (JPH::Vec3Arg p : points)
			box.Encapsulate(p);
		if (points.empty())
			box = JPH::AABox(JPH::Vec3::sReplicate(-0.1f), JPH::Vec3::sReplicate(0.1f));
		return boxOf(box);
	}

	static JPH::ShapeRefC boxOf(const JPH::AABox& box)
	{
		const JPH::Vec3 half = JPH::Vec3::sMax(box.GetExtent(), JPH::Vec3::sReplicate(0.03f));
		const JPH::ShapeRefC shape = new JPH::BoxShape(half, std::min(0.02f, half.ReduceMin() * 0.5f));
		if (box.GetCenter().LengthSq() < 1e-8f)
			return shape;
		return new JPH::RotatedTranslatedShape(box.GetCenter(), JPH::Quat::sIdentity(), shape);
	}

	/// The outermost points in many directions are enough, new models have ten thousands of points.
	JPH::ShapeRefC hullOf(const std::vector<Vec>& source)
	{
		std::vector<JPH::Vec3> all;
		all.reserve(source.size());
		for (const Vec& v : source)
			if (std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z))
				all.push_back(in(v));
		if (all.empty())
			return boxAround(all);

		JPH::Array<JPH::Vec3> points;
		if (all.size() <= 48)
		{
			points.assign(all.begin(), all.end());
		}
		else
		{
			constexpr int DIRECTIONS = 48;
			for (int i = 0; i < DIRECTIONS; ++i)
			{
				const float z = 1.0f - (2.0f * i + 1.0f) / DIRECTIONS, r = std::sqrt(1.0f - z * z), a = 2.39996323f * i;
				const JPH::Vec3 direction(r * std::cos(a), r * std::sin(a), z);
				const JPH::Vec3* best = &all[0];
				float most = -JPH::cLargeFloat;
				for (const JPH::Vec3& p : all)
				{
					const float d = p.Dot(direction);
					if (d > most) { most = d; best = &p; }
				}
				if (std::find(points.begin(), points.end(), *best) == points.end())
					points.push_back(*best);
			}
		}
		if (JPH::ShapeRefC shape = tryHull(points))
			return shape;

		// All points in one plane or nearly so: a plate with a little thickness.
		const JPH::Vec3 p0 = points[0];
		JPH::Vec3 p1 = p0;
		for (JPH::Vec3Arg p : points)
			if ((p - p0).LengthSq() > (p1 - p0).LengthSq())
				p1 = p;
		JPH::Vec3 normal = JPH::Vec3::sZero();
		for (JPH::Vec3Arg p : points)
		{
			const JPH::Vec3 n = (p1 - p0).Cross(p - p0);
			if (n.LengthSq() > normal.LengthSq())
				normal = n;
		}
		if (normal.LengthSq() > 1e-12f)
		{
			normal = normal.Normalized() * 0.03f;
			JPH::Array<JPH::Vec3> thick;
			for (JPH::Vec3Arg p : points)
			{
				thick.push_back(p + normal);
				thick.push_back(p - normal);
			}
			if (JPH::ShapeRefC shape = tryHull(thick))
				return shape;
		}
		return boxAround(all);
	}

	static JPH::ShapeRefC tryHull(const JPH::Array<JPH::Vec3>& points)
	{
		if (points.size() < 4)
			return nullptr;
		JPH::ConvexHullShapeSettings wanted(points, 0.02f);
		wanted.SetEmbedded();
		const JPH::ShapeSettings::ShapeResult result = wanted.Create();
		if (result.HasError())
			return nullptr;
		const JPH::ShapeRefC shape = result.Get();
		return shape->GetVolume() > 1e-6f ? shape : nullptr;
	}

	const JPH::Shape* shapeOf(ShapeId id) const { return id < shapes.size() ? shapes[id].GetPtr() : nullptr; }

	void setShape(ShapeId id, JPH::ShapeRefC shape)
	{
		if (id >= shapes.size())
			shapes.resize(id + 1);
		shapes[id] = std::move(shape);
	}

	void makeTerrain(std::unique_ptr<Terrain> heights)
	{
		terrain = std::move(heights);
		if (!terrainBody.IsInvalid())
		{
			bodies().RemoveBody(terrainBody);
			bodies().DestroyBody(terrainBody);
			terrainBody = JPH::BodyID();
		}
		const Terrain& t = *terrain;
		if (t.width < 2 || t.height < 2 || t.samples.size() != static_cast<std::size_t>(t.width) * t.height)
		{
			terrain.reset();
			return;
		}
		// The shape of the library has y as height and is a square. Its columns are our y and its rows our x, then no axis is
		// mirrored and every cell has the same diagonal as in the game, from the lower left to the upper right corner.
		constexpr int BLOCK = 4;
		const int n = std::max((std::max(t.width, t.height) + BLOCK - 1) / BLOCK * BLOCK, 2 * BLOCK);
		std::vector<float> samples(static_cast<std::size_t>(n) * n, JPH::HeightFieldShapeConstants::cNoCollisionValue);
		for (int y = 0; y < t.height; ++y)
			for (int x = 0; x < t.width; ++x)
				samples[static_cast<std::size_t>(x) * n + y] = t.samples[static_cast<std::size_t>(y) * t.width + x] * scale;
		JPH::HeightFieldShapeSettings wanted(samples.data(), JPH::Vec3(t.originY * scale, 0.0f, t.originX * scale),
			JPH::Vec3(t.cell * scale, 1.0f, t.cell * scale), static_cast<JPH::uint32>(n));
		wanted.SetEmbedded();
		wanted.mBlockSize = BLOCK;
		wanted.mBitsPerSample = 12;
		const JPH::ShapeSettings::ShapeResult result = wanted.Create();
		if (result.HasError())
			return;
		JPH::BodyCreationSettings body(result.Get(), JPH::RVec3::sZero(), JPH::Quat(0.5f, 0.5f, 0.5f, 0.5f), // x to y, y to z, z to x
			JPH::EMotionType::Static, objectLayer(Layer::Ground));
		body.mFriction = 0.9f;
		terrainBody = bodies().CreateAndAddBody(body, JPH::EActivation::DontActivate);
	}

	/// Height of the terrain in meters, or far below outside of the map.
	float groundAt(float x, float y) const
	{
		if (!terrain)
			return -JPH::cLargeFloat;
		const Terrain& t = *terrain;
		const float fx = (x * unscale - t.originX) / t.cell, fy = (y * unscale - t.originY) / t.cell;
		if (!(fx >= 0.0f && fy >= 0.0f && fx < t.width - 1 && fy < t.height - 1))
			return -JPH::cLargeFloat;
		const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
		const float u = fx - ix, v = fy - iy;
		const float* s = &t.samples[static_cast<std::size_t>(iy) * t.width + ix];
		const float a = s[0], b = s[1], c = s[t.width + 1], d = s[t.width];
		return (v > u ? d + (1 - v) * (a - d) + u * (c - d) : b + v * (c - b) + (1 - u) * (a - b)) * scale; // the same two triangles as in the game
	}

	// ---------------------------------------------------------------------------------------------- orders

	Piece* piece(BodyId id)
	{
		const int slot = slotOf(id);
		return slot >= 0 && slot < static_cast<int>(pieces.size()) && pieces[slot].id == id ? &pieces[slot] : nullptr;
	}

	void drop(JPH::BodyID body)
	{
		if (body.IsInvalid())
			return;
		bodies().RemoveBody(body);
		bodies().DestroyBody(body);
	}

	void obey(Command& c)
	{
		switch (c.type)
		{
			case Command::HULL: setShape(c.shape, hullOf(c.points)); break;
			case Command::FORGET_SHAPE: setShape(c.shape, nullptr); break;
			case Command::BOX: setShape(c.shape, boxOf(JPH::AABox(in(c.a), in(c.b)))); break;
			case Command::TERRAIN: makeTerrain(std::move(c.terrain)); break;
			case Command::ADD_FIXED: addFixed(c); break;
			case Command::MOVE_FIXED:
			{
				const int slot = slotOf(c.id) - settings.maxPieces;
				Fixed& f = fixed[slot];
				if (f.id != c.id)
					break;
				f.position = in(c.pose.position);
				f.rotation = in(c.pose.rotation);
				if (f.moves == 0)
					moving.push_back(slot);
				f.moves = 2;
				break;
			}
			case Command::ADD_PIECE: addPiece(c.id, c.piece); break;
			case Command::REMOVE:
				if (Piece* p = piece(c.id))
				{
					dropJoints(c.id);
					drop(p->body);
					*p = Piece();
					while (highest > 0 && pieces[highest - 1].id == 0)
						--highest;
				}
				else if (const int slot = slotOf(c.id) - settings.maxPieces; slot >= 0 && slot < static_cast<int>(fixed.size()) && fixed[slot].id == c.id)
				{
					wakeAround(fixed[slot].body);
					drop(fixed[slot].body);
					if (fixed[slot].moves)
						moving.erase(std::remove(moving.begin(), moving.end(), slot), moving.end());
					fixed[slot] = Fixed();
				}
				break;
			case Command::WATER:
				if (Piece* p = piece(c.id))
					p->water = c.f * scale;
				break;
			case Command::WIND: wind = in(c.a); break;
			case Command::PUSH:
				if (Piece* p = piece(c.id))
					bodies().AddLinearAndAngularVelocity(p->body, in(c.a), JPH::Vec3(c.b.x, c.b.y, c.b.z));
				break;
			case Command::BLAST: blast(in(c.a), c.f * scale, c.b.x * scale); break;
			case Command::JOIN: join(c); break;
			case Command::CLEAR:
				joints.clear();
				pieces.assign(pieces.size(), Piece());
				fixed.assign(fixed.size(), Fixed());
				moving.clear();
				shapes.clear();
				terrain.reset();
				terrainBody = JPH::BodyID();
				highest = 0;
				makeSystem();
				workEpoch = c.id;
				now = c.time;
				running = false;
				break;
		}
	}

	void addFixed(const Command& c)
	{
		const JPH::Shape* shape = shapeOf(c.shape);
		if (!shape)
			return;
		const bool vehicle = c.layer == Layer::Vehicle;
		JPH::BodyCreationSettings body(shape, in(c.pose.position), in(c.pose.rotation), vehicle ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static, objectLayer(c.layer));
		body.mFriction = STUFF[static_cast<int>(c.material)].friction;
		body.mUserData = c.id;
		Fixed& f = fixed[slotOf(c.id) - settings.maxPieces];
		f.body = bodies().CreateAndAddBody(body, vehicle ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
		f.id = f.body.IsInvalid() ? 0 : c.id;
		f.position = JPH::Vec3(body.mPosition);
		f.rotation = body.mRotation;
	}

	void addPiece(BodyId id, const PieceDesc& d)
	{
		const JPH::Shape* shape = shapeOf(d.shape);
		if (!shape)
			return;
		const Stuff& stuff = STUFF[static_cast<int>(d.material)];
		// Pose and velocity belong to a moment that has already been computed or is still to come: go there as a body in free flight does.
		const float late = static_cast<float>(std::clamp(now - d.time, -MOST_EXTRAPOLATION, MOST_EXTRAPOLATION));
		const JPH::Vec3 gravity = system->GetGravity() * d.gravity;
		const JPH::Vec3 velocity = in(d.velocity), spin(d.spin.x, d.spin.y, d.spin.z);
		JPH::Quat rotation = in(d.pose.rotation);
		const JPH::Vec3 centre = in(d.pose.position) + rotation * shape->GetCenterOfMass() + velocity * late + gravity * (0.5f * late * late);
		if (const float angle = spin.Length() * late; angle > 1e-4f)
			rotation = (JPH::Quat::sRotation(spin.Normalized(), angle) * rotation).Normalized();

		JPH::BodyCreationSettings body(shape, centre - rotation * shape->GetCenterOfMass(), rotation, JPH::EMotionType::Dynamic, objectLayer(d.freshTime > 0.0f ? Layer::Fresh : Layer::Piece));
		body.mLinearVelocity = velocity + gravity * late;
		body.mAngularVelocity = spin;
		body.mFriction = stuff.friction;
		body.mRestitution = stuff.bounce;
		body.mAngularDamping = stuff.turning;
		body.mLinearDamping = d.material == Material::Cloth ? 0.0f : 0.03f; // cloth is carried by the wind instead, see prepareStep
		body.mGravityFactor = d.gravity;
		body.mMotionQuality = JPH::EMotionQuality::LinearCast;
		body.mUserData = id;
		if (d.group)
			body.mCollisionGroup = JPH::CollisionGroup(sameGroup, d.group, 0);
		body.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
		body.mMassPropertiesOverride.mMass = std::clamp(shape->GetVolume() * stuff.density, 0.5f, 20000.0f);
		body.mInertiaMultiplier = 1.3f; // thin plates and rods stay calm

		Piece& p = pieces[slotOf(id)];
		p.body = bodies().CreateAndAddBody(body, JPH::EActivation::Activate);
		if (p.body.IsInvalid())
			return;
		p.id = id;
		p.material = d.material;
		p.freshUntil = d.freshTime > 0.0f ? d.time + d.freshTime : 0.0;
		p.water = -1e30f;
		p.wet = false;
		p.radius = shape->GetInnerRadius();
		highest = std::max(highest, slotOf(id) + 1);
	}

	void join(const Command& c)
	{
		const Piece *a = piece(c.id), *b = piece(c.other);
		if (!a || !b)
			return;
		const JointDesc& d = *c.joint;
		const JPH::BodyLockInterfaceNoLock& access = system->GetBodyLockInterfaceNoLock();
		JPH::Body *bodyA = access.TryGetBody(a->body), *bodyB = access.TryGetBody(b->body);
		const auto direction = [](const Vec& v, JPH::Vec3Arg other) { return JPH::Vec3(v.x, v.y, v.z).NormalizedOr(other); };
		JPH::SwingTwistConstraintSettings s;
		s.SetEmbedded();
		s.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
		s.mPosition1 = in(d.anchorA) - bodyA->GetShape()->GetCenterOfMass();
		s.mPosition2 = in(d.anchorB) - bodyB->GetShape()->GetCenterOfMass();
		s.mTwistAxis1 = direction(d.alongA, JPH::Vec3::sAxisZ());
		s.mTwistAxis2 = direction(d.alongB, JPH::Vec3::sAxisZ());
		const JPH::Vec3 sideA = direction(d.sideA, JPH::Vec3::sAxisX()), sideB = direction(d.sideB, JPH::Vec3::sAxisX());
		s.mPlaneAxis1 = (sideA - s.mTwistAxis1 * sideA.Dot(s.mTwistAxis1)).NormalizedOr(s.mTwistAxis1.GetNormalizedPerpendicular());
		s.mPlaneAxis2 = (sideB - s.mTwistAxis2 * sideB.Dot(s.mTwistAxis2)).NormalizedOr(s.mTwistAxis2.GetNormalizedPerpendicular());
		s.mNormalHalfConeAngle = s.mPlaneHalfConeAngle = std::clamp(d.swing, 0.02f, 3.0f);
		s.mTwistMinAngle = -std::clamp(d.twist, 0.0f, 3.0f);
		s.mTwistMaxAngle = -s.mTwistMinAngle;
		s.mMaxFrictionTorque = d.stiff / std::max(bodyB->GetMotionProperties()->GetInverseMass(), 1e-6f);
		Joint joint;
		joint.a = c.id;
		joint.b = c.other;
		joint.constraint = s.Create(*bodyA, *bodyB);
		system->AddConstraint(joint.constraint);
		joints.push_back(std::move(joint));
	}

	void dropJoints(BodyId id)
	{
		for (std::size_t i = 0; i < joints.size();)
		{
			if (joints[i].a != id && joints[i].b != id)
			{
				++i;
				continue;
			}
			system->RemoveConstraint(joints[i].constraint);
			joints[i] = std::move(joints.back());
			joints.pop_back();
		}
	}

	void wakeAround(JPH::BodyID body)
	{
		if (!body.IsInvalid())
		{
			JPH::AABox box = bodies().GetTransformedShape(body).GetWorldSpaceBounds();
			box.ExpandBy(JPH::Vec3::sReplicate(0.2f));
			bodies().ActivateBodiesInAABox(box, JPH::SpecifiedBroadPhaseLayerFilter(BroadLayers::MOVING), {});
		}
	}

	void blast(JPH::Vec3Arg centre, float radius, float speed)
	{
		if (!(radius > 0.0f))
			return;
		for (int slot = 0; slot < highest; ++slot)
		{
			const Piece& p = pieces[slot];
			if (!p.id)
				continue;
			const JPH::Vec3 way = JPH::Vec3(bodies().GetCenterOfMassPosition(p.body)) - centre;
			const float distance = way.Length();
			if (distance >= radius)
				continue;
			const JPH::Vec3 direction = (way + JPH::Vec3(0.0f, 0.0f, 0.3f * radius)).NormalizedOr(JPH::Vec3::sAxisZ());
			const float mass = std::max(1.0f / std::max(system->GetBodyLockInterfaceNoLock().TryGetBody(p.body)->GetMotionProperties()->GetInverseMass(), 1e-6f), 1.0f);
			const float gain = speed * (1.0f - distance / radius) / std::cbrt(1.0f + mass / 30.0f);
			bodies().AddLinearAndAngularVelocity(p.body, direction * gain, JPH::Vec3(nextRandom(), nextRandom(), nextRandom()) * std::min(gain, 12.0f));
		}
	}

	// ---------------------------------------------------------------------------------------------- one step

	void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override
	{
		note(a, b, manifold.GetWorldSpaceContactPointOn1(0), -manifold.mWorldSpaceNormal);
		note(b, a, manifold.GetWorldSpaceContactPointOn2(0), manifold.mWorldSpaceNormal);
	}

	void note(const JPH::Body& body, const JPH::Body& other, JPH::RVec3Arg point, JPH::Vec3Arg normal)
	{
		if (!body.IsDynamic())
			return;
		const JPH::Vec3 speed = body.GetPointVelocity(point) - (other.IsStatic() ? JPH::Vec3::sZero() : other.GetPointVelocity(point));
		const float against = -speed.Dot(normal);
		if (against * unscale < 4.0f)
			return;
		const BodyId id = static_cast<BodyId>(body.GetUserData());
		Contact c;
		c.body = id;
		c.position = out(JPH::Vec3(point));
		c.normal = { normal.GetX(), normal.GetY(), normal.GetZ() };
		c.speed = against * unscale;
		c.slide = (speed + normal * against).Length() * unscale;
		c.other = static_cast<Layer>(other.GetObjectLayer());
		remember(id, c);
	}

	/// Only the strongest impact of a piece in each step.
	void remember(BodyId id, Contact& c)
	{
		const int slot = slotOf(id);
		if (slot < 0 || slot >= static_cast<int>(pieces.size()))
			return;
		c.material = pieces[slot].material;
		int& index = contactOfSlot[slot];
		if (index < 0)
		{
			index = static_cast<int>(stepContacts.size());
			stepContacts.push_back(c);
		}
		else if (c.speed > stepContacts[index].speed)
			stepContacts[index] = c;
	}

	void prepareStep(float dt)
	{
		for (std::size_t i = 0; i < moving.size();)
		{
			Fixed& f = fixed[moving[i]];
			if ((JPH::Vec3(bodies().GetPosition(f.body)) - f.position).LengthSq() > 9.0f)
				bodies().SetPositionAndRotation(f.body, f.position, f.rotation, JPH::EActivation::Activate); // a jump, not a movement
			bodies().MoveKinematic(f.body, f.position, f.rotation, dt);
			if (--f.moves > 0)
				++i;
			else
			{
				f.moves = 0;
				moving[i] = moving.back();
				moving.pop_back();
			}
		}

		const JPH::BodyLockInterfaceNoLock& access = system->GetBodyLockInterfaceNoLock();
		for (int slot = 0; slot < highest; ++slot)
		{
			Piece& p = pieces[slot];
			if (!p.id)
				continue;
			JPH::Body* body = access.TryGetBody(p.body);
			if (!body->IsActive())
				continue;
			const JPH::Vec3 centre(body->GetCenterOfMassPosition());

			if (p.freshUntil > 0.0 && now >= p.freshUntil)
			{
				JPH::AnyHitCollisionCollector<JPH::CollidePointCollector> inside;
				system->GetNarrowPhaseQueryNoLock().CollidePoint(centre, inside, {}, SolidLayers());
				if (inside.HadHit())
					p.freshUntil = now + 0.25; // still in the house or vehicle it came from
				else
				{
					bodies().SetObjectLayer(p.body, objectLayer(Layer::Piece));
					p.freshUntil = 0.0;
				}
			}

			if (p.material == Material::Cloth)
				body->SetLinearVelocityClamped(body->GetLinearVelocity() + (wind - body->GetLinearVelocity()) * std::min(1.2f * dt, 1.0f));

			if (centre.GetZ() < p.water)
			{
				const Stuff& stuff = STUFF[static_cast<int>(p.material)];
				if (!p.wet)
				{
					p.wet = true;
					Contact c;
					c.body = p.id;
					c.position = out(JPH::Vec3(centre.GetX(), centre.GetY(), p.water));
					c.normal = { 0.0f, 0.0f, 1.0f };
					c.speed = -body->GetLinearVelocity().GetZ() * unscale;
					c.water = true;
					remember(p.id, c);
				}
				body->ApplyBuoyancyImpulse(JPH::Vec3(centre.GetX(), centre.GetY(), p.water), JPH::Vec3::sAxisZ(), stuff.buoyancy, 0.6f, 0.4f, JPH::Vec3::sZero(), system->GetGravity(), dt);
				body->SetLinearVelocityClamped(body->GetLinearVelocity() * (1.0f - std::min(1.5f * dt, 0.5f)));
			}

			// Nothing may fall through the ground, however fast and thin it is.
			const float ground = groundAt(centre.GetX(), centre.GetY());
			if (centre.GetZ() < ground - 0.3f)
			{
				bodies().SetPosition(p.body, body->GetPosition() + JPH::Vec3(0.0f, 0.0f, ground - centre.GetZ() + p.radius), JPH::EActivation::Activate);
				JPH::Vec3 v = body->GetLinearVelocity() * 0.5f;
				v.SetZ(std::max(v.GetZ(), 0.0f));
				body->SetLinearVelocityClamped(v);
			}
		}
	}

	void step()
	{
		const float dt = settings.step;
		stepContacts.clear();
		prepareStep(dt);
		system->Update(dt, 1, memory.get(), jobs.get());
		now += dt;
		for (const Contact& c : stepContacts)
			contactOfSlot[slotOf(c.body)] = -1;
	}

	void publish(std::unique_ptr<Frame>& frame)
	{
		frame->time = now;
		frame->epoch = workEpoch;
		frame->pieces.resize(highest);
		frame->contacts = stepContacts;
		const JPH::BodyLockInterfaceNoLock& access = system->GetBodyLockInterfaceNoLock();
		for (int slot = 0; slot < highest; ++slot)
		{
			const Piece& p = pieces[slot];
			FramePiece& f = frame->pieces[slot];
			f.id = p.id;
			if (!p.id)
				continue;
			const JPH::Body* body = access.TryGetBody(p.body);
			f.active = body->IsActive();
			f.pose.position = out(JPH::Vec3(body->GetPosition()));
			f.pose.rotation = out(body->GetRotation());
			f.velocity = out(body->GetLinearVelocity());
		}
	}

	// ---------------------------------------------------------------------------------------------- the thread

	void run()
	{
		JPH::FPFlushDenormals flush; // of this thread only
		layerVsBroad = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(broadLayers, 2, layerPairs, static_cast<JPH::uint>(Layer::Count));
		sameGroup = new SameGroupFilter;
		memory = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(8 * 1024 * 1024);
		jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
		makeSystem();

		std::vector<Command> orders;
		std::unique_lock<std::mutex> hold(lock);
		for (;;)
		{
			const bool due = started && (!running || now < target || target < now - 1.0); // the last one: the time was set back
			if (commands.empty() && !due && !quit)
			{
				busy = false;
				idle.notify_all();
				wake.wait(hold);
				continue;
			}
			if (quit)
				break;
			busy = true;
			orders.swap(commands);
			const double until = target;
			const bool go = started;
			std::unique_ptr<Frame> frame;
			if (!spare.empty())
			{
				frame = std::move(spare.back());
				spare.pop_back();
			}
			hold.unlock();

			// First the time that is left out, so that new pieces come into the right moment: all of it but one step if nothing moves.
			std::uint64_t skipped = 0;
			const auto leaveOut = [&](int most)
			{
				const double missing = (until - now) / settings.step;
				if (missing > most + 0.5)
				{
					const std::uint64_t steps = static_cast<std::uint64_t>(std::ceil(missing - 0.5)) - most;
					skipped += steps;
					now += steps * static_cast<double>(settings.step);
				}
			};
			if (go && running)
				leaveOut(system->GetNumActiveBodies(JPH::EBodyType::RigidBody) == 0 ? 1 : MOST_STEPS);
			for (Command& c : orders)
				obey(c);
			orders.clear();
			if (!frame)
				frame = std::make_unique<Frame>();

			double ms = 0.0;
			bool stepped = false;
			if (go)
			{
				if (!running || until < now - 1.0)
				{
					now = until - settings.step;
					running = true;
				}
				leaveOut(MOST_STEPS);
				if (now < until)
				{
					const auto begin = std::chrono::steady_clock::now();
					step();
					publish(frame);
					ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
					stepped = true;
				}
			}

			hold.lock();
			counted.active = static_cast<int>(system->GetNumActiveBodies(JPH::EBodyType::RigidBody));
			counted.skipped += skipped;
			if (stepped)
			{
				ready.push_back(std::move(frame));
				++counted.steps;
				stepSum += ms;
				++stepCount;
				counted.worstStepMs = std::max(counted.worstStepMs, static_cast<float>(ms));
			}
			else
				spare.push_back(std::move(frame));
		}
		hold.unlock();
		joints.clear();
		system.reset();
		shapes.clear();
		sameGroup = nullptr;
	}
};

PhysicsWorld::PhysicsWorld(const Settings& settings) : m_impl(std::make_unique<Impl>(settings))
{
	m_impl->thread = std::thread([this] { m_impl->run(); });
}

PhysicsWorld::~PhysicsWorld()
{
	{
		std::lock_guard<std::mutex> hold(m_impl->lock);
		m_impl->quit = true;
	}
	m_impl->wake.notify_all();
	m_impl->thread.join();
}

void PhysicsWorld::clear(double time)
{
	Impl& m = *m_impl;
	m.waiting.clear();
	m.pieceSlots.clear();
	m.fixedSlots.clear();
	m.frames.clear();
	m.shownContacts.clear();
	m.lastShape = 0;
	m.shownTime = time;
	Command c { Command::CLEAR };
	c.id = ++m.epoch;
	c.time = time;
	std::lock_guard<std::mutex> hold(m.lock);
	m.commands.clear();
	m.commands.push_back(std::move(c));
	m.started = false;
	m.wake.notify_all();
}

ShapeId PhysicsWorld::makeHull(const float* points, int count, std::size_t stride)
{
	Command c { Command::HULL };
	c.shape = ++m_impl->lastShape;
	c.points.resize(count);
	const char* from = reinterpret_cast<const char*>(points);
	for (int i = 0; i < count; ++i, from += stride)
		std::memcpy(&c.points[i], from, sizeof(Vec));
	m_impl->waiting.push_back(std::move(c));
	return m_impl->lastShape;
}

void PhysicsWorld::forgetShape(ShapeId shape)
{
	Command c { Command::FORGET_SHAPE };
	c.shape = shape;
	m_impl->waiting.push_back(std::move(c));
}

ShapeId PhysicsWorld::makeBox(const Vec& low, const Vec& high)
{
	Command c { Command::BOX };
	c.shape = ++m_impl->lastShape;
	c.a = low;
	c.b = high;
	m_impl->waiting.push_back(std::move(c));
	return m_impl->lastShape;
}

void PhysicsWorld::setTerrain(Terrain terrain)
{
	Command c { Command::TERRAIN };
	c.terrain = std::make_unique<Terrain>(std::move(terrain));
	m_impl->waiting.push_back(std::move(c));
}

BodyId PhysicsWorld::addFixed(ShapeId shape, const Pose& pose, Layer layer, Material material)
{
	Command c { Command::ADD_FIXED };
	c.id = m_impl->fixedSlots.take();
	if (!c.id)
		return 0;
	c.shape = shape;
	c.pose = pose;
	c.layer = layer;
	c.material = material;
	const BodyId id = c.id;
	m_impl->waiting.push_back(std::move(c));
	return id;
}

void PhysicsWorld::moveFixed(BodyId body, const Pose& pose)
{
	if (!m_impl->fixedSlots.has(body))
		return;
	Command c { Command::MOVE_FIXED };
	c.id = body;
	c.pose = pose;
	m_impl->waiting.push_back(std::move(c));
}

BodyId PhysicsWorld::addPiece(const PieceDesc& desc)
{
	Command c { Command::ADD_PIECE };
	c.id = m_impl->pieceSlots.take();
	if (!c.id)
		return 0;
	c.piece = desc;
	const BodyId id = c.id;
	m_impl->waiting.push_back(std::move(c));
	return id;
}

void PhysicsWorld::join(BodyId a, BodyId b, const JointDesc& desc)
{
	if (a == b || !m_impl->pieceSlots.has(a) || !m_impl->pieceSlots.has(b))
		return;
	Command c { Command::JOIN };
	c.id = a;
	c.other = b;
	c.joint = std::make_unique<JointDesc>(desc);
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::remove(BodyId body)
{
	if (!m_impl->pieceSlots.give(body) && !m_impl->fixedSlots.give(body))
		return;
	Command c { Command::REMOVE };
	c.id = body;
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::setWater(BodyId body, float height)
{
	if (!m_impl->pieceSlots.has(body))
		return;
	Command c { Command::WATER };
	c.id = body;
	c.f = height;
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::setWind(const Vec& velocity)
{
	Command c { Command::WIND };
	c.a = velocity;
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::push(BodyId body, const Vec& velocity, const Vec& spin)
{
	if (!m_impl->pieceSlots.has(body))
		return;
	Command c { Command::PUSH };
	c.id = body;
	c.a = velocity;
	c.b = spin;
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::blast(const Vec& centre, float radius, float speed)
{
	Command c { Command::BLAST };
	c.a = centre;
	c.f = radius;
	c.b.x = speed;
	m_impl->waiting.push_back(std::move(c));
}

void PhysicsWorld::advance(double time, double ahead)
{
	Impl& m = *m_impl;
	m.shownTime = time;
	std::vector<std::unique_ptr<Frame>> done;
	{
		std::lock_guard<std::mutex> hold(m.lock);
		if (m.commands.empty())
			m.commands.swap(m.waiting);
		else
			for (Command& c : m.waiting)
				m.commands.push_back(std::move(c));
		m.target = time + ahead + 1e-6;
		m.started = true;
		done.swap(m.ready);
	}
	m.waiting.clear();
	m.wake.notify_one();

	std::vector<std::unique_ptr<Frame>> old;
	for (std::unique_ptr<Frame>& frame : done)
	{
		if (frame->epoch == m.epoch)
		{
			if (!m.frames.empty() && frame->time <= m.frames.back()->time) // the time was set back
				while (!m.frames.empty()) { old.push_back(std::move(m.frames.front())); m.frames.pop_front(); }
			m.frames.push_back(std::move(frame));
		}
		else
			old.push_back(std::move(frame));
	}
	m.shownContacts.clear();
	for (std::unique_ptr<Frame>& frame : m.frames)
	{
		if (frame->time > time)
			break;
		m.shownContacts.insert(m.shownContacts.end(), frame->contacts.begin(), frame->contacts.end());
		frame->contacts.clear();
	}
	while (m.frames.size() > 1 && m.frames[1]->time <= time)
	{
		old.push_back(std::move(m.frames.front()));
		m.frames.pop_front();
	}
	if (!old.empty())
	{
		std::lock_guard<std::mutex> hold(m.lock);
		for (std::unique_ptr<Frame>& frame : old)
			if (m.spare.size() < 32)
				m.spare.push_back(std::move(frame));
	}
}

bool PhysicsWorld::pose(BodyId body, Pose& result) const
{
	const Impl& m = *m_impl;
	const std::size_t slot = static_cast<std::size_t>(slotOf(body));
	if (!body || m.frames.empty())
		return false;
	const auto find = [&](const Frame& frame) -> const FramePiece* { return slot < frame.pieces.size() && frame.pieces[slot].id == body ? &frame.pieces[slot] : nullptr; };
	const Frame& first = *m.frames[0];
	if (first.time > m.shownTime + 1e-6) // computed ahead, nothing for this moment yet
		return false;
	const FramePiece* a = find(first);
	if (!a)
		return false;
	result = a->pose;
	if (m.frames.size() < 2)
		return true;
	const Frame& second = *m.frames[1];
	const FramePiece* b = find(second);
	if (!b)
		return true;
	const float t = static_cast<float>(std::clamp((m.shownTime - first.time) / (second.time - first.time), 0.0, 1.0));
	const Vec& p = a->pose.position;
	const Vec& q = b->pose.position;
	result.position = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t };
	result.rotation = between(a->pose.rotation, b->pose.rotation, t);
	return true;
}

bool PhysicsWorld::shown(BodyId body, Shown& result) const
{
	const Impl& m = *m_impl;
	const std::size_t slot = static_cast<std::size_t>(slotOf(body));
	if (!body || m.frames.empty())
		return false;
	const Frame& first = *m.frames[0];
	if (slot >= first.pieces.size() || first.pieces[slot].id != body)
		return false;
	const FramePiece& a = first.pieces[slot];
	result.velocity = a.velocity;
	result.sleeps = !a.active;
	if (first.time > m.shownTime + 1e-6) // computed ahead, nothing for this moment yet
		return false;
	result.pose = a.pose;
	if (m.frames.size() < 2)
		return true;
	const Frame& second = *m.frames[1];
	if (slot >= second.pieces.size() || second.pieces[slot].id != body)
		return true;
	const FramePiece& b = second.pieces[slot];
	if (result.sleeps && !b.active)
		return true;
	const float t = static_cast<float>(std::clamp((m.shownTime - first.time) / (second.time - first.time), 0.0, 1.0));
	const Vec& p = a.pose.position;
	const Vec& q = b.pose.position;
	result.pose.position = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t };
	result.pose.rotation = between(a.pose.rotation, b.pose.rotation, t);
	return true;
}

bool PhysicsWorld::sleeps(BodyId body) const
{
	const std::size_t slot = static_cast<std::size_t>(slotOf(body));
	if (!body || m_impl->frames.empty())
		return false;
	const Frame& frame = *m_impl->frames[0];
	return slot < frame.pieces.size() && frame.pieces[slot].id == body && !frame.pieces[slot].active;
}

Vec PhysicsWorld::velocity(BodyId body) const
{
	const std::size_t slot = static_cast<std::size_t>(slotOf(body));
	if (!body || m_impl->frames.empty())
		return {};
	const Frame& frame = *m_impl->frames[0];
	return slot < frame.pieces.size() && frame.pieces[slot].id == body ? frame.pieces[slot].velocity : Vec();
}

const std::vector<Contact>& PhysicsWorld::contacts() const
{
	return m_impl->shownContacts;
}

Stats PhysicsWorld::stats()
{
	Impl& m = *m_impl;
	std::lock_guard<std::mutex> hold(m.lock);
	Stats s = m.counted;
	s.stepMs = m.stepCount ? static_cast<float>(m.stepSum / m.stepCount) : 0.0f;
	m.counted.worstStepMs = 0.0f;
	m.stepSum = 0.0;
	m.stepCount = 0;
	s.pieces = m.pieceSlots.count();
	s.fixed = m.fixedSlots.count();
	return s;
}

void PhysicsWorld::finish()
{
	Impl& m = *m_impl;
	std::unique_lock<std::mutex> hold(m.lock);
	for (Command& c : m.waiting)
		m.commands.push_back(std::move(c));
	m.waiting.clear();
	m.busy = true;
	m.wake.notify_one();
	m.idle.wait(hold, [&] { return !m.busy; });
}

}
