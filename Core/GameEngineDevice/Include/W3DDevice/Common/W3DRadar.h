/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: W3DRadar.h ///////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, January 2002
// Desc:   W3D radar implementation, this has the necessary device dependent drawing
//				 necessary for the radar

///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "Common/Radar.h"
#include "W3DDevice/Common/W3DRadarPicture.h"
#include "WW3D2/ww3dformat.h"
#include <vector>

// FORWARD REFERENCES /////////////////////////////////////////////////////////////////////////////
class TextureClass;
class SurfaceClass;
class TerrainLogic;

// PROTOTYPES /////////////////////////////////////////////////////////////////////////////////////
//-------------------------------------------------------------------------------------------------
/** W3D radar class.  This has the device specific implementation of the radar such as
	* the drawing routines */
//-------------------------------------------------------------------------------------------------
class W3DRadar : public Radar
{

public:

	W3DRadar();
	virtual ~W3DRadar() override;

	virtual void xfer( Xfer *xfer ) override;

	virtual void init() override;																		///< subsystem init
	virtual void update() override;																	///< subsystem update
	virtual void reset() override;																		///< subsystem reset

	virtual void newMap( TerrainLogic *terrain ) override;				///< reset radar for new map

	virtual void draw( Int pixelX, Int pixelY, Int width, Int height ) override;		///< draw the radar

	virtual void clearShroud() override;
	virtual void setShroudLevel(Int x, Int y, CellShroudStatus setting) override; ///< set the shroud level at shroud cell x,y
	virtual void beginSetShroudLevel() override; ///< call this once before multiple calls to setShroudLevel for better performance
	virtual void endSetShroudLevel() override; ///< call this once after beginSetShroudLevel and setShroudLevel

	virtual void refreshTerrain( TerrainLogic *terrain ) override;
	virtual void refreshObjects() override;

protected:

	void drawSingleBeaconEvent( Int pixelX, Int pixelY, Int width, Int height, Int index );
	void drawSingleGenericEvent( Int pixelX, Int pixelY, Int width, Int height, Int index );

	void initializeTextureFormats();				///< find format to use for the radar texture
	void deleteResources();									///< delete resources used
	void drawEvents( Int pixelX, Int pixelY, Int width, Int height);		///< draw all of the radar events
	void drawHeroIcon( Int pixelX, Int pixelY, Int width, Int height, const Coord3D *pos );	//< draw a hero icon
	void drawViewBox( Int pixelX, Int pixelY, Int width, Int height );  ///< draw view box
	void updateTerrainTexture( Int width, Int height );	 ///< Definitive Edition: paint the map if it has changed, in the size of the screen
	void drawIcons( Int pixelX, Int pixelY, Int width, Int height );	///< draw all of the radar icons
	void updateBlips();																				///< Definitive Edition: remember what has to be drawn for the objects
	void addBlips( const RadarObject *listHead );
	void drawBlips( Int pixelX, Int pixelY, Int width, Int height );
	void updateShroudTexture();																///< Definitive Edition: fog with soft edges that opens softly
	void drawSmoothLine( const Coord2D &from, const Coord2D &to, const IRegion2D &clip, Real width, Color color1, Color color2 );
	void drawEventMarker( Int pixelX, Int pixelY, Int width, Int height, const RadarEvent &event, Real maxSize, Real turns );
	void worldToPixel( const Coord3D &world, Int pixelX, Int pixelY, Int width, Int height, Coord2D *pixel ) const;
	static Bool canRenderObject( const RadarObject *rObj, const Player *localPlayer );

	WW3DFormat m_terrainTextureFormat;						///< format to use for terrain texture
	Image *m_terrainImage;												///< terrain image abstraction for drawing
	TextureClass *m_terrainTexture;								///< terrain background texture

	// Definitive Edition: The objects are drawn as sharp marks with the resolution of the screen.
	struct Blip
	{
		Real x, y;																	///< position on the map, 0..1
		Color color;
		Bool structure;
		Bool stealthed;
	};
	std::vector<Blip> m_blips;
	WW3DFormat m_overlayTextureFormat;						///< format to use for the marks
	Image *m_blipImage[ 2 ];											///< unit and structure, white with a dark rim
	TextureClass *m_blipTexture;
	Int m_blipSize;																///< size in pixels for which they were drawn

	WW3DFormat m_shroudTextureFormat;							///< format to use for shroud texture
	Image *m_shroudImage;													///< shroud image abstraction for drawing
	TextureClass *m_shroudTexture;								///< shroud texture
	std::vector<UnsignedByte> m_shroudCells;			///< Definitive Edition: what the game wants to be covered
	std::vector<Real> m_shroudShown;							///< and what is shown at the moment, it follows softly
	UnsignedInt m_shroudTime;											///< time of the last step
	Bool m_shroudMoving;													///< the two are different
	Bool m_shroudJump;														///< show the next state at once

	W3DRadarPicture m_picture;										///< Definitive Edition: the painted map
	Bool m_paintTerrain;													///< the map has changed
	ICoord2D m_terrainSize;												///< size in pixels that the terrain texture was made for

	UnsignedInt m_lastOverlayRefreshFrame;							///< last game frame when m_blips was updated
};
