// Definitive Edition: ground, plants and weather for the Direct3D 11 driver, see GraphicsDriver/Landscape.h.
#pragma once

#include "D3D11Air.h"
#include "D3D11Grass.h"
#include "D3D11Plants.h"
#include "D3D11SceneLight.h"
#include "D3D11Weather.h"
#include "GraphicsDriver/Landscape.h"

#include <d3d11.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Landscape : public RHI::ILandscape
{
public:
	static constexpr uint32_t kMaxLayers = 128u;

	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile);
	void release();
	bool isReady() const { return m_device != nullptr; }
	uint32_t generation() const override { return m_generation; }
	/// begin: makes sure that the target is bound and returns its samples (0: nothing can be drawn); end: the other code binds its states again
	/// depth: the depth of the bound target for reading
	void setDrawHooks(std::function<uint32_t()> begin, std::function<void()> end, std::function<ID3D11ShaderResourceView *()> depth)
	{
		m_beginDraw = std::move(begin);
		m_endDraw = std::move(end);
		m_sceneDepth = std::move(depth);
	}

	/// The pixel shader for the draws at the moment, null: the usual one. multiplies: the draw only darkens what is there (fog of war).
	ID3D11PixelShader *groundShader(bool relief, bool multiplies) const;

	bool setGroundLayers(const RHI::GfxGroundLayer *layers, const RHI::GfxGroundImage *images, uint32_t count, uint32_t size) override;
	bool setGroundDetails(const RHI::GfxGroundImage *images, uint32_t count, uint32_t size) override;
	bool setGroundMap(const RHI::GfxGroundMap &map) override;
	void updateGroundHeights(const uint8_t *heights) override;
	void setGroundLight(const RHI::GfxGroundLight &light) override;
	void setGroundQuality(const RHI::GfxGroundQuality &quality) override;
	void releaseGround() override;
	bool setGroundPass(RHI::GfxGroundPass pass) override;
	bool setGroundNature(const uint8_t *rgba) override;
	bool setGroundCover(const uint8_t *cover, uint32_t width, uint32_t height) override;
	bool setWater(const float *heights) override;
	bool setFog(const uint8_t *fog, uint32_t width, uint32_t height) override;
	bool drawGrass(const RHI::GfxGrass &grass, const RHI::GfxGrassPatch *patches, uint32_t count) override;
	bool setPlantImages(const RHI::GfxGroundImage *images, uint32_t count, uint32_t size) override;
	int32_t addPlant(const RHI::GfxPlantModel &model) override { return m_plants.addModel(model); }
	bool drawPlants(const RHI::GfxPlantView &view, const RHI::GfxPlantInstance *instances, uint32_t numInstances, const RHI::GfxPlantGroup *groups, uint32_t numGroups) override;
	bool drawFall(const RHI::GfxFall &fall) override;
	bool drawAir(const RHI::GfxAir &air) override;
	bool drawSplashes(const RHI::GfxSplashes &splashes) override;
	uint64_t usedMemory() const override;

private:
	struct Picture
	{
		ID3D11Texture2D *texture = nullptr;
		ID3D11ShaderResourceView *srv = nullptr;
		uint64_t bytes = 0u;
	};
	struct alignas(16) GroundBlock // cbuffer Ground in D3D11Landscape.cpp
	{
		float map[4];
		float ambient[4];
		float toLight[4][4];
		float light[4][4];
		float cloud[4];
		float lightMap[4];
		float fade[4];
		float amount[4];
		float wet[4];
		float layers[kMaxLayers][3][4];
	};

	static void releasePicture(Picture &picture);
	bool createArray(Picture &picture, const RHI::GfxGroundImage *images, bool relief, uint32_t count, uint32_t size);
	bool createPicture(Picture &picture, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t pixelBytes, const void *data);
	bool updatePicture(Picture &picture, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t pixelBytes, const void *data);
	std::string groundHeader(int32_t level) const;
	D3D11Air::Map airMap() const;
	bool createVariation();
	bool compileGround();
	void releaseShaders();
	void fillShape(uint32_t top, uint32_t bottom, std::vector<int16_t> &out) const;

	ID3D11Device *m_device = nullptr;
	uint32_t m_generation = 0u; // how often it was created
	ID3D11DeviceContext *m_context = nullptr;
	D3D11SceneLight::Compiler m_compile;

	RHI::GfxGroundPass m_pass = RHI::GfxGroundPass::None;
	RHI::GfxGroundQuality m_quality;
	int32_t m_compiledLevel = 0;
	ID3D11PixelShader *m_terrainPS = nullptr;
	std::array<ID3D11PixelShader *, 2> m_decalPS = {}; // without and with relief
	ID3D11PixelShader *m_surfacePS = nullptr;
	ID3D11Buffer *m_groundCB = nullptr;
	GroundBlock m_ground = {};
	bool m_groundChanged = true;
	ID3D11SamplerState *m_wrap = nullptr;
	ID3D11SamplerState *m_clamp = nullptr;

	Picture m_shape;     // for every point of the map: normal x and y, height, free
	Picture m_cells;
	Picture m_color;
	Picture m_relief;
	Picture m_details;
	Picture m_variation; // soft noise without a border
	Picture m_nature;
	Picture m_cover;
	Picture m_fog;
	Picture m_water;
	uint32_t m_width = 0u, m_height = 0u;
	float m_cellSize = 10.0f, m_heightScale = 0.625f;
	std::vector<uint8_t> m_heights;

	std::function<uint32_t()> m_beginDraw;
	std::function<void()> m_endDraw;
	std::function<ID3D11ShaderResourceView *()> m_sceneDepth;
	D3D11Plants m_plants;
	D3D11Grass m_grass;
	D3D11Weather m_weather;
	D3D11Air m_air;
	Picture m_leaves;
	Picture m_leavesRelief;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
