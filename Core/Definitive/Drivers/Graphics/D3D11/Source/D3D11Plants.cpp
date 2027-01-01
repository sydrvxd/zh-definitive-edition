// Definitive Edition: trees and bushes for the Direct3D 11 driver, see GraphicsDriver/Plants.h.
//
// Slots: b6; t8, t9; s6; the vertex buffers 2 and 3. The caller binds the ground pictures again before they are needed.

#include "D3D11Plants.h"
#include "SceneSharedHlsl.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

const char *kPlantsHlsl = R"HLSL(
cbuffer Plants : register(b6)
{
    float4 p_clip[4];
    float4 p_eye;
    float4 p_wind;     // direction, strength, seconds
    float4 p_ambient;  // w: number of lights
    float4 p_toLight[4];
    float4 p_light[4];
    float4 p_info;     // 1 = shadow map and lamps are valid, 1 = several samples per point, 1 = relief
    float4 p_model;    // height, radius, snow, light through the leaves
    float4 p_colors[3];
};

struct VSOut
{
    float4 position : SV_POSITION;
    float3 world    : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float4 uv       : TEXCOORD2; // u, v, layer, place between the colours
    float4 look     : TEXCOORD3; // light in the crown, 1 = leaf, brightness, height 0 to 1
};
)HLSL";

const char *kPlantsVertexHlsl = R"HLSL(
struct VSIn
{
    float3 position : POSITION;
    float4 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float4 wind     : TEXCOORD1;
    float4 look     : TEXCOORD2;
    float4 row0     : TEXCOORD3;
    float4 row1     : TEXCOORD4;
    float4 row2     : TEXCOORD5;
    float4 extra    : TEXCOORD6; // phase, brightness, height of the ground, share of the wind
};

float strengthAt(float2 world) // windAt() of SceneShared.h, also valid without the new light
{
    float along = dot(world, p_wind.xy), across = world.y * p_wind.x - world.x * p_wind.y, t = p_wind.w;
    return p_wind.z * (0.70 + 0.20 * sin(0.011 * along - 0.9 * t) + 0.10 * sin(0.027 * along + 0.013 * across - 1.7 * t + 1.0));
}

VSOut main(VSIn input)
{
    VSOut o;
    float4 at = float4(input.position, 1.0);
    float3 world = float3(dot(input.row0, at), dot(input.row1, at), dot(input.row2, at));
    float3 normal = normalize(float3(dot(input.row0.xyz, input.normal.xyz), dot(input.row1.xyz, input.normal.xyz), dot(input.row2.xyz, input.normal.xyz)));
    float size = length(input.row2.xyz), tall = p_model.x * size;
    float h = saturate((world.z - input.extra.z) / tall);
#ifdef FLAT
    // down along the light until the ground, which rises or falls evenly in this direction
    float2 away_ = -p_toLight[0].xy / max(p_toLight[0].z, 0.5 * length(p_toLight[0].xy)); // at most twice as long as the tree is tall
    float drop = max(world.z - input.extra.z, 0.0) / max(1.0 + input.extra.w * length(away_), 0.3);
    world = float3(world.xy + away_ * drop, input.extra.z + input.extra.w * length(away_) * drop + 0.9);
    float4 flat_ = float4(world, 1.0);
    o.position = float4(dot(p_clip[0], flat_), dot(p_clip[1], flat_), dot(p_clip[2], flat_), dot(p_clip[3], flat_));
    o.world = world;
    o.normal = normal;
    o.uv = float4(input.uv, floor(input.look.y * 255.0 + 0.5), input.look.x);
    o.look = float4(input.wind.w, input.look.z, input.extra.y, h);
    return o;
#endif

    // The whole plant leans and swings back slowly, the branches rock, the leaves flutter. The gusts are those of flags and smoke.
    float w = strengthAt(float2(input.row0.w, input.row1.w)) * 2.0 * input.extra.w, t = p_wind.w, phase = input.extra.x * 6.283;
    float lean = 0.055 * w * (0.8 + 0.30 * sin(1.25 * t + phase) + 0.12 * sin(2.13 * t + 2.0 * phase));
    float2 away = p_wind.xy * (lean * h * sqrt(h) * tall);
    world.xy += away;
    world.z -= dot(away, away) * 0.5 / max(h * tall, 0.1);
    float own = input.wind.z * 6.283 + phase;
    float rock = input.wind.x * min(tall, 40.0) * 0.011 * w;
    world += float3(p_wind.xy * (0.6 * sin(1.9 * t + own)), sin(2.57 * t + own * 1.7)) * rock;
    float flutter = input.wind.y * min(tall, 40.0) * 0.0065 * w;
    world += normal * (flutter * sin(6.3 * t + own * 5.0 + 0.4 * world.x)) + float3(p_wind.y, -p_wind.x, 0.5) * (flutter * 0.6 * sin(7.9 * t + own * 3.0));

    float4 p = float4(world, 1.0);
    o.position = float4(dot(p_clip[0], p), dot(p_clip[1], p), dot(p_clip[2], p), dot(p_clip[3], p));
    o.world = world;
    o.normal = normal;
    o.uv = float4(input.uv, floor(input.look.y * 255.0 + 0.5), input.look.x);
    o.look = float4(input.wind.w, input.look.z, input.extra.y, h);
    return o;
}
)HLSL";

const char *kPlantsPixelHlsl = R"HLSL(
Texture2DArray<float4> p_leaves : register(t8);
Texture2DArray<float2> p_relief : register(t9);
SamplerState p_wrap : register(s6);
// Leaves: the finer levels that a sampler for slanted surfaces mixes would lie below the limit of the cut on average, half of the crown was missing.
SamplerState p_even : register(s7);

#ifdef FLAT
void main(VSOut input)
{
    if (input.look.y > 0.5) clip(p_leaves.Sample(p_even, input.uv.xyz).a - 0.42);
}
#elif defined(SHADOW)
void main(VSOut input)
{
    if (input.look.y > 0.5) clip(p_leaves.Sample(p_even, input.uv.xyz).a - 0.42);
}
#else
float4 main(VSOut input) : SV_TARGET
{
    bool leaf = input.look.y > 0.5;
    float sharp = p_info.y > 0.0 ? 0.574 : 0.81; // the edges of the samples smooth it
    float2 along = ddx(input.uv.xy) * sharp, across = ddy(input.uv.xy) * sharp;
    float4 tex;
    [branch] if (leaf) tex = p_leaves.SampleGrad(p_even, input.uv.xyz, along, across);
    else tex = p_leaves.SampleGrad(p_wrap, input.uv.xyz, along, across);
    float alpha = 1.0;
    if (leaf)
    {
        // With several samples the edge of a leaf is smooth, without them it is cut.
        if (p_info.y > 0.0)
        {
            alpha = saturate((tex.a - 0.42) / max(fwidth(tex.a), 0.001) + 0.5);
            clip(alpha - 0.06);
        }
        else clip(tex.a - 0.42);
    }
    float3 shape = normalize(input.normal), normal = shape;
    [branch] if (p_info.z > 0.0)
    {
        float2 bump = p_relief.Sample(p_wrap, input.uv.xyz) * 2.0 - 1.0;
        float3 dpx = ddx(input.world), dpy = ddy(input.world);
        float2 dux = ddx(input.uv.xy), duy = ddy(input.uv.xy);
        float3 tx = cross(dpy, shape), ty = cross(shape, dpx);
        float side = dot(dpx, tx) < 0.0 ? -1.0 : 1.0;
        float3 tangent = (tx * dux.x + ty * duy.x) * side, down = (tx * dux.y + ty * duy.y) * side;
        float scale = max(dot(tangent, tangent), dot(down, down));
        if (scale > 1.0e-20) normal = normalize((tangent * bump.x - down * bump.y) * rsqrt(scale) + shape);
    }
    float3 color = tex.rgb * (1.0 / 0.7);
    float tone = tex.g / 0.7;
    color *= input.look.y > 0.85 ? lerp(p_colors[0].rgb, p_colors[1].rgb, saturate(input.uv.w * 0.5 + (tone - 0.7) * 0.8)) : p_colors[2].rgb; // dead leaves have the colour of the trunk
    if (p_model.z > 0.0)
    {
        // in patches on what points upwards, the same as snow_on() in Tools/Landscape/trees.py
        float lies = smoothstep(0.0, 0.22, shape.z * 0.22 + (tone - 0.95) * 1.5 + (input.uv.w - 0.5) * 0.45 - (0.75 - 1.5 * p_model.z));
        color = lerp(color, float3(0.86, 0.88, 0.92) * (0.75 + 0.35 * tone), lies * (leaf ? 1.0 : 0.5));
    }

    float inside = input.look.x; // light that gets into the crown
    float3 toEye = normalize(p_eye.xyz - input.world);
    float3 rest = p_ambient.rgb * (0.80 + 0.20 * shape.z), sun = float3(0.0, 0.0, 0.0);
    [loop] for (int i = 0; i < (int)p_ambient.w; ++i)
    {
        float facing = dot(normal, p_toLight[i].xyz);
        float hit = leaf ? saturate(facing * 0.72 + 0.28) : saturate(facing);
        if (i == 0)
        {
            sun = p_light[0].rgb * hit;
            if (leaf) sun += p_light[0].rgb * float3(0.85, 1.0, 0.45) * (p_model.w * 0.55 * pow(saturate(-dot(toEye, p_toLight[0].xyz)), 3.0));
        }
        else rest += p_light[i].rgb * hit;
    }
    float3 light = (rest + sun) * inside;
    [branch] if (p_info.x > 0.0)
    {
        // The leaves in front throw their shadow on those behind: a little away from the own surface, so that no leaf darkens itself.
        float visible = 1.0;
        [branch] if (u_shadowInfo.z > 0.0) visible = lerp(1.0, sunVisible(input.world + shape * 0.8 + p_toLight[0].xyz * (leaf ? 2.2 : 1.2)), u_shadowInfo.z);
        light *= lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), visible);
        light += lampLight(input.world, normal, leaf ? 0.9 : 0.3) * inside;
    }
    return float4(saturate(color * min(light, 1.15)) * input.look.z, alpha);
}
#endif
)HLSL";

template <typename T>
void safeRelease(T *&object)
{
	if (object)
	{
		object->Release();
		object = nullptr;
	}
}

} // namespace

bool D3D11Plants::create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile)
{
	release();
	m_device = device;
	m_context = context;
	m_compile = compile;
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = static_cast<UINT>(sizeof(Block));
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	bool ok = SUCCEEDED(device->CreateBuffer(&desc, nullptr, &m_block));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	raster.MultisampleEnable = TRUE;
	ok = ok && SUCCEEDED(device->CreateRasterizerState(&raster, &m_raster[0]));
	raster.DepthClipEnable = FALSE; // a tree above the picture of the sun still throws its shadow
	raster.SlopeScaledDepthBias = 1.5f;
	ok = ok && SUCCEEDED(device->CreateRasterizerState(&raster, &m_raster[1]));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_depth));
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	depth.StencilEnable = TRUE;
	depth.StencilWriteMask = 0xff;
	depth.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
	depth.FrontFace.StencilFailOp = depth.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
	depth.FrontFace.StencilPassOp = D3D11_STENCIL_OP_INCR_SAT;
	depth.BackFace = depth.FrontFace;
	for (int i = 0; i < 2; ++i)
	{
		depth.StencilReadMask = i == 0 ? 0x7f : 0xff;
		ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_marks[i]));
	}
	D3D11_BLEND_DESC blend = {};
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE; // the edges of the water need the alpha
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blend[0]));
	blend.AlphaToCoverageEnable = TRUE;
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blend[1]));
	blend.AlphaToCoverageEnable = FALSE;
	blend.RenderTarget[0].RenderTargetWriteMask = 0;
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blend[2]));
	if (!ok)
	{
		release();
	}
	return ok;
}

void D3D11Plants::release()
{
	releaseModels();
	safeRelease(m_vs);
	safeRelease(m_ps);
	safeRelease(m_shadowPS);
	safeRelease(m_flatVS);
	safeRelease(m_flatPS);
	safeRelease(m_layout);
	safeRelease(m_block);
	safeRelease(m_instances);
	m_capacity = 0u;
	for (int i = 0; i < 2; ++i)
	{
		safeRelease(m_raster[i]);
		safeRelease(m_blend[i]);
	}
	safeRelease(m_blend[2]);
	safeRelease(m_depth);
	safeRelease(m_marks[0]);
	safeRelease(m_marks[1]);
	m_device = nullptr;
	m_context = nullptr;
	m_failed = false;
}

void D3D11Plants::releaseModels()
{
	for (Model &model : m_models)
	{
		safeRelease(model.vertices);
		safeRelease(model.indices);
	}
	m_models.clear();
	m_bytes = 0u;
}

bool D3D11Plants::compile()
{
	if (m_vs || m_failed)
	{
		return m_vs != nullptr;
	}
	m_failed = true;
	const std::string base = getSceneSharedHlsl() + kPlantsHlsl;
	std::vector<uint8_t> vs, ps, shadow, flatVS, flatPS;
	if (!m_compile("plants_vs", (base + kPlantsVertexHlsl).c_str(), "vs_5_0", vs) ||
		!m_compile("plants_ps", (base + kPlantsPixelHlsl).c_str(), "ps_5_0", ps) ||
		!m_compile("plants_shadow", ("#define SHADOW 1\n" + base + kPlantsPixelHlsl).c_str(), "ps_5_0", shadow) ||
		!m_compile("plants_flat_vs", ("#define FLAT 1\n" + base + kPlantsVertexHlsl).c_str(), "vs_5_0", flatVS) ||
		!m_compile("plants_flat_ps", ("#define FLAT 1\n" + base + kPlantsPixelHlsl).c_str(), "ps_5_0", flatPS))
	{
		fprintf(stderr, "[Definitive/D3D11] the shaders for the trees are not available\n");
		return false;
	}
	using V = RHI::GfxPlantVertex;
	using I = RHI::GfxPlantInstance;
	const auto at = [](size_t offset) { return static_cast<UINT>(offset); };
	const D3D11_INPUT_ELEMENT_DESC elements[] = {
		{ "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 2u, at(offsetof(V, position)), D3D11_INPUT_PER_VERTEX_DATA, 0u },
		{ "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_SNORM, 2u, at(offsetof(V, normal)), D3D11_INPUT_PER_VERTEX_DATA, 0u },
		{ "TEXCOORD", 0u, DXGI_FORMAT_R16G16_FLOAT, 2u, at(offsetof(V, uv)), D3D11_INPUT_PER_VERTEX_DATA, 0u },
		{ "TEXCOORD", 1u, DXGI_FORMAT_R8G8B8A8_UNORM, 2u, at(offsetof(V, wind)), D3D11_INPUT_PER_VERTEX_DATA, 0u },
		{ "TEXCOORD", 2u, DXGI_FORMAT_R8G8B8A8_UNORM, 2u, at(offsetof(V, look)), D3D11_INPUT_PER_VERTEX_DATA, 0u },
		{ "TEXCOORD", 3u, DXGI_FORMAT_R32G32B32A32_FLOAT, 3u, at(offsetof(I, rows)), D3D11_INPUT_PER_INSTANCE_DATA, 1u },
		{ "TEXCOORD", 4u, DXGI_FORMAT_R32G32B32A32_FLOAT, 3u, at(offsetof(I, rows) + 16u), D3D11_INPUT_PER_INSTANCE_DATA, 1u },
		{ "TEXCOORD", 5u, DXGI_FORMAT_R32G32B32A32_FLOAT, 3u, at(offsetof(I, rows) + 32u), D3D11_INPUT_PER_INSTANCE_DATA, 1u },
		{ "TEXCOORD", 6u, DXGI_FORMAT_R32G32B32A32_FLOAT, 3u, at(offsetof(I, phase)), D3D11_INPUT_PER_INSTANCE_DATA, 1u },
	};
	const bool ok = SUCCEEDED(m_device->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)), vs.data(), vs.size(), &m_layout)) &&
		SUCCEEDED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_ps)) &&
		SUCCEEDED(m_device->CreatePixelShader(shadow.data(), shadow.size(), nullptr, &m_shadowPS)) &&
		SUCCEEDED(m_device->CreatePixelShader(flatPS.data(), flatPS.size(), nullptr, &m_flatPS)) &&
		SUCCEEDED(m_device->CreateVertexShader(flatVS.data(), flatVS.size(), nullptr, &m_flatVS)) &&
		SUCCEEDED(m_device->CreateVertexShader(vs.data(), vs.size(), nullptr, &m_vs));
	if (!ok)
	{
		safeRelease(m_vs);
		return false;
	}
	m_failed = false;
	return true;
}

int32_t D3D11Plants::addModel(const RHI::GfxPlantModel &from)
{
	if (!m_device || !from.vertices || !from.indices || from.numVertices == 0u || from.numIndices == 0u)
	{
		return -1;
	}
	Model model;
	D3D11_BUFFER_DESC desc = {};
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	desc.ByteWidth = from.numVertices * static_cast<UINT>(sizeof(RHI::GfxPlantVertex));
	D3D11_SUBRESOURCE_DATA data = { from.vertices, 0u, 0u };
	bool ok = SUCCEEDED(m_device->CreateBuffer(&desc, &data, &model.vertices));
	const uint32_t vertexBytes = desc.ByteWidth;
	desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
	desc.ByteWidth = from.numIndices * 4u;
	data.pSysMem = from.indices;
	ok = ok && SUCCEEDED(m_device->CreateBuffer(&desc, &data, &model.indices));
	if (!ok)
	{
		safeRelease(model.vertices);
		return -1;
	}
	for (uint32_t i = 0u; i < RHI::GfxPlantModel::kLods; ++i)
	{
		const bool valid = from.firstIndex[i] <= from.numIndices && from.countIndex[i] <= from.numIndices - from.firstIndex[i];
		model.first[i] = valid ? from.firstIndex[i] : 0u;
		model.count[i] = valid ? from.countIndex[i] : 0u;
	}
	model.look[0][0] = (std::max)(from.height, 0.1f);
	model.look[0][1] = from.radius;
	model.look[0][2] = from.snow;
	model.look[0][3] = from.through;
	for (int i = 0; i < 3; ++i)
	{
		std::memcpy(model.look[i + 1], from.colors[i], sizeof(from.colors[i]));
	}
	m_models.push_back(model);
	m_bytes += vertexBytes + desc.ByteWidth;
	return static_cast<int32_t>(m_models.size()) - 1;
}

bool D3D11Plants::draw(const RHI::GfxPlantView &view, const RHI::GfxPlantInstance *instances, uint32_t numInstances, const RHI::GfxPlantGroup *groups, uint32_t numGroups,
	uint32_t samples, ID3D11ShaderResourceView *color, ID3D11ShaderResourceView *relief, ID3D11SamplerState *const (&samplers)[2])
{
	if (!m_device || !color || !relief || numInstances == 0u || !compile())
	{
		return false;
	}
	if (numInstances > m_capacity)
	{
		safeRelease(m_instances);
		m_capacity = 0u;
		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = (numInstances + numInstances / 2u + 256u) * static_cast<UINT>(sizeof(RHI::GfxPlantInstance));
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(m_device->CreateBuffer(&desc, nullptr, &m_instances)))
		{
			return false;
		}
		m_capacity = desc.ByteWidth / static_cast<UINT>(sizeof(RHI::GfxPlantInstance));
	}
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(m_context->Map(m_instances, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
	{
		return false;
	}
	std::memcpy(mapped.pData, instances, numInstances * sizeof(RHI::GfxPlantInstance));
	m_context->Unmap(m_instances, 0u);

	Block block = {};
	std::memcpy(block.clip, view.clip, sizeof(block.clip));
	std::memcpy(block.eye, view.eye, sizeof(view.eye));
	std::memcpy(block.wind, view.wind, sizeof(view.wind));
	std::memcpy(block.ambient, view.ambient, sizeof(view.ambient));
	const uint32_t lights = (std::min)(view.lights, 4u);
	block.ambient[3] = static_cast<float>(lights);
	for (uint32_t i = 0u; i < lights; ++i)
	{
		std::memcpy(block.toLight[i], view.toLight[i], sizeof(view.toLight[i]));
		std::memcpy(block.light[i], view.color[i], sizeof(view.color[i]));
	}
	const bool flat = !view.shadowMap && view.shadowMarks != 0u, smooth = !view.shadowMap && !flat && samples > 1u;
	block.info[0] = view.sceneLight ? 1.0f : 0.0f;
	block.info[1] = smooth ? 1.0f : 0.0f;
	block.info[2] = view.relief ? 1.0f : 0.0f;

	m_context->IASetInputLayout(m_layout);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(flat ? m_flatVS : m_vs, nullptr, 0u);
	m_context->PSSetShader(flat ? m_flatPS : view.shadowMap ? m_shadowPS : m_ps, nullptr, 0u);
	m_context->RSSetState(m_raster[view.shadowMap ? 1 : 0]);
	m_context->OMSetDepthStencilState(flat ? m_marks[view.shadowMarks == 0xffu ? 1 : 0] : m_depth, 0u);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(m_blend[flat ? 2 : smooth ? 1 : 0], kFactor, 0xffffffffu);
	ID3D11ShaderResourceView *views[2] = { color, relief };
	m_context->PSSetShaderResources(8u, 2u, views);
	m_context->PSSetSamplers(6u, 2u, samplers);
	m_context->VSSetConstantBuffers(6u, 1u, &m_block);
	m_context->PSSetConstantBuffers(6u, 1u, &m_block);

	int32_t bound = -1;
	for (uint32_t i = 0u; i < numGroups; ++i)
	{
		const RHI::GfxPlantGroup &group = groups[i];
		if (group.model < 0 || static_cast<size_t>(group.model) >= m_models.size() || group.lod >= RHI::GfxPlantModel::kLods ||
			group.count == 0u || group.first + group.count > numInstances)
		{
			continue;
		}
		const Model &model = m_models[group.model];
		if (model.count[group.lod] == 0u)
		{
			continue;
		}
		if (bound != group.model)
		{
			std::memcpy(block.model, model.look, sizeof(block.model));
			if (FAILED(m_context->Map(m_block, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
			{
				continue;
			}
			std::memcpy(mapped.pData, &block, sizeof(block));
			m_context->Unmap(m_block, 0u);
			ID3D11Buffer *buffers[2] = { model.vertices, m_instances };
			const UINT strides[2] = { static_cast<UINT>(sizeof(RHI::GfxPlantVertex)), static_cast<UINT>(sizeof(RHI::GfxPlantInstance)) };
			const UINT offsets[2] = {};
			m_context->IASetVertexBuffers(2u, 2u, buffers, strides, offsets);
			m_context->IASetIndexBuffer(model.indices, DXGI_FORMAT_R32_UINT, 0u);
			bound = group.model;
		}
		m_context->DrawIndexedInstanced(model.count[group.lod], group.count, model.first[group.lod], 0, group.first);
	}
	return true;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
