/*
**	Definitive Edition: Ground, plants and weather with real materials, see W3DLandscape.h.
**
**	Only the picture is changed here. The lines in Options.ini:
**	  Ground = 0/1/2/3       like the original / materials / without visible repetition / with shadows in the relief and fine structure
**
**	The materials are in Packs/Landscape.pack: Art/Ground/<texture>.dds (BC7, colour without light, A = height), <texture>_rel.dds (BC5, normal)
**	and Art/Ground/ground.txt with one line for each. They are made by the scripts in Tools/Landscape.
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "Common/TerrainTypes.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/Landscape.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/W3DGrass.h"
#include "W3DDevice/GameClient/W3DLandscape.h"
#include "W3DDevice/GameClient/W3DMapState.h"
#include "W3DDevice/GameClient/W3DPlants.h"
#include "W3DDevice/GameClient/W3DShaderManager.h"
#include "W3DDevice/GameClient/W3DWeather.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/shader.h"

namespace Gfx = Definitive::Graphics;

Int TheLandscapeTestLevel = -1;

namespace
{

struct Material
{
	Real period = 80.0f, relief = 1.0f, depth = 1.0f, gloss = 0.0f, averageHeight = 0.5f, ownShadow = 1.0f;
	Int detail = -1;
	Bool madeByHand = FALSE;
	Real grass = 0.0f, grassLength = 1.0f, dust = 0.0f, snow = 0.0f;	// shares
};

struct Picture // DDS file with the header DX10
{
	std::vector<UnsignedByte> file;
	UnsignedInt format = 0, size = 0;
	const UnsignedByte *data() const { return file.data() + 148; }
};

const UnsignedInt kBC7 = 98, kBC5 = 83;

Int s_level = -1;
const WorldHeightMap *s_map = nullptr;	// the map that the driver has
UnsignedInt s_generation = 0;	// of the driver when it got the map
const WorldHeightMap *s_failed = nullptr;	// the map that it cannot draw
Bool s_drewGround = FALSE;	// the ground of this picture is drawn by the new shader
TextureClass *s_clouds = nullptr, *s_lightMap = nullptr;	// only valid while a picture is drawn

Gfx::RHI::ILandscape *driver()
{
	return Gfx::landscape(DX8Wrapper::_Get_D3D_Device8());
}

UnsignedInt read32(const UnsignedByte *at)
{
	return at[0] | (at[1] << 8) | (at[2] << 16) | ((UnsignedInt)at[3] << 24);
}

Bool readFile(const std::string &name, std::vector<UnsignedByte> &data)
{
	File *file = TheFileSystem->openFile(name.c_str(), File::READ | File::BINARY);
	if (!file)
		return FALSE;
	const Int size = file->size();
	data.resize(std::max(size, 0));
	const Bool ok = size > 0 && file->read(data.data(), size) == size;
	file->close();
	return ok;
}

Bool readPicture(const std::string &name, UnsignedInt format, Picture &picture)
{
	if (!readFile(name, picture.file) || picture.file.size() < 148 || memcmp(picture.file.data(), "DDS ", 4) != 0 || memcmp(&picture.file[84], "DX10", 4) != 0)
		return FALSE;
	picture.size = read32(&picture.file[12]);
	picture.format = read32(&picture.file[128]);
	size_t bytes = 0;
	UnsignedInt levels = 0;
	for (UnsignedInt size = picture.size; size > 0; size >>= 1, ++levels)
		bytes += (size_t)((size + 3) / 4) * ((size + 3) / 4) * 16;
	return picture.format == format && picture.size == read32(&picture.file[16]) && read32(&picture.file[28]) == levels && picture.file.size() - 148 >= bytes;
}

std::string baseName(const char *name)
{
	std::string base = name;
	const size_t folder = base.find_last_of("/\\");
	if (folder != std::string::npos)
		base.erase(0, folder + 1);
	const size_t dot = base.rfind('.');
	if (dot != std::string::npos)
		base.erase(dot);
	std::transform(base.begin(), base.end(), base.begin(), [](unsigned char c) { return (char)tolower(c); });
	return base;
}

/// name period relief depth gloss detail madeByHand averageHeight ownShadow grass grassLength dust snow
const std::map<std::string, Material> &materials()
{
	static std::map<std::string, Material> known;
	static Bool read = FALSE;
	if (!read)
	{
		read = TRUE;
		std::vector<UnsignedByte> text;
		if (readFile("Art\\Ground\\ground.txt", text))
		{
			text.push_back(0);
			for (char *line = strtok((char *)text.data(), "\r\n"); line; line = strtok(nullptr, "\r\n"))
			{
				char name[64];
				Material m;
				Int byHand = 0;
				if (sscanf(line, "%63s %f %f %f %f %d %d %f %f %f %f %f %f", name, &m.period, &m.relief, &m.depth, &m.gloss, &m.detail, &byHand, &m.averageHeight, &m.ownShadow, &m.grass, &m.grassLength, &m.dust, &m.snow) >= 7 && m.period > 1.0f)
				{
					m.madeByHand = byHand != 0;
					known[name] = m;
				}
			}
		}
	}
	return known;
}

} // namespace

void W3DLandscape::optionsChanged()
{
	s_level = -1;
}

Int W3DLandscape::getGroundLevel()
{
	if (TheLandscapeTestLevel >= 0)
		return TheLandscapeTestLevel;
	if (s_level < 0)
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("Ground");
		s_level = it == pref.end() ? 3 : std::clamp(atoi(it->second.str()), 0, 3);
	}
	return s_level;
}

void W3DLandscape::mapGone(const WorldHeightMap *map)
{
	// the levels of the options page count from the next map on
	optionsChanged();
	W3DPlants::optionsChanged();
	W3DWeather::optionsChanged();
	W3DGrass::optionsChanged();

	if (s_failed == map)
		s_failed = nullptr;
	if (s_map == map)
	{
		s_map = nullptr;
		W3DMapState::mapGone();
		W3DGrass::mapGone();
		if (Gfx::RHI::ILandscape *to = driver())
			to->releaseGround();
	}
}

/// Hands the materials and cells of the map over to the driver.
Bool W3DLandscape::build(WorldHeightMap *map)
{
	Gfx::RHI::ILandscape *to = driver();
	const Int cells = map->m_dataSize, width = map->m_width;
	if (!to || !map->m_tileNdxes || !map->m_data || map->m_numTextureClasses <= 0)
		return FALSE;

	// which kinds of ground this map uses, and where their pictures begin
	struct Use { Int layer = -1; std::map<Int, Int> phases; };
	std::vector<Use> uses(map->m_numTextureClasses);
	std::vector<Int> layers;
	auto layerOf = [&](Int tile, Int cell) {
		Int c = map->m_numTextureClasses - 1;
		while (c > 0 && ((tile >> 2) < map->m_textureClasses[c].firstTile || (tile >> 2) >= map->m_textureClasses[c].firstTile + map->m_textureClasses[c].numTiles))
			--c;
		if (uses[c].layer < 0)
		{
			uses[c].layer = (Int)layers.size();
			layers.push_back(c);
		}
		const TXTextureClass &t = map->m_textureClasses[c];
		if (cell >= 0 && t.width > 0)
		{
			const Int source = (tile >> 2) - t.firstTile, around = t.width * 2;
			const Int u = (source % t.width) * 2 + (tile & 1) - cell % width, v = (source / t.width) * 2 + ((tile >> 1) & 1) - cell / width;
			++uses[c].phases[((v % around + around) % around) * 256 + (u % around + around) % around];
		}
		return uses[c].layer;
	};
	auto corners = [](const TBlendTileInfo &b) {	// see WorldHeightMap::getAlphaUVData
		const Bool inverted = b.inverted & INVERTED_MASK;
		UnsignedInt bits = 0;
		if (b.horiz)
			bits |= inverted ? 0x9 : 0x6;
		if (b.vert)
			bits |= inverted ? 0x3 : 0xc;
		if (b.rightDiagonal)
			bits |= inverted ? (b.longDiagonal ? 0x7 : 0x2) : (b.longDiagonal ? 0xe : 0x4);
		if (b.leftDiagonal)
			bits |= inverted ? (b.longDiagonal ? 0xb : 0x1) : (b.longDiagonal ? 0xd : 0x8);
		return bits;
	};
	std::vector<UnsignedInt> table(cells);
	for (Int i = 0; i < cells; ++i)
	{
		UnsignedInt value = layerOf(map->m_tileNdxes[i], i) | 0xffff00;
		const Int second = map->m_blendTileNdxes ? map->m_blendTileNdxes[i] : 0, third = map->m_extraBlendTileNdxes ? map->m_extraBlendTileNdxes[i] : 0;
		if (second > 0 && second < NUM_BLEND_TILES)
		{
			const TBlendTileInfo &b = map->m_blendedTiles[second];
			value = (value & ~0xff00u) | (layerOf(b.blendNdx, -1) << 8) | (corners(b) << 24);
		}
		if (third > 0 && third < NUM_BLEND_TILES)
		{
			const TBlendTileInfo &b = map->m_blendedTiles[third];
			value = (value & ~0xff0000u) | (layerOf(b.blendNdx, -1) << 16) | (corners(b) << 28);
		}
		table[i] = value;
	}
	if (layers.empty() || layers.size() > 128)
		return FALSE;

	std::vector<Picture> pictures(layers.size() * 2);
	std::vector<Gfx::RHI::GfxGroundLayer> descriptions(layers.size());
	std::vector<Gfx::RHI::GfxGroundImage> images(layers.size());
	Int good = -1;	// a kind of ground that has a material
	std::vector<const Material *> matters(layers.size(), nullptr);
	std::vector<size_t> missing;	// kinds that have no picture in the original either
	for (size_t i = 0; i < layers.size(); ++i)
	{
		const TXTextureClass &t = map->m_textureClasses[layers[i]];
		TerrainType *terrain = TheTerrainTypes->findTerrain(t.name);
		const std::string name = baseName(terrain ? terrain->getTexture().str() : t.name.str());
		const auto material = materials().find(name);
		if (material == materials().end() && !TheFileSystem->doesFileExist((TERRAIN_TGA_DIR_PATH + name + ".tga").c_str()))
		{
			missing.push_back(i);
			continue;
		}
		if (material == materials().end() || !readPicture("Art\\Ground\\" + name + ".dds", kBC7, pictures[i * 2]) ||
			!readPicture("Art\\Ground\\" + name + "_rel.dds", kBC5, pictures[i * 2 + 1]) ||
			pictures[i * 2 + 1].size != pictures[i * 2].size || (good >= 0 && pictures[i * 2].size != pictures[good * 2].size))
		{
			fprintf(stderr, "[Landscape] no material for %s (%s), the ground is drawn like in the original\n", t.name.str(), name.c_str());
			return FALSE;
		}
		const Material &m = material->second;
		matters[i] = &m;
		Int phase = 0, most = 0;
		for (const auto &p : uses[layers[i]].phases)
			if (p.second > most)
			{
				most = p.second;
				phase = p.first;
			}
		Gfx::RHI::GfxGroundLayer &d = descriptions[i];
		d.scale = 1.0f / m.period;
		d.offset[0] = (map->m_borderSize + phase % 256) * MAP_XY_FACTOR / m.period;
		d.offset[1] = -(map->m_borderSize + phase / 256) * MAP_XY_FACTOR / m.period;
		d.relief = m.relief;
		d.depth = m.depth;
		d.gloss = m.gloss;
		d.detail = m.detail;
		d.averageHeight = m.averageHeight;
		d.ownShadow = m.ownShadow;
		d.madeByHand = m.madeByHand;
		d.soak = 0.32f + 0.04f * m.dust - 0.16f * m.grass - 0.22f * m.snow;
		d.grass = m.grass;
		images[i].color = pictures[i * 2].data();
		images[i].relief = pictures[i * 2 + 1].data();
		if (good < 0)
			good = (Int)i;
	}
	if (good < 0)
		return FALSE;
	for (const size_t i : missing)
	{
		descriptions[i] = descriptions[good];
		images[i] = images[good];
	}
	if (!to->setGroundLayers(descriptions.data(), images.data(), (UnsignedInt)layers.size(), pictures[good * 2].size))
		return FALSE;

	std::vector<Picture> details;
	for (Int i = 0; i < 16; ++i)
	{
		Picture picture;
		if (!readPicture("Art\\Ground\\detail" + std::to_string(i) + ".dds", kBC7, picture) || (!details.empty() && picture.size != details[0].size))
			break;
		details.push_back(std::move(picture));
	}
	if (!details.empty())
	{
		std::vector<Gfx::RHI::GfxGroundImage> fine(details.size());
		for (size_t i = 0; i < details.size(); ++i)
			fine[i].color = details[i].data();
		to->setGroundDetails(fine.data(), (UnsignedInt)fine.size(), details[0].size);
	}

	Gfx::RHI::GfxGroundMap ground;
	ground.width = width;
	ground.height = map->m_height;
	ground.border = map->m_borderSize;
	ground.cellSize = MAP_XY_FACTOR;
	ground.heightScale = MAP_HEIGHT_SCALE;
	ground.heights = map->m_data;
	ground.cells = table.data();
	if (!to->setGroundMap(ground))
		return FALSE;

	// What lies at every point of the map: the uppermost material of the four cells around it
	const Int height = map->m_height;
	std::vector<W3DMapState::Nature> nature((size_t)width * height);
	for (Int y = 0; y < height; ++y)
		for (Int x = 0; x < width; ++x)
		{
			Real sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, parts = 0.0f;
			for (Int k = 0; k < 4; ++k)
			{
				const Int cx = x - ((k == 1 || k == 2) ? 1 : 0), cy = y - (k >= 2 ? 1 : 0);	// this point is corner k of the cell
				if (cx < 0 || cy < 0 || cx >= width - 1 || cy >= height - 1)
					continue;
				const UnsignedInt cell = table[(size_t)cy * width + cx];
				const UnsignedInt layer = ((cell >> 16) & 255) != 255 && ((cell >> (28 + k)) & 1) ? (cell >> 16) & 255 : ((cell >> 8) & 255) != 255 && ((cell >> (24 + k)) & 1) ? (cell >> 8) & 255 : cell & 255;
				const Material *m = layer < matters.size() ? matters[layer] : nullptr;
				parts += 1.0f;
				if (!m)
					continue;
				sum[0] += m->grass;
				sum[1] += m->dust;
				sum[2] += m->snow;
				sum[3] += m->grassLength;
			}
			auto byte = [&](Real value) { return (UnsignedByte)std::clamp(value / std::max(parts, 1.0f) * 255.0f + 0.5f, 0.0f, 255.0f); };
			nature[(size_t)y * width + x] = { byte(sum[0]), byte(sum[1]), byte(sum[2]), byte(sum[3] * 0.25f) };
		}
	to->setGroundNature(&nature[0].grass);
	W3DMapState::setNature(map, std::move(nature));
	fprintf(stderr, "[Landscape] ground with %d materials, %.0f MB\n", (Int)layers.size(), to->usedMemory() / 1048576.0);
	return TRUE;
}

// The device only passes on the textures of stages that are in use, and the shader of the engine leaves stage 1 and 2 switched off.
static void bindTextures(TextureClass *first, TextureClass *second, TextureClass *third)
{
	Renderer::Set_Texture(0, first);
	Renderer::Set_Texture(1, second);
	Renderer::Set_Texture(2, third);
	Renderer::Apply_Render_State_Changes();
	for (UnsignedInt stage = 0; stage < 3; ++stage)
		DX8Wrapper::Set_DX8_Texture_Stage_State(stage, D3DTSS_COLOROP, D3DTOP_MODULATE);
}

Bool W3DLandscape::beginTerrain(WorldHeightMap *map, TextureClass *clouds, TextureClass *lightMap, const Vector3 *depthFade)
{
	const Int level = getGroundLevel();
	Gfx::RHI::ILandscape *to = level > 0 && map && map != s_failed ? driver() : nullptr;
	if (!to)
		return FALSE;
	if (s_map != map || s_generation != to->generation())
	{
		if (s_map != map)
			mapGone(s_map);
		else	// the graphics card was lost in the middle of the match and is empty now
		{
			W3DMapState::mapGone();
			W3DGrass::mapGone();
		}
		s_generation = to->generation();
		if (!build(map))
		{
			s_failed = map;
			to->releaseGround();
			return FALSE;
		}
		s_map = map;
	}
	to->updateGroundHeights(map->getDataPtr());
	W3DMapState::update();

	Gfx::RHI::GfxGroundLight light;
	const RGBColor &ambient = TheGlobalData->m_terrainAmbient[0];
	light.ambient[0] = ambient.red;
	light.ambient[1] = ambient.green;
	light.ambient[2] = ambient.blue;
	light.count = std::min<Int>(TheGlobalData->m_numGlobalLights, 4);
	for (UnsignedInt i = 0; i < light.count; ++i)
	{
		const Coord3D &p = TheGlobalData->m_terrainLightPos[i];
		const Real length = std::max(sqrtf(p.x * p.x + p.y * p.y + p.z * p.z), 1.0e-6f);
		light.toLight[i][0] = -p.x / length;
		light.toLight[i][1] = -p.y / length;
		light.toLight[i][2] = -p.z / length;
		light.color[i][0] = TheGlobalData->m_terrainDiffuse[i].red;
		light.color[i][1] = TheGlobalData->m_terrainDiffuse[i].green;
		light.color[i][2] = TheGlobalData->m_terrainDiffuse[i].blue;
	}
	s_clouds = clouds;
	s_lightMap = lightMap;
	const Real stretch = 1.0f / (63.0f * MAP_XY_FACTOR / 2.0f); // as in W3DShaderManager.cpp
	if (clouds)
	{
		light.cloudScale = stretch;
		W3DShaderManager::getCloudOffset(light.cloudOffset[0], light.cloudOffset[1]);
	}
	if (lightMap)
		light.lightMapScale = stretch;
	if (depthFade)
	{
		light.waterFade[0] = depthFade->X;
		light.waterFade[1] = depthFade->Y;
		light.waterFade[2] = depthFade->Z;
		light.waterLevel = TheGlobalData->m_waterPositionZ;
	}
	light.wetness = W3DWeather::getWetness();
	to->setGroundLight(light);
	Gfx::RHI::GfxGroundQuality quality;
	quality.level = level;
	quality.sceneLight = Gfx::currentScene() != nullptr;
	to->setGroundQuality(quality);
	if (!to->setGroundPass(Gfx::RHI::GfxGroundPass::Terrain))
	{
		s_failed = map;
		s_map = nullptr;
		to->releaseGround();
		return FALSE;
	}
	s_drewGround = TRUE;
	bindTextures(clouds, lightMap, nullptr);
	return TRUE;
}

Bool W3DLandscape::beginDecals()
{
	Gfx::RHI::ILandscape *to = s_drewGround ? driver() : nullptr;
	return to && to->setGroundPass(Gfx::RHI::GfxGroundPass::Decal);
}

Bool W3DLandscape::beginSurfaces()
{
	Gfx::RHI::ILandscape *to = s_drewGround ? driver() : nullptr;
	return to && to->setGroundPass(Gfx::RHI::GfxGroundPass::Surface);
}

Bool W3DLandscape::finishGround()
{
	const Bool drew = s_drewGround;
	s_drewGround = FALSE;
	return drew;
}

void W3DLandscape::setDecalTexture(TextureClass *texture)
{
	bindTextures(texture, s_clouds, s_lightMap);
}

void W3DLandscape::end()
{
	if (Gfx::RHI::ILandscape *to = driver())
		to->setGroundPass(Gfx::RHI::GfxGroundPass::None);
	Renderer::Set_Texture(0, nullptr);
	Renderer::Set_Texture(1, nullptr);
	Renderer::Set_Texture(2, nullptr);
	DX8Wrapper::Set_DX8_Texture_Stage_State(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
	ShaderClass::Invalidate();
}
