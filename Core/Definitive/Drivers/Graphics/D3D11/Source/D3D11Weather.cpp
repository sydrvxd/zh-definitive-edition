// Definitive Edition: falling snow and rain for the Direct3D 11 driver, see GraphicsDriver/Weather.h.
//
// Slot: b6, the same as the plants.

#include "D3D11Weather.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

const char *kFallHlsl = R"HLSL(
cbuffer Fall : register(b6)
{
    float4 f_clip[4];
    float4 f_eye;
    float4 f_right;
    float4 f_up;
    float4 f_wind;     // direction, strength, seconds
    float4 f_color;    // w: 1 = rain
    float4 f_size;     // diameter, points of the picture for size 1 at distance 1, most points, strength of the layer
    float4 f_sway;     // width, two frequencies, number of the layer
    float4 f_velocity; // of the drops
    float4 f_middle;   // middle and length of the cube
    float4 f_offset;
};
struct VSOut
{
    float4 position : SV_POSITION;
    float4 place    : TEXCOORD0; // -1 to 1 across and along, points across, own number
    float  alpha    : TEXCOORD1;
    float  soft     : TEXCOORD2; // 1: out of focus
};
)HLSL";

const char *kFallVertexHlsl = R"HLSL(
uint3 mix3(uint3 v) // pcg3d
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}

float strengthAt(float2 world) // windAt() of SceneShared.h, also valid without the new light
{
    float along = dot(world, f_wind.xy), across = world.y * f_wind.x - world.x * f_wind.y, t = f_wind.w;
    return f_wind.z * (0.70 + 0.20 * sin(0.011 * along - 0.9 * t) + 0.10 * sin(0.027 * along + 0.013 * across - 1.7 * t + 1.0));
}

VSOut main(uint corner : SV_VertexID, uint number : SV_InstanceID)
{
    VSOut o = (VSOut)0;
    uint3 random = mix3(uint3(number, (uint)f_sway.w, 77u));
    float3 h = (random >> 8u) * (1.0 / 16777216.0);
    float3 k = (mix3(random) >> 8u) * (1.0 / 16777216.0);
    float box = f_middle.w;
    float3 part = frac((h * box + f_offset.xyz - f_middle.xyz) / box + 0.5) - 0.5;
    float3 p = f_middle.xyz + part * box;
    float3 border = abs(part) * 2.0;
    float fade = 1.0 - smoothstep(0.7, 1.0, max(border.x, max(border.y, border.z)));

    bool rain = f_color.w > 0.5;
    if (!rain)
    {
        // A flake swings while it falls, every one in its own way, and gusts push it.
        p.xy += f_sway.x * float2(sin(p.z * f_sway.y * (0.7 + 0.6 * k.x) + h.x * 40.0), sin(p.z * f_sway.z * (0.7 + 0.6 * k.y) + h.y * 40.0));
        p.xy += float2(sin(p.z * 0.9 + k.z * 40.0), cos(p.z * 0.8 + k.x * 40.0)) * 0.25;
    }
    p.xy += f_wind.xy * ((strengthAt(p.xy) - f_wind.z * 0.7) * (rain ? 3.0 : 9.0));

    float distance_ = max(length(p - f_eye.xyz), 0.1);
    float size = f_size.x * (rain ? 0.55 + 0.9 * k.y * k.y : 0.60 + 0.85 * k.y);
    float wanted = size * f_size.y / distance_; // points of the picture
    float points_ = clamp(wanted, rain ? 1.1 : 1.8, f_size.z);
    float share = saturate(wanted / points_);
    // Less than a point: the flake stays as big as a point and gets paler. Very near the lens it is out of focus.
    o.alpha = fade * f_size.w * (rain ? share : pow(share, 1.2)) * smoothstep(3.0, 12.0, distance_);
    o.soft = rain ? 0.0 : 1.0 - smoothstep(12.0, 30.0, distance_);
    o.alpha *= 1.0 - 0.45 * o.soft;
    float2 q = float2((corner & 1u) ? 1.0 : -1.0, (corner & 2u) ? 1.0 : -1.0);
    float half_ = points_ * 0.5 * distance_ / f_size.y;
    float3 at;
    if (rain)
    {
        float3 away = f_velocity.xyz / max(length(f_velocity.xyz), 0.01), look = normalize(p - f_eye.xyz);
        float3 side = cross(away, look);
        side /= max(length(side), 0.05);
        float long_ = f_velocity.w * (0.6 + 0.8 * k.z);
        at = p + side * (q.x * half_) + away * (q.y * 0.5 * long_);
    }
    else
    {
        float turn = k.x * 6.283 + (k.z - 0.5) * p.z * 0.35;
        float2 c = float2(cos(turn), sin(turn)) * half_ * 1.35; // room for the ragged edge
        at = p + f_right.xyz * (q.x * c.x - q.y * c.y) + f_up.xyz * (q.x * c.y + q.y * c.x);
    }
    float4 w = float4(at, 1.0);
    o.position = o.alpha > 0.004 ? float4(dot(f_clip[0], w), dot(f_clip[1], w), dot(f_clip[2], w), dot(f_clip[3], w)) : float4(2.0, 2.0, 2.0, 1.0);
    o.place = float4(q, points_, h.z);
    return o;
}
)HLSL";

const char *kFallPixelHlsl = R"HLSL(
float4 main(VSOut input) : SV_TARGET
{
    float a;
    if (f_color.w > 0.5)
        a = (1.0 - input.place.x * input.place.x) * saturate((1.0 - abs(input.place.y)) * 2.5);
    else
    {
        // A loose clump of crystals: round when it is small, with a ragged edge near by.
        float2 p = input.place.xy * 1.35;
        float r = length(p), turn = atan2(p.y, p.x), own = input.place.w * 40.0;
        float edge = 1.0 + saturate((input.place.z - 2.5) * 0.3) * (0.20 * sin(turn * 2.0 + own) + 0.14 * sin(turn * 3.0 + own * 1.7) + 0.09 * sin(turn * 5.0 + own * 2.3));
        a = 1.0 - smoothstep(0.35 * (1.0 - input.soft) * edge, edge, r);
    }
    a *= input.alpha;
    return float4(f_color.rgb * a, a);
}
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

bool D3D11Weather::create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile)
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
	ok = ok && SUCCEEDED(device->CreateRasterizerState(&raster, &m_raster));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_depth));
	D3D11_BLEND_DESC blend = {}; // the colour is already multiplied by alpha, the alpha of the picture is needed for the edges of the water
	D3D11_RENDER_TARGET_BLEND_DESC &to = blend.RenderTarget[0];
	to.BlendEnable = TRUE;
	to.SrcBlend = to.SrcBlendAlpha = D3D11_BLEND_ONE;
	to.DestBlend = to.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	to.BlendOp = to.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	to.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blend));
	if (!ok)
	{
		release();
	}
	return ok;
}

void D3D11Weather::release()
{
	safeRelease(m_vs);
	safeRelease(m_ps);
	safeRelease(m_block);
	safeRelease(m_raster);
	safeRelease(m_depth);
	safeRelease(m_blend);
	m_device = nullptr;
	m_context = nullptr;
	m_failed = false;
}

bool D3D11Weather::compile()
{
	if (m_vs || m_failed)
	{
		return m_vs != nullptr;
	}
	std::vector<uint8_t> vs, ps;
	const std::string base = kFallHlsl;
	m_failed = !m_compile("fall_vs", (base + kFallVertexHlsl).c_str(), "vs_5_0", vs) || !m_compile("fall_ps", (base + kFallPixelHlsl).c_str(), "ps_5_0", ps) ||
		FAILED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_ps)) || FAILED(m_device->CreateVertexShader(vs.data(), vs.size(), nullptr, &m_vs));
	if (m_failed)
	{
		fprintf(stderr, "[Definitive/D3D11] the shaders for snow and rain are not available\n");
		safeRelease(m_vs);
		safeRelease(m_ps);
	}
	return !m_failed;
}

bool D3D11Weather::drawFall(const RHI::GfxFall &fall)
{
	if (!m_device || !compile())
	{
		return false;
	}
	Block block = {};
	std::memcpy(block.clip, fall.clip, sizeof(block.clip));
	std::memcpy(block.eye, fall.eye, sizeof(fall.eye));
	std::memcpy(block.right, fall.right, sizeof(fall.right));
	std::memcpy(block.up, fall.up, sizeof(fall.up));
	std::memcpy(block.wind, fall.wind, sizeof(fall.wind));
	std::memcpy(block.color, fall.color, sizeof(fall.color));
	block.color[3] = fall.rain ? 1.0f : 0.0f;
	block.size[0] = fall.size;
	block.size[1] = fall.pixels;
	block.size[2] = fall.mostPixels;
	block.sway[0] = fall.sway;
	block.sway[1] = fall.frequency[0];
	block.sway[2] = fall.frequency[1];
	std::memcpy(block.velocity, fall.velocity, sizeof(fall.velocity));

	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	m_context->VSSetShader(m_vs, nullptr, 0u);
	m_context->PSSetShader(m_ps, nullptr, 0u);
	m_context->RSSetState(m_raster);
	m_context->OMSetDepthStencilState(m_depth, 0u);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(m_blend, kFactor, 0xffffffffu);
	m_context->VSSetConstantBuffers(6u, 1u, &m_block);
	m_context->PSSetConstantBuffers(6u, 1u, &m_block);
	for (uint32_t i = 0u; i < RHI::GfxFall::kLayers; ++i)
	{
		const RHI::GfxFallLayer &layer = fall.layers[i];
		if (layer.count == 0u || layer.strength <= 0.0f)
		{
			continue;
		}
		block.size[0] = fall.size * layer.size;
		block.size[3] = layer.strength;
		block.sway[3] = static_cast<float>(i);
		block.velocity[3] = fall.size * (i == 0u ? 7.0f : 10.0f); // streaks of rain
		for (int k = 0; k < 3; ++k)
		{
			block.middle[k] = fall.eye[k] + fall.forward[k] * layer.ahead;
			block.offset[k] = layer.offset[k];
		}
		block.middle[3] = layer.box;
		D3D11_MAPPED_SUBRESOURCE mapped = {};
		if (FAILED(m_context->Map(m_block, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
		{
			return false;
		}
		std::memcpy(mapped.pData, &block, sizeof(block));
		m_context->Unmap(m_block, 0u);
		m_context->DrawInstanced(4u, layer.count, 0u, 0u);
	}
	return true;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
