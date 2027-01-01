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


// FILE: W3DPushButton.cpp ////////////////////////////////////////////////////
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
// File name: W3DPushButton.cpp
//
// Created:   Colin Day, June 2001
//
// Desc:			W3D implementation for the push button control element
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include <stdlib.h>
#include <map>
#include <string>
#include <tuple>

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "GameClient/Gadget.h"
#include "GameClient/GameWindowGlobal.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/GameFont.h"
#include "W3DDevice/GameClient/W3DGameWindow.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DGadget.h"




// DEFINES ////////////////////////////////////////////////////////////////////

// PRIVATE TYPES //////////////////////////////////////////////////////////////

// PRIVATE DATA ///////////////////////////////////////////////////////////////

// PUBLIC DATA ////////////////////////////////////////////////////////////////

// PRIVATE PROTOTYPES /////////////////////////////////////////////////////////

void W3DGadgetPushButtonImageDrawThree(GameWindow *window, WinInstanceData *instData );
void W3DGadgetPushButtonImageDrawOne(GameWindow *window, WinInstanceData *instData );

// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////

// updateButtonLife ===========================================================
/** Definitive Edition: Small life of the buttons. The original pictures for the mouse over a button, for a pushed one and for a
	* flashing one do not appear and disappear at once, they fade within a moment. A pushed button is shown at once. Has no
	* influence on the input, a click counts in the same moment as always. */
//=============================================================================
const ButtonLife &updateButtonLife( GameWindow *window, WinInstanceData *instData )
{
	ButtonLife &life = instData->m_life;
	const UnsignedInt now = timeGetTime();
	const UnsignedInt passed = now - life.time;
	const Image *image = GadgetButtonGetEnabledImage( window );
	if( passed == 0 && life.image == image )
		return life; // drawn twice in one picture

	const Bool enabled = BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED );
	const Bool selected = BitIsSet( instData->getState(), WIN_STATE_SELECTED );
	const Real hover = enabled && !selected && BitIsSet( instData->getState(), WIN_STATE_HILITED ) ? 1.0f : 0.0f;
	const Real push = enabled && selected ? 1.0f : 0.0f;
	const Real flash = BitIsSet( window->winGetStatus(), WIN_STATUS_FLASHING ) ? 1.0f : 0.0f;
	const PushButtonData *data = (const PushButtonData *)window->winGetUserData();

	if( life.time == 0 || passed > 300 || life.image != image )
	{
		// it was hidden or belongs to something else now
		life = ButtonLife();
		life.hover = hover;
		life.push = push;
		life.flash = flash;
		life.image = image;
	}
	else
	{
		const auto fade = [passed]( Real &value, Real wanted, Real in, Real out )
		{
			value = wanted > value ? std::min( wanted, value + passed / in ) : std::max( wanted, value - passed / out );
		};
		fade( life.hover, hover, 90.0f, 160.0f );
		fade( life.push, push, 1.0f, 140.0f );
		fade( life.flash, flash, 120.0f, 220.0f );
		fade( life.ready, 0.0f, 1.0f, 900.0f );
	}
	if( data && data->drawClock != NO_CLOCK )
	{
		life.clockPercent = data->percentClock;
		life.clockTime = now;
	}
	else if( life.clockTime != 0 && now - life.clockTime > 150 )
	{
		if( life.clockPercent >= 95 && enabled ) // it was nearly finished, so it is ready now and was not cancelled
			life.ready = 1.0f;
		life.clockTime = 0;
	}
	life.time = now;
	return life;
}

// drawFaded ==================================================================
//=============================================================================
static void drawFaded( const Image *image, const ICoord2D &start, const ICoord2D &size, Real alpha )
{
	if( image && alpha > 0.0f )
		TheDisplay->drawImage( image, start.x, start.y, start.x + size.x, start.y + size.y, GameMakeColor( 255, 255, 255, (Int)(std::min( alpha, 1.0f ) * 255.0f + 0.5f) ) );
}

// fitButtonText ==============================================================
/** Definitive Edition: A long word, mostly in German, does not fit on the button and its two lines touched the frame. Such a text
	* gets a smaller font, so that it stays on one line. The size is only searched once for each text. */
//=============================================================================
static void fitButtonText( DisplayString *text, GameFont *font, const ICoord2D &size )
{
	typedef std::tuple<std::wstring, std::string, Int, Int> Key;
	static std::map<Key, Int> found;

	const Key key( text->getText().str(), font->nameString.str(), font->pointSize, size.x );
	std::map<Key, Int>::const_iterator it = found.find( key );
	if( it == found.end() )
	{
		const Int room = size.x - TheDisplay->getUILayoutPixels( 6 );
		Int points = font->pointSize, width, height;
		text->setFont( font );
		text->getSize( &width, &height );
		if( height > font->height * 3 / 2 )
		{
			// leave it as it is when even a much smaller font does not help
			for( Int smaller = font->pointSize - 1; smaller >= font->pointSize * 6 / 10 && smaller > 0; --smaller )
			{
				GameFont *other = TheFontLibrary->getFont( font->nameString, smaller, font->bold );
				if( other == nullptr )
					break;
				text->setFont( other );
				text->getSize( &width, &height );
				if( height <= other->height * 3 / 2 && width <= room )
				{
					points = smaller;
					break;
				}
			}
		}
		if( found.size() > 1000 )
			found.clear(); // texts that change all the time
		it = found.insert( std::make_pair( key, points ) ).first;
	}

	if( it->second != font->pointSize )
	{
		if( GameFont *other = TheFontLibrary->getFont( font->nameString, it->second, font->bold ) )
			font = other;
	}
	if( text->getFont() != font )
		text->setFont( font );
}


// drawButtonText =============================================================
/** Draw button text to the screen */
//=============================================================================
static void drawButtonText( GameWindow *window, WinInstanceData *instData )
{
	ICoord2D origin, size, textPos;
	Int width, height;
	Color textColor, dropColor;
	DisplayString *text = instData->getTextDisplayString();

	// sanity
	if( text == nullptr || text->getTextLength() == 0 )
		return;

	// get window position and size
	window->winGetScreenPosition( &origin.x, &origin.y );
	window->winGetSize( &size.x, &size.y );

	// set whether or not we center the wrapped text
	text->setWordWrapCentered( BitIsSet( instData->getStatus(), WIN_STATUS_WRAP_CENTERED ));
	text->setWordWrap(size.x);
	// get the right text color
	if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
	{
		textColor = window->winGetDisabledTextColor();
		dropColor = window->winGetDisabledTextBorderColor();
	}
	else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
	{
		textColor = window->winGetHiliteTextColor();
		dropColor = window->winGetHiliteTextBorderColor();
	}
	else
	{
		textColor = window->winGetEnabledTextColor();
		dropColor = window->winGetEnabledTextBorderColor();
	}

	// set our font to that of our parent if not the same
	if( window->winGetFont() != nullptr && !BitIsSet( window->winGetStatus(), WIN_STATUS_SHORTCUT_BUTTON ) && !BitIsSet( instData->getStatus(), WIN_STATUS_WRAP_CENTERED ) )
		fitButtonText( text, window->winGetFont(), size );
	else if( text->getFont() != window->winGetFont() )
		text->setFont( window->winGetFont() );

	// get text size
	text->getSize( &width, &height );

	// where to draw
	if( BitIsSet( window->winGetStatus(), WIN_STATUS_SHORTCUT_BUTTON ) )
	{
		// Oh god... this is a total hack for shortcut buttons to handle rendering text top left corner...
		textPos.x = origin.x + 2;
		textPos.y = origin.y + 0;
	}
	else
	{
		textPos.x = origin.x + (size.x / 2) - (width / 2);
		textPos.y = origin.y + (size.y / 2) - (height / 2);
	}

	// draw it
	text->draw( textPos.x, textPos.y, textColor, dropColor );

}

///////////////////////////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// W3DGadgetPushButtonDraw ====================================================
/** Draw colored pushbutton using standard graphics */
//=============================================================================
void W3DGadgetPushButtonDraw( GameWindow *window, WinInstanceData *instData )
{
	Color color, border;
	ICoord2D origin, size, start, end;

	// get window position and size
	window->winGetScreenPosition( &origin.x, &origin.y );
	window->winGetSize( &size.x, &size.y );

	//
	// get pointer to image we want to draw depending on our state,
	// see GadgetPushButton.h for info
	//
	if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			color			= GadgetButtonGetDisabledSelectedColor( window );
			border		= GadgetButtonGetDisabledSelectedBorderColor( window );
		}
		else
		{
			color			= GadgetButtonGetDisabledColor( window );
			border		= GadgetButtonGetDisabledBorderColor( window );
		}

	}
	else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			color			= GadgetButtonGetHiliteSelectedColor( window );
			border		= GadgetButtonGetHiliteSelectedBorderColor( window );
		}
		else
		{
			color			= GadgetButtonGetHiliteColor( window );
			border		= GadgetButtonGetHiliteBorderColor( window );
		}

	}
	else
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			color			= GadgetButtonGetEnabledSelectedColor( window );
			border		= GadgetButtonGetEnabledSelectedBorderColor( window );
		}
		else
		{
			color			= GadgetButtonGetEnabledColor( window );
			border		= GadgetButtonGetEnabledBorderColor( window );
		}

	}

	// compute draw position
	start.x = origin.x;
	start.y = origin.y;
	end.x = start.x + size.x;
	end.y = start.y + size.y;

	// box and border
	if( border != WIN_COLOR_UNDEFINED )
	{

		TheWindowManager->winOpenRect( border, WIN_DRAW_LINE_WIDTH,
																	 start.x, start.y, end.x, end.y );

	}

	if( color != WIN_COLOR_UNDEFINED )
	{

		// draw inside border
		start.x++;
		start.y++;
		end.x--;
		end.y--;
		TheWindowManager->winFillRect( color, WIN_DRAW_LINE_WIDTH,
																	 start.x, start.y, end.x, end.y );

	}

	// draw the button text
	if( instData->getTextLength() )
		drawButtonText( window, instData );

	// if we have a video buffer, draw the video buffer
	if ( instData->m_videoBuffer )
	{
		TheDisplay->drawVideoBuffer( instData->m_videoBuffer, origin.x, origin.y, origin.x + size.x, origin.y + size.y );
	}

	PushButtonData *pData = (PushButtonData *)window->winGetUserData();
	if( pData )
	{
		if( pData->overlayImage )
		{
			//Render the overlay image now.
			TheDisplay->drawImage( pData->overlayImage, origin.x, origin.y, origin.x + size.x, origin.y + size.y );
		}

		if( pData->drawClock )
		{
			if( pData->drawClock == NORMAL_CLOCK )
			{
				TheDisplay->drawRectClock(origin.x, origin.y, size.x, size.y, pData->percentClock,pData->colorClock);
			}
			else if( pData->drawClock == INVERSE_CLOCK )
			{
				TheDisplay->drawRemainingRectClock( origin.x, origin.y, size.x, size.y, pData->percentClock,pData->colorClock );
			}
			pData->drawClock = NO_CLOCK;
			window->winSetUserData(pData);
		}

		if( pData->drawBorder && pData->colorBorder != GAME_COLOR_UNDEFINED )
		{
			TheDisplay->drawOpenRect(origin.x -1, origin.y - 1, size.x + 2, size.y + 2, TheDisplay->getThinLineWidth(), pData->colorBorder);
		}
	}

}




// W3DGadgetPushButtonImageDraw ===============================================
/** Draw pushbutton with user supplied images */
//=============================================================================
void W3DGadgetPushButtonImageDraw( GameWindow *window,
																	 WinInstanceData *instData )
{
	// if we return nullptr then we'll call the one picture drawing code, if we return a value
	// then we'll call the 3 picture drawing code
	if( GadgetButtonGetMiddleEnabledImage( window ) )
	{
		if( BitIsSet( instData->getState(), WIN_STATUS_USE_OVERLAY_STATES ) )
		{
			ICoord2D size, start;
			// get window position
			window->winGetScreenPosition( &start.x, &start.y );
			window->winGetSize( &size.x, &size.y );
			// offset position by image offset
			start.x += instData->m_imageOffset.x;
			start.y += instData->m_imageOffset.y;

			DEBUG_CRASH( ("Button at %d,%d is attempting to render with W3DGadgetPushButtonImageDrawThree(), but is using overlay states! Forcing the code to use W3DGadgetPushButtonImageDrawOne() instead.", start.x, start.y ) );
			W3DGadgetPushButtonImageDrawOne( window, instData );
		}
		else
		{
			W3DGadgetPushButtonImageDrawThree( window, instData );
		}
	}
	else
	{
		W3DGadgetPushButtonImageDrawOne( window, instData );
	}
}

void W3DGadgetPushButtonImageDrawOne( GameWindow *window,
																	 WinInstanceData *instData )
{
	const Image *image = nullptr;
	ICoord2D size, start, end;

	//
	// get pointer to image we want to draw depending on our state,
	// see GadgetPushButton.h for info
	//
	image = GadgetButtonGetEnabledImage( window );
	const ButtonLife &life = updateButtonLife( window, instData );
	const Image *fadedImage = nullptr; // Definitive Edition: picture for the mouse over the button that fades in or out

	if( !BitIsSet( window->winGetStatus(), WIN_STATUS_USE_OVERLAY_STATES ) )
	{
		//Certain buttons have the option to specify specific images for
		//altered states. If they do, then we won't render the auto-overlay versions.
		if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
		{

			if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
				image			= GadgetButtonGetDisabledSelectedImage( window );
			else
				image			= GadgetButtonGetDisabledImage( window );

		}
		else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
		{

			if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
				image			= GadgetButtonGetHiliteSelectedImage( window );
			else
				image			= GadgetButtonGetHiliteImage( window );

		}
		else
		{

			if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
				image			= GadgetButtonGetHiliteSelectedImage( window );
		}

		if( life.hover > 0.0f && life.hover < 1.0f && BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) && !BitIsSet( instData->getState(), WIN_STATE_SELECTED )
			&& GadgetButtonGetEnabledImage( window ) && GadgetButtonGetHiliteImage( window ) )
		{
			image = GadgetButtonGetEnabledImage( window );
			fadedImage = GadgetButtonGetHiliteImage( window );
		}
	}


	// draw the image
	if( image )
	{

		// get window position
		window->winGetScreenPosition( &start.x, &start.y );
		window->winGetSize( &size.x, &size.y );


		// offset position by image offset
		start.x += instData->m_imageOffset.x;
		start.y += instData->m_imageOffset.y;

		// find end point
		end.x = start.x + size.x;
		end.y = start.y + size.y;

		Display::DrawImageMode	drawMode=Display::DRAW_IMAGE_ALPHA;
		Int colorMultiplier = 0xffffffff;

		if(BitIsSet( window->winGetStatus(), WIN_STATUS_USE_OVERLAY_STATES ) )
		{
			//we're using a new drawing system which does "grayscale" disabled buttons using original color artwork.
			if( !BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) )
			{
				if( !BitIsSet( window->winGetStatus(), WIN_STATUS_NOT_READY ) )
				{
					//The button is disabled -- but if the button isn't "ready", we don't want to do this because
					//we want to show the button in color with just the clock overlay.
					if( !BitIsSet( window->winGetStatus(), WIN_STATUS_ALWAYS_COLOR ) )
					{
						drawMode=Display::DRAW_IMAGE_GRAYSCALE;
					}
					else
					{
						colorMultiplier = 0xff909090; //RGB values are 144/255 (90) -- Alpha is opaque (ff) --> ff909090;
					}
				}
			}
		}
		TheDisplay->drawImage( image, start.x, start.y, end.x, end.y, colorMultiplier, drawMode );
		drawFaded( fadedImage, start, size, life.hover );
	}

	// draw the button text
	if( instData->getTextLength() )
		drawButtonText( window, instData );

	// get window position
	window->winGetScreenPosition( &start.x, &start.y );
	window->winGetSize( &size.x, &size.y );


	// if we have a video buffer, draw the video buffer
	if ( instData->m_videoBuffer )
	{
		TheDisplay->drawVideoBuffer( instData->m_videoBuffer, start.x, start.y, start.x + size.x, start.y + size.y );
	}
	PushButtonData *pData = (PushButtonData *)window->winGetUserData();

	if( pData )
	{
		if( pData->overlayImage )
		{
			//Render the overlay image now.
			TheDisplay->drawImage( pData->overlayImage, start.x, start.y, start.x + size.x, start.y + size.y );
		}

		if( pData->drawClock )
		{
			if( pData->drawClock == NORMAL_CLOCK )
			{
				TheDisplay->drawRectClock(start.x, start.y, size.x, size.y, pData->percentClock,pData->colorClock);
			}
			else if( pData->drawClock == INVERSE_CLOCK )
			{
				TheDisplay->drawRemainingRectClock( start.x, start.y, size.x, size.y, pData->percentClock,pData->colorClock );
			}
			pData->drawClock = NO_CLOCK;
			window->winSetUserData(pData);
		}

		if( pData->drawBorder && pData->colorBorder != GAME_COLOR_UNDEFINED )
		{

			TheDisplay->drawOpenRect(start.x - 1, start.y - 1, size.x + 2, size.y + 2, TheDisplay->getThinLineWidth(), pData->colorBorder);

		}
	}

	//Now render overlays that pertain to the correct state.

	// Definitive Edition: They fade, see updateButtonLife. The pictures are those of the original.
	static const Image *pushedOverlayIcon	= TheMappedImageCollection->findImageByName( "Cameo_push" );
	static const Image *hilitedOverlayIcon = TheMappedImageCollection->findImageByName( "Cameo_hilited" );

	//Handle cameo flashing (let the flashing stack with overlay states)
	drawFaded( pushedOverlayIcon, start, size, life.flash );

	if( BitIsSet( window->winGetStatus(), WIN_STATUS_USE_OVERLAY_STATES ) && BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) )
	{
		//The button is pushed, hilited and pushed or a CHECK_LIKE button that is on.
		drawFaded( pushedOverlayIcon, start, size, life.push );
		//The button is hilited, or it has just become ready again.
		drawFaded( hilitedOverlayIcon, start, size, std::max( life.hover, life.ready ) );
	}
}


void W3DGadgetPushButtonImageDrawThree(GameWindow *window, WinInstanceData *instData )
{

	const Image *leftImage, *rightImage, *centerImage;
	ICoord2D origin, size, start, end;
	Int xOffset, yOffset;
	Int i;

	// get screen position and size
	window->winGetScreenPosition( &origin.x, &origin.y );
	window->winGetSize( &size.x, &size.y );

	// get image offset
	xOffset = instData->m_imageOffset.x;
	yOffset = instData->m_imageOffset.y;


	//
	// get pointer to image we want to draw depending on our state,
	// see GadgetPushButton.h for info
	//
	if( BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) == FALSE )
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			leftImage					= GadgetButtonGetLeftDisabledSelectedImage( window );
			rightImage				= GadgetButtonGetRightDisabledSelectedImage( window );
			centerImage				= GadgetButtonGetMiddleDisabledSelectedImage( window );
		}
		else
		{

			leftImage					= GadgetButtonGetLeftDisabledImage( window );
			rightImage				= GadgetButtonGetRightDisabledImage( window );
			centerImage				= GadgetButtonGetMiddleDisabledImage( window );

		}

	}
	else if( BitIsSet( instData->getState(), WIN_STATE_HILITED ) )
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			leftImage					= GadgetButtonGetLeftHiliteSelectedImage( window );
			rightImage				= GadgetButtonGetRightHiliteSelectedImage( window );
			centerImage				= GadgetButtonGetMiddleHiliteSelectedImage( window );
		}
		else
		{

			leftImage					= GadgetButtonGetLeftHiliteImage( window );
			rightImage				= GadgetButtonGetRightHiliteImage( window );
			centerImage				= GadgetButtonGetMiddleHiliteImage( window );

		}

	}
	else
	{

		if( BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
		{
			leftImage					= GadgetButtonGetLeftEnabledSelectedImage( window );
			rightImage				= GadgetButtonGetRightEnabledSelectedImage( window );
			centerImage				= GadgetButtonGetMiddleEnabledSelectedImage( window );
		}
		else
		{

			leftImage					= GadgetButtonGetLeftEnabledImage( window );
			rightImage				= GadgetButtonGetRightEnabledImage( window );
			centerImage				= GadgetButtonGetMiddleEnabledImage( window );

		}

	}

	// sanity, we need to have these images to make it look right
	if( leftImage == nullptr || rightImage == nullptr ||
			centerImage == nullptr )
		return;

	// Definitive Edition: the picture for the mouse over the button fades in and out over the normal one
	const Image *layerImages[ 2 ][ 3 ] = { { leftImage, rightImage, centerImage } };
	Int numLayers = 1;
	const Real hover = updateButtonLife( window, instData ).hover;
	if( hover > 0.0f && hover < 1.0f && BitIsSet( window->winGetStatus(), WIN_STATUS_ENABLED ) && !BitIsSet( instData->getState(), WIN_STATE_SELECTED ) )
	{
		const Image *normal[ 3 ] = { GadgetButtonGetLeftEnabledImage( window ), GadgetButtonGetRightEnabledImage( window ), GadgetButtonGetMiddleEnabledImage( window ) };
		const Image *hilite[ 3 ] = { GadgetButtonGetLeftHiliteImage( window ), GadgetButtonGetRightHiliteImage( window ), GadgetButtonGetMiddleHiliteImage( window ) };
		if( normal[ 0 ] && normal[ 1 ] && normal[ 2 ] && hilite[ 0 ] && hilite[ 1 ] && hilite[ 2 ] )
		{
			for( i = 0; i < 3; i++ )
			{
				layerImages[ 0 ][ i ] = normal[ i ];
				layerImages[ 1 ][ i ] = hilite[ i ];
			}
			numLayers = 2;
		}
	}
	for( Int layer = 0; layer < numLayers; layer++ )
	{
		leftImage = layerImages[ layer ][ 0 ];
		rightImage = layerImages[ layer ][ 1 ];
		centerImage = layerImages[ layer ][ 2 ];
		const Color layerColor = GameMakeColor( 255, 255, 255, layer == 0 ? 255 : (Int)(hover * 255.0f) );

		// get image sizes for the ends
		ICoord2D leftSize, rightSize;
		leftSize.x = TheDisplay->getUILayoutPixels(leftImage->getImageWidth());
		leftSize.y = TheDisplay->getUILayoutPixels(leftImage->getImageHeight());
		rightSize.x = TheDisplay->getUILayoutPixels(rightImage->getImageWidth());
		rightSize.y = TheDisplay->getUILayoutPixels(rightImage->getImageHeight());

		// get two key points used in the end drawing
		ICoord2D leftEnd, rightStart;
		leftEnd.x = origin.x + leftSize.x + xOffset;
		leftEnd.y = origin.y + size.y + yOffset;
		rightStart.x = origin.x + size.x - rightSize.x + xOffset;
		rightStart.y = origin.y + yOffset;

		// draw the center repeating bar
		Int centerWidth, pieces;

		// get width we have to draw our repeating center in
		centerWidth = rightStart.x - leftEnd.x;

		if( centerWidth <= 0)
		{
			// draw left end
			start.x = origin.x + xOffset;
			start.y = origin.y + yOffset;
			end.y = leftEnd.y;
			end.x = origin.x + xOffset + size.x/2;
			TheWindowManager->winDrawImage(leftImage, start.x, start.y, end.x, end.y, layerColor );

			// draw right end
			start.y = rightStart.y;
			start.x = end.x;
			end.x = origin.x + size.x;
			end.y = start.y + size.y;
			TheWindowManager->winDrawImage(rightImage, start.x, start.y, end.x, end.y, layerColor );
		}
		else
		{

			// how many whole repeating pieces will fit in that width
			pieces = centerWidth / TheDisplay->getUILayoutPixels(centerImage->getImageWidth());

			// draw the pieces
			start.x = leftEnd.x;
			start.y = origin.y + yOffset;
			end.y = start.y + size.y + yOffset; //TheDisplay->getUILayoutPixels(centerImage->getImageHeight()) + yOffset;
			for( i = 0; i < pieces; i++ )
			{

				end.x = start.x + TheDisplay->getUILayoutPixels(centerImage->getImageWidth());
				TheWindowManager->winDrawImage( centerImage,
																				start.x, start.y,
																				end.x, end.y, layerColor );
				start.x += TheDisplay->getUILayoutPixels(centerImage->getImageWidth());

			}

			// we will draw the image but clip the parts we don't want to show
			IRegion2D reg;
			reg.lo.x = start.x;
			reg.lo.y = start.y;
			reg.hi.x = rightStart.x;
			reg.hi.y = end.y;
			centerWidth = rightStart.x - start.x;
			if( centerWidth > 0)
			{
				TheDisplay->setClipRegion(&reg);
				end.x = start.x + TheDisplay->getUILayoutPixels(centerImage->getImageWidth());
				TheWindowManager->winDrawImage( centerImage,
																				start.x, start.y,
																				end.x, end.y, layerColor );
				TheDisplay->enableClipping(FALSE);
			}

			// draw left end
			start.x = origin.x + xOffset;
			start.y = origin.y + yOffset;
			end = leftEnd;
			TheWindowManager->winDrawImage(leftImage, start.x, start.y, end.x, end.y, layerColor );

			// draw right end
			start = rightStart;
			end.x = start.x + rightSize.x;
			end.y = start.y + size.y;
			TheWindowManager->winDrawImage(rightImage, start.x, start.y, end.x, end.y, layerColor );
		}
	}

	// draw the button text
	if( instData->getTextLength() )
		drawButtonText( window, instData );

	// get window position
	window->winGetScreenPosition( &start.x, &start.y );
	window->winGetSize( &size.x, &size.y );


	// if we have a video buffer, draw the video buffer
	if ( instData->m_videoBuffer )
	{
		TheDisplay->drawVideoBuffer( instData->m_videoBuffer, start.x, start.y, start.x + size.x, start.y + size.y );
	}
	PushButtonData *pData = (PushButtonData *)window->winGetUserData();

	if( pData )
	{
		if( pData->overlayImage )
		{
			//Render the overlay image now.
			TheDisplay->drawImage( pData->overlayImage, origin.x, origin.y, origin.x + size.x, origin.y + size.y );
		}

		if( pData->drawClock )
		{
			if( pData->drawClock == NORMAL_CLOCK )
			{
				TheDisplay->drawRectClock(start.x, start.y, size.x, size.y, pData->percentClock,pData->colorClock);
			}
			else if( pData->drawClock == INVERSE_CLOCK )
			{
				TheDisplay->drawRemainingRectClock( start.x, start.y, size.x, size.y, pData->percentClock,pData->colorClock );
			}
			pData->drawClock = NO_CLOCK;
			window->winSetUserData(pData);
		}

		if( pData->drawBorder && pData->colorBorder != GAME_COLOR_UNDEFINED )
		{
			TheDisplay->drawOpenRect(start.x - 1, start.y - 1, size.x + 2, size.y + 2, TheDisplay->getThinLineWidth(), pData->colorBorder);
		}
	}
}
