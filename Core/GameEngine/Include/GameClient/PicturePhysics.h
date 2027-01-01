/*
**	Definitive Edition: physics of the picture (debris and what else falls, rolls and swings).
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// The match itself never sees anything of this: GameLogic may tell it what happens, but must not read anything from it that has an
// effect on an object. PCs with and without it play the same match.

#pragma once

#include "Common/GameType.h"
#include "GameLogic/Damage.h"

class Drawable;
class Locomotor;
class Matrix3D;
class Object;
struct TWheelInfo;

class PicturePhysics
{
public:
	virtual ~PicturePhysics() {}

	/// Forgets everything. Before the drawables of a match are deleted.
	virtual void reset() = 0;
	/// Once for each picture, before particles and scene.
	virtual void update() = 0;

	/// Where the picture of this object is, if it has gone its own way. For smoke trails and the like.
	virtual Bool getPictureTransform(ObjectID id, Matrix3D &transform) const = 0;
	/// The sound of the impact comes from here, when the picture hits the ground.
	virtual Bool playsBounceSound(ObjectID id) const = 0;

	/// A building is badly damaged and has its new model already: the pieces it can break into are prepared.
	virtual void buildingDamaged(Drawable *draw) = 0;
	/// A building is destroyed but still has its old model. If the model disappears, its pieces fall down.
	virtual void buildingDestroyed(Drawable *draw) = 0;
	/// A building begins to sink into the ground. True if it falls apart instead: then its model has to be out of sight.
	virtual Bool buildingSinks(Drawable *draw) = 0;

	/// A vehicle stands on its springs. Once for each step of the match in which it is drawn. False: the caller goes on as before.
	virtual Bool moveVehicle(const Drawable *draw, const Locomotor *locomotor, Bool treads, TWheelInfo &wheels, Real &pitch, Real &roll, Real &z) = 0;
	/// It shoots, or something hits it: its body is pushed.
	virtual void vehicleFired(const Drawable *draw, WeaponSlotType slot, const Coord3D *target) = 0;
	virtual void vehicleHit(const Object *victim, const Object *source, Real damage, DamageType type) = 0;

	/// An explosion pushes what lies around.
	virtual void explosion(const Coord3D &centre, Real radius, Real damage, DamageType type) = 0;
};

/// nullptr if it is switched off or nothing is drawn at all
extern PicturePhysics *ThePicturePhysics;
