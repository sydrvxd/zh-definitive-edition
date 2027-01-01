// Definitive Edition: haze, dust, drifting snow and splashes for the Direct3D 11 driver, see GraphicsDriver/Air.h.
//
// Slots: b6; t8 to t13; s6, s7, for pixels and vertices. The colour is multiplied by the fog of war: what a player has never seen stays black.

#include "D3D11Air.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

const char *kAirHlsl = R"HLSL(
cbuffer Air : register(b6)
{
    float4 a_toWorld[4];
    float4 a_clip[4];
    float4 a_eye;
    float4 a_wind;   // direction, strength, seconds
    float4 a_haze;   // colour, strength
    float4 a_range;  // start, 1 / length, drift
    float4 a_dust;
    float4 a_snow;
    float4 a_map;    // border in cells, 1 / size of a cell, cells across, cells up
    float4 a_place;  // scale of the fog, height of a step, -
    float4 a_screen; // 1 / width, 1 / height of the view, its corner
    float4 a_splash; // middle, reach, size of 1 unit at distance 1
};
#ifdef SAMPLES
Texture2DMS<float> a_depth  : register(t8);
#else
Texture2D<float> a_depth    : register(t8);
#endif
Texture2D<float4> a_shape   : register(t9);  // normal x, y, height
Texture2D<float4> a_nature  : register(t10); // grass, dust, snow, length
Texture2D<float> a_water    : register(t11);
Texture2D<float> a_fog      : register(t12);
Texture2D<float4> a_noise   : register(t13);
SamplerState a_wrap  : register(s6);
SamplerState a_clamp : register(s7);

float2 mapPlace(float2 world) { return (world * a_map.y + a_map.x + 0.5) / a_map.zw; }

float gustAt(float2 world) // windAt() of SceneShared.h
{
    float along = dot(world, a_wind.xy), across = world.y * a_wind.x - world.x * a_wind.y, t = a_wind.w;
    return a_wind.z * (0.70 + 0.20 * sin(0.011 * along - 0.9 * t) + 0.10 * sin(0.027 * along + 0.013 * across - 1.7 * t + 1.0));
}
)HLSL";

const char *kAirVertexHlsl = R"HLSL(
float4 main(uint number : SV_VertexID) : SV_POSITION
{
    return float4(number == 1u ? 3.0 : -1.0, number == 2u ? 3.0 : -1.0, 0.0, 1.0);
}
)HLSL";

const char *kAirPixelHlsl = R"HLSL(
float4 main(float4 position : SV_POSITION) : SV_TARGET
{
#ifdef SAMPLES
    float depth = a_depth.Load(int2(position.xy), 0);
#else
    float depth = a_depth.Load(int3(position.xy, 0));
#endif
    float2 ndc = ((position.xy - a_screen.zw) * a_screen.xy * 2.0 - 1.0) * float2(1.0, -1.0);
    float4 p = float4(ndc, min(depth, 0.99999), 1.0);
    p = float4(dot(a_toWorld[0], p), dot(a_toWorld[1], p), dot(a_toWorld[2], p), dot(a_toWorld[3], p));
    float3 world = p.xyz / p.w;
    float seen = a_fog.SampleLevel(a_clamp, world.xy * a_place.xy, 0.0);
    if (seen <= 0.004) return float4(0.0, 0.0, 0.0, 0.0);

    float far_ = length(world - a_eye.xyz);
    float haze = a_haze.w * (1.0 - exp(-max(far_ - a_range.x, 0.0) * a_range.y));
    float3 color = a_haze.rgb * haze;
    float cover = haze;

    [branch] if (a_dust.w + a_snow.w > 0.0)
    {
        float2 at = mapPlace(world.xy);
        float4 nature = a_nature.SampleLevel(a_clamp, at, 0.0);
        float loose = nature.g * a_dust.w + nature.b * a_snow.w;
        [branch] if (loose > 0.004)
        {
            float ground = a_shape.SampleLevel(a_clamp, at, 0.0).z * a_place.z;
            float water = a_water.SampleLevel(a_clamp, at, 0.0);
            // long veils close to the ground, thin ones in them; both move with the wind, the thin ones faster
            float2 q = float2(dot(world.xy, a_wind.xy), world.y * a_wind.x - world.x * a_wind.y);
            float bend = a_noise.SampleLevel(a_wrap, q / 1440.0, 0.0).g - 0.5;
            float veil = a_noise.Sample(a_wrap, float2(q.x / 960.0 - a_range.z / 2880.0 * 3.0, q.y / 320.0 + bend * 0.25)).r;
            float thin = a_noise.Sample(a_wrap, float2(q.x / 288.0 - a_range.z / 2880.0 * 15.0, q.y / 48.0 + bend * 1.2)).b;
            float finer = a_noise.Sample(a_wrap, float2(q.x / 90.0 - a_range.z / 2880.0 * 48.0, q.y / 20.0 + bend * 2.0)).a;
            float amount = smoothstep(0.42, 0.85, veil) * (0.25 + 1.1 * smoothstep(0.40, 0.75, thin) * (0.55 + 0.9 * finer));
            amount *= saturate(gustAt(world.xy) * 1.5) * exp(-max(world.z - ground, 0.0) * 0.30) * (water > ground + 0.2 ? 0.0 : 1.0);
            float a = saturate(loose * amount);
            float3 tone = (a_dust.rgb * nature.g * a_dust.w + a_snow.rgb * nature.b * a_snow.w) / max(loose, 0.001);
            color = color * (1.0 - a) + tone * a;
            cover = 1.0 - (1.0 - cover) * (1.0 - a);
        }
    }
    float grain = frac(52.9829189 * frac(dot(position.xy, float2(0.06711056, 0.00583715)))) - 0.5; // no steps in the soft colours
    return float4(max(color * seen + grain * (cover * 0.012), 0.0), cover);
}
)HLSL";

const char *kSplashVertexHlsl = R"HLSL(
struct SplashOut
{
    float4 position : SV_POSITION;
    float4 place    : TEXCOORD0; // -1 to 1 across and up, age, 1 = on water
    float  alpha    : TEXCOORD1;
};
uint3 mix3(uint3 v) // pcg3d
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
SplashOut main(uint corner : SV_VertexID, uint number : SV_InstanceID)
{
    SplashOut o = (SplashOut)0;
    o.position = float4(2.0, 2.0, 2.0, 1.0);
    float3 h = (mix3(uint3(number, 3u, 5u)) >> 8u) * (1.0 / 16777216.0);
    float time = a_wind.w * (1.6 + 0.8 * h.z) + h.x * 7.0; // lives of this drop
    float3 k = (mix3(uint3(number, (uint)floor(time), 11u)) >> 8u) * (1.0 / 16777216.0);
    float age = frac(time), side = a_splash.z * 2.0;
    float2 at = a_splash.xy + (frac((k.xy * side - a_splash.xy) / side) - 0.5) * side; // stands still in the world when the camera moves
    float2 map_ = mapPlace(at);
    if (any(map_ < 0.0) || any(map_ > 1.0)) return o;
    float seen = a_fog.SampleLevel(a_clamp, at * a_place.xy, 0.0);
    float ground = a_shape.SampleLevel(a_clamp, map_, 0.0).z * a_place.z, water = a_water.SampleLevel(a_clamp, map_, 0.0);
    bool wet = water > ground + 0.1;
    float z = (wet ? water : ground) + 0.35;
    float2 q = float2((corner & 1u) ? 1.0 : -1.0, (corner & 2u) ? 1.0 : -1.0);
    float size = (wet ? 0.35 + 1.5 * age : 0.25 + 0.55 * age) * (0.7 + 0.6 * k.z);
    float distance_ = max(length(float3(at, z) - a_eye.xyz), 1.0);
    size = max(size, 1.3 * distance_ / a_splash.w);
    float4 w = float4(at + q * size, z, 1.0);
    o.position = float4(dot(a_clip[0], w), dot(a_clip[1], w), dot(a_clip[2], w), dot(a_clip[3], w));
    o.position.z -= 0.0002 * o.position.w; // not swallowed by the slope that it lies on
    o.place = float4(q, age, wet ? 1.0 : 0.0);
    o.alpha = (1.0 - age) * (1.0 - age) * seen * (wet ? 1.0 : 0.8) * a_haze.w;
    return o;
}
)HLSL";

const char *kSplashPixelHlsl = R"HLSL(
struct SplashOut
{
    float4 position : SV_POSITION;
    float4 place    : TEXCOORD0;
    float  alpha    : TEXCOORD1;
};
float4 main(SplashOut input) : SV_TARGET
{
    float r = length(input.place.xy);
    float ring = saturate(1.0 - abs(r - 0.78) * 5.5), dot_ = saturate(1.0 - r * 1.6) * (1.0 - input.place.w);
    float a = max(ring, dot_) * input.alpha;
    return float4(a_haze.rgb * a, a);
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

bool invert(const float (&from)[4][4], float (&to)[4][4])
{
	double m[4][8] = {};
	for (int row = 0; row < 4; ++row)
	{
		for (int col = 0; col < 4; ++col)
			m[row][col] = from[row][col];
		m[row][4 + row] = 1.0;
	}
	for (int col = 0; col < 4; ++col)
	{
		int best = col;
		for (int row = col + 1; row < 4; ++row)
			if (std::fabs(m[row][col]) > std::fabs(m[best][col]))
				best = row;
		if (std::fabs(m[best][col]) < 1.0e-12)
			return false;
		for (int k = 0; k < 8; ++k)
			std::swap(m[col][k], m[best][k]);
		const double scale = 1.0 / m[col][col];
		for (int k = 0; k < 8; ++k)
			m[col][k] *= scale;
		for (int row = 0; row < 4; ++row)
			if (row != col)
			{
				const double part = m[row][col];
				for (int k = 0; k < 8; ++k)
					m[row][k] -= part * m[col][k];
			}
	}
	for (int row = 0; row < 4; ++row)
		for (int col = 0; col < 4; ++col)
			to[row][col] = static_cast<float>(m[row][4 + col]);
	return true;
}

} // namespace

bool D3D11Air::create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile)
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
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_noDepth));
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_testDepth));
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

void D3D11Air::release()
{
	safeRelease(m_vs);
	safeRelease(m_ps[0]);
	safeRelease(m_ps[1]);
	safeRelease(m_splashVS);
	safeRelease(m_splashPS);
	safeRelease(m_block);
	safeRelease(m_raster);
	safeRelease(m_noDepth);
	safeRelease(m_testDepth);
	safeRelease(m_blend);
	m_device = nullptr;
	m_context = nullptr;
	m_failed = false;
}

bool D3D11Air::compile()
{
	if (m_vs || m_failed)
	{
		return m_vs != nullptr;
	}
	m_failed = true;
	const std::string base = kAirHlsl, sampled = "#define SAMPLES 1\n" + base;
	std::vector<uint8_t> vs, ps, psSamples, splashVS, splashPS;
	const bool ok = m_compile("air_vs", (base + kAirVertexHlsl).c_str(), "vs_5_0", vs) && m_compile("air_ps", (base + kAirPixelHlsl).c_str(), "ps_5_0", ps) &&
		m_compile("air_ps_samples", (sampled + kAirPixelHlsl).c_str(), "ps_5_0", psSamples) && m_compile("splash_vs", (base + kSplashVertexHlsl).c_str(), "vs_5_0", splashVS) &&
		m_compile("splash_ps", (base + kSplashPixelHlsl).c_str(), "ps_5_0", splashPS) &&
		SUCCEEDED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_ps[0])) && SUCCEEDED(m_device->CreatePixelShader(psSamples.data(), psSamples.size(), nullptr, &m_ps[1])) &&
		SUCCEEDED(m_device->CreatePixelShader(splashPS.data(), splashPS.size(), nullptr, &m_splashPS)) &&
		SUCCEEDED(m_device->CreateVertexShader(splashVS.data(), splashVS.size(), nullptr, &m_splashVS)) && SUCCEEDED(m_device->CreateVertexShader(vs.data(), vs.size(), nullptr, &m_vs));
	if (!ok)
	{
		fprintf(stderr, "[Definitive/D3D11] the shaders for haze and dust are not available\n");
		return false;
	}
	m_failed = false;
	return true;
}

void D3D11Air::fillMap(Block &block, const Map &map, const float fogScale[2]) const
{
	block.map[0] = map.border;
	block.map[1] = 1.0f / map.cellSize;
	block.map[2] = map.width;
	block.map[3] = map.height;
	block.place[0] = fogScale[0];
	block.place[1] = fogScale[1];
	block.place[2] = map.heightScale * 32767.0f / 128.0f;
}

bool D3D11Air::upload(const Block &block)
{
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(m_context->Map(m_block, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
	{
		return false;
	}
	std::memcpy(mapped.pData, &block, sizeof(block));
	m_context->Unmap(m_block, 0u);
	return true;
}

bool D3D11Air::draw(const RHI::GfxAir &air, const Map &map, ID3D11ShaderResourceView *depth, uint32_t samples)
{
	if (!m_device || !depth || !map.shape || !map.nature || !map.water || !map.fog || !map.variation || !compile())
	{
		return false;
	}
	Block block = {};
	std::memcpy(block.clip, air.clip, sizeof(block.clip));
	if (!invert(air.clip, block.toWorld))
	{
		return false;
	}
	std::memcpy(block.eye, air.eye, sizeof(air.eye));
	std::memcpy(block.wind, air.wind, sizeof(air.wind));
	std::memcpy(block.haze, air.haze, sizeof(air.haze));
	block.range[0] = air.hazeStart;
	block.range[1] = 1.0f / air.hazeLength;
	block.range[2] = air.drift[0];
	block.range[3] = air.drift[1];
	std::memcpy(block.dust, air.dust, sizeof(air.dust));
	std::memcpy(block.snow, air.snow, sizeof(air.snow));
	fillMap(block, map, air.fogScale);
	D3D11_VIEWPORT viewport = {};
	UINT count = 1u;
	m_context->RSGetViewports(&count, &viewport);
	if (count == 0u || viewport.Width < 1.0f || viewport.Height < 1.0f)
	{
		return false;
	}
	block.screen[0] = 1.0f / viewport.Width;
	block.screen[1] = 1.0f / viewport.Height;
	block.screen[2] = viewport.TopLeftX;
	block.screen[3] = viewport.TopLeftY;
	if (!upload(block))
	{
		return false;
	}
	ID3D11RenderTargetView *target = nullptr;
	ID3D11DepthStencilView *targetDepth = nullptr;
	m_context->OMGetRenderTargets(1u, &target, &targetDepth);
	m_context->OMSetRenderTargets(1u, &target, nullptr);

	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_vs, nullptr, 0u);
	m_context->PSSetShader(m_ps[samples > 1u ? 1 : 0], nullptr, 0u);
	m_context->RSSetState(m_raster);
	m_context->OMSetDepthStencilState(m_noDepth, 0u);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(m_blend, kFactor, 0xffffffffu);
	m_context->PSSetConstantBuffers(6u, 1u, &m_block);
	ID3D11SamplerState *samplers[2] = { map.wrap, map.clamp };
	m_context->PSSetSamplers(6u, 2u, samplers);
	ID3D11ShaderResourceView *views[6] = { depth, map.shape, map.nature, map.water, map.fog, map.variation };
	m_context->PSSetShaderResources(8u, 6u, views);
	m_context->Draw(3u, 0u);
	ID3D11ShaderResourceView *none[6] = {};
	m_context->PSSetShaderResources(8u, 6u, none);
	m_context->OMSetRenderTargets(1u, &target, targetDepth);
	safeRelease(target);
	safeRelease(targetDepth);
	return true;
}

bool D3D11Air::drawSplashes(const RHI::GfxSplashes &splashes, const Map &map)
{
	if (!m_device || !map.shape || !map.water || !map.fog || !compile())
	{
		return false;
	}
	Block block = {};
	std::memcpy(block.clip, splashes.clip, sizeof(block.clip));
	std::memcpy(block.eye, splashes.eye, sizeof(splashes.eye));
	std::memcpy(block.haze, splashes.color, sizeof(splashes.color));
	block.wind[3] = splashes.seconds;
	block.splash[0] = splashes.middle[0];
	block.splash[1] = splashes.middle[1];
	block.splash[2] = splashes.reach;
	block.splash[3] = splashes.pixels;
	fillMap(block, map, splashes.fogScale);
	if (!upload(block))
	{
		return false;
	}
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	m_context->VSSetShader(m_splashVS, nullptr, 0u);
	m_context->PSSetShader(m_splashPS, nullptr, 0u);
	m_context->RSSetState(m_raster);
	m_context->OMSetDepthStencilState(m_testDepth, 0u);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(m_blend, kFactor, 0xffffffffu);
	m_context->VSSetConstantBuffers(6u, 1u, &m_block);
	m_context->PSSetConstantBuffers(6u, 1u, &m_block);
	ID3D11SamplerState *samplers[2] = { map.wrap, map.clamp };
	m_context->VSSetSamplers(6u, 2u, samplers);
	ID3D11ShaderResourceView *views[5] = { map.shape, map.nature, map.water, map.fog, map.variation };
	m_context->VSSetShaderResources(9u, 5u, views);
	m_context->DrawInstanced(4u, splashes.count, 0u, 0u);
	ID3D11ShaderResourceView *none[5] = {};
	m_context->VSSetShaderResources(9u, 5u, none);
	return true;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
