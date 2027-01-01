/*
**	Definitive Edition: buildings that fall down, for the picture.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

// When a building is destroyed, its last model breaks into pieces (see Definitive/Physics/Breaker.h) that fall as rigid bodies. The match knows
// nothing about it: its object disappears, becomes a ruin or sinks as before, at the same moment.
// The pieces of a model are computed once, in a thread of their own, as soon as a building of this kind is badly damaged.

#pragma once

#include "Common/AsciiString.h"
#include "Common/GameType.h"
#include "Definitive/Physics/Breaker.h"
#include "W3DDevice/GameClient/W3DPieceCloud.h"
#include "WWMath/matrix3d.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Drawable;
class MeshModelClass;
class RenderObjClass;
class ShadowDepthClass;

class VertexMaterialClass;

class W3DCollapse
{
public:
	/// One piece of a building, given to the physics when its time has come.
	struct FallingPiece
	{
		Vector3 building;									///< its middle and size: at first the big cloud of dust is there
		Real reach;
		double cloudUntil;
		RenderObjClass *model = nullptr;	///< the receiver has to release it
		W3DPieceCloud::Entry *entry = nullptr;	///< and has to take this out of the cloud before
		Definitive::Physics::ShapeId shape = 0;
		Definitive::Physics::PieceDesc start;
		Real radius = 1.0f;
	};

	W3DCollapse();
	~W3DCollapse();
	W3DCollapse(const W3DCollapse &) = delete;
	W3DCollapse &operator=(const W3DCollapse &) = delete;

	void reset();

	/// The building looks badly damaged now: its pieces are computed.
	void prepare(Drawable *draw);
	/// The building is destroyed, its model is still the last one. Whether it really disappears turns out in update().
	void destroyed(Drawable *draw);
	/// The building starts to sink. True if it falls apart instead, then it must not be seen any more.
	Bool sinks(Drawable *draw);

	/// Once for each picture. New pieces for the physics are added to the list, at most as many as there is room for.
	void update(double time, Definitive::Physics::PhysicsWorld &world, std::vector<FallingPiece> &out, Int room);

	/// Not in the fog and not farther away from the visible part of the map than this.
	static Bool isSeen(const Coord3D &place, Real radius);

	/// Buildings whose pieces are not ready yet.
	void collectCasters(ShadowDepthClass &depth) const;

	Int count() const { return static_cast<Int>(m_falls.size()); }
	double longestMake() const { return m_longestMake; }	///< one piece, ms
	double longestStart() const { return m_longestStart; }	///< the building becomes pieces, ms
	Int fallen() const { return m_fallen; }		///< buildings since the beginning of the match

private:
	struct Look;
	struct Job;
	struct Piece;
	struct Broken;
	struct Fall;
	class Worker;

	Broken *brokenOf(Drawable *draw);
	Fall *begin(Drawable *draw);
	void make(Broken &broken, Piece &piece, Definitive::Physics::PhysicsWorld &world);
	void start(Fall &fall, double time);
	void makeRoom(Definitive::Physics::PhysicsWorld &world);

	std::unique_ptr<Worker> m_worker;
	VertexMaterialClass *m_stone = nullptr;	///< of the broken surfaces: no colour of its own
	std::unordered_map<std::string, std::unique_ptr<Broken>> m_known;
	std::vector<std::unique_ptr<Fall>> m_falls;
	std::vector<DrawableID> m_damaged;		///< to be prepared with the next picture
	Int m_fallen = 0;
	double m_longestMake = 0.0, m_longestStart = 0.0;
	UnsignedInt m_groups = 0;
};
