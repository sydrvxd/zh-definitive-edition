/*
**	Definitive Edition: Paints the picture of the map for the minimap in high resolution: the real ground with its
**	transitions, heights lit from the upper left, shores, roads, bridges and trees. The tones are those of the original
**	minimap (color of the ground, lighter with the height, water darker with the depth).
**	Only used for drawing, reads the map but never changes it. Has no influence on the game logic.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, version 3 or later.
*/

#pragma once

#include "Lib/BaseType.h"
#include <vector>

class TerrainLogic;
class TextureClass;

class W3DRadarPicture
{
public:
	enum { SIZE = 1024 }; ///< it is painted with this size, whatever the size on the screen is

	/// Row 0 is the southern edge of the map. averageZ: the height that keeps the color of the ground.
	void paint( TerrainLogic *terrain, const Region3D &extent, Real averageZ );
	Bool isPainted() const { return !m_picture.empty(); }
	/// Reduces the picture to the given size with the colors 0xAARRGGBB.
	void write( UnsignedInt *dest, Int destPitch, Int width, Int height ) const;

private:
	struct Tone { float r, g, b; };
	void paintGround();
	void paintRoads();
	void paintHeights( Real averageZ );
	void paintWater( TerrainLogic *terrain );
	void paintTrees();
	void paintBridges( TerrainLogic *terrain, Real averageZ );
	void shade( Tone &tone, float height, float high, float middle, float low ) const;
	void blend( Int x, Int y, const Tone &tone, float alpha );

	std::vector<UnsignedInt> m_picture;
	std::vector<Tone> m_tones; ///< only while painting
	std::vector<float> m_heights;
	Region3D m_extent;
	float m_perPixelX = 1.0f, m_perPixelY = 1.0f; ///< size of a pixel in the world
};
