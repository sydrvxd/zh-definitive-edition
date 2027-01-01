/*
**	Definitive Edition: Paints the picture of the map for the minimap in high resolution, see W3DRadarPicture.h.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, version 3 or later.
*/

#include "Common/GlobalData.h"
#include "GameClient/TerrainRoads.h"
#include "GameClient/Water.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "W3DDevice/Common/W3DRadarPicture.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/W3DRoadBuffer.h"
#include "W3DDevice/GameClient/W3DSmoothImage.h"
#include "W3DDevice/GameClient/W3DTreeBuffer.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"

namespace
{
/// A texture in the memory, reduced to a small size. The colors are weighted with the opacity.
struct SmallTexture
{
	enum { SIDE = 64 };
	struct Texel { float r = 0, g = 0, b = 0, a = 0; };
	std::vector<Texel> texels;

	bool load( TextureClass *texture )
	{
		if( texture == nullptr )
			return false;
		if( !texture->Is_Initialized() )
			texture->Init();
		IDirect3DTexture8 *picture = texture->Peek_D3D_Texture();
		D3DSURFACE_DESC desc;
		if( picture == nullptr || FAILED( picture->GetLevelDesc( 0, &desc ) ) || desc.Width == 0 || desc.Height == 0 )
			return false;
		// a smaller picture of the texture is enough, if there is one
		UINT level = 0;
		while( level + 1 < picture->GetLevelCount() && desc.Width >= SIDE * 4 && desc.Height >= SIDE * 4 && SUCCEEDED( picture->GetLevelDesc( level + 1, &desc ) ) )
			++level;
		if( FAILED( picture->GetLevelDesc( level, &desc ) ) )
			return false;

		IDirect3DSurface8 *source = nullptr, *plain = nullptr;
		D3DLOCKED_RECT rect;
		const bool ok = SUCCEEDED( picture->GetSurfaceLevel( level, &source ) )
			&& SUCCEEDED( DX8Wrapper::_Get_D3D_Device8()->CreateImageSurface( desc.Width, desc.Height, D3DFMT_A8R8G8B8, &plain ) )
			&& SUCCEEDED( D3DXLoadSurfaceFromSurface( plain, nullptr, nullptr, source, nullptr, nullptr, D3DX_FILTER_NONE, 0 ) )
			&& SUCCEEDED( plain->LockRect( &rect, nullptr, D3DLOCK_READONLY ) );
		if( ok )
		{
			std::vector<float> count( SIDE * SIDE );
			texels.assign( SIDE * SIDE, Texel() );
			for( UINT y = 0; y < desc.Height; ++y )
				for( UINT x = 0; x < desc.Width; ++x )
				{
					const UnsignedInt c = ((const UnsignedInt *)((const char *)rect.pBits + y * rect.Pitch))[ x ];
					const Int i = (y * SIDE / desc.Height) * SIDE + x * SIDE / desc.Width;
					const float a = (c >> 24) / 255.0f;
					texels[ i ].r += ((c >> 16) & 255) / 255.0f * a;
					texels[ i ].g += ((c >> 8) & 255) / 255.0f * a;
					texels[ i ].b += (c & 255) / 255.0f * a;
					texels[ i ].a += a;
					count[ i ] += 1.0f;
				}
			for( Int i = 0; i < SIDE * SIDE; ++i )
				if( count[ i ] > 0.0f )
				{
					texels[ i ].r /= count[ i ];
					texels[ i ].g /= count[ i ];
					texels[ i ].b /= count[ i ];
					texels[ i ].a /= count[ i ];
				}
			plain->UnlockRect();
		}
		if( plain )
			plain->Release();
		if( source )
			source->Release();
		return ok;
	}

	const Texel &at( float u, float v ) const
	{
		const Int x = (Int)floorf( u * SIDE ) & (SIDE - 1), y = (Int)floorf( v * SIDE ) & (SIDE - 1);
		return texels[ y * SIDE + x ];
	}
};
}

//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::blend( Int x, Int y, const Tone &tone, float alpha )
{
	if( x < 0 || y < 0 || x >= SIZE || y >= SIZE || alpha <= 0.0f )
		return;
	Tone &t = m_tones[ y * SIZE + x ];
	t.r += (tone.r - t.r) * alpha;
	t.g += (tone.g - t.g) * alpha;
	t.b += (tone.b - t.b) * alpha;
}

//-------------------------------------------------------------------------------------------------
/** The same tones as W3DRadar::interpolateColorForHeight. The original passes the highest point of the map as the middle one
	* for the ground, so the ground is darker the lower it lies. That belongs to its look, therefore it stays. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::shade( Tone &tone, float height, float high, float middle, float low ) const
{
	const float howBright = 0.95f, howDark = 0.60f;
	if( high == middle )
		high = middle + 0.1f;
	if( middle == low )
		low = middle - 0.1f;
	if( high == low )
		high = low + 0.2f;

	float target, t;
	if( height >= middle )
	{
		t = (height - middle) / (high - middle) * howBright;
		target = 1.0f;
	}
	else
	{
		t = (middle - height) / (middle - low) * howDark;
		target = 0.0f;
	}
	tone.r = std::clamp( tone.r + (target - tone.r) * t, 0.0f, 1.0f );
	tone.g = std::clamp( tone.g + (target - tone.g) * t, 0.0f, 1.0f );
	tone.b = std::clamp( tone.b + (target - tone.b) * t, 0.0f, 1.0f );
}

//-------------------------------------------------------------------------------------------------
/** The textures of the ground with their soft transitions, four pixels for each cell of the map. Most textures repeat after
	* four cells, which would be visible as a pattern of dots. The average over four cells takes it away, only a trace is left. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintGround()
{
	enum { DETAIL = 4 };
	WorldHeightMap *map = TheTerrainRenderObject ? TheTerrainRenderObject->getMap() : nullptr;
	if( map == nullptr )
		return;

	const Int border = map->getBorderSizeInline();
	const Int cellsX = REAL_TO_INT_CEIL( m_extent.width() / MAP_XY_FACTOR ) + 1, cellsY = REAL_TO_INT_CEIL( m_extent.height() / MAP_XY_FACTOR ) + 1;
	const Int width = cellsX * DETAIL, height = cellsY * DETAIL;
	std::vector<Tone> ground( width * height, Tone{ 0.0f, 0.0f, 0.0f } );
	for( Int cy = 0; cy < cellsY; ++cy )
		for( Int cx = 0; cx < cellsX; ++cx )
		{
			const Int x = std::min( cx + border, map->getXExtent() - 1 ), y = std::min( cy + border, map->getYExtent() - 1 );
			const UnsignedByte *data = map->getPointerToTileData( x, y, DETAIL );
			if( data == nullptr )
				continue;
			for( Int j = 0; j < DETAIL; ++j )
				for( Int i = 0; i < DETAIL; ++i, data += 4 )
					ground[ (cy * DETAIL + j) * width + cx * DETAIL + i ] = Tone{ data[ 2 ] / 255.0f, data[ 1 ] / 255.0f, data[ 0 ] / 255.0f };
		}

	const auto average = [&]( std::vector<Tone> &tones, Int count, Int lines, Int next, Int nextLine ) {
		enum { REPEAT = DETAIL * 4 };
		std::vector<Tone> line( count );
		for( Int l = 0; l < lines; ++l )
		{
			Tone *first = &tones[ l * nextLine ];
			for( Int i = 0; i < count; ++i )
				line[ i ] = first[ i * next ];
			Tone sum = { 0.0f, 0.0f, 0.0f };
			const auto add = [&]( Int i, float sign ) {
				const Tone &t = line[ std::clamp( i, 0, count - 1 ) ];
				sum.r += t.r * sign;
				sum.g += t.g * sign;
				sum.b += t.b * sign;
			};
			for( Int i = -REPEAT / 2; i < REPEAT / 2; ++i )
				add( i, 1.0f );
			for( Int i = 0; i < count; ++i )
			{
				first[ i * next ] = Tone{ sum.r / REPEAT, sum.g / REPEAT, sum.b / REPEAT };
				add( i - REPEAT / 2, -1.0f );
				add( i + REPEAT / 2, 1.0f );
			}
		}
	};
	std::vector<Tone> smooth = ground;
	average( smooth, width, height, 1, width );
	average( smooth, height, width, width, 1 );
	for( size_t i = 0; i < ground.size(); ++i )
	{
		const float trace = 0.05f;
		ground[ i ].r = smooth[ i ].r + (ground[ i ].r - smooth[ i ].r) * trace;
		ground[ i ].g = smooth[ i ].g + (ground[ i ].g - smooth[ i ].g) * trace;
		ground[ i ].b = smooth[ i ].b + (ground[ i ].b - smooth[ i ].b) * trace;
	}

	smoothimage::forRows( SIZE, [&]( int from, int to ) {
		for( int y = from; y < to; ++y )
			for( int x = 0; x < SIZE; ++x )
			{
				const float gx = std::clamp( (x + 0.5f) * m_perPixelX / MAP_XY_FACTOR * DETAIL - 0.5f, 0.0f, width - 1.001f );
				const float gy = std::clamp( (y + 0.5f) * m_perPixelY / MAP_XY_FACTOR * DETAIL - 0.5f, 0.0f, height - 1.001f );
				const Int ix = (Int)gx, iy = (Int)gy;
				const float fx = gx - ix, fy = gy - iy;
				const Tone &a = ground[ iy * width + ix ], &b = ground[ iy * width + ix + 1 ];
				const Tone &c = ground[ (iy + 1) * width + ix ], &d = ground[ (iy + 1) * width + ix + 1 ];
				const float wa = (1 - fx) * (1 - fy), wb = fx * (1 - fy), wc = (1 - fx) * fy, wd = fx * fy;
				m_tones[ y * SIZE + x ] = Tone{ a.r * wa + b.r * wb + c.r * wc + d.r * wd, a.g * wa + b.g * wb + c.g * wc + d.g * wd, a.b * wa + b.b * wb + c.b * wc + d.b * wd };
			}
	} );
}

//-------------------------------------------------------------------------------------------------
/** The roads as they lie on the map, with curves and crossings. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintRoads()
{
	W3DRoadBuffer *roads = TheTerrainRenderObject ? TheTerrainRenderObject->m_roadBuffer : nullptr;
	if( roads == nullptr || roads->m_roads == nullptr || roads->m_roadTypes == nullptr )
		return;

	std::vector<RoadType *> types;
	for( Int i = 0; i < roads->m_maxRoadTypes; ++i )
		if( roads->m_roadTypes[ i ].m_roadTexture != nullptr )
			types.push_back( &roads->m_roadTypes[ i ] );
	std::stable_sort( types.begin(), types.end(), []( RoadType *a, RoadType *b ) { return a->getStacking() < b->getStacking(); } );

	std::vector<VertexFormatXYZDUV1> vertices;
	std::vector<UnsignedShort> indices;
	for( RoadType *type : types )
	{
		SmallTexture texture;
		bool loaded = false;
		for( Int s = 0; s < roads->m_numRoads; ++s )
		{
			RoadSegment &segment = roads->m_roads[ s ];
			if( segment.m_uniqueID != type->getUniqueID() || segment.GetNumVertex() <= 0 || segment.GetNumIndex() <= 0 )
				continue;
			if( !loaded )
				loaded = texture.load( type->m_roadTexture );
			if( !loaded )
				break;
			vertices.resize( segment.GetNumVertex() );
			indices.resize( segment.GetNumIndex() );
			if( segment.GetVertices( vertices.data(), (Int)vertices.size() ) <= 0 || segment.GetIndices( indices.data(), (Int)indices.size(), 0 ) <= 0 )
				continue;
			for( size_t i = 0; i + 2 < indices.size(); i += 3 )
			{
				if( indices[ i ] >= vertices.size() || indices[ i + 1 ] >= vertices.size() || indices[ i + 2 ] >= vertices.size() )
					continue;
				const VertexFormatXYZDUV1 &a = vertices[ indices[ i ] ], &b = vertices[ indices[ i + 1 ] ], &c = vertices[ indices[ i + 2 ] ];
				const float ax = a.x / m_perPixelX - 0.5f, ay = a.y / m_perPixelY - 0.5f, bx = b.x / m_perPixelX - 0.5f, by = b.y / m_perPixelY - 0.5f;
				const float cx = c.x / m_perPixelX - 0.5f, cy = c.y / m_perPixelY - 0.5f;
				const float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
				if( fabsf( area ) < 1e-6f )
					continue;
				const Int x0 = std::max( 0, (Int)ceilf( std::min( { ax, bx, cx } ) ) ), x1 = std::min( SIZE - 1, (Int)floorf( std::max( { ax, bx, cx } ) ) );
				const Int y0 = std::max( 0, (Int)ceilf( std::min( { ay, by, cy } ) ) ), y1 = std::min( SIZE - 1, (Int)floorf( std::max( { ay, by, cy } ) ) );
				for( Int y = y0; y <= y1; ++y )
					for( Int x = x0; x <= x1; ++x )
					{
						const float wb = ((x - ax) * (cy - ay) - (y - ay) * (cx - ax)) / area, wc = ((bx - ax) * (y - ay) - (by - ay) * (x - ax)) / area, wa = 1.0f - wb - wc;
						if( wa < 0.0f || wb < 0.0f || wc < 0.0f )
							continue;
						const SmallTexture::Texel &t = texture.at( a.u1 * wa + b.u1 * wb + c.u1 * wc, a.v1 * wa + b.v1 * wb + c.v1 * wc );
						if( t.a > 0.01f )
							blend( x, y, Tone{ t.r / t.a, t.g / t.a, t.b / t.a }, t.a );
					}
			}
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** Lighter with the height like in the original, and in addition light from the upper left on the slopes. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintHeights( Real averageZ )
{
	smoothimage::forRows( SIZE, [&]( int from, int to ) {
		for( int y = from; y < to; ++y )
			for( int x = 0; x < SIZE; ++x )
			{
				Tone &tone = m_tones[ y * SIZE + x ];
				const Int l = std::max( x - 1, 0 ), r = std::min( x + 1, SIZE - 1 ), d = std::max( y - 1, 0 ), u = std::min( y + 1, SIZE - 1 );
				const float slopeX = (m_heights[ y * SIZE + r ] - m_heights[ y * SIZE + l ]) / ((r - l) * m_perPixelX);
				const float slopeY = (m_heights[ u * SIZE + x ] - m_heights[ d * SIZE + x ]) / ((u - d) * m_perPixelY);
				shade( tone, m_heights[ y * SIZE + x ], averageZ, m_extent.hi.z, m_extent.lo.z );
				// positive on the sides that look to the left and up
				const float light = (slopeX - slopeY) * 0.7071f / sqrtf( 1.0f + slopeX * slopeX + slopeY * slopeY );
				const float factor = 1.0f + (light > 0.0f ? light * 0.45f : light * 0.60f);
				tone.r = std::clamp( tone.r * factor, 0.0f, 1.0f );
				tone.g = std::clamp( tone.g * factor, 0.0f, 1.0f );
				tone.b = std::clamp( tone.b * factor, 0.0f, 1.0f );
			}
	} );
}

//-------------------------------------------------------------------------------------------------
/** Water with an exact shore. The level of the water is asked for every fourth pixel, and for every one at its borders. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintWater( TerrainLogic *terrain )
{
	enum { STEP = 4, COARSE = SIZE / STEP };
	const float none = -1e9f;
	const auto level = [&]( float px, float py ) {
		Real z = none;
		terrain->isUnderwater( px * m_perPixelX, py * m_perPixelY, &z );
		return (float)z;
	};
	std::vector<float> coarse( COARSE * COARSE );
	bool any = false;
	for( Int y = 0; y < COARSE; ++y )
		for( Int x = 0; x < COARSE; ++x )
		{
			coarse[ y * COARSE + x ] = level( (x + 0.5f) * STEP, (y + 0.5f) * STEP );
			any = any || coarse[ y * COARSE + x ] > none;
		}
	if( !any )
		return;

	const Tone water = { TheWaterTransparency->m_radarColor.red, TheWaterTransparency->m_radarColor.green, TheWaterTransparency->m_radarColor.blue };
	for( Int y = 0; y < SIZE; ++y )
		for( Int x = 0; x < SIZE; ++x )
		{
			const Int cx = x / STEP, cy = y / STEP;
			float z = coarse[ cy * COARSE + cx ];
			for( Int i = 0; i < 9; ++i )
				if( coarse[ std::clamp( cy + i / 3 - 1, 0, COARSE - 1 ) * COARSE + std::clamp( cx + i % 3 - 1, 0, COARSE - 1 ) ] != coarse[ cy * COARSE + cx ] )
				{
					z = level( x + 0.5f, y + 0.5f );
					break;
				}
			if( z <= none )
				continue;
			const float ground = m_heights[ y * SIZE + x ];
			const float slopeX = m_heights[ y * SIZE + std::min( x + 1, SIZE - 1 ) ] - m_heights[ y * SIZE + std::max( x - 1, 0 ) ];
			const float slopeY = m_heights[ std::min( y + 1, SIZE - 1 ) * SIZE + x ] - m_heights[ std::max( y - 1, 0 ) * SIZE + x ];
			const float change = std::max( 0.05f, sqrtf( slopeX * slopeX + slopeY * slopeY ) * 0.5f ); // over one pixel
			const float covered = std::clamp( 0.5f + (z - ground) / change, 0.0f, 1.0f );
			if( covered <= 0.0f )
				continue;
			Tone tone = water;
			shade( tone, std::min( ground, z ), z, z, m_extent.lo.z );
			blend( x, y, tone, covered );
		}
}

//-------------------------------------------------------------------------------------------------
/** The crowns of the trees with a short shadow. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintTrees()
{
	W3DTreeBuffer *trees = TheTerrainRenderObject ? TheTerrainRenderObject->m_treeBuffer : nullptr;
	if( trees == nullptr )
		return;
	const Tone leaves = { 0.20f, 0.27f, 0.12f }, shadow = { 0.05f, 0.05f, 0.03f };
	for( Int pass = 0; pass < 2; ++pass )
		for( Int i = 0; i < trees->m_numTrees; ++i )
		{
			const TTree &tree = trees->m_trees[ i ];
			if( tree.treeType < 0 || tree.treeType >= trees->m_numTreeTypes )
				continue;
			const float radius = std::clamp( trees->m_treeTypes[ tree.treeType ].m_bounds.Radius * tree.scale * 0.45f / m_perPixelX, 1.2f, 8.0f );
			const float move = pass == 0 ? radius * 0.6f : 0.0f;
			const float cx = tree.location.X / m_perPixelX - 0.5f + move, cy = tree.location.Y / m_perPixelY - 0.5f - move;
			for( Int y = (Int)floorf( cy - radius ); y <= (Int)ceilf( cy + radius ); ++y )
				for( Int x = (Int)floorf( cx - radius ); x <= (Int)ceilf( cx + radius ); ++x )
				{
					const float dx = (x - cx) / radius, dy = (y - cy) / radius, distance = sqrtf( dx * dx + dy * dy );
					const float inside = std::clamp( (1.0f - distance) * radius + 0.5f, 0.0f, 1.0f );
					if( pass == 0 )
						blend( x, y, shadow, inside * 0.35f );
					else
					{
						const float light = 1.0f + (dy - dx) * 0.35f;
						blend( x, y, Tone{ leaves.r * light, leaves.g * light, leaves.b * light }, inside * 0.75f );
					}
				}
		}
}

//-------------------------------------------------------------------------------------------------
/** The bridges that can be used, in the color that the original minimap has for them. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paintBridges( TerrainLogic *terrain, Real averageZ )
{
	for( Bridge *bridge = terrain->getFirstBridge(); bridge != nullptr; bridge = bridge->getNext() )
	{
		const BridgeInfo *info = bridge->peekBridgeInfo();
		Object *obj = TheGameLogic->findObjectByID( info->bridgeObjectID );
		if( obj == nullptr || obj->getBodyModule() == nullptr || obj->getBodyModule()->getDamageState() == BODY_RUBBLE )
			continue;
		TerrainRoadType *type = TheTerrainRoads->findBridge( bridge->getBridgeTemplateName() );
		const RGBColor color = type ? type->getRadarColor() : RGBColor{ 1.0f, 1.0f, 1.0f };
		Tone tone = { color.red, color.green, color.blue };
		shade( tone, (info->fromLeft.z + info->fromRight.z + info->toLeft.z + info->toRight.z) / 4.0f, averageZ, m_extent.hi.z, m_extent.lo.z );
		const Tone edge = { tone.r * 0.45f, tone.g * 0.45f, tone.b * 0.45f };

		const Coord3D *corners[ 4 ] = { &info->fromLeft, &info->fromRight, &info->toRight, &info->toLeft };
		float px[ 4 ], py[ 4 ], area = 0.0f;
		for( Int i = 0; i < 4; ++i )
		{
			px[ i ] = corners[ i ]->x / m_perPixelX - 0.5f;
			py[ i ] = corners[ i ]->y / m_perPixelY - 0.5f;
		}
		for( Int i = 0; i < 4; ++i )
			area += px[ i ] * py[ (i + 1) & 3 ] - px[ (i + 1) & 3 ] * py[ i ];
		const float turn = area < 0.0f ? -1.0f : 1.0f;
		const Int x0 = std::max( 0, (Int)floorf( *std::min_element( px, px + 4 ) ) - 1 ), x1 = std::min( SIZE - 1, (Int)ceilf( *std::max_element( px, px + 4 ) ) + 1 );
		const Int y0 = std::max( 0, (Int)floorf( *std::min_element( py, py + 4 ) ) - 1 ), y1 = std::min( SIZE - 1, (Int)ceilf( *std::max_element( py, py + 4 ) ) + 1 );
		for( Int y = y0; y <= y1; ++y )
			for( Int x = x0; x <= x1; ++x )
			{
				float inside = 1e9f, side = 1e9f; // distance to the nearest edge, and to the railings
				for( Int i = 0; i < 4; ++i )
				{
					const Int n = (i + 1) & 3;
					const float dx = px[ n ] - px[ i ], dy = py[ n ] - py[ i ], length = std::max( 1e-3f, sqrtf( dx * dx + dy * dy ) );
					const float distance = turn * (dx * (y - py[ i ]) - dy * (x - px[ i ])) / length;
					inside = std::min( inside, distance );
					if( i & 1 )
						side = std::min( side, distance );
				}
				const float covered = std::clamp( inside + 0.5f, 0.0f, 1.0f );
				blend( x, y, side < 1.6f ? edge : tone, covered );
			}
	}
}

//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::paint( TerrainLogic *terrain, const Region3D &extent, Real averageZ )
{
	m_extent = extent;
	m_perPixelX = extent.width() / SIZE;
	m_perPixelY = extent.height() / SIZE;
	m_tones.assign( SIZE * SIZE, Tone{ 0.0f, 0.0f, 0.0f } );
	m_heights.resize( SIZE * SIZE );
	smoothimage::forRows( SIZE, [&]( int from, int to ) {
		for( int y = from; y < to; ++y )
			for( int x = 0; x < SIZE; ++x )
				m_heights[ y * SIZE + x ] = terrain->getGroundHeight( (x + 0.5f) * m_perPixelX, (y + 0.5f) * m_perPixelY );
	} );
	paintGround();
	paintRoads();
	paintHeights( averageZ );
	paintWater( terrain );
	paintTrees();
	paintBridges( terrain, averageZ );

	m_picture.resize( SIZE * SIZE );
	for( size_t i = 0; i < m_picture.size(); ++i )
	{
		const Tone &t = m_tones[ i ];
		m_picture[ i ] = 0xFF000000 | (UnsignedInt)(t.r * 255.0f + 0.5f) << 16 | (UnsignedInt)(t.g * 255.0f + 0.5f) << 8 | (UnsignedInt)(t.b * 255.0f + 0.5f);
	}
	std::vector<Tone>().swap( m_tones );
	std::vector<float>().swap( m_heights );
}

//-------------------------------------------------------------------------------------------------
/** Every pixel gets the average of the part of the picture that it covers. */
//-------------------------------------------------------------------------------------------------
void W3DRadarPicture::write( UnsignedInt *dest, Int destPitch, Int width, Int height ) const
{
	struct Part { Int first; std::vector<float> weights; };
	const auto divide = []( Int size ) {
		std::vector<Part> parts( size );
		const float step = (float)SIZE / size;
		for( Int i = 0; i < size; ++i )
		{
			const float from = i * step, to = std::min( from + step, (float)SIZE );
			parts[ i ].first = (Int)from;
			for( Int j = (Int)from; j < SIZE && j < to; ++j )
				parts[ i ].weights.push_back( (std::min( to, j + 1.0f ) - std::max( from, (float)j )) / (to - from) );
		}
		return parts;
	};
	const std::vector<Part> columns = divide( width ), rows = divide( height );
	smoothimage::forRows( height, [&]( int from, int to ) {
		for( Int y = from; y < to; ++y )
		{
			UnsignedInt *line = (UnsignedInt *)((char *)dest + y * destPitch);
			for( Int x = 0; x < width; ++x )
			{
				float r = 0.5f, g = 0.5f, b = 0.5f;
				for( size_t j = 0; j < rows[ y ].weights.size(); ++j )
				{
					const UnsignedInt *source = &m_picture[ (rows[ y ].first + j) * SIZE + columns[ x ].first ];
					for( size_t i = 0; i < columns[ x ].weights.size(); ++i )
					{
						const float weight = rows[ y ].weights[ j ] * columns[ x ].weights[ i ];
						r += ((source[ i ] >> 16) & 255) * weight;
						g += ((source[ i ] >> 8) & 255) * weight;
						b += (source[ i ] & 255) * weight;
					}
				}
				line[ x ] = 0xFF000000 | (UnsignedInt)std::min( r, 255.0f ) << 16 | (UnsignedInt)std::min( g, 255.0f ) << 8 | (UnsignedInt)std::min( b, 255.0f );
			}
		}
	} );
}
