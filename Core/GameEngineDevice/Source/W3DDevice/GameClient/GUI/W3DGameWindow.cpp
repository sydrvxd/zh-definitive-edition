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

// FILE: W3DGameWindow.cpp ////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//
//                       Westwood Studios Pacific.
//
//                       Confidential Information
//                Copyright (C) 2001 - All Rights Reserved
//
//-----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: W3DGameWindow.cpp
//
// Created:   Colin Day, June 2001
//
// Desc:      W3D implementation of a game window
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include <stdlib.h>

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "GameClient/Gadget.h"
#include "GameClient/GameWindowGlobal.h"
#include "W3DDevice/GameClient/W3DGameWindow.h"
#include "W3DDevice/GameClient/W3DGameWindowManager.h"
#include "W3DDevice/GameClient/W3DDisplay.h"

// DEFINES ////////////////////////////////////////////////////////////////////
// Definitive Edition: the border grows with the interface, as it was drawn for 800x600
#define BORDER_CORNER_SIZE	(TheDisplay->getUILayoutPixels( 20 ) - TheDisplay->getUILayoutPixels( 5 ))
#define BORDER_LINE_SIZE		(TheDisplay->getUILayoutPixels( 10 ) * 2)

// PRIVATE TYPES //////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// PRIVATE DATA ///////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
static Bool bordersInit = FALSE;
static const Image *borderPieces[NUM_BORDER_PIECES] = { nullptr };

// PUBLIC DATA ////////////////////////////////////////////////////////////////

// PRIVATE PROTOTYPES /////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// initBorders ================================================================
//=============================================================================
static void initBorders()
{

	borderPieces[ BORDER_CORNER_UL ] =
						TheMappedImageCollection->findImageByName( "BorderCornerUL" );

	borderPieces[ BORDER_CORNER_UR ] =
						TheMappedImageCollection->findImageByName( "BorderCornerUR" );

	borderPieces[ BORDER_CORNER_LL ] =
						TheMappedImageCollection->findImageByName( "BorderCornerLL" );

	borderPieces[ BORDER_CORNER_LR ] =
						TheMappedImageCollection->findImageByName( "BorderCornerLR" );

	borderPieces[ BORDER_VERTICAL_LEFT ] =
						TheMappedImageCollection->findImageByName( "BorderLeft" );

	borderPieces[ BORDER_VERTICAL_LEFT_SHORT ] =
						TheMappedImageCollection->findImageByName( "BorderLeftShort" );

	borderPieces[ BORDER_HORIZONTAL_TOP ] =
						TheMappedImageCollection->findImageByName( "BorderTop" );

	borderPieces[ BORDER_HORIZONTAL_TOP_SHORT ] =
						TheMappedImageCollection->findImageByName( "BorderTopShort" );

	borderPieces[ BORDER_VERTICAL_RIGHT ] =
						TheMappedImageCollection->findImageByName( "BorderRight" );

	borderPieces[ BORDER_VERTICAL_RIGHT_SHORT ] =
						TheMappedImageCollection->findImageByName( "BorderRightShort" );

	borderPieces[ BORDER_HORIZONTAL_BOTTOM ] =
						TheMappedImageCollection->findImageByName( "BorderBottom" );

	borderPieces[ BORDER_HORIZONTAL_BOTTOM_SHORT ] =
						TheMappedImageCollection->findImageByName( "BorderBottomShort" );

	bordersInit = TRUE;

}

// W3DGameWindow::blitBorderRect ==============================================
//=============================================================================
void W3DGameWindow::blitBorderRect( Int x, Int y, Int width, Int height )
{
	Int Offset = BORDER_CORNER_SIZE;
	Int OffsetLower = TheDisplay->getUILayoutPixels( 5 );
	// init image loc if needed
	if( bordersInit == FALSE )
		initBorders();

	// save original x, y
	Int originalX = x;
	Int originalY = y;
	Int maxX = x + width;
	Int maxY = y + height;
	Int x2, y2;			// used for simultaneous drawing of line pairs
	Int size = BORDER_LINE_SIZE;
	Int halfSize = size / 2;

	// Draw Horizontal Lines
	// All border pieces are based on a 10 pixel offset from the centerline
	y = originalY - Offset;
	y2 = maxY - OffsetLower;
	x2 = maxX - (OffsetLower + BORDER_LINE_SIZE);

	for( x=(originalX + OffsetLower); x <= x2; x += BORDER_LINE_SIZE )
	{

		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_TOP ],
													 x, y, x + size, y + size );
		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_BOTTOM ],
													 x, y2, x + size, y2 + size );

	}

	x2 = maxX - OffsetLower;//BORDER_CORNER_SIZE;

	// x == place to draw remainder if any
	if( (x2 - x) >= (BORDER_LINE_SIZE / 2) )
	{

		//Blit Half piece
		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_TOP_SHORT ],
													 x, y, x + halfSize, y + size );
		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_BOTTOM_SHORT ],
													 x, y2, x + halfSize, y2 + size );

		x += (BORDER_LINE_SIZE / 2);

	}

	// x2 - x ... must now be less than a half piece
	// check for equals and if not blit an adjusted half piece border pieces have
	// a two pixel repeat so we will blit one pixel over if necessary to line up
	// the art, but we'll cover-up the overlap with the corners
	if( x < x2 )
	{
		x -= ((BORDER_LINE_SIZE / 2) - (((x2 - x) + 1) & ~1));

		//Blit Half piece
		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_TOP_SHORT ],
													 x, y, x + halfSize, y + size );
		TheDisplay->drawImage( borderPieces[ BORDER_HORIZONTAL_BOTTOM_SHORT ],
													 x, y2, x + halfSize, y2 + size );

	}

	// Draw Vertical Lines
	// All border pieces are based on a 10 pixel offset from the centerline
	x = originalX - Offset;
	x2 = maxX - OffsetLower;
	y2 = maxY - (OffsetLower + BORDER_LINE_SIZE);

	for( y=(originalY + OffsetLower); y <= y2; y += BORDER_LINE_SIZE )
	{

		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_LEFT ],
													 x, y, x + size, y + size );
		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_RIGHT ],
													 x2, y, x2 + size, y + size );

	}

	y2 = maxY - OffsetLower;//BORDER_CORNER_SIZE;

	// y == place to draw remainder if any
	if( (y2 - y) >= (BORDER_LINE_SIZE / 2) )
	{

		//Blit Half piece
		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_LEFT_SHORT ],
													 x, y, x + size, y + halfSize );
		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_RIGHT_SHORT ],
													 x2, y, x2 + size, y + halfSize );

		y += (BORDER_LINE_SIZE / 2);
	}

	// y2 - y ... must now be less than a half piece
	// check for equals and if not blit an adjusted half piece border pieces have
	// a two pixel repeat so we will blit one pixel over if necessary to line up
	// the art, but we'll cover-up the overlap with the corners
	if( y < y2 )
	{
		y -= ((BORDER_LINE_SIZE / 2) - (((y2 - y) + 1) & ~1));

		//Blit Half piece
		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_LEFT_SHORT ],
													 x, y, x + size, y + halfSize );
		TheDisplay->drawImage( borderPieces[ BORDER_VERTICAL_RIGHT_SHORT ],
													 x2, y, x2 + size, y + halfSize );

	}

	// Draw Corners
	x = originalX - BORDER_CORNER_SIZE ;
	y = originalY - BORDER_CORNER_SIZE;
	TheDisplay->drawImage( borderPieces[ BORDER_CORNER_UL ],
												 x, y, x + size, y + size );
	x = maxX - OffsetLower;//BORDER_CORNER_SIZE;
	y = originalY - BORDER_CORNER_SIZE;
	TheDisplay->drawImage( borderPieces[ BORDER_CORNER_UR ],
												 x, y, x + size, y + size );
	x = originalX - BORDER_CORNER_SIZE;
	y = maxY - OffsetLower;//BORDER_CORNER_SIZE;
	TheDisplay->drawImage( borderPieces[ BORDER_CORNER_LL ],
												 x, y, x + size, y + size );
	x = maxX - OffsetLower;//BORDER_CORNER_SIZE;
	y = maxY - OffsetLower;//BORDER_CORNER_SIZE;
	TheDisplay->drawImage( borderPieces[ BORDER_CORNER_LR ],
												 x, y, x + size, y + size );

}

///////////////////////////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// W3DGameWindow::W3DGameWindow ===============================================
//=============================================================================
W3DGameWindow::W3DGameWindow()
{

	// override the default draw with our own default draw function for W3D
	winSetDrawFunc( TheWindowManager->getDefaultDraw() );

	m_textPos.x = m_textPos.y = 0;
	m_currTextColor = WIN_COLOR_UNDEFINED;
	m_needPolyDraw = FALSE;
	m_newTextPos = FALSE;

}

// W3DGameWindow::~W3DGameWindow ==============================================
//=============================================================================
W3DGameWindow::~W3DGameWindow()
{

}

//=============================================================================
/** Does this window cover the whole area of the interface? */
//=============================================================================
static Bool coversInterface( const ICoord2D& origin, const ICoord2D& size )
{
	const Int offset = TheDisplay->getUILayoutOriginX();
	const Int tolerance = TheDisplay->getHeight() / 200; // some layouts end at 799 or 598
	return abs( origin.x - offset ) <= tolerance && abs( origin.y ) <= tolerance
		&& size.x >= (Int)TheDisplay->getUILayoutWidth() - tolerance && size.y >= (Int)TheDisplay->getHeight() - tolerance;
}

//=============================================================================
/** Widescreen: is this window a background that covers the whole area of the interface? */
//=============================================================================
static Bool isFullscreenBackground( const ICoord2D& origin, const ICoord2D& size )
{
	return TheDisplay->getUILayoutOriginX() > 0 && coversInterface( origin, size );
}

//=============================================================================
/** Definitive Edition: Some original backgrounds contain frames for texts and pictures. Draw them on top of the own background. */
//=============================================================================
static void drawOwnFrames( const Image *image )
{
	struct Frame
	{
		const char *name;
		Int left, top, right, bottom; // in the 800x600 pixels of the original picture
	};
	static const Frame frames[] =
	{
		{ "MDSkirmishLoadB", 55, 114, 749, 326 },
		{ "MDSkirmishLoadB", 55, 332, 749, 557 },
		{ "GeneralsChallengeWinLoss", 232, 133, 570, 466 },
		{ "GeneralsChallengeWinLoss", 142, 476, 657, 549 },
	};

	const Real scaleX = (Real)TheDisplay->getUILayoutWidth() / 800.0f;
	const Real scaleY = (Real)TheDisplay->getHeight() / 600.0f;
	const Real line = scaleY > 1.0f ? scaleY : 1.0f;
	for( Int i = 0; i < ARRAY_SIZE( frames ); ++i )
	{
		if( image->getName().compareNoCase( frames[ i ].name ) != 0 )
			continue;
		const Int x = TheDisplay->getUILayoutOriginX() + REAL_TO_INT( frames[ i ].left * scaleX );
		const Int y = REAL_TO_INT( frames[ i ].top * scaleY );
		const Int width = REAL_TO_INT( (frames[ i ].right - frames[ i ].left) * scaleX );
		const Int height = REAL_TO_INT( (frames[ i ].bottom - frames[ i ].top) * scaleY );
		TheDisplay->drawFillRect( x, y, width, height, GameMakeColor( 4, 12, 30, 150 ) );
		TheDisplay->drawOpenRect( x, y, width, height, line, GameMakeColor( 110, 160, 215, 200 ) );
	}
}

//=============================================================================
/** Definitive Edition: Show the own widescreen picture instead of the small original one. It fills the whole screen, nothing is
	* stretched. The pictures are in Packs/Core.pack, in the upper 2048x1152 pixels of their textures. */
//=============================================================================
static Bool drawOwnBackground( const Image *image )
{
	struct OwnBackground
	{
		const char *name;
		const char *file;
		Real focusX; // this part of the picture stays visible when the sides are cut
		Real focusY; // and this one when top and bottom are cut
	};
	static const OwnBackground backgrounds[] =
	{
		{ "MainMenuBackdrop", "OwnMenu.tga", 0.5f, 0.5f },
		{ "TitleScreen", "OwnTitle.tga", 0.35f, 0.6f },
		{ "CreditsScreen", "OwnCredits.tga", 0.5f, 1.0f },
		{ "Mp_Load", "OwnMap.tga", 0.5f, 0.4f },
		{ "ReturnLoadPage", "OwnMap.tga", 0.5f, 0.4f },
		{ "LoadPageHuge", "OwnMap.tga", 0.5f, 0.4f },
		{ "GCBackgroundMinSpec", "OwnMap.tga", 0.5f, 0.4f },
		{ "GeneralsChallengeWinLoss", "OwnChallenge.tga", 0.5f, 0.9f },
		{ "MDSkirmishLoadB", "OwnLoad.tga", 0.5f, 1.0f },
	};

	for( Int i = 0; i < ARRAY_SIZE( backgrounds ); ++i )
	{
		if( image->getName().compareNoCase( backgrounds[ i ].name ) != 0 )
			continue;

		const Real aspect = 16.0f / 9.0f;
		const Real screenAspect = (Real)TheDisplay->getWidth() / (Real)TheDisplay->getHeight();
		const Real shownX = screenAspect < aspect ? screenAspect / aspect : 1.0f;
		const Real shownY = screenAspect > aspect ? aspect / screenAspect : 1.0f;
		const Real pictureHeight = 1152.0f / 2048.0f;

		Region2D uv;
		uv.lo.x = (1.0f - shownX) * backgrounds[ i ].focusX;
		uv.hi.x = uv.lo.x + shownX;
		uv.lo.y = (1.0f - shownY) * backgrounds[ i ].focusY * pictureHeight;
		uv.hi.y = uv.lo.y + shownY * pictureHeight;

		static Image *part = newInstance( Image );
		part->clearStatus( 0xFFFFFFFF );
		part->setFilename( backgrounds[ i ].file );
		part->setUV( &uv );
		TheWindowManager->winDrawImage( part, 0, 0, TheDisplay->getWidth(), TheDisplay->getHeight() );
		drawOwnFrames( image );
		return TRUE;
	}
	return FALSE;
}

//=============================================================================
/** Definitive Edition: The menus show the lettering of this game. */
//=============================================================================
static Bool drawOwnLogo( const Image *image, const ICoord2D& origin, const ICoord2D& size )
{
	if( image->getName().compareNoCase( "GeneralsLogo" ) != 0 )
		return FALSE;

	static Image *logo = nullptr;
	if( logo == nullptr )
	{
		// 1480x484 pixels in the corner of a texture with 2048x512
		Region2D uv;
		uv.lo.x = uv.lo.y = 0.0f;
		uv.hi.x = 1480.0f / 2048.0f;
		uv.hi.y = 484.0f / 512.0f;
		logo = newInstance( Image );
		logo->clearStatus( 0xFFFFFFFF );
		logo->setFilename( "OwnLogo.tga" );
		logo->setUV( &uv );
	}
	TheWindowManager->winDrawImage( logo, origin.x, origin.y, origin.x + size.x, origin.y + size.y );
	return TRUE;
}

//=============================================================================
/** Widescreen: continue a background image to the left and right edge of the screen. The image is mirrored at its
	* edges, therefore there is no seam and nothing is stretched. */
//=============================================================================
static void drawBackgroundSides( const Image *image, ICoord2D start, ICoord2D end )
{
	static Image *part = newInstance( Image );
	part->clearStatus( 0xFFFFFFFF );
	part->setStatus( image->getStatus() );
	part->setFilename( image->getFilename() );
	part->setRawTextureData( const_cast<void *>( image->getRawTextureData() ) );

	// The pictures contain the frame of the menu, which must not appear a second time. Only repeat the grid outside of it.
	const Bool isFrame = image->getName().compareNoCase( "MainMenuRuler" ) == 0;
	const Real width = end.x - start.x;
	const Real tile = width * 0.03f;
	const Bool rotated = BitIsSet( image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE );
	const Region2D full = *image->getUV();
	const Real uvStart = rotated ? full.lo.y : full.lo.x;
	const Real uvSize = rotated ? full.hi.y - full.lo.y : full.hi.x - full.lo.x;

	// Some pictures have a line of another color at their edge. Cover it, but do not draw the transparent frame twice.
	const Int inset = isFrame ? 0 : REAL_TO_INT_CEIL( width * 2.0f / 800.0f );
	const Real uvInset = inset / width;
	start.x += inset;
	end.x -= inset;

	for( Int side = 0; side < 2; ++side )
	{
		const Int edge = side == 0 ? start.x : end.x;
		const Int length = side == 0 ? start.x : (Int)TheDisplay->getWidth() - end.x;
		for( Int i = 0; i * tile < length; ++i )
		{
			// distances from the edge of the image, outwards on the screen and inwards in the image
			const Int from = REAL_TO_INT( i * tile );
			const Int to = std::min( length, REAL_TO_INT( (i + 1) * tile ) );
			const Real used = (to - from) / width;
			const Real tileUv = tile / width;
			Real a = uvInset + ((i & 1) ? tileUv : 0.0f);
			Real b = uvInset + ((i & 1) ? tileUv - used : used);
			if( side == 1 && isFrame )
			{
				a = 1.0f - a;
				b = 1.0f - b;
			}
			// Other pictures use their left edge for both sides, because some of them have bright lines at the right one.
			const Real uvLeft = uvStart + uvSize * (side == 0 ? b : a);
			const Real uvRight = uvStart + uvSize * (side == 0 ? a : b);
			Region2D uv = full;
			if( rotated )
			{
				uv.lo.y = uvLeft;
				uv.hi.y = uvRight;
			}
			else
			{
				uv.lo.x = uvLeft;
				uv.hi.x = uvRight;
			}
			part->setUV( &uv );
			if( side == 0 )
				TheWindowManager->winDrawImage( part, edge - to, start.y, edge - from, end.y );
			else
				TheWindowManager->winDrawImage( part, edge + from, start.y, edge + to, end.y );
		}
	}
}

//=============================================================================
/** Widescreen: the pictures of the score screen and of the loading screen contain a frame and end somewhere next to it.
	* Show the background of the menus on the whole screen and only the part inside of the frame of these pictures. */
//=============================================================================
static Bool drawFramedBackground( const Image *image, const ICoord2D& start, const ICoord2D& end )
{
	Region2D frame; // position of the frame, in the 800x600 pixels of the picture
	if( strstr( image->getName().str(), "ScoreScreen" ) != nullptr )
	{
		frame.lo.x = 35.0f; frame.lo.y = 27.5f; frame.hi.x = 769.5f; frame.hi.y = 549.5f;
	}
	else if( strstr( image->getName().str(), "SkirmishLoad" ) != nullptr )
	{
		frame.lo.x = 37.0f; frame.lo.y = 37.5f; frame.hi.x = 764.0f; frame.hi.y = 563.0f;
	}
	else
		return FALSE;

	const Image *backdrop = TheMappedImageCollection->findImageByName( "MainMenuBackdrop" );
	const Image *grid = TheMappedImageCollection->findImageByName( "MainMenuRuler" );
	if( backdrop == nullptr || grid == nullptr || BitIsSet( image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE ) )
		return FALSE;

	drawOwnBackground( backdrop );

	// The grid beside the frame of the menus, repeated over the whole screen.
	ICoord2D gridStart = start, gridEnd = end;
	gridStart.x = TheDisplay->getWidth();
	gridEnd.x = gridStart.x + end.x - start.x;
	drawBackgroundSides( grid, gridStart, gridEnd );

	static Image *part = newInstance( Image );
	part->clearStatus( 0xFFFFFFFF );
	part->setStatus( image->getStatus() );
	part->setFilename( image->getFilename() );
	part->setRawTextureData( const_cast<void *>( image->getRawTextureData() ) );
	const Region2D *full = image->getUV();
	Region2D uv;
	uv.lo.x = full->lo.x + (full->hi.x - full->lo.x) * frame.lo.x / 800.0f;
	uv.hi.x = full->lo.x + (full->hi.x - full->lo.x) * frame.hi.x / 800.0f;
	uv.lo.y = full->lo.y + (full->hi.y - full->lo.y) * frame.lo.y / 600.0f;
	uv.hi.y = full->lo.y + (full->hi.y - full->lo.y) * frame.hi.y / 600.0f;
	part->setUV( &uv );
	TheWindowManager->winDrawImage( part,
		start.x + REAL_TO_INT( (end.x - start.x) * frame.lo.x / 800.0f ), start.y + REAL_TO_INT( (end.y - start.y) * frame.lo.y / 600.0f ),
		start.x + REAL_TO_INT( (end.x - start.x) * frame.hi.x / 800.0f ), start.y + REAL_TO_INT( (end.y - start.y) * frame.hi.y / 600.0f ) );
	return TRUE;
}

// W3DGameWinDefaultDraw ======================================================
/** The default redraw callback.  Draws the background using either
	* the drawData or the background color unless the background color
	* is set to -1 indicating that default drawing is turned off. */
//=============================================================================
void W3DGameWinDefaultDraw( GameWindow *window, WinInstanceData *instData )
{
	Real borderWidth = 1.0f;
	ICoord2D origin;
	ICoord2D size;
	W3DGameWindow *w3dWindow = (W3DGameWindow *)window;

	/** @todo NOTE that we're making a W3DGameWindow cast here, it seems
	logical because we are in a W3D draw function so it's reasonable to assume
	that we have a W3DGameWindow.  However, we may want to revisit this
	type of casting in the future, we have the same problems with the
	ObjectModules where we cast object modules for their individual methods.
	Also note that the other W3D implementations of GUI controls are making
	a similar cast for their device implementation functions */

	// get the window position in the screen coordinates
	w3dWindow->winGetScreenPosition( &origin.x, &origin.y );

	// get size of window
	w3dWindow->winGetSize( &size.x, &size.y );

	// image drawing vs color drawing
	if( BitIsSet( window->winGetStatus(), WIN_STATUS_IMAGE ) )
	{
		const Image *image;

		// get image
		if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
			image = window->winGetDisabledImage( 0 );
		else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
			image = window->winGetHiliteImage( 0 );
		else
			image = window->winGetEnabledImage( 0 );

		if( image )
		{
			ICoord2D start, end;

			start.x = origin.x + instData->m_imageOffset.x;
			start.y = origin.y + instData->m_imageOffset.y;
			end.x = start.x + size.x;
			end.y = start.y + size.y;
			const Bool isBackground = isFullscreenBackground( origin, size );
			const Bool isOwn = (coversInterface( origin, size ) && drawOwnBackground( image )) || drawOwnLogo( image, origin, size );
			if( !isOwn && (!isBackground || !drawFramedBackground( image, start, end )) )
			{
				TheWindowManager->winDrawImage( image, start.x, start.y, end.x, end.y );
				if( isBackground )
					drawBackgroundSides( image, start, end );
			}

		}

	}
	else
	{
		if( isFullscreenBackground( origin, size ) )
		{
			origin.x = 0;
			size.x = TheDisplay->getWidth();
		}

		Color color, borderColor;

		// get colors
		if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
		{

			color				= window->winGetDisabledColor( 0 );
			borderColor = window->winGetDisabledBorderColor( 0 );

		}
		else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
		{

			color				= window->winGetHiliteColor( 0 );
			borderColor = window->winGetHiliteBorderColor( 0 );

		}
		else
		{

			color				= window->winGetEnabledColor( 0 );
			borderColor = window->winGetEnabledBorderColor( 0 );

		}

		//
		// draw the border at the edges
		//
		if( borderColor != WIN_COLOR_UNDEFINED )
			TheWindowManager->winOpenRect( borderColor, borderWidth,
																		 origin.x, origin.y,
																		 origin.x + size.x, origin.y + size.y );

		// draw filled background
		if( color != WIN_COLOR_UNDEFINED )
			TheWindowManager->winFillRect( color, borderWidth,
																		 origin.x + borderWidth,
																		 origin.y + borderWidth,
																		 origin.x + size.x - borderWidth,
																		 origin.y + size.y - borderWidth );

	}

	// if we have a video buffer, draw the video buffer
	if ( instData->m_videoBuffer )
	{
		ICoord2D pos, size;
		window->winGetScreenPosition( &pos.x, &pos.y );
		window->winGetSize( &size.x, &size.y );

		TheDisplay->drawVideoBuffer( instData->m_videoBuffer, pos.x, pos.y, pos.x + size.x, pos.y + size.y );
	}

}

// W3DGameWindow::winDrawBorder ===============================================
//=============================================================================
void W3DGameWindow::winDrawBorder()
{
	Bool found = FALSE;
	Int originalX, originalY;
	Int x, y;
	Int width;
	Int i, bits;

/** @todo this WinDrawBorder is the old Nox function for drawing the borders
	* on various windows and controls.  We should derive classes of game
	* windows for the different GUI controls and move the specific pieces of
	* code that apply for those gadgets to those classes */

	// based on window class pass different regions to real draw

	winGetScreenPosition( &originalX, &originalY );

	for( i = 0; (i < (sizeof(UnsignedInt) * 8)) && (found == FALSE); i++ )
	{

		bits = (1 << i);

		if( m_instData.getStyle() & bits )
		{

			switch( m_instData.getStyle() & bits )
			{
				case GWS_CHECK_BOX:
					found = TRUE;
					break;

				case GWS_ENTRY_FIELD:
				{
//					EntryData *e = (EntryData *)m_userData;
					width = m_size.x;

					x = originalX;
					y = originalY;

					// Calculate space for Label
					if( m_instData.getTextLength() )
					{
						Int textWidth = 0;

						TheWindowManager->winGetTextSize( m_instData.getFont(),
																							m_instData.getText(),
																							&textWidth, nullptr, 0 );
						width -= textWidth + 6;
						x += textWidth + 6;

					}

/*
// Colin: The very notion of entry width makes no sense to me since
// we already have a gadget width, and the max characters for
// an entry box so I am removing this.
					// Adjust entry box if an entryWidth is provided
					if( (e->entryWidth > 0) && (width > e->entryWidth) )
					{
						width = e->entryWidth;
						x = originalX + (m_size.x - e->entryWidth);
					}
*/

					blitBorderRect( x, y, width, m_size.y );

					found = TRUE;
					break;
				}

				// Sliders may need a bar for the button
				// it is assumed that the smaller size component (width, height)
				// is the axis of the slider
				case GWS_VERT_SLIDER:
				case GWS_HORZ_SLIDER:
//					blitBorderLine( originalX, originalY, window->size.x, window->size.y );

					found = TRUE;
					break;

				case GWS_SCROLL_LISTBOX:
				{
					ListboxData *list = (ListboxData *)m_userData;
					Int sliderAdjustment = 0;
					Int labelAdjustment = 0;

					if( list->scrollBar )
					{
						GameWindow *child = list->slider->winGetChild();
						ICoord2D size;

						child->winGetSize( &size.x, &size.y );
						sliderAdjustment = size.y;

					}

					if( m_instData.getTextLength() )
						labelAdjustment = 4;

					blitBorderRect( (originalX - 3),
													(originalY - (3 + labelAdjustment)),
													(m_size.x + 3 - sliderAdjustment),
													(m_size.y + 6) );

					found = TRUE;
					break;
				}

				case GWS_RADIO_BUTTON:
				case GWS_STATIC_TEXT:
				case GWS_PROGRESS_BAR:
				case GWS_PUSH_BUTTON:
				case GWS_USER_WINDOW:
				case GWS_TAB_CONTROL:
					blitBorderRect( originalX, originalY, m_size.x, m_size.y );

					found = TRUE;
					break;

			}

		}

	}

}

// W3DGameWindow::winSetFont ==================================================
/** Set the font for a window */
//=============================================================================
void W3DGameWindow::winSetFont( GameFont *font )
{

	if (font == nullptr)
		return;

	// extending functionality
	GameWindow::winSetFont( font );

	// assign font to text renderer
	m_textRenderer.Set_Font( static_cast<FontCharsClass *>(font->fontData) );

	// this is a visual change
	m_needPolyDraw = TRUE;

}

// W3DGameWindow::winSetText ==================================================
/** Set the text for window */
//=============================================================================
Int W3DGameWindow::winSetText( UnicodeString newText )
{

	// extending functionality
	GameWindow::winSetText( newText );

	// rebuild the sentence in our text renderer
	m_textRenderer.Build_Sentence( m_instData.getText().str(),nullptr, nullptr );

	// this is a visual change
	m_needPolyDraw = TRUE;

	return WIN_ERR_OK;

}

// W3DGameWindow::winSetPosition ==============================================
/** Set window position */
//=============================================================================
Int W3DGameWindow::winSetPosition( Int x, Int y )
{
	ICoord2D prevPos;

	// get previous position
	prevPos.x = m_region.lo.x;
	prevPos.y = m_region.lo.y;

	// extending functionality
	GameWindow::winSetPosition( x, y );

	// update any text position change
	m_textPos.x += m_region.lo.x - prevPos.x;
	m_textPos.y += m_region.lo.y - prevPos.y;
	m_newTextPos = TRUE;

	return WIN_ERR_OK;

}

// W3DGameWindow::getTextSize =================================================
/** Get the size of the text in our inst data */
//=============================================================================
void W3DGameWindow::getTextSize( Int *width, Int *height )
{
	Vector2 extents = m_textRenderer.Get_Text_Extents( m_instData.getText().str() );

	if( width )
		*width = extents.X;
	if( height )
		*height = extents.Y;

}

// W3DGameWindow::getTextLoc ==================================================
// Set our text rendering location */
//=============================================================================
void W3DGameWindow::setTextLoc( Int x, Int y )
{

	if( m_textPos.x != x )
	{

		m_textPos.x = x;
		m_newTextPos = TRUE;

	}
	if( m_textPos.y != y )
	{

		m_textPos.y = y;
		m_newTextPos = TRUE;

	}

}

// W3DGameWindow::drawText ====================================================
/** Draw the text in our 2d sentence renderer */
//=============================================================================
void W3DGameWindow::drawText( Color color )
{
	Bool needDraw = FALSE;

	// if new text pos we need to redraw
	if( m_newTextPos )
	{

		m_newTextPos = FALSE;
		needDraw = TRUE;

	}

	// if color switch, set new color
	if( m_currTextColor != color )
	{

		m_currTextColor = color;
		needDraw = TRUE;

	}

	// draw the quads if needed
	if( needDraw || m_needPolyDraw )
	{
		UnsignedInt outline = TheWindowManager->winMakeColor( 0, 0, 0, 255 );

		m_textRenderer.Reset_Polys();
		m_textRenderer.Set_Location( Vector2( m_textPos.x + 1, m_textPos.y + 1 ) );
		m_textRenderer.Draw_Sentence( outline );

		m_textRenderer.Set_Location( Vector2( m_textPos.x, m_textPos.y ) );
		m_textRenderer.Draw_Sentence( m_currTextColor );

		m_needPolyDraw = FALSE;

	}

	// do the render
	m_textRenderer.Render();

}

