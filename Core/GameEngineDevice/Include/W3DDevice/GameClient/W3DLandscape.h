/*
**	Definitive Edition: Ground, plants and weather with real materials. The shaders are in D3D11Landscape.cpp.
**
**	Only for the picture: nothing here changes heights, cells, objects or anything else that GameLogic can see.
*/
#pragma once

class WorldHeightMap;
class TextureClass;
class Vector3;

class W3DLandscape
{
public:
	/// 0: like the original, 1 to 3: ground with materials, each level with more detail
	static Int getGroundLevel();

	/// Starts the drawing of the triangles of the terrain. FALSE: this map or this computer cannot do it, draw like the original.
	/// depthFade: colour of the ground deep under water, may be null.
	static Bool beginTerrain(WorldHeightMap *map, TextureClass *clouds, TextureClass *lightMap, const Vector3 *depthFade);
	/// Starts the drawing of things that lie on the ground: roads, scorch marks, tracks. FALSE: the ground of this picture is like in the original.
	static Bool beginDecals();
	/// For every texture of those things; the vertex and index buffers are the business of the caller.
	static void setDecalTexture(TextureClass *texture);
	/// Starts the drawing of old surfaces on the ground (bridges, foundations): they keep their look and get the shadows and lamps.
	static Bool beginSurfaces();
	static void end();

	/// After the terrain object: TRUE if everything of it already has shadows and lamps, W3DRealLight::lightGround() must be left out then.
	static Bool finishGround();

	static void mapGone(const WorldHeightMap *map);	///< This map does not exist any more.
	static void optionsChanged();					///< Reads the options again.

private:
	static Bool build(WorldHeightMap *map);
};

/// For the tests: level that is used instead of the options, -1: none (ShowPlaces.cpp)
extern Int TheLandscapeTestLevel;
