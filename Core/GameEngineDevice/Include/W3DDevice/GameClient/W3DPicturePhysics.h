/*
**	Definitive Edition: physics of the picture, the side of the game.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// Debris is an object of the match that flies on a simple curve. Its picture starts with the same place, speed and spin and is a rigid body
// from then on: it hits the ground, buildings, vehicles and other pieces, slides, comes to rest and sinks into the ground at the end.
// The object of the match lives, lands and ends as before and does not know about it.

#pragma once

#include "GameClient/PicturePhysics.h"
#include "Common/AsciiString.h"
#include "Definitive/Physics/PhysicsWorld.h"
#include "W3DDevice/GameClient/W3DCollapse.h"
#include "W3DDevice/GameClient/W3DFigures.h"
#include "W3DDevice/GameClient/W3DRides.h"
#include "WWMath/matrix3d.h"

#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

class Drawable;
class Object;
class RenderObjClass;
class Shadow;
class ShadowDepthClass;
class W3DPieceCloud;

class W3DPicturePhysics final : public PicturePhysics
{
public:
	W3DPicturePhysics();
	virtual ~W3DPicturePhysics() override;

	/// For tests: writes into the log of the self test whether bodies are computed here, and how many pieces were drawn in the old way.
	static void report();
	static void countOldWay() { ++s_oldWay; }

	/// Setting PicturePhysics in Options.ini, or DEFINITIVE_PHYSICS=0 / 1 for tests
	static Bool isWanted();

	virtual void reset() override;
	virtual void update() override;
	virtual Bool getPictureTransform(ObjectID id, Matrix3D &transform) const override;
	virtual Bool playsBounceSound(ObjectID id) const override;
	virtual void buildingDamaged(Drawable *draw) override;
	virtual void buildingDestroyed(Drawable *draw) override;
	virtual Bool buildingSinks(Drawable *draw) override;
	virtual Bool moveVehicle(const Drawable *draw, const Locomotor *locomotor, Bool treads, TWheelInfo &wheels, Real &pitch, Real &roll, Real &z) override;
	virtual void vehicleFired(const Drawable *draw, WeaponSlotType slot, const Coord3D *target) override { m_rides.fired(draw, slot, target); }
	virtual void vehicleHit(const Object *victim, const Object *source, Real damage, DamageType type) override { m_rides.hit(victim, source, damage, type); }
	virtual void explosion(const Coord3D &centre, Real radius, Real damage, DamageType type) override;

	/// From now on the physics moves this model. 0 if there is no room or the object is no flying debris: the caller goes on as before.
	UnsignedInt addDebris(Drawable *draw, RenderObjClass *model, const AsciiString &modelName, const Matrix3D &pose);
	/// A figure that was thrown by an explosion moves its limbs freely. For each picture, after its animation has been set up.
	void showFigure(const Drawable *draw, RenderObjClass *model);
	/// The object is gone, its picture stays until it has sunk into the ground. False if the piece is not known: the caller deletes both.
	Bool takeOver(UnsignedInt piece, RenderObjClass *model, Shadow *shadow);
	/// Pieces without a shadow of the original kind throw one into the shadow map, too.
	void collectCasters(ShadowDepthClass &depth) const;

private:
	struct Piece
	{
		UnsignedInt handle = 0;			///< 0 = this place is free
		Definitive::Physics::BodyId body = 0;
		Definitive::Physics::Material material = Definitive::Physics::Material::Stone;
		RenderObjClass *model = nullptr;	///< belongs to the drawable until takeOver()
		W3DPieceCloud::Entry *entry = nullptr;	///< as soon as the model is ours
		Shadow *shadow = nullptr;
		ObjectID object = INVALID_ID;
		AsciiString bounceSound;
		Matrix3D pose;
		Definitive::Physics::PieceDesc start;
		Real scale = 1.0f;
		Real radius = 1.0f;
		double restSince = -1.0;
		double goneSince = -1.0;			///< since the object is gone
		double sinkSince = -1.0;
		Real sinkDepth = 0.0f;
		double lastSound = -1.0;
		Int sounds = 0;
		Bool computed = FALSE;
		Bool hidden = FALSE;
		Bool rubble = FALSE;					///< of a building
		Vector3 building;							///< no dust of single pieces while its big cloud is there
		Real reach = 0.0f;
		double cloudUntil = -1.0;
	};
	struct Solid
	{
		Definitive::Physics::BodyId body = 0;
		UnsignedInt seen = 0;
		Bool vehicle = FALSE;
	};
	struct Model
	{
		Definitive::Physics::ShapeId shape = 0;
		Real radius = 1.0f;
		Bool wheel = FALSE;
	};

	Piece *newPiece(Definitive::Physics::BodyId body, const Definitive::Physics::PieceDesc &desc, RenderObjClass *model);
	void addRubble();
	Piece *find(UnsignedInt handle);
	void drop(Piece &piece);
	void showPieces();
	void show(Piece &piece, const Matrix3D &pose);
	void hideInFog(Piece &piece);
	void updateWater();
	void updateTerrain(Bool now);
	void updateBridges();
	void scanSolids();
	void moveVehicles();
	void dropSolids();
	Bool isVisible(const Coord3D &place) const;
	void impacts();
	void puff(const char *system, const Coord3D &place, Real count, Real size, UnsignedInt frames);
	Definitive::Physics::ShapeId solidShape(const Object *object, Bool vehicle);
	UnsignedInt refuse(const char *why);
	const Model &modelOf(RenderObjClass *model, const AsciiString &name, Real scale);
	void writeStats();

	std::unique_ptr<Definitive::Physics::PhysicsWorld> m_world;
	W3DPieceCloud *m_cloud = nullptr;
	std::unique_ptr<W3DCollapse> m_collapse;
	W3DRides m_rides;
	W3DFigures m_figures;
	std::vector<W3DCollapse::FallingPiece> m_falling;
	std::vector<Piece> m_pieces;
	std::vector<Int> m_free;
	std::vector<Int> m_ofBody;		///< place of a piece by the lower part of its body number
	std::unordered_map<ObjectID, UnsignedInt> m_ofObject;
	std::map<std::string, Model> m_models;
	std::map<std::tuple<Int, Real, Real, Real, Real>, Definitive::Physics::ShapeId> m_solidShapes;
	std::unordered_map<ObjectID, Solid> m_solids;
	std::vector<Definitive::Physics::BodyId> m_bridges;
	std::vector<UnsignedInt> m_bridgeStates;
	std::vector<UnsignedByte> m_heights;	///< of the map the physics knows
	Int m_count = 0;
	UnsignedInt m_uses = 0;
	double m_time = -1.0;
	double m_ahead = 1.0 / 60.0;
	double m_lastTerrainCheck = -1.0;
	double m_lastPiece = -1.0;
	UnsignedInt m_lastFrame = 0;
	Int m_sinceReset = -1;				///< steps of the match, only counted by tests
	UnsignedInt m_lastScan = 0;
	Int m_nextWater = 0;
	double m_effectsLeft = 0.0, m_effectTime = 0.0;	///< dust and sparks that are allowed now, grows with the time of the match
	struct Puff { Coord3D place; double time; };
	std::vector<Puff> m_lastPuffs;							///< no second cloud beside a new one
	Bool m_dirty = FALSE;
	Bool m_scanNow = FALSE;
	UnsignedInt m_scan = 0;

	// for tests, DEFINITIVE_PHYSICS_STATS=<file>
	double m_msSum = 0.0, m_msWorst = 0.0;		///< only pictures with moving pieces
	double m_msAll = 0.0;											///< all pictures, also while pieces are only made ready
	double m_msLongest[5] = {};								///< the parts of the longest one: ground, buildings, objects, handing over, showing
	UnsignedInt m_picturesAll = 0;
	UnsignedInt m_pictures = 0, m_added = 0, m_refused = 0, m_puffs = 0, m_soundsPlayed = 0;
	Int m_most = 0;
	const char *m_lastRefusal = "";
	static UnsignedInt s_oldWay;
};

extern W3DPicturePhysics *TheW3DPicturePhysics;
