/*
**	Definitive Edition: figures that are thrown by explosions.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// Only those that the match throws into the air as well (SlowDeathBehavior with a force): their limbs swing freely instead of the
// animation, and they stay lying as they fell. The match goes on with its own object, which decides when they sink into the ground.
// The parts of the body are found by the names of the bones, which are the same in all skeletons of the game.
#pragma once

#include "Common/GameType.h"
#include "Definitive/Physics/PhysicsWorld.h"
#include "WWMath/matrix3d.h"

#include <unordered_map>
#include <vector>

class Drawable;
class RenderObjClass;

class W3DFigures
{
public:
	static constexpr Int MOST_FIGURES = 24;
	static constexpr Int MOST_PARTS = 12;	///< with the weapon

	/// The bodies are gone already or go with the world.
	void reset() { m_figures.clear(); m_moving = 0; }
	/// Before the figure is drawn, after its own animation has been set up.
	void show(const Drawable *draw, RenderObjClass *model, Definitive::Physics::PhysicsWorld &world, double time);
	/// Once for each step of the match
	void clean(Definitive::Physics::PhysicsWorld &world);

	Int moving() const { return m_moving; }
	UnsignedInt thrown() const { return m_thrown; }

private:
	struct Part
	{
		Definitive::Physics::BodyId body = 0;
		Matrix3D start, now;
	};
	struct Figure
	{
		std::vector<Part> parts;			///< empty: goes on with its animation
		std::vector<Int> partOfBone;
		std::vector<Matrix3D> onPart;	///< place of each bone on its part
		std::vector<Matrix3D> onParent;	///< and in the pose without animation
		std::vector<Bool> visible;
		Matrix3D root;
		Vector3 velocity;
		double started = 0.0, resting = -1.0;
		Real ground = 0.0f, down = 0.0f;
		UnsignedInt frame = ~0u;			///< the step of the match that these come from
		Bool sinks = FALSE;
		Bool counted = FALSE;					///< in m_moving
	};

	Bool start(Figure &figure, const Drawable *draw, RenderObjClass *model, Definitive::Physics::PhysicsWorld &world, double time);
	Bool bind(Figure &figure, RenderObjClass *model);
	void dropBodies(Figure &figure, Definitive::Physics::PhysicsWorld &world);

	std::unordered_map<DrawableID, Figure> m_figures;
	Int m_moving = 0;							///< figures with bodies
	UnsignedInt m_thrown = 0;
	UnsignedInt m_group = 0;
};
