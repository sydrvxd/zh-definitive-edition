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

// FILE: W3DRadar.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, January 2002
// Desc:   W3D radar implementation, this has the necessary device dependent drawing
//				 necessary for the radar
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "Common/AudioEventRTS.h"
#include "Common/Debug.h"
#include "Common/GlobalData.h"
#include "Common/GameUtility.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"

#include "GameLogic/TerrainLogic.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

#include "GameClient/Color.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindow.h"
#include "GameClient/Image.h"
#include "GameClient/TerrainVisual.h"
#include "GameClient/Water.h"
#include "W3DDevice/Common/W3DRadar.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "WW3D2/texture.h"
#include "WW3D2/Renderer.h"
#include "WWMath/vector2i.h"

#include <algorithm>
#include <cmath>



// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
enum { OVERLAY_REFRESH_RATE = 6 };  ///< over updates once this many frames

// Definitive Edition: The fog is drawn with twice the resolution of the cells.
enum { SHROUD_TEXTURE_SIZE = RADAR_CELL_WIDTH * 2 };
const Real SHROUD_CHANGE_TIME = 350.0f; ///< time in milliseconds until a change of the fog is shown completely
enum { BLIP_TEXTURE_SIZE = 64 }; ///< two marks side by side, each with up to half of this size

//-------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
static WW3DFormat findFormat(const WW3DFormat formats[], WW3DFormat fallback = WW3D_FORMAT_X8R8G8B8)
{
	for( Int i = 0; formats[ i ] != WW3D_FORMAT_UNKNOWN; i++ )
	{

		if( Renderer::Supports_Texture_Format( formats[ i ] ) )
		{

			return formats[ i ];

		}

	}
	// GeneralsX @bugfix W3DRadar: When DXVK/MoltenVK caps query returns no supported
	// format (e.g. CheckDeviceFormat fails on macOS for R8G8B8/R5G6B5), fall back to 
	// the provided fallback which is guaranteed to be supported on any modern Vulkan-capable GPU. 
	// Without this, texture creation silently produces a null D3D texture and crashes later in buildTerrainTexture.
#if !defined(_WIN32)
	fprintf(stderr, "W3DRadar: findFormat: no supported format found in caps query - falling back to %d\n", fallback);
	fflush(stderr);
#endif
	DEBUG_CRASH(("WW3DRadar: No appropriate texture format") );
	return fallback;
}

//-------------------------------------------------------------------------------------------------
/** Find the texture format we're going to use for the radar.  The texture format must
	* be supported by the hardware.  The "more preferred" formats appear at the top of
	* the format tables in order from most preferred to least preferred */
//-------------------------------------------------------------------------------------------------
void W3DRadar::initializeTextureFormats()
{
	const WW3DFormat terrainFormats[] =
	{
		WW3D_FORMAT_X8R8G8B8, // Definitive Edition: always 32 bit
		WW3D_FORMAT_A8R8G8B8,
		WW3D_FORMAT_UNKNOWN				// keep this one last
	};
	const WW3DFormat overlayFormats[] =
	{
		WW3D_FORMAT_A8R8G8B8,
		WW3D_FORMAT_UNKNOWN				// keep this one last
	};
	const WW3DFormat shroudFormats[] =
	{
		WW3D_FORMAT_A8R8G8B8,
		WW3D_FORMAT_UNKNOWN				// keep this one last
	};

	// find a format for the terrain texture
	m_terrainTextureFormat = findFormat(terrainFormats, WW3D_FORMAT_X8R8G8B8);

	// find a format for the overlay texture
	m_overlayTextureFormat = findFormat(overlayFormats, WW3D_FORMAT_A8R8G8B8);

	// find a format for the shroud texture
	m_shroudTextureFormat = findFormat(shroudFormats, WW3D_FORMAT_A8R8G8B8);

}

//-------------------------------------------------------------------------------------------------
/** Delete resources used specifically in this W3D radar implementation */
//-------------------------------------------------------------------------------------------------
void W3DRadar::deleteResources()
{

	//
	// delete terrain resources used
	//
	if( m_terrainTexture )
		m_terrainTexture->Release_Ref();
	m_terrainTexture = nullptr;

	deleteInstance(m_terrainImage);
	m_terrainImage = nullptr;

	//
	// delete overlay resources used
	//
	if( m_blipTexture )
		m_blipTexture->Release_Ref();
	m_blipTexture = nullptr;

	for( Int i = 0; i < 2; i++ )
	{
		deleteInstance(m_blipImage[ i ]);
		m_blipImage[ i ] = nullptr;
	}

	//
	// delete shroud resources used
	//
	if( m_shroudTexture )
		m_shroudTexture->Release_Ref();
	m_shroudTexture = nullptr;

	deleteInstance(m_shroudImage);
	m_shroudImage = nullptr;

}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: Convert a point of the world to its place on the screen, without rounding. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::worldToPixel( const Coord3D &world, Int pixelX, Int pixelY, Int width, Int height, Coord2D *pixel ) const
{
	pixel->x = pixelX + world.x / m_mapExtent.width() * width;
	// note the "inverted" y here to orient the way our world looks with +x=right and -y=down
	pixel->y = pixelY + (1.0f - world.y / m_mapExtent.height()) * height;
}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: Draw the part of a line that lies in the given area. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawSmoothLine( const Coord2D &from, const Coord2D &to, const IRegion2D &clip, Real width, Color color1, Color color2 )
{
	const Real dx = to.x - from.x, dy = to.y - from.y;
	const Real change[ 4 ] = { -dx, dx, -dy, dy };
	const Real room[ 4 ] = { from.x - clip.lo.x, clip.hi.x - from.x, from.y - clip.lo.y, clip.hi.y - from.y };
	Real start = 0.0f, end = 1.0f;
	for( Int i = 0; i < 4; i++ )
	{
		if( change[ i ] == 0.0f )
		{
			if( room[ i ] < 0.0f )
				return;
		}
		else if( change[ i ] < 0.0f )
			start = std::max( start, room[ i ] / change[ i ] );
		else
			end = std::min( end, room[ i ] / change[ i ] );
	}
	if( start >= end )
		return;

	const auto mix = [ color1, color2 ]( Real t ) {
		Color result = 0;
		for( Int shift = 0; shift < 32; shift += 8 )
			result |= (Color)( ((color1 >> shift) & 255) * (1.0f - t) + ((color2 >> shift) & 255) * t + 0.5f ) << shift;
		return result;
	};
	Coord2D a, b;
	a.x = from.x + dx * start;
	a.y = from.y + dy * start;
	b.x = from.x + dx * end;
	b.y = from.y + dy * end;
	static_cast<W3DDisplay *>( TheDisplay )->drawSmoothLine( a, b, width, mix( start ), mix( end ) );
}

//-------------------------------------------------------------------------------------------------
/** Draw a hero icon at a position, given radar box upper left location and dimensions.  */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawHeroIcon( Int pixelX, Int pixelY, Int width, Int height, const Coord3D *pos )
{
	// get the hero icon image
	static const Image *image = (Image *)TheMappedImageCollection->findImageByName("HeroReticle");
	if (image != nullptr)
	{
		// Definitive Edition: in the exact place, and as large in relation to the map as in the original resolution
		Coord2D center;
		worldToPixel( *pos, pixelX, pixelY, width, height, &center );
		const Real scale = std::max( 1.0f, TheDisplay->getHeight() / 600.0f );
		const Int iconWidth = REAL_TO_INT( image->getImageWidth() * scale + 0.5f );
		const Int iconHeight = REAL_TO_INT( image->getImageHeight() * scale + 0.5f );
		const Int x = REAL_TO_INT_FLOOR( center.x - iconWidth * 0.5f + 0.5f );
		const Int y = REAL_TO_INT_FLOOR( center.y - iconHeight * 0.5f + 0.5f );

		// draw the icon
		TheDisplay->drawImage( image, x, y, x + iconWidth, y + iconHeight );
	}
}

//-------------------------------------------------------------------------------------------------
/** Draw a "box" into the texture passed in that represents the viewable area for
	* the tactical display into the game world */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawViewBox( Int pixelX, Int pixelY, Int width, Int height )
{
	const Color topColor = GameMakeColor( 225, 225, 0, 255 );
	const Color bottomColor = GameMakeColor( 158, 158, 0, 255 );
	const Real lineWidth = std::max( 1.0f, TheDisplay->getHeight() / 850.0f );

	//
	// setup the clipping region ... note that this clipping region is not over just the
	// radar image area ... it's in the WHOLE window available for the radar
	//
	IRegion2D clipRegion;
	ICoord2D radarWindowSize, radarWindowScreenPos;
	m_radarWindow->winGetSize( &radarWindowSize.x, &radarWindowSize.y );
	m_radarWindow->winGetScreenPosition( &radarWindowScreenPos.x, &radarWindowScreenPos.y );
	clipRegion.lo.x = radarWindowScreenPos.x;
	clipRegion.lo.y = radarWindowScreenPos.y;
	clipRegion.hi.x = radarWindowScreenPos.x + radarWindowSize.x;
	clipRegion.hi.y = radarWindowScreenPos.y + radarWindowSize.y;

	// Get the 4 points of the view corners in the 3D world at the average Z height in the map
	//
	//  0-------1
	//   \     /
	//    3---2
	// Definitive Edition: Without rounding to the cells of the map the box moves evenly, so it can be made every time.
	Coord3D world[ 4 ];
	Coord2D corner[ 4 ];
	if( TheTacticalView->getScreenCornerWorldPointsAtZ(&world[0], &world[1], &world[2], &world[3], getTerrainAverageZ()) == PlaneClass::NO_INTERSECTION )
		return;
	for( Int i = 0; i < 4; i++ )
		worldToPixel( world[ i ], pixelX, pixelY, width, height, &corner[ i ] );

	drawSmoothLine( corner[ 0 ], corner[ 1 ], clipRegion, lineWidth, topColor, topColor );
	drawSmoothLine( corner[ 1 ], corner[ 2 ], clipRegion, lineWidth, topColor, bottomColor );
	drawSmoothLine( corner[ 2 ], corner[ 3 ], clipRegion, lineWidth, bottomColor, bottomColor );
	drawSmoothLine( corner[ 3 ], corner[ 0 ], clipRegion, lineWidth, bottomColor, topColor );
}

// ------------------------------------------------------------------------------------------------
/** The spinning triangle that gets smaller, with the colors and times of the original.
	* Definitive Edition: with soft lines and a faint pulsing glow. */
// ------------------------------------------------------------------------------------------------
void W3DRadar::drawEventMarker( Int pixelX, Int pixelY, Int width, Int height, const RadarEvent &event, Real maxSize, Real turns )
{
	const Real TIME_FROM_FULL_SIZE_TO_SMALL_SIZE = static_cast<float>(LOGICFRAMES_PER_SECOND) * 1.5f;
	const Real minSize = 6.0f;
	const UnsignedInt currentFrame = TheGameLogic->getFrame();
	const Real progress = (currentFrame - event.createFrame) / TIME_FROM_FULL_SIZE_TO_SMALL_SIZE;

	// it is largest when it starts and smallest at the end, in cells of the radar
	const Real cell = std::max( width / static_cast<float>(RADAR_CELL_WIDTH), height / static_cast<float>(RADAR_CELL_HEIGHT) );
	const Real size = std::max( minSize, maxSize * (1.0f - progress) ) * cell;

	IRegion2D clipRegion;
	clipRegion.lo.x = pixelX;
	clipRegion.lo.y = pixelY;
	clipRegion.hi.x = pixelX + width;
	clipRegion.hi.y = pixelY + height;

	Coord2D corner[ 3 ];
	for( Int i = 0; i < 3; i++ )
	{
		const Real angle = i * 2.0f * PI / 3.0f - turns * 2.0f * PI * progress;
		corner[ i ].x = pixelX + (event.radarLoc.x + 0.5f) * width / static_cast<float>(RADAR_CELL_WIDTH) + std::cos( angle ) * size;
		corner[ i ].y = pixelY + height - (event.radarLoc.y + 0.5f) * height / static_cast<float>(RADAR_CELL_HEIGHT) - std::sin( angle ) * size;
	}

	//
	// when we're at our smallest size we will start to fade the alpha away to transparent
	// so that at our lifetime frame we are completely gone
	//
	Real visible = 1.0f;
	if( currentFrame > event.fadeFrame && event.dieFrame > event.fadeFrame )
		visible = std::clamp( 1.0f - (Real)(currentFrame - event.fadeFrame) / (Real)(event.dieFrame - event.fadeFrame), 0.0f, 1.0f );
	const auto color = [ visible ]( const RGBAColorInt &c, Real strength ) {
		return GameMakeColor( c.red, c.green, c.blue, REAL_TO_INT( c.alpha * visible * strength ) );
	};

	const Real lineWidth = std::max( 1.0f, TheDisplay->getHeight() / 850.0f );
	const Real glow = 0.20f + 0.15f * std::sin( timeGetTime() * 0.0075f );
	for( Int i = 0; i < 3; i++ )
	{
		drawSmoothLine( corner[ i ], corner[ (i + 1) % 3 ], clipRegion, lineWidth * 3.0f, color( event.color1, glow ), color( event.color2, glow ) );
		drawSmoothLine( corner[ i ], corner[ (i + 1) % 3 ], clipRegion, lineWidth, color( event.color1, 1.0f ), color( event.color2, 1.0f ) );
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void W3DRadar::drawSingleBeaconEvent( Int pixelX, Int pixelY, Int width, Int height, Int index )
{
	drawEventMarker( pixelX, pixelY, width, height, m_event[ index ], RADAR_CELL_WIDTH / 10.0f, -1.0f );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void W3DRadar::drawSingleGenericEvent( Int pixelX, Int pixelY, Int width, Int height, Int index )
{
	drawEventMarker( pixelX, pixelY, width, height, m_event[ index ], RADAR_CELL_WIDTH / 2.0f, 1.0f );
}

//-------------------------------------------------------------------------------------------------
/** Draw all the radar events */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawEvents( Int pixelX, Int pixelY, Int width, Int height )
{
	Int i;

	for( i = 0;  i < MAX_RADAR_EVENTS; i++ )
	{

		// only 'active' events actually have something to draw
		if( m_event[ i ].active == TRUE && m_event[ i ].type != RADAR_EVENT_FAKE )
		{

			// if we haven't played the sound for this event, do it now that we can see it
			if( m_event[ i ].soundPlayed == FALSE && m_event[i].type != RADAR_EVENT_BEACON_PULSE )
			{
				static AudioEventRTS eventSound("RadarEvent");
				TheAudio->addAudioEvent( &eventSound );

			}

			m_event[ i ].soundPlayed = TRUE;

			if ( m_event[ i ].type == RADAR_EVENT_BEACON_PULSE )
				drawSingleBeaconEvent( pixelX, pixelY, width, height, i );
			else
				drawSingleGenericEvent( pixelX, pixelY, width, height, i );

		}

	}

}


//-------------------------------------------------------------------------------------------------
/** Draw all the radar icons */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawIcons( Int pixelX, Int pixelY, Int width, Int height )
{
	Player *player = rts::getObservedOrLocalPlayer();
	for (RadarObject *heroObj = m_localObjectList; heroObj; heroObj = heroObj->friend_getNext())
	{
		const Object *obj = heroObj->friend_getObject();

		if (!obj->isHero())
			continue;

		if (!canRenderObject(heroObj, player))
			continue;

		drawHeroIcon(pixelX, pixelY, width, height, obj->getPosition());
	}
}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: Remember what has to be drawn for the objects. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::updateBlips()
{
	m_blips.clear();
	addBlips( m_objectList );
	addBlips( m_localObjectList );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
Bool W3DRadar::canRenderObject( const RadarObject *rObj, const Player *localPlayer )
{
	if (rObj->isTemporarilyHidden())
	{
		return false;
	}

	const Int playerIndex = localPlayer->getPlayerIndex();
	const Object *obj = rObj->friend_getObject();

	//
	// check for shrouded status
	// if object is fogged or shrouded, don't render it
	//
	if (obj->getShroudedStatus(playerIndex) > OBJECTSHROUD_PARTIAL_CLEAR)
	{
		return false;
	}

	//
	// objects with a local only unit priority will only appear on the radar if they
	// are controlled by the local player, or if the local player is an observer (cause
	// they are godlike and can see everything)
	//
	if (obj->getRadarPriority() == RADAR_PRIORITY_LOCAL_UNIT_ONLY &&
		obj->getControllingPlayer() != localPlayer &&
		localPlayer->isPlayerActive() )
	{
		return false;
	}

	//
	// ML-- What the heck is this? local-only and neutral-observer-viewed units are stealthy?? Since when?
	// Now it twinkles for any stealthed object, whether locally controlled or neutral-observer-viewed
	//
	if (TheControlBar->getCurrentlyViewedPlayerRelationship(obj->getTeam()) == ENEMIES &&
		obj->testStatus( OBJECT_STATUS_STEALTHED ) &&
		!obj->testStatus( OBJECT_STATUS_DETECTED ) &&
		!obj->testStatus( OBJECT_STATUS_DISGUISED ) )
	{
		return false;
	}

	return true;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DRadar::addBlips( const RadarObject *listHead )
{
	const Player *player = rts::getObservedOrLocalPlayer();

	for( const RadarObject *rObj = listHead; rObj; rObj = rObj->friend_getNext() )
	{
		if (!canRenderObject(rObj, player))
			continue;

		const Object *obj = rObj->friend_getObject();
		const Coord3D *pos = obj->getPosition();

		Blip blip;
		blip.x = pos->x / m_mapExtent.width();
		blip.y = pos->y / m_mapExtent.height();
		if( blip.x < 0.0f || blip.y < 0.0f || blip.x >= 1.0f || blip.y >= 1.0f )
			continue;
		blip.color = rObj->getColor();
		blip.structure = obj->isKindOf( KINDOF_STRUCTURE );
		blip.stealthed = obj->testStatus( OBJECT_STATUS_STEALTHED );
		m_blips.push_back( blip );
	}
}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: The marks for the objects are as large as in the original, two cells of the radar. They are drawn
	* pixel by pixel, therefore they are sharp: buildings as squares, everything else with round corners. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::drawBlips( Int pixelX, Int pixelY, Int width, Int height )
{
	const Real cell = std::max( width / static_cast<float>(RADAR_CELL_WIDTH), height / static_cast<float>(RADAR_CELL_HEIGHT) );
	const Int size = std::clamp( REAL_TO_INT( cell * 2.0f + 0.5f ) + 2, 4, BLIP_TEXTURE_SIZE / 2 ); // with the dark rim
	if( m_blipSize != size )
	{
		SurfaceClass *surface = m_blipTexture->Get_Surface_Level();
		if( surface == nullptr )
			return;
		int pitch = 0;
		char *bits = (char *)surface->Lock( &pitch );
		for( Int y = 0; bits != nullptr && y < BLIP_TEXTURE_SIZE; y++ )
			for( Int x = 0; x < BLIP_TEXTURE_SIZE; x++ )
			{
				const Int structure = x / (BLIP_TEXTURE_SIZE / 2), column = x % (BLIP_TEXTURE_SIZE / 2);
				UnsignedInt pixel = 0;
				if( column < size && y < size )
				{
					// distance from the edge of a square with round corners
					const Real half = size * 0.5f, radius = structure ? 0.0f : half * 0.7f;
					const Real dx = std::fabs( column + 0.5f - half ) - (half - radius), dy = std::fabs( y + 0.5f - half ) - (half - radius);
					const Real outside = std::sqrt( sqr( std::max( dx, 0.0f ) ) + sqr( std::max( dy, 0.0f ) ) ) + std::min( std::max( dx, dy ), 0.0f );
					const Real inside = radius - outside;
					const Real covered = std::clamp( inside + 0.5f, 0.0f, 1.0f ), bright = std::clamp( inside - 0.5f, 0.0f, 1.0f );
					// light falls from the upper left, only just visible
					const Real light = 1.0f - 0.22f * (column + y) / (2.0f * (size - 1));
					const UnsignedInt value = (UnsignedInt)( bright * light * 255.0f + 0.5f );
					pixel = (UnsignedInt)( (0.65f + 0.35f * bright) * covered * 255.0f + 0.5f ) << 24 | value << 16 | value << 8 | value;
				}
				((UnsignedInt *)(bits + y * pitch))[ x ] = pixel;
			}
		surface->Unlock();
		REF_PTR_RELEASE(surface);
		for( Int i = 0; i < 2; i++ )
		{
			Region2D uv;
			uv.lo.x = i * 0.5f;
			uv.lo.y = 0.0f;
			uv.hi.x = uv.lo.x + size / static_cast<float>(BLIP_TEXTURE_SIZE);
			uv.hi.y = size / static_cast<float>(BLIP_TEXTURE_SIZE);
			m_blipImage[ i ]->setUV( &uv );
		}
		m_blipSize = size;
	}

	const Bool batch = !TheDisplay->isBatching();
	if( batch )
		TheDisplay->beginBatch();
	for( const Blip &blip : m_blips )
	{
		Color color = blip.color;

		// Now it twinkles for any stealthed object, whether locally controlled or neutral-observer-viewed
		if( blip.stealthed )
		{
			UnsignedByte r, g, b, a;
			GameGetColorComponents( color, &r, &g, &b, &a );

			const UnsignedInt framesForTransition = LOGICFRAMES_PER_SECOND;
			const UnsignedByte minAlpha = 32;

			// Definitive Edition: fades in and out evenly, once a second like before
			const Real alphaScale = INT_TO_REAL(TheGameLogic->getFrame() % framesForTransition) / (framesForTransition / 2.0f);
			a = REAL_TO_UNSIGNEDBYTE( std::fabs( alphaScale - 1.0f ) * (255.0f - minAlpha) + minAlpha );
			color = GameMakeColor( r, g, b, a );
		}

		const Int x = std::clamp<Int>( REAL_TO_INT_FLOOR( pixelX + blip.x * width - size * 0.5f + 0.5f ), pixelX, pixelX + width - size );
		const Int y = std::clamp<Int>( REAL_TO_INT_FLOOR( pixelY + (1.0f - blip.y) * height - size * 0.5f + 0.5f ), pixelY, pixelY + height - size );
		TheDisplay->drawImage( m_blipImage[ blip.structure ? 1 : 0 ], x, y, x + size, y + size, color );
	}
	if( batch )
		TheDisplay->endBatch();
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS /////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DRadar::W3DRadar()
{

	m_terrainTextureFormat = WW3D_FORMAT_UNKNOWN;
	m_terrainImage = nullptr;
	m_terrainTexture = nullptr;

	m_overlayTextureFormat = WW3D_FORMAT_UNKNOWN;
	m_blipImage[ 0 ] = m_blipImage[ 1 ] = nullptr;
	m_blipTexture = nullptr;
	m_blipSize = 0;

	m_shroudTextureFormat = WW3D_FORMAT_UNKNOWN;
	m_shroudImage = nullptr;
	m_shroudTexture = nullptr;
	m_shroudCells.assign( RADAR_CELL_WIDTH * RADAR_CELL_HEIGHT, 0 );
	m_shroudShown.assign( RADAR_CELL_WIDTH * RADAR_CELL_HEIGHT, 0.0f );
	m_shroudTime = 0;
	m_shroudMoving = TRUE;
	m_shroudJump = TRUE;

	m_paintTerrain = FALSE;
	m_terrainSize.x = m_terrainSize.y = 0;

	m_lastOverlayRefreshFrame = 0xffffffffu;

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DRadar::~W3DRadar()
{

	// delete resources used for the W3D radar
	deleteResources();

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DRadar::xfer( Xfer *xfer )
{
	Radar::xfer(xfer);
}

//-------------------------------------------------------------------------------------------------
/** Radar initialization */
//-------------------------------------------------------------------------------------------------
void W3DRadar::init()
{
	// extending functionality
	Radar::init();

	// gather specific texture format information
	initializeTextureFormats();

	const auto createTexture = []( Int size, WW3DFormat format ) {
		TextureClass *texture = MSGNEW("TextureClass") TextureClass( size, size, format, MIP_LEVELS_1 );
		DEBUG_ASSERTCRASH( texture, ("W3DRadar: Unable to allocate texture") );
		texture->Get_Filter().Set_U_Addr_Mode( TextureFilterClass::TEXTURE_ADDRESS_CLAMP );
		texture->Get_Filter().Set_V_Addr_Mode( TextureFilterClass::TEXTURE_ADDRESS_CLAMP );
		return texture;
	};
	//
	// create images used for rendering and set them up with the textures
	// note the UV coords change it from (0,0) in the upper left
	// to (0,0) in the lower left cause that's how we are initially oriented in the
	// world (positive X to the right and positive Y up)
	//
	const auto createImage = []( TextureClass *texture, Int textureSize ) {
		Image *image = newInstance(Image);
		ICoord2D size;
		Region2D uv;
		uv.lo.x = 0.0f;
		uv.lo.y = 1.0f;
		uv.hi.x = 1.0f;
		uv.hi.y = 0.0f;
		image->setStatus( IMAGE_STATUS_RAW_TEXTURE );
		image->setRawTextureData( texture );
		image->setUV( &uv );
		image->setTextureWidth( textureSize );
		image->setTextureHeight( textureSize );
		size.x = textureSize;
		size.y = textureSize;
		image->setImageSize( &size );
		return image;
	};

	m_terrainTexture = createTexture( W3DRadarPicture::SIZE, m_terrainTextureFormat );
	m_blipTexture = createTexture( BLIP_TEXTURE_SIZE, m_overlayTextureFormat );
	m_shroudTexture = createTexture( SHROUD_TEXTURE_SIZE, m_shroudTextureFormat );
	m_terrainImage = createImage( m_terrainTexture, W3DRadarPicture::SIZE );
	m_shroudImage = createImage( m_shroudTexture, SHROUD_TEXTURE_SIZE );
	for( Int i = 0; i < 2; i++ )
		m_blipImage[ i ] = createImage( m_blipTexture, BLIP_TEXTURE_SIZE );
	m_blipSize = 0;

}

//-------------------------------------------------------------------------------------------------
/** Reset the radar to the initial empty state ready for new data */
//-------------------------------------------------------------------------------------------------
void W3DRadar::reset()
{

	// extending functionality, call base class
	Radar::reset();

	// clear our texture data, but do not delete the resources
	SurfaceClass *surface;

	surface = m_terrainTexture->Get_Surface_Level();
	if( surface )
	{
		surface->Clear();
		REF_PTR_RELEASE(surface);
	}

	m_blips.clear();
	m_paintTerrain = FALSE;
	m_terrainSize.x = m_terrainSize.y = 0;

	// don't call Clear(); that wips to transparent. do this instead.
	//gs Dude, it's called CLEARshroud.  It needs to clear the shroud.
	clearShroud();
	m_lastOverlayRefreshFrame = 0xffffffffu;

}

//-------------------------------------------------------------------------------------------------
/** Update */
//-------------------------------------------------------------------------------------------------
void W3DRadar::update()
{

	// extend base class
	Radar::update();

	// GeneralsX @performance Mr. Meeseeks 24/12/2026 Refresh radar overlay texture pre-pass and at most once per game frame.
	if (TheGameClient && rts::localPlayerHasRadar())
	{
		const UnsignedInt curFrame = TheGameClient->getFrame();
		if (m_lastOverlayRefreshFrame == 0xffffffffu ||
			(curFrame != m_lastOverlayRefreshFrame && (curFrame % OVERLAY_REFRESH_RATE) == 0))
		{
			updateBlips();
			m_lastOverlayRefreshFrame = curFrame;
		}
	}

	// Definitive Edition: Paint the map in the first frame of the game, so that it is ready when the player gets a radar.
	if (m_paintTerrain && TheGameLogic->isInGame())
		updateTerrainTexture( m_terrainSize.x, m_terrainSize.y );

}

//-------------------------------------------------------------------------------------------------
/** Reset the radar for the new map data being given to it */
//-------------------------------------------------------------------------------------------------
void W3DRadar::newMap( TerrainLogic *terrain )
{

	//
	// extending functionality, call the base class ... this will cause a reset of the
	// system which will clear out our textures but not free them
	//
	Radar::newMap( terrain );

	// sanity
	if( terrain == nullptr )
		return;

	// build terrain texture
	m_paintTerrain = TRUE;
	m_lastOverlayRefreshFrame = 0xffffffffu;

}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: Paint the map again if it has changed, and bring it to the size it is drawn with. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::updateTerrainTexture( Int width, Int height )
{
	if( m_paintTerrain && TheTerrainLogic != nullptr )
	{
		const UnsignedInt start = timeGetTime();
		m_picture.paint( TheTerrainLogic, m_mapExtent, getTerrainAverageZ() );
		fprintf( stderr, "INFO: minimap painted in %u ms\n", timeGetTime() - start );
		m_paintTerrain = FALSE;
		m_terrainSize.x = m_terrainSize.y = 0;
	}
	width = std::min<Int>( width, W3DRadarPicture::SIZE );
	height = std::min<Int>( height, W3DRadarPicture::SIZE );
	if( width <= 0 || height <= 0 || !m_picture.isPainted() || (m_terrainSize.x == width && m_terrainSize.y == height) )
		return;

	SurfaceClass *surface = m_terrainTexture->Get_Surface_Level();
	if( surface == nullptr )
		return;
	int pitch = 0;
	if( UnsignedInt *bits = (UnsignedInt *)(void *)surface->Lock( &pitch ) )
	{
		m_picture.write( bits, pitch, width, height );
		m_terrainSize.x = width;
		m_terrainSize.y = height;
	}
	surface->Unlock();
	REF_PTR_RELEASE(surface);

	Region2D uv;
	uv.lo.x = 0.0f;
	uv.lo.y = height / static_cast<float>(W3DRadarPicture::SIZE);
	uv.hi.x = width / static_cast<float>(W3DRadarPicture::SIZE);
	uv.hi.y = 0.0f;
	m_terrainImage->setUV( &uv );
}

// ------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DRadar::clearShroud()
{
#if ENABLE_CONFIGURABLE_SHROUD
	if (!TheGlobalData->m_shroudOn)
		return;
#endif

	// fill to clear, shroud will make black.  Don't want to make something black that logic can't clear
	std::fill( m_shroudCells.begin(), m_shroudCells.end(), (UnsignedByte)0 );
	m_shroudMoving = TRUE;
	m_shroudJump = TRUE; // whatever comes now is a new map
}

// ------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DRadar::setShroudLevel(Int shroudX, Int shroudY, CellShroudStatus setting)
{
#if ENABLE_CONFIGURABLE_SHROUD
	if (!TheGlobalData->m_shroudOn)
		return;
#endif

	W3DShroud* shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
	if (!shroud)
		return;

	Int mapMinX = shroudX * shroud->getCellWidth();
	Int mapMinY = shroudY * shroud->getCellHeight();
	Int mapMaxX = (shroudX+1) * shroud->getCellWidth();
	Int mapMaxY = (shroudY+1) * shroud->getCellHeight();

	ICoord2D radarPoint;
	Coord3D worldPoint;

	worldPoint.x = mapMinX;
	worldPoint.y = mapMinY;
	worldToRadar( &worldPoint, &radarPoint );
	const Int radarMinX = radarPoint.x;
	const Int radarMinY = radarPoint.y;

	worldPoint.x = mapMaxX;
	worldPoint.y = mapMaxY;
	worldToRadar( &worldPoint, &radarPoint );
	const Int radarMaxX = radarPoint.x;
	const Int radarMaxY = radarPoint.y;

	// Int radarMinX = REAL_TO_INT_FLOOR(mapMinX / getXSample());
	// Int radarMinY = REAL_TO_INT_FLOOR(mapMinY / getYSample());
	// Int radarMaxX = REAL_TO_INT_CEIL(mapMaxX / getXSample());
	// Int radarMaxY = REAL_TO_INT_CEIL(mapMaxY / getYSample());

	//Logic is saying shroud.  We can add alpha levels here in client if needed.
	// W3DShroud is a 0-255 alpha byte.  Logic shroud is a double reference count.
	Int alpha;
	if( setting == CELLSHROUD_SHROUDED )
		alpha = 255;
	else if( setting == CELLSHROUD_FOGGED )
		alpha = 127;///< @todo placeholder to get feedback on logic work while graphic side being decided
	else
		alpha = 0;

	for( Int y = std::max( radarMinY, 0 ); y <= radarMaxY && y < RADAR_CELL_HEIGHT; ++y )
	{
		for( Int x = std::max( radarMinX, 0 ); x <= radarMaxX && x < RADAR_CELL_WIDTH; ++x )
		{
			m_shroudCells[ y * RADAR_CELL_WIDTH + x ] = (UnsignedByte)alpha;
		}
	}
	m_shroudMoving = TRUE;
}

// Definitive Edition: The cells are only collected, updateShroudTexture brings them to the texture once for each picture.
void W3DRadar::beginSetShroudLevel()
{
}

void W3DRadar::endSetShroudLevel()
{
}

//-------------------------------------------------------------------------------------------------
/** Definitive Edition: Bring the fog to the texture. The edges are soft and a change is shown within a short time. */
//-------------------------------------------------------------------------------------------------
void W3DRadar::updateShroudTexture()
{
	const UnsignedInt now = timeGetTime();
	const UnsignedInt passed = now - m_shroudTime;
	if( !m_shroudMoving || (passed < 30 && !m_shroudJump) )
		return;
	m_shroudTime = now;

	enum { CELLS = RADAR_CELL_WIDTH, SIZE = SHROUD_TEXTURE_SIZE };
	const Real step = m_shroudJump ? 255.0f : 255.0f * std::min( passed, 100u ) / SHROUD_CHANGE_TIME;
	m_shroudJump = FALSE;
	m_shroudMoving = FALSE;
	for( size_t i = 0; i < m_shroudShown.size(); ++i )
	{
		const Real target = m_shroudCells[ i ];
		if( m_shroudShown[ i ] == target )
			continue;
		m_shroudShown[ i ] = m_shroudShown[ i ] < target ? std::min( m_shroudShown[ i ] + step, target ) : std::max( m_shroudShown[ i ] - step, target );
		m_shroudMoving = m_shroudMoving || m_shroudShown[ i ] != target;
	}

	// a soft filter first along the lines, then across them and at the same time to twice the size
	static Real lines[ CELLS ][ SIZE ];
	static const Real weights[ 2 ][ 6 ] = { { 0.006f, 0.077f, 0.308f, 0.406f, 0.177f, 0.026f }, { 0.026f, 0.177f, 0.406f, 0.308f, 0.077f, 0.006f } };
	for( Int y = 0; y < CELLS; ++y )
		for( Int x = 0; x < SIZE; ++x )
		{
			Real sum = 0.0f;
			for( Int i = 0; i < 6; ++i )
				sum += m_shroudShown[ y * CELLS + std::clamp( x / 2 - 3 + (x & 1) + i, 0, CELLS - 1 ) ] * weights[ x & 1 ][ i ];
			lines[ y ][ x ] = sum;
		}

	SurfaceClass *surface = m_shroudTexture->Get_Surface_Level();
	if( surface == nullptr )
		return;
	int pitch = 0;
	char *bits = (char *)surface->Lock( &pitch );
	for( Int y = 0; bits != nullptr && y < SIZE; ++y )
	{
		const Real *source[ 6 ];
		for( Int i = 0; i < 6; ++i )
			source[ i ] = lines[ std::clamp( y / 2 - 3 + (y & 1) + i, 0, CELLS - 1 ) ];
		UnsignedInt *dest = (UnsignedInt *)(bits + y * pitch);
		for( Int x = 0; x < SIZE; ++x )
		{
			Real sum = 0.5f;
			for( Int i = 0; i < 6; ++i )
				sum += source[ i ][ x ] * weights[ y & 1 ][ i ];
			dest[ x ] = (UnsignedInt)std::min( sum, 255.0f ) << 24;
		}
	}
	surface->Unlock();
	REF_PTR_RELEASE(surface);
}

//-------------------------------------------------------------------------------------------------
/** Actually draw the radar at the screen coordinates provided
	* NOTE about how drawing works: The radar images are computed at samples across the
	* map and are built into a "square" texture area.  At the time of drawing and computing
	* radar<->world coords we consider the "ratio" of width to height of the map dimensions
	* so that when we draw we preserve the aspect ratio of the map and don't squish it in
	* any direction that would cause the map to be distorted.  Extra blank space is drawn
	* around the radar images to keep the whole radar area covered when the map displayed
	* is "long" or "tall" */
//-------------------------------------------------------------------------------------------------
void W3DRadar::draw( Int pixelX, Int pixelY, Int width, Int height )
{
	// if the local player does not have a radar then we can't draw anything
	if( !rts::localPlayerHasRadar() )
		return;

	//
	// given a upper left corner at pixelX|Y and a width and height to draw into, figure out
	// where we should start and end the image so that the final drawn image has the
	// same ratio as the map and isn't stretched or distorted
	//
	ICoord2D ul, lr;
	findDrawPositions( pixelX, pixelY, width, height, &ul, &lr );

	Int scaledWidth = lr.x - ul.x;
	Int scaledHeight = lr.y - ul.y;

	// draw black border areas where we need map
	Color fillColor = GameMakeColor( 0, 0, 0, 255 );
	Color lineColor = GameMakeColor( 50, 50, 50, 255 );
	const Int edge = (Int)TheDisplay->getThinLineWidth(); // Definitive Edition: the bars reach the map, the control bar shone through a gap
	if( m_mapExtent.width()/width >= m_mapExtent.height()/height )
	{

		// draw horizontal bars at top and bottom
		TheDisplay->drawFillRect( pixelX, pixelY, width, ul.y - pixelY, fillColor );
		TheDisplay->drawFillRect( pixelX, lr.y, width, pixelY + height - lr.y, fillColor );
		if( ul.y - pixelY > edge )
			TheDisplay->drawFillRect( pixelX, ul.y - edge, width, edge, lineColor );
		if( pixelY + height - lr.y > edge )
			TheDisplay->drawFillRect( pixelX, lr.y, width, edge, lineColor );

	}
	else
	{

		// draw vertical bars to the left and right
		TheDisplay->drawFillRect( pixelX, pixelY, ul.x - pixelX, height, fillColor );
		TheDisplay->drawFillRect( lr.x, pixelY, pixelX + width - lr.x, height, fillColor );
		if( ul.x - pixelX > edge )
			TheDisplay->drawFillRect( ul.x - edge, pixelY, edge, height, lineColor );
		if( pixelX + width - lr.x > edge )
			TheDisplay->drawFillRect( lr.x, pixelY, edge, height, lineColor );

	}

	// draw the terrain texture
	updateTerrainTexture( scaledWidth, scaledHeight );
	TheDisplay->drawImage( m_terrainImage, ul.x, ul.y, lr.x, lr.y );

	// refresh the objects only as fallback if draw runs before any update
	if (m_lastOverlayRefreshFrame == 0xffffffffu)
	{
		updateBlips();
		m_lastOverlayRefreshFrame = TheGameClient ? TheGameClient->getFrame() : 0u;
	}

	// draw the objects
	drawBlips( ul.x, ul.y, scaledWidth, scaledHeight );

	// draw the shroud image
#if ENABLE_CONFIGURABLE_SHROUD
	if( TheGlobalData->m_shroudOn )
#else
	if (true)
#endif
	{
		updateShroudTexture();
		TheDisplay->drawImage( m_shroudImage, ul.x, ul.y, lr.x, lr.y );
	}

	// draw any icons
	drawIcons( ul.x, ul.y, scaledWidth, scaledHeight );

	// draw any radar events
	drawEvents( ul.x, ul.y, scaledWidth, scaledHeight );

	// draw the view region on top of the radar
	drawViewBox( ul.x, ul.y, scaledWidth, scaledHeight );

}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void W3DRadar::refreshTerrain( TerrainLogic *terrain )
{

	// extend base class
	Radar::refreshTerrain( terrain );

	// rebuild the entire terrain texture
	m_paintTerrain = TRUE;

}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void W3DRadar::refreshObjects()
{
	if constexpr (OVERLAY_REFRESH_RATE > 1)
	{
		updateBlips();
		m_lastOverlayRefreshFrame = TheGameClient ? TheGameClient->getFrame() : 0u;
	}
}


///The following is an "archive" of an attempt to foil the mapshroud hack... saved for later, since it is too close to release to try it


/*
 *
	void W3DRadar::renderObjectList( const RadarObject *listHead, TextureClass *texture )
{

	// sanity
	if( listHead == nullptr || texture == nullptr )
		return;

	// get surface for texture to render into
	SurfaceClass *surface = texture->Get_Surface_Level();

	// loop through all objects and draw
	ICoord2D radarPoint;

	Player *player = rts::getObservedOrLocalPlayer();
	const Int playerIndex = player->getPlayerIndex();

	UnsignedByte minAlpha = 8;

	int pitch;
	void *pBits = surface->Lock(&pitch);
	const unsigned int bytesPerPixel = surface->Get_Bytes_Per_Pixel();

	for( const RadarObject *rObj = listHead; rObj; rObj = rObj->friend_getNext() )
	{
    UnsignedByte h = (UnsignedByte)(rObj->isTemporarilyHidden());
    if ( h )
			continue;

    UnsignedByte a = 0;

		// get object
		const Object *obj = rObj->friend_getObject();
		UnsignedByte r = 1;   // all decoys

		// get the color we're going to draw in
		UnsignedInt c = 0xfe000000;// this is a decoy
    c |= (UnsignedInt)( obj->testStatus( OBJECT_STATUS_STEALTHED ) );//so is this

		// check for shrouded status
		UnsignedByte k =  (UnsignedByte)(obj->getShroudedStatus(playerIndex) > OBJECTSHROUD_PARTIAL_CLEAR);
    if ( k || a)
			continue;	//object is fogged or shrouded, don't render it.

 		//
 		// objects with a local only unit priority will only appear on the radar if they
 		// are controlled by the local player, or if the local player is an observer (cause
		// they are godlike and can see everything)
 		//
 		if( obj->getRadarPriority() == RADAR_PRIORITY_LOCAL_UNIT_ONLY &&
				obj->getControllingPlayer() != player &&
				player->isPlayerActive() )
 			continue;

    UnsignedByte g = c|a;
    UnsignedByte b = h|a;
		// get object position
		const Coord3D *pos = obj->getPosition();

		// compute object position as a radar blip
		radarPoint.x = pos->x / (m_mapExtent.width() / RADAR_CELL_WIDTH);
		radarPoint.y = pos->y / (m_mapExtent.height() / RADAR_CELL_HEIGHT);


		const UnsignedInt framesForTransition = LOGICFRAMES_PER_SECOND;



		// adjust the alpha for stealth units so they "fade/blink" on the radar for the controller
		// if( obj->getRadarPriority() == RADAR_PRIORITY_LOCAL_UNIT_ONLY )
		// ML-- What the heck is this? local-only and neutral-observier-viewed units are stealthy?? Since when?
		// Now it twinkles for any stealthed object, whether locally controlled or neutral-observier-viewed
    c = rObj->getColor();

		if( g & r )
		{
		  Real alphaScale = INT_TO_REAL(TheGameLogic->getFrame() % framesForTransition) / (framesForTransition * 0.5f);
      minAlpha <<= 2; // decoy

 			if ( ( obj->isLocallyControlled() == (Bool)a ) && // another decoy, comparing the return of this non-inline with a local
        !obj->testStatus( OBJECT_STATUS_DISGUISED ) &&
        !obj->testStatus( OBJECT_STATUS_DETECTED ) &&
        ++a != 0 && // The trick is that this increment does not occur unless all three above conditions are true
        minAlpha == 32 &&  // tricksy hobbit decoy
        c != 0 )        // ditto
      {
        g = (UnsignedByte)(rObj->getColor());
        continue;
      }

      a |= k | b;
			GameGetColorComponentsWithCheatSpy( c, &r, &g, &b, &a );//this function does not touch the low order bit in 'a'


			if( alphaScale > 0.0f )
				a = REAL_TO_UNSIGNEDBYTE( ((alphaScale - 1.0f) * (255.0f - minAlpha)) + minAlpha );
			else
				a = REAL_TO_UNSIGNEDBYTE( (alphaScale * (255.0f - minAlpha)) + minAlpha );
			c = GameMakeColor( r, g, b, a );

		}




		// draw the blip, but make sure the points are legal
		if( legalRadarPoint( radarPoint.x, radarPoint.y ) )
			surface->Draw_Pixel( radarPoint.x, radarPoint.y, c, bytesPerPixel, pBits, pitch );

		radarPoint.x++;
		if( legalRadarPoint( radarPoint.x, radarPoint.y ) )
			surface->Draw_Pixel( radarPoint.x, radarPoint.y, c, bytesPerPixel, pBits, pitch );

		radarPoint.y++;
		if( legalRadarPoint( radarPoint.x, radarPoint.y ) )
			surface->Draw_Pixel( radarPoint.x, radarPoint.y, c, bytesPerPixel, pBits, pitch );

		radarPoint.x--;
		if( legalRadarPoint( radarPoint.x, radarPoint.y ) )
			surface->Draw_Pixel( radarPoint.x, radarPoint.y, c, bytesPerPixel, pBits, pitch );




	}

	surface->Unlock();
	REF_PTR_RELEASE(surface);

}


 *
 */
