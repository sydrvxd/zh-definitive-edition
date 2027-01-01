// Definitive Edition: moving waves, reflections and glints for the water, for the pixel shader of the combiner.
//
// The water of the original (texture, colour, soft shore, fog of war) stays as it is, addWater() works on its colour.
// Needs the shared include of the scene, surroundings() and the constants of the screen passes (b4).
#pragma once

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

inline constexpr char kWaterHlsl[] = R"HLSL(
cbuffer Screen : register(b4)
{
    float4 s_view[3];
    float4 s_project;    // P11, P22, P13, P23
    float4 s_depth;      // P33, P34, P43
    float4 s_viewport;   // x, y, width, height
    float4 s_size;       // of the half depth, 1 / size
    float4 s_copy;       // 1 / size of the copy of the scene, z: 1 = the copy and the half depth belong to this picture
    float4 s_direction;
};
Texture2D u_sceneCopy : register(t16);       // the picture without the water
Texture2D<float> u_sceneDepth : register(t17); // distance along the view, every second pixel
Texture2D u_waves : register(t18);           // xy slope / 3, z mean square of the slope / 8
SamplerState u_waveSamp : register(s8);
SamplerState u_copySamp : register(s9);

float2 screenOf(float3 view) // view space -> pixel
{
    float2 ndc = (s_project.xy * view.xy + s_project.zw * view.z) / (s_depth.z * view.z);
    return (ndc * float2(0.5, -0.5) + 0.5) * s_viewport.zw + s_viewport.xy + 0.5;
}
float distanceAt(float2 pixel)
{
    int2 at = clamp(int2((pixel - s_viewport.xy) * 0.5), int2(0, 0), int2(s_size.xy) - 1);
    return u_sceneDepth.Load(int3(at, 0));
}

// What is reflected of the things on the screen; a: how sure
// The way of the ray is followed in even steps on the screen, so nothing that is wider than a step gets lost between them.
float4 reflectedScene(float3 from, float3 dir, float2 pixel)
{
    static const float kFar = 190.0;
    float w0 = s_depth.z * from.z, w = s_depth.z * dir.z; // distance along the view
    float range = (w0 + w * kFar < 1.0) ? (1.0 - w0) / w : kFar; // ends in front of the camera
    float2 begin = screenOf(from), way = screenOf(from + dir * range) - begin;
    float2 side = (way > 0.0 ? s_viewport.xy + s_viewport.zw - 1.0 : s_viewport.xy + 1.0) - begin;
    float2 toSide = side / (abs(way) < 1.0e-3 ? 1.0e-3 : way);
    float reach = saturate(min(toSide.x, toSide.y)); // the part of the way that is on the screen
    float k0 = 1.0 / w0, k1 = 1.0 / (w0 + w * range);

    float pixels = length(way) * reach;
    int steps = (int)clamp(pixels * 0.2, 6.0, 44.0);
    float bend = saturate(1.0 - pixels / (steps * 6.0)); // long ways: short steps near the shore, longer ones behind
    static const float kOrder[4] = { 0.25, 0.75, 1.0, 0.5 };
    float start = kOrder[((uint)pixel.x & 1u) + 2u * ((uint)pixel.y & 1u)];
    float before = 0.0, last = w0;
    [loop] for (int i = 0; i < steps; ++i)
    {
        float part = (i + start) / steps;
        float t = reach * part * lerp(1.0, part, bend);
        float now = 1.0 / lerp(k0, k1, t);
        float behind = now - distanceAt(begin + way * t);
        if (behind > 0.15 && behind < 7.0 + 1.5 * abs(now - last))
        {
            float a = before, b = t;
            [unroll] for (int k = 0; k < 4; ++k)
            {
                float middle = 0.5 * (a + b);
                if (1.0 / lerp(k0, k1, middle) > distanceAt(begin + way * middle) + 0.15) b = middle; else a = middle;
            }
            float2 p = begin + way * b;
            float2 border = (p - s_viewport.xy) / s_viewport.zw;
            float2 edge = smoothstep(0.0, 0.08, border) * smoothstep(0.0, 0.08, 1.0 - border);
            float far = b * k1 / lerp(k0, k1, b) * range / kFar;
            float3 color = u_sceneCopy.SampleLevel(u_copySamp, p * s_copy.xy, 0.0).rgb;
            return float4(color * color, edge.x * edge.y * (1.0 - far));
        }
        before = t;
        last = now;
    }
    return float4(0.0, 0.0, 0.0, 0.0);
}

float4 addWater(float4 color, PSInput input)
{
    if (u_sky.w <= 0.0) return color;
    float3x3 toView = (float3x3)u_view;
    float3 position = input.viewPos.xyz;
    float3 world = mul(position - float3(u_view._m03, u_view._m13, u_view._m23), toView);
    float3 eye = mul(-float3(u_view._m03, u_view._m13, u_view._m23), toView);
    float3 toEye = normalize(eye - world);

    // three layers of the same wave picture in different sizes, all move with the wind. Whole numbers of repetitions in 200 pi seconds.
    float2 along = u_wind.xy, side = float2(-along.y, along.x);
    float2 p = float2(dot(world.xy, along), dot(world.xy, side));
    float t = u_wind.w / 628.3185307;
    float2 q = float2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y), r = float2(0.92 * p.x + 0.39 * p.y, 0.92 * p.y - 0.39 * p.x);
    float3 a = u_waves.Sample(u_waveSamp, p / 145.0 - t * float2(21.0, 2.0)).xyz;
    float3 b = u_waves.Sample(u_waveSamp, q / 61.0 - t * float2(33.0, 14.0)).xyz;
    float3 c = u_waves.Sample(u_waveSamp, r / 390.0 - t * float2(12.0, -3.0)).xyz;
    float strength = 0.065 + 0.135 * windAt(world.xy);
    float2 sa = a.xy * 3.0, sb = float2(0.8 * b.x + 0.6 * b.y, 0.8 * b.y - 0.6 * b.x) * 3.0, sc = float2(0.92 * c.x - 0.39 * c.y, 0.92 * c.y + 0.39 * c.x) * 3.0;
    float2 slope = (sa * 0.62 + sb * 0.50 + sc * 0.60) * strength;
    float lost = max(a.z * 8.0 - dot(sa, sa), 0.0) * 0.38 + max(b.z * 8.0 - dot(sb, sb), 0.0) * 0.25 + max(c.z * 8.0 - dot(sc, sc), 0.0) * 0.36;
    lost *= strength * strength; // waves smaller than a pixel become roughness
    slope = along * slope.x + side * slope.y;
    float3 normal = normalize(float3(-slope, 1.0));

    // Rivers have the fog of war in the colour of their points, reflections must get dark there too.
    float3 full = max(u_cloth[1].rgb, 0.02);
    float seen = saturate(max(input.color.r / full.r, max(input.color.g / full.g, input.color.b / full.b)));

    float lit = u_shadowInfo.z > 0.0 ? lerp(1.0, sunVisibleSoft(world, float3(0.0, 0.0, 1.0)), u_shadowInfo.z) : 1.0;
    float3 shade = lerp(float3(1.0, 1.0, 1.0), lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), lit), 0.75);
    float3 lamps = lampLight(world, normal, 0.6);
    float3 base = color.rgb * (clamp(1.0 + 2.6 * dot(normal.xy, u_sun.xy) + 0.9 * dot(normal.xy, toEye.xy), 0.45, 1.8) * shade + lamps * seen);

    float turn = 1.0 - saturate(dot(normalize(float3(-slope * 0.6, 1.0)), toEye));
    float fresnel = 0.035 + 0.80 * turn * turn * turn * turn * turn;
    float3 calm = normalize(float3(-slope * 0.14, 1.0)); // things on the shore stay in one piece, steep waves would tear them into single dots
    float3 reflected = reflect(-toEye, normal);
    reflected.z = abs(reflected.z) + 0.02;
    float3 env = surroundings(normalize(reflected), 0.12 + saturate(lost * 6.0) * 0.4);
    float3 hue = color.rgb / max(dot(color.rgb, float3(0.3, 0.59, 0.11)), 0.02);
    env *= lerp(float3(1.0, 1.0, 1.0), min(hue * hue, 2.5), 0.6); // the sky takes over a part of the colour of the map's water, it would turn grey otherwise
    if (s_copy.z > 0.0)
    {
        float3 dir = reflect(-toEye, calm);
        dir.z = abs(dir.z) + 0.01;
        float4 scene = reflectedScene(position + mul(toView, float3(0.0, 0.0, 0.4)), mul(toView, normalize(dir)), input.position.xy);
        env = lerp(env, scene.rgb, scene.a);
        fresnel = lerp(fresnel, min(fresnel * 2.4 + 0.03, 1.0), scene.a); // seen from above so little is reflected that things at the shore would not be noticed
    }

    // the sun and explosions in the waves
    float alpha2 = 0.0012 + 2.0 * lost;
    float3 h = normalize(u_sun.xyz + toEye);
    float nh = saturate(dot(normal, h)), d = nh * nh * (alpha2 - 1.0) + 1.0;
    float3 glint = u_sunColor.rgb * u_sunColor.rgb * (min(0.25 * alpha2 / (d * d), 24.0) * 0.16 * lit * saturate(u_sun.z * 4.0));
    int count = (int)u_lightInfo.x;
    [loop] for (int k = 0; k < count; ++k)
    {
        float3 hit = u_lightPos[k].xyz - world;
        float dist = length(hit), near1 = saturate((u_lightColor[k].w * 1.5 - dist) * u_lightPos[k].w * 0.6);
        if (near1 <= 0.0) continue;
        h = normalize(hit / max(dist, 1.0e-4) + toEye);
        nh = saturate(dot(normal, h));
        float wide = alpha2 + 0.004;
        d = nh * nh * (wide - 1.0) + 1.0;
        glint += u_lightColor[k].rgb * u_lightColor[k].rgb * (near1 * min(0.25 * wide / (d * d), 14.0) * 0.05);
    }

    // a little foam where the water ends
    float foam = 0.0;
    if (s_copy.z > 0.0)
    {
        float below = (distanceAt(input.position.xy) / max(abs(position.z), 0.1) - 1.0) * (eye.z - world.z);
        float line1 = 1.7 + 0.9 * sin(0.21 * dot(world.xy, float2(0.7, 0.7)) + 0.9 * u_wind.w) + clamp(9.0 * dot(slope, float2(0.7, -0.7)), -0.6, 1.2); // always above zero, otherwise there would be foam in deep water
        foam = smoothstep(line1, line1 * 0.35, below) * smoothstep(-0.6, 0.1, below) * 0.30;
    }

    float mirror = saturate(fresnel * u_sky.w);
    float3 linearColor = base * base * (1.0 - mirror) + (env * mirror + glint * u_sky.w) * seen * seen;
    float3 result = sqrt(max(linearColor, 0.0));
    float bright = dot(u_sunColor.rgb + u_ambient.rgb, float3(0.3, 0.59, 0.11));
    result = lerp(result, saturate(float3(0.82, 0.86, 0.86) * bright) * shade * seen, foam);
    return float4(saturate(result), saturate(color.a + (1.0 - color.a) * max(mirror * 0.6, foam)));
}
)HLSL";

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
