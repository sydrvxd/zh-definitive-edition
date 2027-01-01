// Definitive Edition: Place of the control bar on displays that are wider than 4:3. See ControlBarLayout.h.

#include "PreRTS.h"

#include "GameClient/ControlBarLayout.h"

#include "Common/INI.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/ControlBarScheme.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "GameClient/Image.h"

#include <algorithm>
#include <iterator>

namespace
{
// All numbers are places in the design of 800x600.
constexpr Real DESIGN_WIDTH = 800.0f;
constexpr Real DESIGN_HEIGHT = 600.0f;
constexpr Real MAP_BLOCK_GROWTH = 0.22f; // as much larger the minimap gets when there is enough room
constexpr Real MAP_BLOCK_ROOM = 0.8f; // part of the free room at the left that the minimap may take
constexpr Real MAP_BLOCK_RIGHT = 182.0f; // the frame between minimap and commands ends here
constexpr Real EVEN_LEFT = 268.0f, EVEN_RIGHT = 504.0f; // at these places the frame is even and can be continued
constexpr Real EVEN_LENGTH = 28.0f; // to the right of both places

// A part of the picture that belongs to the block with the minimap but reaches over the commands: the piece from x0 to x1 down to a
// lower edge that goes from y0 to y1. The commands begin below it at 'middle', or at the same edge.
struct Overhang { Real x0, x1, y0, y1, middle; };

struct Shape { const char *image; Real mapBlockRight; const Overhang *overhangs; Int count; };

constexpr Overhang CABLES_OF_THE_LAMP[] = { { 181, 199, 480, 480, 451 }, { 199, 204, 480, 451, 451 }, { 204, 217, 451, 451, 451 } };
constexpr Overhang TIP_OF_THE_SPIKE[] = { { 182, 199, 442, 428.5f, 0 } };

constexpr Shape SHAPES[] = {
	{ "InGameUIGLABase", 181, CABLES_OF_THE_LAMP, (Int)std::size(CABLES_OF_THE_LAMP) },
	{ "InGameUIChinaBase", 182, TIP_OF_THE_SPIKE, (Int)std::size(TIP_OF_THE_SPIKE) },
};
constexpr Shape PLAIN_SHAPE = { "", MAP_BLOCK_RIGHT, nullptr, 0 };

struct Layout
{
	Real scale; // pixels of the display for one unit of the design
	Real side; // free room at each side of the design, in units
	Real growth; // scale of the block with the minimap

	Real mapBlockShift() const { return MAP_BLOCK_RIGHT * (growth - 1.0f); }
	Real growX( Real x ) const { return x * growth; }
	Real growY( Real y ) const { return DESIGN_HEIGHT - (DESIGN_HEIGHT - y) * growth; }
};

Layout getLayout()
{
	Layout layout;
	layout.scale = (Real)TheDisplay->getHeight() / DESIGN_HEIGHT;
	layout.side = (Real)TheDisplay->getUILayoutOriginX() / layout.scale;
	layout.growth = 1.0f + std::min( MAP_BLOCK_GROWTH, layout.side * MAP_BLOCK_ROOM / MAP_BLOCK_RIGHT );
	return layout;
}

Int toPixel( Real value )
{
	return REAL_TO_INT_FLOOR( value + 0.5f );
}

struct Rect { Real x0, y0, x1, y1; };

Rect placeOnWideDisplay( const Layout &layout, Rect rect )
{
	const Real x = (rect.x0 + rect.x1) * 0.5f;
	const Real y = (rect.y0 + rect.y1) * 0.5f;
	const Real end = DESIGN_WIDTH + 2.0f * layout.side;

	if (rect.x0 < 20.0f && rect.x1 > DESIGN_WIDTH - 20.0f) // the ground of the whole bar
		return { 0.0f, rect.y0, end, rect.y1 };

	const Bool isLampBesideMap = x < 217.0f && y < 452.0f;
	if (x < MAP_BLOCK_RIGHT || isLampBesideMap)
		return { layout.growX( rect.x0 ), layout.growY( rect.y0 ), layout.growX( rect.x1 ), layout.growY( rect.y1 ) };

	Real shift0 = layout.side, shift1 = layout.side;
	if (rect.x0 < EVEN_LEFT && rect.x1 > EVEN_RIGHT) // the power bar gets as long as its frame
	{
		shift0 = layout.mapBlockShift();
		shift1 = 2.0f * layout.side;
	}
	else if (x < EVEN_LEFT)
		shift0 = shift1 = layout.mapBlockShift();
	else if (x > EVEN_RIGHT)
		shift0 = shift1 = 2.0f * layout.side;
	return { rect.x0 + shift0, rect.y0, rect.x1 + shift1, rect.y1 };
}

// Draws pieces of one picture. The picture is always drawn whole and cut at the edges of the piece, so that all pieces are made from
// the same copy and fit together without a seam.
class PieceDrawer
{
public:
	PieceDrawer( const ControlBarSchemeImage &part, const Layout &layout, const ICoord2D &offset ) : m_part( part ), m_layout( layout ), m_offset( offset ) {}
	~PieceDrawer() { TheDisplay->enableClipping( FALSE ); }

	/// From x0 to x1 of the design, below 'top', moved to the right by 'shift'
	void drawMoved( Real x0, Real x1, Real top, Real shift ) const
	{
		drawCut( { x0 + shift, top, x1 + shift, DESIGN_HEIGHT },
			{ m_part.m_position.x + shift, (Real)m_part.m_position.y, m_part.m_position.x + m_part.m_size.x + shift, (Real)(m_part.m_position.y + m_part.m_size.y) } );
	}

	/// From x0 to x1 of the design, above 'bottom', as a part of the grown block with the minimap
	void drawGrown( Real x0, Real x1, Real bottom ) const
	{
		drawCut( { m_layout.growX( x0 ), m_layout.growY( 0.0f ), m_layout.growX( x1 ), m_layout.growY( bottom ) },
			{ m_layout.growX( m_part.m_position.x ), m_layout.growY( m_part.m_position.y ),
				m_layout.growX( m_part.m_position.x + m_part.m_size.x ), m_layout.growY( m_part.m_position.y + m_part.m_size.y ) } );
	}

	/// Continues the frame from x0 to x1 of the display with the even piece that begins at 'even'. Every second piece is
	/// mirrored, so that each one ends where the next begins, and the last one ends where it all began.
	void drawContinued( Real even, Real x0, Real x1 ) const
	{
		const Int pairs = REAL_TO_INT_CEIL( (x1 - x0) / (2.0f * EVEN_LENGTH) );
		if (pairs <= 0)
			return;
		const Real length = (x1 - x0) / (2.0f * pairs);
		for (Int i = 0; i < pairs; ++i)
		{
			const Real x = x0 + 2.0f * length * i;
			drawMoved( even, even + length, 0.0f, x - even );
			drawMirrored( even, even + length, x + length );
		}
	}

private:
	/// From x0 to x1 of the design with left and right swapped, beginning at 'to' of the display
	void drawMirrored( Real x0, Real x1, Real to ) const
	{
		const Real right = to + x1 - m_part.m_position.x;
		drawCut( { to, 0.0f, to + x1 - x0, DESIGN_HEIGHT },
			{ right - m_part.m_size.x, (Real)m_part.m_position.y, right, (Real)(m_part.m_position.y + m_part.m_size.y) }, Display::DRAW_IMAGE_MIRRORED );
	}

	void drawCut( const Rect &cut, const Rect &picture, Display::DrawImageMode mode = Display::DRAW_IMAGE_ALPHA ) const
	{
		IRegion2D region;
		region.lo.x = toPixel( cut.x0 * m_layout.scale ) + m_offset.x;
		region.lo.y = toPixel( cut.y0 * m_layout.scale ) + m_offset.y;
		region.hi.x = toPixel( cut.x1 * m_layout.scale ) + m_offset.x;
		region.hi.y = toPixel( cut.y1 * m_layout.scale ) + m_offset.y;
		TheDisplay->setClipRegion( &region );

		// The size does not depend on the place, otherwise the pieces would be scaled differently by one pixel.
		const Int left = toPixel( picture.x0 * m_layout.scale ) + m_offset.x;
		const Int top = toPixel( picture.y0 * m_layout.scale ) + m_offset.y;
		TheDisplay->drawImage( m_part.m_image, left, top, left + toPixel( (picture.x1 - picture.x0) * m_layout.scale ), top + toPixel( (picture.y1 - picture.y0) * m_layout.scale ), 0xFFFFFFFF, mode );
	}

	const ControlBarSchemeImage &m_part;
	const Layout &m_layout;
	const ICoord2D &m_offset;
};

void drawWholeBar( const ControlBarSchemeImage &part, const Layout &layout, const ICoord2D &offset )
{
	const Shape *shape = &PLAIN_SHAPE;
	for (const Shape &candidate : SHAPES)
		if (part.m_image->getName().compareNoCase( candidate.image ) == 0)
			shape = &candidate;

	const PieceDrawer drawer( part, layout, offset );
	const Real shiftLeft = shape->mapBlockRight * (layout.growth - 1.0f);
	const Real shiftRight = 2.0f * layout.side;

	// the commands with the frame around them, then the portrait
	Real x = shape->mapBlockRight;
	for (Int i = 0; i < shape->count; ++i)
	{
		const Overhang &hang = shape->overhangs[i];
		for (; x < hang.x1; x += 1.0f)
			drawer.drawMoved( x, x + 1.0f, hang.middle > 0.0f ? hang.middle : hang.y0 + (hang.y1 - hang.y0) * (x + 0.5f - hang.x0) / (hang.x1 - hang.x0), shiftLeft );
	}
	drawer.drawMoved( x, EVEN_LEFT, 0.0f, shiftLeft );
	drawer.drawContinued( EVEN_LEFT, EVEN_LEFT + shiftLeft, EVEN_LEFT + layout.side );
	drawer.drawMoved( EVEN_LEFT, EVEN_RIGHT, 0.0f, layout.side );
	drawer.drawContinued( EVEN_RIGHT, EVEN_RIGHT + layout.side, EVEN_RIGHT + shiftRight );
	drawer.drawMoved( EVEN_RIGHT, DESIGN_WIDTH, 0.0f, shiftRight );

	// the minimap
	drawer.drawGrown( 0.0f, shape->mapBlockRight, DESIGN_HEIGHT );
	for (Int i = 0; i < shape->count; ++i)
	{
		const Overhang &hang = shape->overhangs[i];
		for (Real at = hang.x0; at < hang.x1; at += 1.0f)
			drawer.drawGrown( at, at + 1.0f, hang.y0 + (hang.y1 - hang.y0) * (at + 0.5f - hang.x0) / (hang.x1 - hang.x0) );
	}
}

void moveTo( GameWindow *window, const IRegion2D &place, const ICoord2D &parentPosition )
{
	window->winSetPosition( place.lo.x - parentPosition.x, place.lo.y - parentPosition.y );
	window->winSetSize( place.width(), place.height() );
}

IRegion2D toPixels( const Layout &layout, const Rect &rect )
{
	IRegion2D region;
	region.lo.x = toPixel( rect.x0 * layout.scale );
	region.lo.y = toPixel( rect.y0 * layout.scale );
	region.hi.x = toPixel( rect.x1 * layout.scale );
	region.hi.y = toPixel( rect.y1 * layout.scale );
	return region;
}
} // namespace

//-------------------------------------------------------------------------------------------------
Bool ControlBarLayout::isWide()
{
	return TheDisplay->getUILayoutOriginX() > 0;
}

//-------------------------------------------------------------------------------------------------
IRegion2D ControlBarLayout::place( const ICoord2D &upperLeft, const ICoord2D &lowerRight, const ICoord2D &creationRes )
{
	if (isWide())
	{
		const Real x = DESIGN_WIDTH / creationRes.x;
		const Real y = DESIGN_HEIGHT / creationRes.y;
		const Layout layout = getLayout();
		return toPixels( layout, placeOnWideDisplay( layout, { upperLeft.x * x, upperLeft.y * y, lowerRight.x * x, lowerRight.y * y } ) );
	}

	const Real x = (Real)TheDisplay->getUILayoutWidth() / creationRes.x;
	const Real y = (Real)TheDisplay->getHeight() / creationRes.y;
	IRegion2D region;
	region.lo.x = (Int)(upperLeft.x * x);
	region.lo.y = (Int)(upperLeft.y * y);
	region.hi.x = region.lo.x + (Int)((lowerRight.x - upperLeft.x) * x);
	region.hi.y = region.lo.y + (Int)((lowerRight.y - upperLeft.y) * y);
	return region;
}

//-------------------------------------------------------------------------------------------------
void ControlBarLayout::spread( GameWindow *bar )
{
	if (bar == nullptr || !isWide())
		return;

	const Layout layout = getLayout();
	const NameKeyType commandsKey = NAMEKEY( "ControlBar.wnd:CenterBackground" );
	const auto getDesign = [&]( GameWindow *window )
	{
		Int x, y, width, height;
		window->winGetScreenPosition( &x, &y );
		window->winGetSize( &width, &height );
		x -= TheDisplay->getUILayoutOriginX();
		return Rect{ x / layout.scale, y / layout.scale, (x + width) / layout.scale, (y + height) / layout.scale };
	};

	// All windows of the bar are placed relative to it. Where they were has to be known before it moves.
	struct Child { GameWindow *window; Rect design; };
	std::vector<Child> children;
	for (GameWindow *child = bar->winGetChild(); child; child = child->winGetNext())
		children.push_back( { child, getDesign( child ) } );

	// The bar has to reach as high as the grown minimap, windows outside of it would not get the mouse.
	Rect design = getDesign( bar );
	Rect whole = placeOnWideDisplay( layout, design );
	whole.y0 = layout.growY( design.y0 );
	moveTo( bar, toPixels( layout, whole ), { 0, 0 } );
	ICoord2D barPosition;
	bar->winGetScreenPosition( &barPosition.x, &barPosition.y );

	for (const Child &child : children)
	{
		ICoord2D before, after;
		before.x = toPixel( child.design.x0 * layout.scale ) + TheDisplay->getUILayoutOriginX();
		before.y = toPixel( child.design.y0 * layout.scale );
		moveTo( child.window, toPixels( layout, placeOnWideDisplay( layout, child.design ) ), barPosition );
		if (child.window->winGetWindowId() != commandsKey)
			continue;

		// The ground of the commands gets as wide as the display, the commands on it stay where they are.
		child.window->winGetScreenPosition( &after.x, &after.y );
		for (GameWindow *group = child.window->winGetChild(); group; group = group->winGetNext())
		{
			Int x, y;
			group->winGetPosition( &x, &y );
			group->winSetPosition( x + before.x - after.x, y + before.y - after.y );
		}
	}
}

//-------------------------------------------------------------------------------------------------
void ControlBarLayout::moveBesideMinimap( GameWindow *window )
{
	if (window == nullptr || !isWide())
		return;

	constexpr Real RIGHTMOST_PART = 217.0f; // the lamp beside the minimap of the GLA
	const Layout layout = getLayout();
	Int x, y, width, height;
	window->winGetPosition( &x, &y );
	window->winGetSize( &width, &height );
	const Int beside = std::min( toPixel( layout.growX( RIGHTMOST_PART ) * layout.scale ), (Int)TheDisplay->getWidth() - width );
	window->winSetPosition( std::max( x, beside ), y );
}

//-------------------------------------------------------------------------------------------------
Int ControlBarLayout::getLoweredPosition( Int defaultPosition )
{
	const Real lowered = 0.9f * TheDisplay->getHeight();
	if (!isWide())
		return (Int)lowered;

	// The same way down as in the original. The bar itself begins higher because of the larger minimap.
	constexpr Real ORIGINAL_TOP = 416.0f;
	return defaultPosition + (Int)(lowered - ORIGINAL_TOP / DESIGN_HEIGHT * TheDisplay->getHeight());
}

//-------------------------------------------------------------------------------------------------
void ControlBarLayout::draw( const ControlBarSchemeImage &part, const Coord2D &scale, const ICoord2D &offset, const ICoord2D &creationRes )
{
	if (isWide())
	{
		const Bool isWholeBar = creationRes.x == (Int)DESIGN_WIDTH && creationRes.y == (Int)DESIGN_HEIGHT && part.m_position.x == 0 && part.m_size.x >= (Int)DESIGN_WIDTH - 1;
		if (isWholeBar)
		{
			drawWholeBar( part, getLayout(), offset );
			return;
		}
		const ICoord2D lowerRight = { part.m_position.x + part.m_size.x, part.m_position.y + part.m_size.y };
		const IRegion2D region = place( part.m_position, lowerRight, creationRes );
		TheDisplay->drawImage( part.m_image, region.lo.x + offset.x, region.lo.y + offset.y, region.hi.x + offset.x, region.hi.y + offset.y );
		return;
	}

	TheDisplay->drawImage( part.m_image, part.m_position.x * scale.x + offset.x, part.m_position.y * scale.y + offset.y,
		(part.m_position.x + part.m_size.x) * scale.x + offset.x, (part.m_position.y + part.m_size.y) * scale.y + offset.y );
}
