// Definitive Edition: haze, dust, drifting snow and splashes for the Direct3D 11 driver, see GraphicsDriver/Air.h.
#pragma once

#include "D3D11SceneLight.h"
#include "GraphicsDriver/Air.h"

#include <d3d11.h>

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Air
{
public:
	/// Pictures of the map, see D3D11Landscape.h
	struct Map
	{
		ID3D11ShaderResourceView *shape = nullptr, *nature = nullptr, *water = nullptr, *fog = nullptr, *variation = nullptr;
		float border = 0.0f, cellSize = 10.0f, width = 1.0f, height = 1.0f, heightScale = 0.625f;
		ID3D11SamplerState *wrap = nullptr, *clamp = nullptr;
	};

	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile);
	void release();
	/// depth: what the picture shows until now. The target is bound again without it for this pass.
	bool draw(const RHI::GfxAir &air, const Map &map, ID3D11ShaderResourceView *depth, uint32_t samples);
	bool drawSplashes(const RHI::GfxSplashes &splashes, const Map &map);

private:
	struct alignas(16) Block // cbuffer Air in D3D11Air.cpp
	{
		float toWorld[4][4];
		float clip[4][4];
		float eye[4];
		float wind[4];
		float haze[4];
		float range[4];
		float dust[4];
		float snow[4];
		float map[4];
		float place[4];
		float screen[4];
		float splash[4];
	};

	bool compile();
	void fillMap(Block &block, const Map &map, const float fogScale[2]) const;
	bool upload(const Block &block);

	ID3D11Device *m_device = nullptr;
	ID3D11DeviceContext *m_context = nullptr;
	D3D11SceneLight::Compiler m_compile;
	bool m_failed = false;
	ID3D11VertexShader *m_vs = nullptr;
	ID3D11PixelShader *m_ps[2] = {}; // without and with samples
	ID3D11VertexShader *m_splashVS = nullptr;
	ID3D11PixelShader *m_splashPS = nullptr;
	ID3D11Buffer *m_block = nullptr;
	ID3D11RasterizerState *m_raster = nullptr;
	ID3D11DepthStencilState *m_noDepth = nullptr;
	ID3D11DepthStencilState *m_testDepth = nullptr;
	ID3D11BlendState *m_blend = nullptr;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
