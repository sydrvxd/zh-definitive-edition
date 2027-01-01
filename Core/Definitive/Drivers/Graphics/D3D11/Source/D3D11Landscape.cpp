// Definitive Edition: ground, plants and weather for the Direct3D 11 driver, see GraphicsDriver/Landscape.h.
//
// Slots that belong to this file: b5; t8 to t13; s6, s7. The slots of the combiner (0 to 4) and of the effects (b2 to b4, t5, t6, s5) are used as they are.

#include "D3D11Landscape.h"
#include "D3D11Shaders.h"
#include "SceneSharedHlsl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

constexpr UINT kFirstView = 8u, kNumViews = 7u;

const char *kGroundHlsl = R"HLSL(
cbuffer VertexUniforms : register(b2) // the first values of the vertex shader
{
    column_major float4x4 u_world;
    column_major float4x4 u_view;
};
cbuffer Ground : register(b5)
{
    float4 g_map;        // border in cells, 1 / size of a cell, cells across, cells up
    float4 g_ambient;    // w: number of lights
    float4 g_toLight[4];
    float4 g_light[4];
    float4 g_cloud;      // scale, offset, 1 = there are clouds
    float4 g_lightMap;   // scale, -, -, 1 = there is a light map
    float4 g_fade;       // colour deep under water, height of the water
    float4 g_amount;     // relief, detail, variation, 1 = shadow map and lamps are valid
    float4 g_wet;        // rain, 1 = g_water is valid, height of a step of the map
    float4 g_layers[MAX_LAYERS * 3]; // scale, offset x, y, made by hand | relief, depth, gloss, detail | average height, light that its own shadows leave, darkness when wet, share of grass
};
Texture2D<float4>      g_shape     : register(t8);  // normal x and y, height
Texture2D<uint>        g_cells     : register(t9);
Texture2DArray<float4> g_color     : register(t10); // A: height
Texture2DArray<float2> g_relief    : register(t11);
Texture2DArray<float4> g_details   : register(t12);
Texture2D<float4>      g_variation : register(t13);
Texture2D<float>       g_water     : register(t14);
SamplerState g_wrap  : register(s6);
SamplerState g_clamp : register(s7);

float3 worldPosition(float3 viewPos)
{
    return mul(viewPos - float3(u_view._m03, u_view._m13, u_view._m23), (float3x3)u_view);
}

float3 shapeNormal(float2 world)
{
    float2 at = world * g_map.y + g_map.x + 0.5;
    float2 slope = g_shape.SampleLevel(g_clamp, at / g_map.zw, 0.0).xy;
    return normalize(float3(slope, sqrt(saturate(1.0 - dot(slope, slope)))));
}

// Light of the map on the plain shape of the ground, like the original computes it for every corner.
float3 plainLight(float3 normal)
{
    float3 sum = g_ambient.rgb;
    [loop] for (int i = 0; i < (int)g_ambient.w; ++i)
        sum += g_light[i].rgb * saturate(dot(normal, g_toLight[i].xyz));
    return sum;
}

// The place where the shadow map is read, a little above the ground like in lightGround()
float3 shadowPlace(float3 world)
{
    return world + float3(0.0, 0.0, u_shadowInfo.y);
}

// 1: the sun shines here
float sunHere(float3 world, float3 shape)
{
    [branch] if (g_amount.w > 0.0 && u_shadowInfo.z > 0.0) 
        return sunVisibleSoft(shadowPlace(world), shape);
    return 1.0;
}

// The same with relief. open: how much of the sky is seen, sun: 0 in the shadow of a building or a stone
float3 reliefLight(float3 plain, float3 normal, float3 shape, float open, float sun)
{
    float3 brightest = normalize(float3(g_toLight[0].xy * 0.6, 1.0)); // the sky is a little brighter on the side of the sun
    float sky = open * (0.6 + 0.4 * saturate(dot(normal, brightest))) / (0.6 + 0.4 * saturate(dot(shape, brightest)));
    float half_ = lerp(1.0, open, 0.5);
    float3 sum = g_ambient.rgb * sky, rest = g_ambient.rgb; // rest: the plain light without the sun
    [loop] for (int i = 1; i < (int)g_ambient.w; ++i)
    {
        sum += g_light[i].rgb * (saturate(dot(normal, g_toLight[i].xyz)) * half_);
        rest += g_light[i].rgb * saturate(dot(shape, g_toLight[i].xyz));
    }
    float3 inShadow = min(sum / max(rest, 0.02), 1.6);
    sum += g_light[0].rgb * (saturate(dot(normal, g_toLight[0].xyz)) * half_);
    // The original cuts the light off at 1. The relief has to stay visible in full sunlight as well.
    float3 flat_ = min(plain, 1.0), lit = flat_ * min(sum / max(plain, 0.02), 1.6);
    // The original multiplies the shadow colour onto the finished light, without the sun only the other lights shape the relief.
    float3 dark = g_amount.w > 0.0 && u_shadowInfo.z > 0.0 ? u_shadowColor.rgb : float3(0.62, 0.62, 0.62);
    return lerp(min(flat_ * dark * inShadow, lit), lit, sun);
}

float3 lampsHere(float3 world, float3 normal)
{
    [branch] if (g_amount.w > 0.0) return lampLight(world, normal, 1.0); // as in lightGround()
    return float3(0.0, 0.0, 0.0);
}

float3 cloudsAndLightMap(float2 world, Texture2D clouds, Texture2D map)
{
    float3 factor = float3(1.0, 1.0, 1.0);
    if (g_cloud.w > 0.0) factor *= clouds.Sample(g_wrap, world * g_cloud.x + g_cloud.yz).rgb;
    if (g_lightMap.w > 0.0) factor *= map.Sample(g_wrap, world * g_lightMap.x).rgb;
    return factor;
}

// How wet the ground is. x: from the lake beside it, y: from the rain
float2 wetHere(float3 world, float flatness, float noise)
{
    float2 wet = float2(0.0, g_wet.x * saturate(flatness * 4.0 - 2.4));
    [branch] if (g_wet.y > 0.0)
    {
        float2 at = clamp(world.xy * g_map.y + g_map.x + 0.5, 0.0, g_map.zw - 1.0);
        float above = world.z - g_water.Load(int3(at, 0));
        // The waves have been up to here. The original shows the ground below the water as it is, so it is only dark at the edge.
        wet.x = above < 40.0 ? 0.75 * smoothstep(1.7, 0.4, above - (noise - 0.5) * 1.6) * smoothstep(-5.0, 0.0, above) : 0.0;
    }
    return wet;
}

float3 underWater(float z)
{
    return z <= g_fade.w ? 1.0 - saturate((1.4 - z) / max(g_fade.w, 0.1)) * (1.0 - g_fade.rgb) : float3(1.0, 1.0, 1.0);
}
)HLSL";

const char *kTerrainPixelHlsl = R"HLSL(
struct Surface
{
    float3 color;
    float  height;
    float3 slope;  // in the world: how far the relief leans the normal
};

float2 reliefSlope(float2 packed)
{
    float2 n = packed * 2.0 - 1.0;
    return n / sqrt(max(1.0 - dot(n, n), 0.09));
}

Surface fetchPlain(float layer, float2 uv, float2 dx, float2 dy, float3 right, float3 up)
{
    Surface s;
    float4 c = g_color.SampleGrad(g_wrap, float3(uv, layer), dx, dy);
    float2 b = reliefSlope(g_relief.SampleGrad(g_wrap, float3(uv, layer), dx, dy));
    s.color = c.rgb;
    s.height = c.a;
    s.slope = right * b.x + up * b.y;
    return s;
}

Surface mixSurface(Surface a, Surface b, float t)
{
    a.color = lerp(a.color, b.color, t);
    a.height = lerp(a.height, b.height, t);
    a.slope = lerp(a.slope, b.slope, t);
    return a;
}

float2 shift(float index)
{
    return frac(sin(float2(127.1, 311.7) * (index + 1.0)) * 437.585);
}

// The same picture lies in big, irregular pieces that are shifted against each other, so that no pattern repeats.
Surface fetchLoose(float layer, float2 uv, float2 dx, float2 dy, float3 right, float3 up, float patches)
{
#if LEVEL >= 2
    float index = floor(patches), part = frac(patches);
    float2 uvA = uv + shift(index), uvB = uv + shift(index + 1.0);
    Surface a = (Surface)0;
    [branch] if (part < 0.72) a = fetchPlain(layer, uvA, dx, dy, right, up);
    [branch] if (part > 0.28)
    {
        Surface b = fetchPlain(layer, uvB, dx, dy, right, up);
        if (part >= 0.72) return b;
        float t = saturate((part - 0.5) * 4.0 + 0.5 + (b.height - a.height) * 1.2);
        return mixSurface(a, b, t);
    }
    return a;
#else
    return fetchPlain(layer, uv, dx, dy, right, up);
#endif
}

// How far sideways the picture has to be seen: 0 on flat ground, 1 on walls
float steepness(float3 shape)
{
    return saturate((0.82 - shape.z) * 5.0);
}

Surface surfaceAt(uint layer, float3 world, float3 dx, float3 dy, float3 shape, float steep, float patches)
{
    float4 place = g_layers[layer * 3u], matter = g_layers[layer * 3u + 1u];
    float index = (float)layer;
    float2 scale = float2(place.x, -place.x);
    Surface s = (Surface)0;
    [branch] if (steep < 1.0)
    {
        float2 uv = world.xy * scale + place.yz;
        if (place.w > 0.0) s = fetchPlain(index, uv, dx.xy * scale, dy.xy * scale, float3(1, 0, 0), float3(0, 1, 0));
        else s = fetchLoose(index, uv, dx.xy * scale, dy.xy * scale, float3(1, 0, 0), float3(0, 1, 0), patches);
    }
    [branch] if (steep > 0.0) // from the side
    {
        float2 w = shape.xy * shape.xy;
        w = saturate((w / max(w.x + w.y, 1.0e-6) - 0.3) * 2.5);
        Surface side = (Surface)0;
        [branch] if (w.x > 0.0) side = fetchPlain(index, world.yz * scale + place.yz, dx.yz * scale, dy.yz * scale, float3(0, 1, 0), float3(0, 0, 1));
        [branch] if (w.y > 0.0)
        {
            Surface other = fetchPlain(index, world.xz * scale + place.yz + 0.37, dx.xz * scale, dy.xz * scale, float3(1, 0, 0), float3(0, 0, 1));
            side = mixSurface(side, other, w.y);
        }
        s = mixSurface(s, side, steep);
    }
    s.slope *= matter.x;
    return s;
}

// Share of the second material: stones stick out of the sand, the sand lies in the gaps.
float mixByHeight(float share, float below, float above)
{
    float range = 4.0 * share * (1.0 - share) * 0.7;
    float a = 1.0 - share + below * range, b = share + above * range;
    float level = max(a, b) - 0.38;
    a = max(a - level, 0.0);
    b = max(b - level, 0.0);
    return b / max(a + b, 1.0e-5);
}

float4 main(PSInput input) : SV_TARGET
{
    float3 world = worldPosition(input.viewPos.xyz);
    float3 dx = ddx(world), dy = ddy(world);
    float3 shape = shapeNormal(world.xy);
    // The soft slope reaches over the foot of a cliff, seen from the side the flat ground there would be drawn out into stripes: the real surface decides as well.
    float3 facet = normalize(cross(dx, dy));
    float steep = min(steepness(shape), steepness(facet * (facet.z < 0.0 ? -1.0 : 1.0)));

    float3 slow = g_variation.Sample(g_wrap, world.xy * (1.0 / 830.0)).rgb;
    float patches = slow.r * 9.0;

    // Where the materials meet, the border is pushed around a little: nothing of the pattern of the cells is left.
    float2 push = (g_variation.Sample(g_wrap, world.xy * (1.0 / 137.0)).ba - 0.5) * 4.5 + (g_variation.Sample(g_wrap, world.yx * (1.0 / 41.0)).ba - 0.5) * 2.4;
    float2 last = g_map.zw - 2.0;
    uint cell = g_cells.Load(int3(clamp(world.xy * g_map.y + g_map.x, 0.0, last), 0));
    uint3 ids = uint3(cell & 255u, (cell >> 8) & 255u, (cell >> 16) & 255u);
    float stiff = max(g_layers[ids.x * 3u].w, ids.y < 255u ? g_layers[ids.y * 3u].w : 0.0);
    float2 at = clamp((world.xy + push * (1.0 - 0.9 * stiff)) * g_map.y + g_map.x, 0.0, last + 0.999);
    cell = g_cells.Load(int3(at, 0));
    ids = uint3(cell & 255u, (cell >> 8) & 255u, (cell >> 16) & 255u);
    float2 part = frac(at);
    float4 corners = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), part.x * part.y, (1.0 - part.x) * part.y);
    float second = ids.y < 255u ? dot(corners, float4((cell >> 24) & 1u, (cell >> 25) & 1u, (cell >> 26) & 1u, (cell >> 27) & 1u)) : 0.0;
    float third = ids.z < 255u ? dot(corners, float4((cell >> 28) & 1u, (cell >> 29) & 1u, (cell >> 30) & 1u, (cell >> 31) & 1u)) : 0.0;

    Surface s = (Surface)0;
    float4 matter = g_layers[ids.x * 3u + 1u];
    float3 extra = g_layers[ids.x * 3u + 2u].xyz;
    uint main_ = ids.x;
    [branch] if (second < 1.0 && third < 1.0) s = surfaceAt(ids.x, world, dx, dy, shape, steep, patches);
    [branch] if (second > 0.0 && third < 1.0)
    {
        Surface b = surfaceAt(ids.y, world, dx, dy, shape, steep, patches);
        float t = second >= 1.0 ? 1.0 : mixByHeight(second, s.height - extra.x, b.height - g_layers[ids.y * 3u + 2u].x);
        s = mixSurface(s, b, t);
        matter = lerp(matter, g_layers[ids.y * 3u + 1u], t);
        extra = lerp(extra, g_layers[ids.y * 3u + 2u].xyz, t);
        if (t > 0.5) main_ = ids.y;
    }
    [branch] if (third > 0.0)
    {
        Surface b = surfaceAt(ids.z, world, dx, dy, shape, steep, patches);
        float t = third >= 1.0 ? 1.0 : mixByHeight(third, s.height - extra.x, b.height - g_layers[ids.z * 3u + 2u].x);
        s = mixSurface(s, b, t);
        matter = lerp(matter, g_layers[ids.z * 3u + 1u], t);
        extra = lerp(extra, g_layers[ids.z * 3u + 2u].xyz, t);
        if (t > 0.5) main_ = ids.z;
    }

    float footprint = max(length(dx), length(dy)); // size of a point of the screen in the world
    float3 color = s.color;
    float3 slope = s.slope;
#if LEVEL >= 3
    float near_ = saturate((0.30 - footprint) * 6.0) * g_amount.y;
    float fine = g_layers[main_ * 3u + 1u].w;
    [branch] if (near_ > 0.0 && fine >= 0.0 && steep < 1.0)
    {
        float2 uv = float2(world.x, -world.y) * (1.0 / 17.0);
        float4 d = g_details.SampleGrad(g_wrap, float3(uv, fine), dx.xy * float2(1, -1) / 17.0, dy.xy * float2(1, -1) / 17.0);
        slope.xy += (d.xy * 2.0 - 1.0) * (near_ * (1.0 - steep));
        color *= lerp(1.0, d.z * 2.0, near_ * (1.0 - steep));
    }
#endif
    color *= 1.0 + (slow.g - 0.5) * 0.34 * g_amount.z * (1.0 - g_layers[main_ * 3u].w);

    float2 wets = wetHere(world, shape.z, slow.b);
    float wet = max(wets.x, wets.y * (0.75 + 0.25 * saturate(1.0 - s.height * 1.4)));
    float puddle = 0.0;
    [branch] if (wet > 0.0)
    {
        // Water fills the gaps between the grains: darker, a little stronger in colour, smoother
        float grey = dot(color, float3(0.3, 0.59, 0.11));
        color = max(lerp(grey.xxx, color, 1.0 + 0.18 * wet), 0.0) * (1.0 - extra.z * max(wets.x, wets.y * 0.05)); // rain: the maps with rain are as dark as they should be already
        puddle = wets.y * smoothstep(0.985, 0.998, shape.z) * smoothstep(0.60, 0.74, slow.b + (0.45 - s.height) * 0.35) * (1.0 - wets.x);
        slope *= (1.0 - 0.35 * wet) * (1.0 - 0.9 * puddle);
        matter.z = max(matter.z, wet * (0.18 + extra.z * 0.9) + puddle * 0.7);
    }
    // Where the sun only grazes a slope every small crack would lie in the dark completely, although its picture is dark already.
    // 1 on flat ground and on slopes towards the sun, 0 on those that turn away from it.
    float towards = smoothstep(0.10, 0.90, dot(shape, g_toLight[0].xyz) / max(g_toLight[0].z, 0.15));
    float3 normal = normalize(shape + slope * (g_amount.x * lerp(0.45, 1.0, towards)));
    // Less light of the sky reaches the gaps, the tips get more. On average it stays the same: that is what counts far away and at night.
    float open = lerp(1.0, (0.45 + 0.75 * smoothstep(0.0, 0.8, s.height)) / (0.45 + 0.75 * smoothstep(0.0, 0.8, extra.x)), saturate(g_amount.x) * saturate(matter.y * 1.2));
    float sun = sunHere(world, shape);
#if LEVEL >= 3
    float4 place = g_layers[main_ * 3u];
    float depth = g_layers[main_ * 3u + 1u].y;
    [branch] if (sun > 0.0 && steep <= 0.0 && depth > 0.0 && footprint < 0.6 && s.height < 0.8 && g_toLight[0].z > 0.15)
    {
        // shadows inside the relief: a few steps towards the sun over the heights of the material
        float2 way = g_toLight[0].xy / g_toLight[0].z * depth * float2(place.x, -place.x);
        float2 uv = world.xy * float2(place.x, -place.x) + place.yz;
        if (place.w <= 0.0) uv += shift(floor(patches) + (frac(patches) > 0.5 ? 1.0 : 0.0));
        float size = max(footprint * place.x * 1024.0, 1.0), level = log2(size);
        float from = g_color.SampleLevel(g_wrap, float3(uv, main_), level).a, cover = 0.0;
        [unroll] for (int i = 1; i <= 5; ++i)
        {
            float rise = i * 0.13;
            float h = g_color.SampleLevel(g_wrap, float3(uv + way * rise, main_), level).a;
            cover = max(cover, (h - from - rise) * 9.0);
        }
        float strength = saturate((0.6 - footprint) * 4.0) * towards;
        sun = min(sun, 1.0 - saturate(cover) * strength);
        // The ground keeps its brightness when its own small shadows appear. The average was measured with the sun at 27 degrees.
        color *= 1.0 + (1.0 / clamp(extra.y, 0.7, 1.0) - 1.0) * strength * clamp(length(g_toLight[0].xy) / g_toLight[0].z * 0.5, 0.0, 1.5);
    }
#endif
    float3 plain = plainLight(shape);
    float3 light = reliefLight(plain, normal, shape, open, sun) + lampsHere(world, normal);
    color *= light * underWater(world.z);
    if (matter.z > 0.0) // ice, wet stone
    {
        float3 toEye = normalize(mul(-input.viewPos.xyz, (float3x3)u_view));
        float3 halfway = normalize(g_toLight[0].xyz + toEye);
        float shine = pow(saturate(dot(normal, halfway)), 48.0) * matter.z;
        color += g_light[0].rgb * (shine * sun * 0.6);
        if (puddle > 0.0) // the sky in it
            color = lerp(color, saturate(plain * float3(0.62, 0.68, 0.74)), puddle * (0.22 + 0.5 * pow(1.0 - saturate(dot(normal, toEye)), 3.0)));
    }
    color *= cloudsAndLightMap(world.xy, u_tex0, u_tex1);
    return finalize_pixel_output(float4(saturate(color), 1.0), input.fog);
}
)HLSL";

const char *kDecalPixelHlsl = R"HLSL(
#ifdef DE_RELIEF
Texture2D u_relief : register(t5);
#endif
float4 main(PSInput input) : SV_TARGET
{
    float2 uv = resolve_stage_uv(input.uv0, u_ps_tex_flags.x);
    float4 tex = u_tex0.Sample(u_samp0, uv);
    float alpha = tex.a * input.color.a;
    float3 world = worldPosition(input.viewPos.xyz);
    float3 shape = shapeNormal(world.xy);
    float3 normal = shape;
    float open = 1.0;
#ifdef DE_RELIEF
    float4 relief = u_relief.Sample(u_samp0, uv);
    float3 bump = relief.xyz * 2.0 - 1.0;
    float3 dpx = ddx(world), dpy = ddy(world);
    float2 dux = ddx(uv), duy = ddy(uv);
    float3 tx = cross(dpy, shape), ty = cross(shape, dpx);
    float side = dot(dpx, tx) < 0.0 ? -1.0 : 1.0;
    float3 tangent = (tx * dux.x + ty * duy.x) * side, down = (tx * dux.y + ty * duy.y) * side;
    float scale = max(dot(tangent, tangent), dot(down, down));
    if (scale > 1.0e-20)
    {
        scale = rsqrt(scale);
        normal = normalize((tangent * bump.x - down * bump.y) * (scale * g_amount.x) + shape * max(bump.z, 0.05));
    }
#endif
    float3 plain = plainLight(shape);
    float2 wets = wetHere(world, shape.z, 0.5);
    tex.rgb *= 1.0 - 0.28 * max(wets.x, wets.y * 0.05);
    float3 color = tex.rgb * (reliefLight(plain, normal, shape, open, sunHere(world, shape)) + lampsHere(world, normal)) * underWater(world.z);
    color *= cloudsAndLightMap(world.xy, u_tex1, u_tex2);
    return finalize_pixel_output(float4(saturate(color), alpha), input.fog);
}
)HLSL";

// The old look with the factor of lightGround() (D3D11SceneLight.cpp)
const char *kSurfacePixelHlsl = R"HLSL(
float4 main(PSInput input) : SV_TARGET
{
    float4 color = u_tex0.Sample(u_samp0, resolve_stage_uv(input.uv0, u_ps_tex_flags.x)) * input.color;
    float3 world = worldPosition(input.viewPos.xyz);
    if (g_cloud.w > 0.0) color.rgb *= u_tex1.Sample(g_wrap, world.xy * g_cloud.x + g_cloud.yz).rgb;
    [branch] if (g_amount.w > 0.0)
    {
        float3 normal = cross(ddy(world), ddx(world));
        float len = length(normal);
        normal = len > 1.0e-12 ? normal / len : float3(0.0, 0.0, 1.0);
        if (normal.z < 0.0) normal = -normal;
        normal = normalize(normal + float3(0.0, 0.0, 1.0));
        float3 factor = shadowFactor(shadowPlace(world), normal), lamps = lampLight(world, normal, 1.0);
        float3 own = max(u_sunColor.rgb * saturate(u_sun.z) + u_ambient.rgb, 0.04);
        own *= u_lightInfo.y * 3.0 / dot(own, 1.0);
        float3 room = (2.0 - factor) * own / max(lamps, 1.0e-4);
        color.rgb *= factor + max(clamp(1.0 - own * factor, 0.0, lamps) / own, lamps / own * saturate(min(room.r, min(room.g, room.b))));
    }
    return finalize_pixel_output(saturate(color), input.fog);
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

uint32_t levelsOf(uint32_t size)
{
	uint32_t levels = 1u;
	while (size > 1u)
	{
		size >>= 1u;
		++levels;
	}
	return levels;
}

} // namespace

bool D3D11Landscape::create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile)
{
	release();
	if (!device || !context || device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
	{
		return false;
	}
	++m_generation;
	m_device = device;
	m_context = context;
	m_compile = compile;

	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = static_cast<UINT>(sizeof(GroundBlock));
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	bool ok = SUCCEEDED(device->CreateBuffer(&desc, nullptr, &m_groundCB));

	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_ANISOTROPIC;
	sampler.MaxAnisotropy = 8u;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(device->CreateSamplerState(&sampler, &m_wrap));
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	ok = ok && SUCCEEDED(device->CreateSamplerState(&sampler, &m_clamp));
	ok = ok && createVariation() && m_plants.create(device, context, compile) && m_grass.create(device, context, compile) && m_weather.create(device, context, compile) &&
		m_air.create(device, context, compile);
	if (!ok)
	{
		release();
	}
	return ok;
}

void D3D11Landscape::release()
{
	releaseGround();
	releaseShaders();
	releasePicture(m_variation);
	releasePicture(m_leaves);
	releasePicture(m_leavesRelief);
	releasePicture(m_fog);
	m_plants.release();
	m_grass.release();
	m_weather.release();
	m_air.release();
	safeRelease(m_groundCB);
	safeRelease(m_wrap);
	safeRelease(m_clamp);
	m_pass = RHI::GfxGroundPass::None;
	m_device = nullptr;
	m_context = nullptr;
}

void D3D11Landscape::releaseGround()
{
	releasePicture(m_shape);
	releasePicture(m_cells);
	releasePicture(m_color);
	releasePicture(m_relief);
	releasePicture(m_details);
	releasePicture(m_nature);
	releasePicture(m_cover);
	releasePicture(m_water);
	m_ground.wet[1] = 0.0f;
	m_heights.clear();
	m_width = m_height = 0u;
	m_pass = RHI::GfxGroundPass::None;
}

void D3D11Landscape::releaseShaders()
{
	safeRelease(m_terrainPS);
	safeRelease(m_decalPS[0]);
	safeRelease(m_decalPS[1]);
	safeRelease(m_surfacePS);
	m_compiledLevel = 0;
}

void D3D11Landscape::releasePicture(Picture &picture)
{
	safeRelease(picture.srv);
	safeRelease(picture.texture);
	picture.bytes = 0u;
}

uint64_t D3D11Landscape::usedMemory() const
{
	return m_shape.bytes + m_cells.bytes + m_color.bytes + m_relief.bytes + m_details.bytes + m_variation.bytes + m_leaves.bytes + m_leavesRelief.bytes + m_nature.bytes +
		m_cover.bytes + m_fog.bytes + m_water.bytes + m_plants.usedMemory();
}

bool D3D11Landscape::createPicture(Picture &picture, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t pixelBytes, const void *data)
{
	releasePicture(picture);
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1u;
	desc.Format = format;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA initial = { data, width * pixelBytes, 0u };
	if (FAILED(m_device->CreateTexture2D(&desc, &initial, &picture.texture)) ||
		FAILED(m_device->CreateShaderResourceView(picture.texture, nullptr, &picture.srv)))
	{
		releasePicture(picture);
		return false;
	}
	picture.bytes = static_cast<uint64_t>(width) * height * pixelBytes;
	return true;
}

/// The same picture with other contents
bool D3D11Landscape::updatePicture(Picture &picture, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t pixelBytes, const void *data)
{
	if (!m_device || !data || width == 0u || height == 0u)
	{
		return false;
	}
	D3D11_TEXTURE2D_DESC desc = {};
	if (picture.texture)
	{
		picture.texture->GetDesc(&desc);
	}
	if (desc.Width != width || desc.Height != height || desc.Format != format)
	{
		return createPicture(picture, width, height, format, pixelBytes, data);
	}
	m_context->UpdateSubresource(picture.texture, 0u, nullptr, data, width * pixelBytes, 0u);
	return true;
}

bool D3D11Landscape::createArray(Picture &picture, const RHI::GfxGroundImage *images, bool relief, uint32_t count, uint32_t size)
{
	releasePicture(picture);
	const uint32_t levels = levelsOf(size);
	std::vector<D3D11_SUBRESOURCE_DATA> data(static_cast<size_t>(count) * levels);
	uint64_t bytes = 0u;
	for (uint32_t i = 0u; i < count; ++i)
	{
		const uint8_t *from = relief ? images[i].relief : images[i].color;
		for (uint32_t level = 0u; level < levels; ++level)
		{
			const uint32_t blocks = ((std::max)(size >> level, 1u) + 3u) / 4u;
			data[static_cast<size_t>(i) * levels + level] = { from, blocks * 16u, 0u };
			from += static_cast<size_t>(blocks) * blocks * 16u;
			bytes += static_cast<uint64_t>(blocks) * blocks * 16u;
		}
	}
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = desc.Height = size;
	desc.MipLevels = levels;
	desc.ArraySize = count;
	desc.Format = relief ? DXGI_FORMAT_BC5_UNORM : DXGI_FORMAT_BC7_UNORM;
	desc.SampleDesc.Count = 1u;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = desc.Format;
	srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
	srv.Texture2DArray.MipLevels = levels;
	srv.Texture2DArray.ArraySize = count;
	if (FAILED(m_device->CreateTexture2D(&desc, data.data(), &picture.texture)) ||
		FAILED(m_device->CreateShaderResourceView(picture.texture, &srv, &picture.srv)))
	{
		releasePicture(picture);
		return false;
	}
	picture.bytes = bytes;
	return true;
}

// Soft noise that repeats without a border. R and G change slowly, B and A have finer parts as well.
bool D3D11Landscape::createVariation()
{
	constexpr uint32_t size = 256u;
	std::vector<uint8_t> pixels(size * size * 4u);
	auto corner = [](uint32_t x, uint32_t y, uint32_t seed) {
		uint32_t h = x * 374761393u + y * 668265263u + seed * 2246822519u;
		h = (h ^ (h >> 13u)) * 1274126177u;
		return static_cast<float>((h ^ (h >> 16u)) & 0xffffu) / 65535.0f;
	};
	for (uint32_t channel = 0u; channel < 4u; ++channel)
	{
		std::vector<float> sum(size * size, 0.0f);
		const uint32_t octaves = channel < 2u ? 3u : 5u;
		float strength = 1.0f, least = 1.0e9f, most = -1.0e9f;
		for (uint32_t octave = 0u; octave < octaves; ++octave, strength *= 0.5f)
		{
			const uint32_t cells = 6u << octave;
			for (uint32_t y = 0u; y < size; ++y)
				for (uint32_t x = 0u; x < size; ++x)
				{
					const float px = static_cast<float>(x) * cells / size, py = static_cast<float>(y) * cells / size;
					const uint32_t ix = static_cast<uint32_t>(px), iy = static_cast<uint32_t>(py);
					float fx = px - ix, fy = py - iy;
					fx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
					fy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
					const uint32_t jx = (ix + 1u) % cells, jy = (iy + 1u) % cells, seed = channel * 16u + octave + 1u;
					const float a = corner(ix, iy, seed), b = corner(jx, iy, seed), c = corner(ix, jy, seed), d = corner(jx, jy, seed);
					sum[y * size + x] += strength * (a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy);
				}
		}
		for (const float v : sum)
		{
			least = (std::min)(least, v);
			most = (std::max)(most, v);
		}
		for (size_t i = 0u; i < sum.size(); ++i)
			pixels[i * 4u + channel] = static_cast<uint8_t>((sum[i] - least) / (most - least) * 255.0f + 0.5f);
	}
	return createPicture(m_variation, size, size, DXGI_FORMAT_R8G8B8A8_UNORM, 4u, pixels.data());
}

std::string D3D11Landscape::groundHeader(int32_t level) const
{
	return "#define DE_LIT 1\n#define LEVEL " + std::to_string(level) + "\n#define MAX_LAYERS " + std::to_string(kMaxLayers) + "\n";
}

bool D3D11Landscape::compileGround()
{
	const int32_t level = std::clamp(m_quality.level, 1, 3);
	if (m_terrainPS && m_compiledLevel == level)
	{
		return true;
	}
	releaseShaders();
	const std::string head = groundHeader(level);
	auto pixelShader = [&](const char *tag, const std::string &source, ID3D11PixelShader *&shader) {
		std::vector<uint8_t> dxbc;
		if (!m_compile(tag, source.c_str(), "ps_5_0", dxbc) || FAILED(m_device->CreatePixelShader(dxbc.data(), dxbc.size(), nullptr, &shader)))
		{
			fprintf(stderr, "[Definitive/D3D11] ground shader %s is not available\n", tag);
			safeRelease(shader);
			return false;
		}
		return true;
	};
	const std::string base = std::string(getPixelPreludeHlsl()) + getSceneSharedHlsl() + kGroundHlsl;
	const bool ok = pixelShader("ground_terrain", head + base + kTerrainPixelHlsl, m_terrainPS) &&
		pixelShader("ground_decal", head + base + kDecalPixelHlsl, m_decalPS[0]) &&
		pixelShader("ground_decal_relief", head + "#define DE_RELIEF 1\n" + base + kDecalPixelHlsl, m_decalPS[1]) &&
		pixelShader("ground_surface", head + base + kSurfacePixelHlsl, m_surfacePS);
	if (!ok)
	{
		releaseShaders();
		return false;
	}
	m_compiledLevel = level;
	return true;
}

bool D3D11Landscape::setGroundLayers(const RHI::GfxGroundLayer *layers, const RHI::GfxGroundImage *images, uint32_t count, uint32_t size)
{
	if (!m_device || count == 0u || count > kMaxLayers || !createArray(m_color, images, false, count, size) || !createArray(m_relief, images, true, count, size))
	{
		releasePicture(m_color);
		releasePicture(m_relief);
		return false;
	}
	for (uint32_t i = 0u; i < count; ++i)
	{
		const RHI::GfxGroundLayer &from = layers[i];
		float(&to)[3][4] = m_ground.layers[i];
		to[0][0] = from.scale;
		to[0][1] = from.offset[0];
		to[0][2] = from.offset[1];
		to[0][3] = from.madeByHand ? 1.0f : 0.0f;
		to[1][0] = from.relief;
		to[1][1] = from.depth;
		to[1][2] = from.gloss;
		to[1][3] = static_cast<float>(from.detail);
		to[2][0] = from.averageHeight;
		to[2][1] = from.ownShadow;
		to[2][2] = from.soak;
		to[2][3] = from.grass;
	}
	m_groundChanged = true;
	return true;
}

bool D3D11Landscape::setGroundDetails(const RHI::GfxGroundImage *images, uint32_t count, uint32_t size)
{
	return m_device && count > 0u && createArray(m_details, images, false, count, size);
}

/// The normals of the points like W3D computes them for the light: from the neighbours to the left and right, above and below.
void D3D11Landscape::fillShape(uint32_t top, uint32_t bottom, std::vector<int16_t> &out) const
{
	out.resize(static_cast<size_t>(m_width) * (bottom - top) * 4u);
	const float step = m_heightScale / (2.0f * m_cellSize);
	int16_t *to = out.data();
	for (uint32_t y = top; y < bottom; ++y)
	{
		const uint8_t *row = &m_heights[static_cast<size_t>(y) * m_width];
		const uint8_t *below = y > 0u ? row - m_width : row, *above = y + 1u < m_height ? row + m_width : row;
		for (uint32_t x = 0u; x < m_width; ++x, to += 4)
		{
			const float dx = static_cast<float>(row[(std::min)(x + 1u, m_width - 1u)] - row[x > 0u ? x - 1u : 0u]) * step;
			const float dy = static_cast<float>(above[x] - below[x]) * step;
			const float scale = 32767.0f / std::sqrt(dx * dx + dy * dy + 1.0f);
			to[0] = static_cast<int16_t>(-dx * scale);
			to[1] = static_cast<int16_t>(-dy * scale);
			to[2] = static_cast<int16_t>(row[x] * 128);
			to[3] = 0;
		}
	}
}

bool D3D11Landscape::setGroundMap(const RHI::GfxGroundMap &map)
{
	if (!m_device || map.width < 3u || map.height < 3u || !map.heights || !map.cells)
	{
		return false;
	}
	m_width = map.width;
	m_height = map.height;
	m_cellSize = map.cellSize;
	m_heightScale = map.heightScale;
	m_heights.assign(map.heights, map.heights + static_cast<size_t>(m_width) * m_height);
	std::vector<int16_t> shape;
	fillShape(0u, m_height, shape);
	if (!createPicture(m_shape, m_width, m_height, DXGI_FORMAT_R16G16B16A16_SNORM, 8u, shape.data()) ||
		!createPicture(m_cells, m_width, m_height, DXGI_FORMAT_R32_UINT, 4u, map.cells))
	{
		releasePicture(m_shape);
		releasePicture(m_cells);
		return false;
	}
	m_ground.map[0] = static_cast<float>(map.border);
	m_ground.map[1] = 1.0f / m_cellSize;
	m_ground.map[2] = static_cast<float>(m_width);
	m_ground.map[3] = static_cast<float>(m_height);
	m_groundChanged = true;
	return true;
}

void D3D11Landscape::updateGroundHeights(const uint8_t *heights)
{
	if (!m_shape.texture || !heights)
	{
		return;
	}
	uint32_t first = m_height, last = 0u;
	for (uint32_t y = 0u; y < m_height; ++y)
	{
		const size_t row = static_cast<size_t>(y) * m_width;
		if (std::memcmp(&m_heights[row], heights + row, m_width) != 0)
		{
			std::memcpy(&m_heights[row], heights + row, m_width);
			first = (std::min)(first, y);
			last = y;
		}
	}
	if (first > last)
	{
		return;
	}
	first = first > 0u ? first - 1u : 0u;
	last = (std::min)(last + 2u, m_height);
	std::vector<int16_t> shape;
	fillShape(first, last, shape);
	const D3D11_BOX box = { 0u, first, 0u, m_width, last, 1u };
	m_context->UpdateSubresource(m_shape.texture, 0u, &box, shape.data(), m_width * 8u, 0u);
}

void D3D11Landscape::setGroundLight(const RHI::GfxGroundLight &light)
{
	GroundBlock &b = m_ground;
	std::memcpy(b.ambient, light.ambient, sizeof(light.ambient));
	const uint32_t count = (std::min)(light.count, 4u);
	b.ambient[3] = static_cast<float>(count);
	for (uint32_t i = 0u; i < count; ++i)
	{
		std::memcpy(b.toLight[i], light.toLight[i], sizeof(light.toLight[i]));
		std::memcpy(b.light[i], light.color[i], sizeof(light.color[i]));
	}
	b.cloud[0] = light.cloudScale;
	b.cloud[1] = light.cloudOffset[0];
	b.cloud[2] = light.cloudOffset[1];
	b.cloud[3] = light.cloudScale > 0.0f ? 1.0f : 0.0f;
	b.lightMap[0] = light.lightMapScale;
	b.lightMap[3] = light.lightMapScale > 0.0f ? 1.0f : 0.0f;
	std::memcpy(b.fade, light.waterFade, sizeof(light.waterFade));
	b.fade[3] = light.waterLevel;
	b.wet[0] = light.wetness;
	b.wet[2] = m_heightScale * 32767.0f / 128.0f;
	m_groundChanged = true;
}

void D3D11Landscape::setGroundQuality(const RHI::GfxGroundQuality &quality)
{
	m_quality = quality;
	m_ground.amount[0] = quality.relief;
	m_ground.amount[1] = m_details.srv ? quality.detail : 0.0f;
	m_ground.amount[2] = quality.variation;
	m_ground.amount[3] = quality.sceneLight ? 1.0f : 0.0f;
	m_groundChanged = true;
}

bool D3D11Landscape::setGroundPass(RHI::GfxGroundPass pass)
{
	m_pass = RHI::GfxGroundPass::None;
	if (pass == RHI::GfxGroundPass::None || !m_device)
	{
		return true;
	}
	if (!m_shape.srv || !m_cells.srv || !m_color.srv || !m_relief.srv || !compileGround())
	{
		return false;
	}
	if (m_groundChanged)
	{
		D3D11_MAPPED_SUBRESOURCE mapped = {};
		if (FAILED(m_context->Map(m_groundCB, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
		{
			return false;
		}
		std::memcpy(mapped.pData, &m_ground, sizeof(m_ground));
		m_context->Unmap(m_groundCB, 0u);
		m_groundChanged = false;
	}
	m_context->PSSetConstantBuffers(5u, 1u, &m_groundCB);
	ID3D11SamplerState *samplers[2] = { m_wrap, m_clamp };
	m_context->PSSetSamplers(6u, 2u, samplers);
	ID3D11ShaderResourceView *views[kNumViews] = { m_shape.srv, m_cells.srv, m_color.srv, m_relief.srv, m_details.srv, m_variation.srv, m_water.srv };
	m_context->PSSetShaderResources(kFirstView, kNumViews, views);
	m_pass = pass;
	return true;
}

bool D3D11Landscape::setPlantImages(const RHI::GfxGroundImage *images, uint32_t count, uint32_t size)
{
	return m_device && count > 0u && createArray(m_leaves, images, false, count, size) && createArray(m_leavesRelief, images, true, count, size);
}

bool D3D11Landscape::drawPlants(const RHI::GfxPlantView &view, const RHI::GfxPlantInstance *instances, uint32_t numInstances, const RHI::GfxPlantGroup *groups, uint32_t numGroups)
{
	const uint32_t samples = m_device && m_beginDraw ? m_beginDraw() : 0u;
	if (samples == 0u)
	{
		return false;
	}
	ID3D11SamplerState *const filters[2] = { m_wrap, m_clamp };
	const bool drawn = m_plants.draw(view, instances, numInstances, groups, numGroups, samples, m_leaves.srv, m_leavesRelief.srv, filters);
	m_endDraw();
	return drawn;
}

bool D3D11Landscape::setGroundNature(const uint8_t *rgba)
{
	return m_shape.srv && updatePicture(m_nature, m_width, m_height, DXGI_FORMAT_R8G8B8A8_UNORM, 4u, rgba);
}

bool D3D11Landscape::setGroundCover(const uint8_t *cover, uint32_t width, uint32_t height)
{
	return updatePicture(m_cover, width, height, DXGI_FORMAT_R8_UNORM, 1u, cover);
}

bool D3D11Landscape::setWater(const float *heights)
{
	const bool set = m_shape.srv && updatePicture(m_water, m_width, m_height, DXGI_FORMAT_R32_FLOAT, 4u, heights);
	m_ground.wet[1] = set ? 1.0f : 0.0f;
	m_groundChanged = true;
	return set;
}

D3D11Air::Map D3D11Landscape::airMap() const
{
	D3D11Air::Map map;
	map.shape = m_shape.srv;
	map.nature = m_nature.srv;
	map.water = m_water.srv;
	map.fog = m_fog.srv;
	map.variation = m_variation.srv;
	map.border = m_ground.map[0];
	map.cellSize = m_cellSize;
	map.width = static_cast<float>(m_width);
	map.height = static_cast<float>(m_height);
	map.heightScale = m_heightScale;
	map.wrap = m_wrap;
	map.clamp = m_clamp;
	return map;
}

bool D3D11Landscape::drawAir(const RHI::GfxAir &air)
{
	const uint32_t samples = m_device && m_beginDraw && m_sceneDepth && m_shape.srv ? m_beginDraw() : 0u;
	if (samples == 0u)
	{
		return false;
	}
	const bool drawn = m_air.draw(air, airMap(), m_sceneDepth(), samples);
	m_endDraw();
	return drawn;
}

bool D3D11Landscape::drawSplashes(const RHI::GfxSplashes &splashes)
{
	if (!m_device || !m_beginDraw || !m_shape.srv || m_beginDraw() == 0u)
	{
		return false;
	}
	const bool drawn = m_air.drawSplashes(splashes, airMap());
	m_endDraw();
	return drawn;
}

bool D3D11Landscape::setFog(const uint8_t *fog, uint32_t width, uint32_t height)
{
	return updatePicture(m_fog, width, height, DXGI_FORMAT_R8_UNORM, 1u, fog);
}

bool D3D11Landscape::drawGrass(const RHI::GfxGrass &grass, const RHI::GfxGrassPatch *patches, uint32_t count)
{
	if (!m_device || !m_beginDraw || !m_shape.srv || m_beginDraw() == 0u)
	{
		return false;
	}
	bool drawn = setGroundPass(RHI::GfxGroundPass::Terrain); // uploads the light and binds everything for the pixels
	m_pass = RHI::GfxGroundPass::None;
	if (drawn)
	{
		m_context->VSSetConstantBuffers(5u, 1u, &m_groundCB);
		ID3D11SamplerState *samplers[2] = { m_wrap, m_clamp };
		m_context->VSSetSamplers(6u, 2u, samplers);
		ID3D11ShaderResourceView *views[6] = { m_shape.srv, m_cells.srv, m_color.srv, m_relief.srv, m_details.srv, m_variation.srv };
		m_context->VSSetShaderResources(kFirstView, 6u, views);
		drawn = m_grass.draw(grass, patches, count, m_heightScale, groundHeader(1) + getSceneSharedHlsl() + kGroundHlsl, m_nature.srv, m_cover.srv, m_fog.srv);
	}
	m_endDraw();
	return drawn;
}

bool D3D11Landscape::drawFall(const RHI::GfxFall &fall)
{
	if (!m_device || !m_beginDraw || m_beginDraw() == 0u)
	{
		return false;
	}
	const bool drawn = m_weather.drawFall(fall);
	m_endDraw();
	return drawn;
}

ID3D11PixelShader *D3D11Landscape::groundShader(bool relief, bool multiplies) const
{
	switch (m_pass)
	{
		case RHI::GfxGroundPass::Terrain: return m_terrainPS;
		case RHI::GfxGroundPass::Decal: return m_decalPS[relief ? 1 : 0];
		case RHI::GfxGroundPass::Surface: return multiplies ? nullptr : m_surfacePS;
		default: return nullptr;
	}
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
