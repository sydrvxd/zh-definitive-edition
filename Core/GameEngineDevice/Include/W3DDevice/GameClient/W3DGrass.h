/*
**	Definitive Edition: Blades of grass where the ground is grass. The shaders are in D3D11Grass.cpp.
**
**	The original has none, so they are only drawn when Options.ini asks for them. Only for the picture: they hide nothing that is worth
**	seeing (they are shorter than a mine) and nobody can see from them what stands in the fog of war.
*/
#pragma once

class CameraClass;
class W3DBibBuffer;
class W3DRoadBuffer;

class W3DGrass
{
public:
	/// 0: none like in the original, 1 to 3: more and more blades
	static Int getLevel();
	/// After the ground, together with the trees. roads and bibs may be null.
	static void draw(const CameraClass &camera, const W3DRoadBuffer *roads, const W3DBibBuffer *bibs);
	static void mapGone();
	static void optionsChanged();
};
