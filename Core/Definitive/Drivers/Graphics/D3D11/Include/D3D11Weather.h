// Definitive Edition: falling snow and rain for the Direct3D 11 driver, see GraphicsDriver/Weather.h.
#pragma once

#include "D3D11SceneLight.h"
#include "GraphicsDriver/Weather.h"

#include <d3d11.h>

#include <cstdint>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Weather
{
public:
	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile);
	void release();

	/// The caller has bound the target with its depth and binds its own states again afterwards.
	bool drawFall(const RHI::GfxFall &fall);

private:
	struct alignas(16) Block // cbuffer Fall in D3D11Weather.cpp
	{
		float clip[4][4];
		float eye[4];
		float right[4];
		float up[4];
		float wind[4];
		float color[4];
		float size[4];
		float sway[4];
		float velocity[4];
		float middle[4];
		float offset[4];
	};

	bool compile();

	ID3D11Device *m_device = nullptr;
	ID3D11DeviceContext *m_context = nullptr;
	D3D11SceneLight::Compiler m_compile;
	bool m_failed = false;
	ID3D11VertexShader *m_vs = nullptr;
	ID3D11PixelShader *m_ps = nullptr;
	ID3D11Buffer *m_block = nullptr;
	ID3D11RasterizerState *m_raster = nullptr;
	ID3D11DepthStencilState *m_depth = nullptr;
	ID3D11BlendState *m_blend = nullptr;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
