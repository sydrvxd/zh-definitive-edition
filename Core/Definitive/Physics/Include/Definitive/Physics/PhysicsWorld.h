/*
**	Definitive Edition: rigid bodies for the picture.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// A world of rigid bodies that is only looked at. It is computed by Jolt Physics in a thread of its own, so the floating point settings of the
// calling thread are never touched, and in fixed steps, so it looks the same at any frame rate.
// All functions belong to one thread (the one that draws). None of them waits for the computation, except finish() and the destructor.
// Lengths are units of the game, times are seconds of the game, z points up.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Definitive::Physics
{

struct Vec { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct Quat { float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f; };
struct Pose { Vec position; Quat rotation; };

enum class Material : std::uint8_t { Metal, Stone, Wood, Rubber, Cloth, Flesh, Count };

enum class Layer : std::uint8_t
{
	Ground,		///< the terrain and bridges
	Building,	///< does not move
	Vehicle,	///< moved by the game, pushes the pieces
	Fresh,		///< a piece that was just made and may still be inside of its origin: it touches the ground only
	Piece,		///< touches everything
	Count
};

using ShapeId = std::uint32_t; ///< 0: none
using BodyId = std::uint32_t; ///< 0: none

struct PieceDesc
{
	ShapeId shape = 0;
	Pose pose;
	Vec velocity;						///< units per second
	Vec spin;								///< radians per second around the axes of the world
	Material material = Material::Stone;
	double time = 0.0;			///< the moment that pose and velocity belong to
	float freshTime = 0.35f;	///< so long it passes through everything but the ground
	float gravity = 1.0f;
	std::uint32_t group = 0;	///< pieces with the same group number (not 0) never touch each other
};

/// Holds two pieces together, for the limbs of a figure. Places and directions belong to the pieces, as in their shapes.
struct JointDesc
{
	Vec anchorA, anchorB;
	Vec alongA { 0.0f, 0.0f, 1.0f }, alongB { 0.0f, 0.0f, 1.0f };	///< of the limb, turns by at most twist around it
	Vec sideA { 1.0f, 0.0f, 0.0f }, sideB { 1.0f, 0.0f, 0.0f };		///< at a right angle to it
	float swing = 0.8f;		///< radians from the middle in every direction
	float twist = 0.4f;
	float stiff = 0.0f;		///< torque that slows the joint down, in relation to the weight of the second piece
};

struct Contact
{
	BodyId body = 0;
	Vec position;
	Vec normal;							///< away from what was hit
	float speed = 0.0f;			///< against the surface, units per second
	float slide = 0.0f;			///< along the surface
	Material material = Material::Stone;
	Layer other = Layer::Ground;
	bool water = false;			///< it fell into water
};

struct Terrain
{
	int width = 0, height = 0;		///< number of samples
	float originX = 0.0f, originY = 0.0f, cell = 1.0f;
	std::vector<float> samples;		///< width * height, row by row
};

struct Settings
{
	float metersPerUnit = 0.3f;		///< the solver is made for things between 0.1 and 10 m
	float gravity = 64.0f;				///< units per second squared, downwards
	float step = 1.0f / 60.0f;
	int maxPieces = 1024;
	int maxFixed = 4096;					///< buildings, bridges and vehicles
};

struct Stats
{
	int pieces = 0;						///< moving and sleeping
	int active = 0;						///< moving
	int fixed = 0;
	float stepMs = 0.0f;			///< average time of one step in its own thread
	float worstStepMs = 0.0f;	///< since the last call
	std::uint64_t steps = 0;
	std::uint64_t skipped = 0;	///< steps left out because the computer was too slow or the time jumped
};

class PhysicsWorld
{
public:
	explicit PhysicsWorld(const Settings& settings = Settings());
	~PhysicsWorld();
	PhysicsWorld(const PhysicsWorld&) = delete;
	PhysicsWorld& operator=(const PhysicsWorld&) = delete;

	/// Throws away everything, also the terrain and the shapes, and starts at this time.
	void clear(double time);

	/// Hull around points (x y z with this many bytes from one to the next). Flat things get a little thickness.
	ShapeId makeHull(const float* points, int count, std::size_t stride = 3 * sizeof(float));
	ShapeId makeBox(const Vec& low, const Vec& high);
	/// For new bodies it does not exist any more, those that have it keep it.
	void forgetShape(ShapeId shape);

	void setTerrain(Terrain terrain);

	/// Something the pieces hit: Layer::Building, Layer::Ground (a bridge) or Layer::Vehicle.
	BodyId addFixed(ShapeId shape, const Pose& pose, Layer layer, Material material = Material::Stone);
	/// Where a vehicle is now. It moves there within the next step and pushes pieces away.
	void moveFixed(BodyId body, const Pose& pose);

	BodyId addPiece(const PieceDesc& desc);	///< 0 if there is no room
	/// Both have to be new, or at least in the same place to each other as when they were made. Ends when one of them is removed.
	void join(BodyId a, BodyId b, const JointDesc& desc);
	void remove(BodyId body);
	/// Height of the water above this piece: it is slowed down and sinks, wood floats.
	void setWater(BodyId body, float height);
	/// Wind in units per second. Only light pieces (cloth) feel it.
	void setWind(const Vec& velocity);
	void push(BodyId body, const Vec& velocity, const Vec& spin); ///< adds to its velocity
	/// Everything within the radius is thrown outwards, a light piece at the centre with this speed.
	void blast(const Vec& centre, float radius, float speed);

	/// The time that will be shown now, and how much further the next picture will be. Orders the steps up to that time.
	void advance(double time, double ahead = 0.0);

	/// Where the piece is at the time of the last advance(). False if it has not been computed so far.
	bool pose(BodyId body, Pose& out) const;
	/// The same with everything else that a picture needs of a body. Speed and sleep are known a little earlier than the place.
	struct Shown
	{
		Pose pose;
		Vec velocity;
		bool sleeps = false;
	};
	bool shown(BodyId body, Shown& out) const;
	bool sleeps(BodyId body) const;
	/// Speed at the last computed step.
	Vec velocity(BodyId body) const;
	/// Impacts up to the time of the last advance(), each one once.
	const std::vector<Contact>& contacts() const;

	Stats stats();
	/// Waits until all ordered steps are computed (for tests and measurements).
	void finish();

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

}
