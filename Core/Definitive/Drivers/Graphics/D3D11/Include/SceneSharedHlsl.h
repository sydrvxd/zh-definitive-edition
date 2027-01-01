// Definitive Edition: the shader include that all parts of the picture share: sun, sky, shadow map, lamps, wind.
//
// Put getSceneSharedHlsl() in front of the source of a shader. How to use it and who applies what is explained in GraphicsDriver/SceneShared.h,
// which has the same values for C++. Slots: b3, t6, s5, t19, s10 (always bound by D3D11SceneLight::bindShared).
#pragma once

#include "GraphicsDriver/SceneShared.h"

#include <string>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

inline constexpr char kSceneSharedHlsl[] = R"HLSL(
cbuffer Scene : register(b3)
{
    float4 u_toShadow[3];  // position in the world -> u, v, depth
    float4 u_shadowInfo;   // 1 / size, size of a texel in the world, strength, 1 = edges become softer with the distance
    float4 u_shadowColor;  // w: strength of the relief
    float4 u_sun;          // xyz towards the sun
    float4 u_sky;          // colours are linear; w: strength of gloss and reflections
    float4 u_horizon;
    float4 u_ground;
    float4 u_lightInfo;    // x number of lights, y brightness of the light on flat ground
    float4 u_sunColor;     // light on the terrain as the map gives it, not linear
    float4 u_ambient;
    float4 u_wind;         // xy where it blows to, z average strength 0 to 1, w seconds (jump back after 200 pi: only factors with two digits behind the point)
    float4 u_lightPos[SCENE_LIGHTS];   // w: 1 / (far - near)
    float4 u_lightColor[SCENE_LIGHTS]; // w: far
};
Texture2D u_shadowMap : register(t6);
SamplerComparisonState u_shadowSamp : register(s5);

float shadowTap(float2 base, float u, float v, float depth)
{
    return u_shadowMap.SampleCmpLevelZero(u_shadowSamp, base + float2(u, v) * u_shadowInfo.x, depth);
}

// 1 = the sun shines here. The edge is about five texels wide; the pattern of the texels cannot be seen in it.
float sunVisible(float3 world)
{
    float4 p = float4(world, 1.0);
    float3 at = float3(dot(u_toShadow[0], p), dot(u_toShadow[1], p), dot(u_toShadow[2], p));
    float2 border = abs(at.xy - 0.5);
    float fade = smoothstep(0.47, 0.495, max(border.x, border.y));
    if (fade >= 1.0) return 1.0;
    float2 texel = at.xy / u_shadowInfo.x;
    float2 base = floor(texel + 0.5);
    float s = texel.x + 0.5 - base.x, t = texel.y + 0.5 - base.y;
    base = (base - 0.5) * u_shadowInfo.x;
    float uw0 = 4.0 - 3.0 * s, uw1 = 7.0, uw2 = 1.0 + 3.0 * s;
    float u0 = (3.0 - 2.0 * s) / uw0 - 2.0, u1 = (3.0 + s) / uw1, u2 = s / uw2 + 2.0;
    float vw0 = 4.0 - 3.0 * t, vw1 = 7.0, vw2 = 1.0 + 3.0 * t;
    float v0 = (3.0 - 2.0 * t) / vw0 - 2.0, v1 = (3.0 + t) / vw1, v2 = t / vw2 + 2.0;
    float z = at.z, sum = 0.0;
    sum += uw0 * vw0 * shadowTap(base, u0, v0, z);
    sum += uw1 * vw0 * shadowTap(base, u1, v0, z);
    sum += uw2 * vw0 * shadowTap(base, u2, v0, z);
    sum += uw0 * vw1 * shadowTap(base, u0, v1, z);
    sum += uw1 * vw1 * shadowTap(base, u1, v1, z);
    sum += uw2 * vw1 * shadowTap(base, u2, v1, z);
    sum += uw0 * vw2 * shadowTap(base, u0, v2, z);
    sum += uw1 * vw2 * shadowTap(base, u1, v2, z);
    sum += uw2 * vw2 * shadowTap(base, u2, v2, z);
    return lerp(sum / 144.0, 1.0, fade);
}

// The same for all surfaces (ground, roads, objects, water), so that a shadow keeps its edge where it changes from one to the other: the edge becomes
// wider the farther away the object is that throws the shadow. normal: of the surface without its relief, it must not darken itself. Only for pixel
// shaders; leaves and vertex shaders take sunVisible().
float sunVisibleSoft(float3 world, float3 normal)
{
    [branch] if (u_shadowInfo.w <= 0.0) return sunVisible(world);
    float4 p = float4(world, 1.0);
    float3 at = float3(dot(u_toShadow[0], p), dot(u_toShadow[1], p), dot(u_toShadow[2], p));
    float2 border = abs(at.xy - 0.5);
    [branch] if (max(border.x, border.y) > 0.46) return sunVisible(world);
    float perUnit = length(u_toShadow[0].xyz) / u_shadowInfo.x, range = 1.0 / length(u_toShadow[2].xyz); // texels for a unit, units for the whole depth
    float widest = min(4.0 * perUnit, 18.0);
    float2 middle = at.xy / u_shadowInfo.x;
    // how the depth of the surface changes for a step of one texel in the map
    float2 plane = -float2(dot(normal, u_toShadow[0].xyz) / dot(u_toShadow[0].xyz, u_toShadow[0].xyz), dot(normal, u_toShadow[1].xyz) / dot(u_toShadow[1].xyz, u_toShadow[1].xyz)) *
        (u_shadowInfo.x / (range * min(dot(normal, u_toShadow[2].xyz) * range, -0.25)));
    float sum = 0.0, count = 0.0;
    int i, j;
    [unroll] for (j = -2; j <= 2; ++j)
        [unroll] for (i = -2; i <= 2; ++i)
        {
            float2 beside = float2(i, j) * (0.5 * widest);
            float above = at.z + dot(plane, beside) - u_shadowMap.Load(int3(middle + beside, 0)).r;
            if (above * range > 0.5) { sum += above; count += 1.0; }
        }
    float radius = min(sum / max(count, 1.0) * range * 0.022 * perUnit, widest); // the sun is drawn 2.5 degrees wide
    [branch] if (radius < 2.6) return sunVisible(world);
    float step_ = radius * 0.25;
    float2 off = step_ > 2.0 ? frac(52.9829189 * frac(dot(floor(middle * 4.0), float2(0.06711056, 0.00583715))) * float2(1.0, 7.0)) - 0.5 : float2(0.0, 0.0);
    sum = 0.0;
    [loop] for (j = -3; j <= 3; ++j)
        [loop] for (i = -3; i <= 3; ++i)
        {
            float2 beside = (float2(i, j) + off) * step_;
            sum += (4.0 - abs(i)) * (4.0 - abs(j)) * u_shadowMap.SampleCmpLevelZero(u_shadowSamp, at.xy + beside * u_shadowInfo.x, at.z + dot(plane, beside));
        }
    return sum / 256.0;
}

// The colour of a surface that has the light of the original is multiplied by this.
float3 shadowFactor(float3 world, float3 normal)
{
    if (u_shadowInfo.z <= 0.0) return float3(1.0, 1.0, 1.0);
    return lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), lerp(1.0, sunVisibleSoft(world, normal), u_shadowInfo.z));
}

// Light of explosions and lamps, to be added to the light of the sun before the texture is multiplied. wrap: 0 = hard, 1 = also from behind (leaves)
float3 lampLight(float3 world, float3 normal, float wrap)
{
    float3 sum = float3(0.0, 0.0, 0.0);
    int count = (int)u_lightInfo.x;
    [loop] for (int k = 0; k < count; ++k)
    {
        float3 hit = u_lightPos[k].xyz - world;
        float dist = length(hit);
        float strength = saturate((u_lightColor[k].w - dist) * u_lightPos[k].w);
        if (strength <= 0.0) continue;
        sum += u_lightColor[k].rgb * (strength * saturate(dot(normal, hit / max(dist, 1.0e-4)) * (1.0 - 0.5 * wrap) + 0.5 * wrap));
    }
    return sum;
}

// Fine detail near the camera, the same pictures for ground and objects: MATERIAL.md of the model builders, section 4.
// RG = how far the surface leans to the right and upwards (1 = 45 degrees), B = brightness, A = gloss, all around 128.
Texture2DArray u_details : register(t19);
SamplerState u_detailSamp : register(s10);

// 1 near the camera, 0 where a point of the screen is larger than the grain. footprint: size of a point of the screen in units
float detailNear(float footprint)
{
    return saturate((0.30 - footprint) * 6.0);
}

// at: place in units, x to the right and y upwards in the picture; atx, aty: how it changes from one point of the screen to the next
// Returns lean xy, brightness to be added to 1, change of the gloss; all 0 if there is no such layer
float4 fineDetail(float2 at, float2 atx, float2 aty, uint layer, float footprint)
{
    float strength = detailNear(footprint);
    uint width, height, layers;
    u_details.GetDimensions(width, height, layers);
    float4 result = float4(0.0, 0.0, 0.0, 0.0);
    [branch] if (strength > 0.0 && layer < layers)
    {
        float2 toPicture = float2(1.0, -1.0) / 17.0;
        float4 d = u_details.SampleGrad(u_detailSamp, float3(at * toPicture, layer), atx * toPicture, aty * toPicture);
        result = (d * 255.0 - 128.0) / 127.0 * float4(1.0, 1.0, 1.0, 0.5) * strength;
    }
    return result;
}

// Strength of the wind with the gusts that move over the map, the same as windAt() in SceneShared.h.
float windAt(float2 world)
{
    float along = dot(world, u_wind.xy), across = world.y * u_wind.x - world.x * u_wind.y, t = u_wind.w;
    return u_wind.z * (0.70 + 0.20 * sin(0.011 * along - 0.9 * t) + 0.10 * sin(0.027 * along + 0.013 * across - 1.7 * t + 1.0));
}
)HLSL";

inline std::string getSceneSharedHlsl()
{
	return "#define SCENE_LIGHTS " + std::to_string(RHI::GfxScene::kMaxLights) + "\n" + kSceneSharedHlsl;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
