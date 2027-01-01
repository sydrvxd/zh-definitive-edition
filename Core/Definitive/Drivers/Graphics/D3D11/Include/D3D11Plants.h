// Definitive Edition: trees and bushes for the Direct3D 11 driver, see GraphicsDriver/Plants.h.
#pragma once

#include "D3D11SceneLight.h"
#include "GraphicsDriver/Plants.h"

#include <d3d11.h>

#include <array>
#include <cstdint>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Plants
{
public:
	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile);
	void release();

	int32_t addModel(const RHI::GfxPlantModel &model); // -1: not possible
	void releaseModels();
	/// samples: of the target that is bound. color and relief: arrays with the pictures of leaves and bark. The caller restores the bindings.
	bool draw(const RHI::GfxPlantView &view, const RHI::GfxPlantInstance *instances, uint32_t numInstances, const RHI::GfxPlantGroup *groups, uint32_t numGroups,
		uint32_t samples, ID3D11ShaderResourceView *color, ID3D11ShaderResourceView *relief, ID3D11SamplerState *const (&samplers)[2]);
	uint64_t usedMemory() const { return m_bytes; }

private:
	struct Model
	{
		ID3D11Buffer *vertices = nullptr;
		ID3D11Buffer *indices  = nullptr;
		std::array<uint32_t, RHI::GfxPlantModel::kLods> first = {}, count = {};
		float look[4][4] = {};
	};
	struct alignas(16) Block // cbuffer Plants in D3D11Plants.cpp
	{
		float clip[4][4];
		float eye[4];
		float wind[4];
		float ambient[4];
		float toLight[4][4];
		float light[4][4];
		float info[4];
		float model[4][4];
	};
	bool compile();

	ID3D11Device *m_device = nullptr;
	ID3D11DeviceContext *m_context = nullptr;
	D3D11SceneLight::Compiler m_compile;
	bool m_failed = false;
	ID3D11VertexShader *m_vs = nullptr;
	ID3D11PixelShader *m_ps = nullptr;
	ID3D11PixelShader *m_shadowPS = nullptr;
	ID3D11VertexShader *m_flatVS = nullptr;
	ID3D11PixelShader *m_flatPS = nullptr;
	ID3D11InputLayout *m_layout = nullptr;
	ID3D11Buffer *m_block = nullptr;
	ID3D11Buffer *m_instances = nullptr;
	uint32_t m_capacity = 0u;
	ID3D11RasterizerState *m_raster[2] = {};
	ID3D11DepthStencilState *m_depth = nullptr;
	ID3D11DepthStencilState *m_marks[2] = {}; // shadows in the stencil buffer: seven bits, eight bits have to be 0
	ID3D11BlendState *m_blend[3] = {}; // solid, smooth edges by several samples, no colour at all
	std::vector<Model> m_models;
	uint64_t m_bytes = 0u;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
