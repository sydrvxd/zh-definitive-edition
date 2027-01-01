// Definitive Edition: Place of the control bar on displays that are wider than 4:3.
//
// Windows and pictures of the bar are designed for 800x600. On a wide display the bar reaches from edge to edge without being
// stretched: the block with the minimap grows and stands at the left edge, the commands and the money stay in the middle of the
// display, and the block with the portrait stands at the right edge. The frame between them is continued with an even piece of
// itself. On narrower displays, or when the undistorted interface is switched off, everything is placed like in the original.

#pragma once

#include "Lib/BaseType.h"

class ControlBarSchemeImage;
class GameWindow;

namespace ControlBarLayout
{
	Bool isWide();
	IRegion2D place( const ICoord2D &upperLeft, const ICoord2D &lowerRight, const ICoord2D &creationRes ); ///< Pixels of the display for a part of the bar
	void spread( GameWindow *bar ); ///< Moves the windows of a bar that was just loaded
	void moveBesideMinimap( GameWindow *window ); ///< For windows right above the bar, which the grown minimap would cover
	Int getLoweredPosition( Int defaultPosition ); ///< Upper edge of the bar when the player has lowered it
	void draw( const ControlBarSchemeImage &part, const Coord2D &scale, const ICoord2D &offset, const ICoord2D &creationRes );
}
