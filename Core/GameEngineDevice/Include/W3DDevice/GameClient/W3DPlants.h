/*
**	Definitive Edition: Trees and bushes with crown, branches and leaves. The shaders are in D3D11Plants.cpp, the models are made by Tools/Landscape/trees.py.
**
**	Only for the picture: which trees exist, where they stand, how they are pushed aside and fall is still the business of W3DTreeBuffer and
**	GameLogic, only the triangles are others. Kinds without a new model are drawn like in the original.
*/
#pragma once

#include "Common/AsciiString.h"
#include "Common/GameType.h"

class CameraClass;
class RenderObjClass;
class ShadowDepthClass;
class Vector3;
class W3DTreeBuffer;

class W3DPlants
{
public:
	/// 0: like the original, 1 to 3: new trees, each level with more detail
	static Int getLevel();
	static Bool isActive();

	/// Number of the new model for a model and texture of the original, -1: there is none
	static Int find(const AsciiString &model, const AsciiString &texture);
	/// Is this kind drawn here? plant: what find() has returned
	static Bool replaces(Int plant) { return plant >= 0 && isActive(); }
	/// TRUE once after the setting has changed: the old buffers have to be filled again
	static Bool hasChanged();

	/// Draws the new trees of the buffer that can be seen.
	static void draw(const W3DTreeBuffer &buffer, const CameraClass &camera, Bool mirror);
	/// Between beginShadowMap() and endShadowMap(). toShadow: place in the world -> u, v, depth, as in SceneShared.h
	static void drawShadows(const CameraClass &camera, const Vector3 &toSun, const float toShadow[3][4]);
	/// Trees that have no new model or are drawn in the old way: into the shadow map as well
	static void collectOldTrees(ShadowDepthClass &depth);
	/// Without a shadow map, after all trees: their shadows on the ground, only counted in the stencil buffer. bits: these have to be 0. Returns FALSE if there are none
	static Bool markShadows(UnsignedInt bits);
	/// Trees that stand on the map as objects (palms). FALSE: there is no new model for it
	static Bool addObject(DrawableID id, RenderObjClass *object);
	static void removeObject(DrawableID id);
	static Bool hasObject(DrawableID id);	///< It is drawn here at the moment.
	/// The scene wants to draw this object. TRUE: it is drawn here, together with the trees
	static Bool takeObject(const RenderObjClass *object, Bool mirror);

	static void setBuffer(const W3DTreeBuffer *buffer, Bool exists);

	static void optionsChanged();
};
