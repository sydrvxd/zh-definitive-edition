// Definitive Edition: blades of grass and loose stones for the Direct3D 11 driver, see GraphicsDriver/Grass.h.
#pragma once

#include "D3D11SceneLight.h"
#include "GraphicsDriver/Grass.h"

#include <d3d11.h>

#include <cstdint>
#include <string>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Grass
{
public:
	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile);
	void release();

	/// ground: the shader code of the ground with its buffer b5 and the pictures t8 to t13, which the caller has bound for the vertex shader as well.
	bool draw(const RHI::GfxGrass &grass, const RHI::GfxGrassPatch *patches, uint32_t count, float heightScale, const std::string &ground, ID3D11ShaderResourceView *nature,
		ID3D11ShaderResourceView *cover, ID3D11ShaderResourceView *fog);

private:
	struct alignas(16) Block // cbuffer Grass in D3D11Grass.cpp
	{
		float clip[4][4];
		float eye[4];
		float wind[4];
		float size[4];
		float place[4];
		float stones[4];
	};

	bool compile(const std::string &ground);
	void drawStones(const RHI::GfxGrass &grass, uint32_t first);

	ID3D11Device *m_device = nullptr;
	ID3D11DeviceContext *m_context = nullptr;
	D3D11SceneLight::Compiler m_compile;
	bool m_failed = false;
	ID3D11VertexShader *m_vs[2] = {};
	ID3D11PixelShader *m_ps = nullptr;
	enum StoneShader { StoneFine, StoneCoarse, StonePebble, StoneShadow, StoneShaders };
	ID3D11VertexShader *m_stoneVs[StoneShaders] = {};
	ID3D11PixelShader *m_stonePs = nullptr, *m_stoneShadowPs = nullptr;
	ID3D11InputLayout *m_layout = nullptr;
	ID3D11Buffer *m_block = nullptr;
	ID3D11Buffer *m_patches = nullptr;
	uint32_t m_capacity = 0u;
	ID3D11Texture2D *m_pressed = nullptr;
	ID3D11ShaderResourceView *m_pressedSRV = nullptr;
	ID3D11RasterizerState *m_raster = nullptr;
	ID3D11DepthStencilState *m_depth = nullptr;
	ID3D11BlendState *m_blend = nullptr;
	ID3D11RasterizerState *m_shadowRaster = nullptr;
	ID3D11DepthStencilState *m_shadowDepth = nullptr;
	ID3D11BlendState *m_shadowBlend = nullptr;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
