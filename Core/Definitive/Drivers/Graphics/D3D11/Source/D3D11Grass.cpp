// Definitive Edition: blades of grass and loose stones for the Direct3D 11 driver, see GraphicsDriver/Grass.h.
//
// Slots of the vertex shader: b5 and t8 to t13 like the ground, s6, s7; b6; t14 to t17. One instance is a patch, everything else comes from the number of the vertex.

#include "D3D11Grass.h"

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

const char *kGrassHlsl = R"HLSL(
cbuffer Grass : register(b6)
{
    float4 r_clip[4];
    float4 r_eye;
    float4 r_wind;   // direction, strength, seconds
    float4 r_size;   // patch, tallest blade, 1 / cell of the pressed grass, tufts
    float4 r_place;  // scale of the fog, height of a step of the map
    float4 r_stones; // stones, pebbles of a patch
};
Texture2D<float4> r_nature  : register(t14); // share of grass, dust, snow, length of the blades / 4
Texture2D<float>  r_cover   : register(t15); // roads and foundations
Texture2D<float>  r_fog     : register(t16); // fog of war
Texture2D<float>  r_pressed : register(t17);

struct GrassOut
{
    float4 position : SV_POSITION;
    float3 color    : COLOR0;
};

uint3 mix3(uint3 v) // pcg3d
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
float3 unit3(uint3 v) { return (v >> 8u) * (1.0 / 16777216.0); }

float strengthAt(float2 world) // windAt() of SceneShared.h, also valid without the new light
{
    float along = dot(world, r_wind.xy), across = world.y * r_wind.x - world.x * r_wind.y, t = r_wind.w;
    return r_wind.z * (0.70 + 0.20 * sin(0.011 * along - 0.9 * t) + 0.10 * sin(0.027 * along + 0.013 * across - 1.7 * t + 1.0));
}

// The height of the triangles of the ground, not the bilinear one
float heightAt(float2 world)
{
    float2 cell = world * g_map.y + g_map.x, part = frac(cell);
    int3 c = int3(clamp(cell, 0.0, g_map.zw - 2.0), 0);
    float z00 = g_shape.Load(c).z, z10 = g_shape.Load(c + int3(1, 0, 0)).z, z01 = g_shape.Load(c + int3(0, 1, 0)).z, z11 = g_shape.Load(c + int3(1, 1, 0)).z;
    return r_place.z * min(part.x > part.y ? z00 + (z10 - z00) * part.x + (z11 - z10) * part.y : z00 + (z11 - z01) * part.x + (z01 - z00) * part.y,
                           part.x + part.y < 1.0 ? z00 + (z10 - z00) * part.x + (z01 - z00) * part.y : z11 + (z01 - z11) * (1.0 - part.x) + (z10 - z11) * (1.0 - part.y));
}

// The material that lies on top, one of them by chance where they run into each other
uint layerAt(float2 world, float2 chance)
{
    float2 part = frac(world * g_map.y + g_map.x);
    uint cells = g_cells.Load(int3(clamp(world * g_map.y + g_map.x, 0.0, g_map.zw - 2.0), 0));
    uint3 ids = uint3(cells & 255u, (cells >> 8) & 255u, (cells >> 16) & 255u);
    float4 corners = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), part.x * part.y, (1.0 - part.x) * part.y);
    float second = ids.y < 255u ? dot(corners, float4((cells >> 24) & 1u, (cells >> 25) & 1u, (cells >> 26) & 1u, (cells >> 27) & 1u)) : 0.0;
    float third = ids.z < 255u ? dot(corners, float4((cells >> 28) & 1u, (cells >> 29) & 1u, (cells >> 30) & 1u, (cells >> 31) & 1u)) : 0.0;
    return chance.y < third ? ids.z : chance.x < second ? ids.y : ids.x;
}

float4 pictureAt(uint layer, float2 world, float level)
{
    float4 how = g_layers[layer * 3u];
    return g_color.SampleLevel(g_wrap, float3(world * float2(how.x, -how.x) + how.yz, layer), level);
}

float3 lightAt(float3 world, float3 normal, float brightest)
{
    float3 light = min(plainLight(normal), brightest);
    [branch] if (g_amount.w > 0.0)
    {
        float sun = 1.0;
        [branch] if (u_shadowInfo.z > 0.0) sun = sunVisible(world);
        light = light * lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), sun) + lampLight(world, normal, 0.6);
    }
    return light;
}
)HLSL";

const char *kGrassVertexHlsl = R"HLSL(
#ifdef FINE
static const uint VERTICES = 15u; // three bends
static const float2 kBlade[15] = { float2(-0.8, 0), float2(0.8, 0), float2(-0.75, 0.35), float2(0.8, 0), float2(0.75, 0.35), float2(-0.75, 0.35),
    float2(-0.75, 0.35), float2(0.75, 0.35), float2(-0.5, 0.7), float2(0.75, 0.35), float2(0.5, 0.7), float2(-0.5, 0.7), float2(-0.5, 0.7), float2(0.5, 0.7), float2(0, 1) };
#else
static const uint VERTICES = 3u;
static const float2 kBlade[3] = { float2(-1, 0), float2(1, 0), float2(0, 1) };
#endif
static const uint BLADES = 4u;

GrassOut main(uint number : SV_VertexID, float4 place : POSITION, float water : TEXCOORD0)
{
    GrassOut o;
    o.position = float4(2.0, 2.0, 2.0, 1.0); // not to be seen
    o.color = float3(0.0, 0.0, 0.0);
    uint corner = number % VERTICES, blade = number / VERTICES, tuft = blade / BLADES;
    blade %= BLADES;
    uint3 seed = uint3(tuft, asuint(place.x), asuint(place.y));
    uint3 a = mix3(seed), b = mix3(a + 17u + blade * 7919u);
    float3 h = unit3(a), k = unit3(b), m = unit3(mix3(b)), u = unit3(mix3(a + 5u));
    if ((float)tuft >= r_size.w * place.z) return o;

    float2 middle = place.xy + h.xy * r_size.x;
    float2 at = (middle * g_map.y + g_map.x + 0.5) / g_map.zw;
    if (any(at < 0.0) || any(at > 1.0)) return o;
    float4 nature = r_nature.SampleLevel(g_clamp, at, 0.0);
    float4 form = g_shape.SampleLevel(g_clamp, at, 0.0); // normal x, y, height
    // Fewer and shorter blades towards the edge of the grass, none on roads, walls and below houses
    float grows = nature.r * saturate((sqrt(saturate(1.0 - dot(form.xy, form.xy))) - 0.72) * 8.0);
    if (h.z > grows * 1.15 - 0.10) return o;
    float2 out_ = k.xy - 0.5, root = middle + out_ * (0.9 + 0.8 * u.x);
    float free_ = 1.0 - r_cover.SampleLevel(g_clamp, (root * g_map.y + g_map.x) / g_map.zw, 0.0);
    float shade = r_fog.SampleLevel(g_clamp, root * r_place.xy, 0.0);
    if (free_ < 0.5 || shade <= 0.004) return o;

    float z = heightAt(root);
    if (z < water + 0.6) return o;

    uint3 torus = uint3((int2)floor(root * r_size.z) & 255, 0);
    float flat_ = r_pressed.Load(torus);
    float tall = min(nature.a * 4.0 * 0.72, r_size.y) * (0.50 + 0.5 * k.z) * (0.75 + 0.45 * u.y + (u.y > 0.86 ? 0.35 : 0.0)) * (0.55 + 0.45 * saturate(grows * 1.5)) * (1.0 - 0.80 * flat_);
    float2 shape = kBlade[corner];
    // The blades of a tuft lean away from its middle, and all of them a little to one side
    float turn = m.x * 6.283, lean = u.z * 6.283;
    float2 away = normalize(out_ * 2.2 + float2(cos(turn), sin(turn)) * 0.55 + float2(cos(lean), sin(lean)) * 0.45 + 0.001), side = float2(-away.y, away.x);
    float w = strengthAt(root), t = r_wind.w;
    float2 bend = away * (0.35 + 0.95 * m.y) + r_wind.xy * (w * (0.75 + 0.35 * sin(2.3 * t + root.x * 0.35 + root.y * 0.21 + h.x * 3.0)));
    bend = lerp(bend, away * 2.2, flat_);
    float up = shape.y;
    float3 world = float3(root + side * (shape.x * (0.055 + 0.03 * m.z) * place.w) + bend * (up * up * tall * 0.62), z + tall * up * (1.0 - 0.18 * dot(bend, bend) * up));

    // Colour and light of the ground at this place
    uint layer = layerAt(root, k.yz);
    if (g_layers[layer * 3u + 2u].w < 0.12) return o; // bare earth between the grass
    // The picture shows blades and the earth between them. The highest spot nearby is a blade.
    float4 best = pictureAt(layer, root, 1.5);
    [unroll] for (int i = 0; i < 3; ++i)
    {
        float4 other = pictureAt(layer, root + (unit3(mix3(b + 31u * (uint)(i + 1))).xy - 0.5) * 1.6, 1.5);
        if (other.a > best.a) best = other;
    }
    float3 color = lerp(pictureAt(layer, root, 4.5).rgb, best.rgb, 0.75);
    float bright = dot(color, float3(0.3, 0.59, 0.11));
    color = lerp(color, bright * float3(1.16, 1.03, 0.62), saturate((color.r - color.g * 1.04) / max(bright, 0.02) * 5.0) * 0.8); // earth in the picture: straw, not red
    if (m.z > 0.88) color = bright * float3(1.36, 1.16, 0.74); // a dry one
    color *= (0.60 + 0.62 * up) * (0.86 + 0.28 * k.x);
    float3 ground = normalize(float3(form.xy, sqrt(saturate(1.0 - dot(form.xy, form.xy)))));
    o.color = saturate(color * lightAt(float3(root, z + 1.0), ground, 1.0)) * shade;
    float4 p = float4(world, 1.0);
    o.position = float4(dot(r_clip[0], p), dot(r_clip[1], p), dot(r_clip[2], p), dot(r_clip[3], p));
    return o;
}
)HLSL";

// Stones are balls of triangles that are cut by a few planes, every one differently: flat faces with sharp edges, or rounded pebbles.
// FINE: 80 triangles instead of 20. PEBBLE: the small ones. SHADOW: what the stone hides from the sun, laid onto the ground.
const char *kStoneVertexHlsl = R"HLSL(
static const float3 kCorner[12] = { float3(-0.5257, 0, 0.8507), float3(0.5257, 0, 0.8507), float3(-0.5257, 0, -0.8507), float3(0.5257, 0, -0.8507), float3(0, 0.8507, 0.5257), float3(0, 0.8507, -0.5257),
    float3(0, -0.8507, 0.5257), float3(0, -0.8507, -0.5257), float3(0.8507, 0.5257, 0), float3(-0.8507, 0.5257, 0), float3(0.8507, -0.5257, 0), float3(-0.8507, -0.5257, 0) };
static const uint3 kFace[20] = { uint3(0, 4, 1), uint3(0, 9, 4), uint3(9, 5, 4), uint3(4, 5, 8), uint3(4, 8, 1), uint3(8, 10, 1), uint3(8, 3, 10), uint3(5, 3, 8), uint3(5, 2, 3), uint3(2, 7, 3),
    uint3(7, 10, 3), uint3(7, 6, 10), uint3(7, 11, 6), uint3(11, 0, 6), uint3(0, 1, 6), uint3(6, 1, 10), uint3(9, 0, 11), uint3(9, 11, 2), uint3(9, 2, 5), uint3(7, 2, 11) };
#ifdef FINE
static const uint TRIANGLES = 80u;
#else
static const uint TRIANGLES = 20u;
#endif
static const uint CUTS = 7u;

struct StoneOut
{
    float4 position : SV_POSITION;
    float3 color    : COLOR0;
    float3 grain    : TEXCOORD0; // position on the stone
    float3 normal   : TEXCOORD1;
    float3 sun      : TEXCOORD2; // what the shadow of something else leaves of the light
    float3 lamps    : TEXCOORD3;
    float2 low      : TEXCOORD4; // 0 at the ground, 1 above; how much of it is dusty or snowy on top
    nointerpolation float3 ground : TEXCOORD5;
};

float lump(float2 at) // smooth noise
{
    int2 c = (int2)floor(at);
    float2 f = frac(at);
    f = f * f * (3.0 - 2.0 * f);
    float4 v = float4(unit3(mix3(uint3(c, 7))).x, unit3(mix3(uint3(c + int2(1, 0), 7))).x, unit3(mix3(uint3(c + int2(0, 1), 7))).x, unit3(mix3(uint3(c + int2(1, 1), 7))).x);
    return lerp(lerp(v.x, v.y, f.x), lerp(v.z, v.w, f.x), f.y);
}

StoneOut main(uint number : SV_VertexID, float4 place : POSITION, float2 more : TEXCOORD0)
{
    StoneOut o;
    o.position = float4(2.0, 2.0, 2.0, 1.0); // not to be seen
    o.color = float3(1.0, 1.0, 1.0);
    o.grain = o.normal = o.lamps = o.ground = float3(0.0, 0.0, 0.0);
    o.sun = float3(1.0, 1.0, 1.0);
    o.low = float2(1.0, 0.0);
    uint corner = number % 3u, face = number / 3u, stone = face / TRIANGLES;
    face %= TRIANGLES;
#ifdef PEBBLE
    uint3 seed = mix3(uint3(stone + 1000u, asuint(place.x), asuint(place.y)));
#else
    uint3 seed = mix3(uint3(stone + 500u, asuint(place.x), asuint(place.y)));
#endif
    float3 h = unit3(seed), k = unit3(mix3(seed + 3u)), m = unit3(mix3(seed + 11u));
    float2 root = place.xy + h.xy * r_size.x;
    float2 at = (root * g_map.y + g_map.x + 0.5) / g_map.zw;
    if (any(at < 0.0) || any(at > 1.0)) return o;
#ifdef PEBBLE
    float size = 0.07 + 0.20 * k.x * k.x;
#else
    float size = 0.24 + 1.15 * k.x * k.x * k.x * k.x;
#endif
    if (size * 2.4 * 2.0 * more.y < 1.3) return o;

    float4 nature = r_nature.SampleLevel(g_clamp, at, 0.0); // grass, dust, snow
    float4 form = g_shape.SampleLevel(g_clamp, at, 0.0);
    float3 up = float3(form.xy, sqrt(saturate(1.0 - dot(form.xy, form.xy))));
    if (up.z < 0.55) return o;
    uint layer = layerAt(root, k.yz);
    if (g_layers[layer * 3u].w > 0.5) return o; // asphalt, fields
    float free_ = 1.0 - r_cover.SampleLevel(g_clamp, (root * g_map.y + g_map.x) / g_map.zw, 0.0);
    float shade = r_fog.SampleLevel(g_clamp, root * r_place.xy, 0.0);
    if (free_ < 0.5 || shade <= 0.004) return o;
    // What has fallen from a steep slope lies below it.
    float steep = 1.0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        float2 n = g_shape.SampleLevel(g_clamp, at + float2(i == 0 ? 1.1 : i == 1 ? -1.1 : 0.0, i == 2 ? 1.1 : i == 3 ? -1.1 : 0.0) / g_map.zw, 0.0).xy;
        steep = min(steep, 1.0 - dot(n, n));
    }
    float scree = saturate((0.72 - steep) * 3.0);
    float rest = saturate(1.0 - nature.r - nature.g - nature.b);
    float heaps = smoothstep(0.42, 0.80, 0.62 * lump(root / 34.0) + 0.38 * lump(root / 8.0 + 40.0));
    float lies = (nature.r * 0.05 + nature.g * 0.30 + nature.b * 0.10 + rest * 0.7) * (0.10 + 2.2 * heaps * heaps) + scree * 0.8;
    if (h.z > lies) return o;
    size *= (1.0 + 1.1 * scree * m.x) * (0.65 + 0.75 * heaps);
    float z = heightAt(root);
    if (z < more.x - 1.0) return o;

    // The planes
    float round_ = saturate(nature.g * 0.30 + (m.y - 0.6) * 0.9);
    float4 cuts[CUTS];
    [unroll] for (uint c = 0u; c < CUTS; ++c)
    {
        float3 v = unit3(mix3(seed + 101u + c * 13u)) * 2.0 - 1.0;
        cuts[c] = float4(normalize(v + 0.01), lerp(0.44, 0.76, round_) + 0.16 * v.y);
    }
#ifdef FINE
    uint3 f = kFace[face / 4u];
    float3 a = kCorner[f.x], b = kCorner[f.y], e = kCorner[f.z], ab = normalize(a + b), be = normalize(b + e), ea = normalize(e + a);
    uint part = face % 4u;
    float3 dirs[3] = { part == 0u ? a : part == 1u ? b : part == 2u ? e : ab, part == 0u ? ab : part == 1u ? be : part == 2u ? ea : be, part == 0u ? ea : part == 1u ? ab : part == 2u ? be : ea };
#else
    uint3 f = kFace[face];
    float3 dirs[3] = { kCorner[f.x], kCorner[f.y], kCorner[f.z] };
#endif
    float3 form_ = float3(1.0, 0.55 + 0.40 * m.x, 0.40 + 0.42 * m.z) * size * 1.35;
    float sunk = form_.z * (0.30 - 0.32 * h.y);
    float cosine = cos(m.z * 40.0), sine = sin(m.z * 40.0);
    float3 p[3];
    [unroll] for (uint q = 0u; q < 3u; ++q)
    {
        float r = 1.0;
        [unroll] for (uint c2 = 0u; c2 < CUTS; ++c2)
        {
            float along = dot(dirs[q], cuts[c2].xyz);
            if (along > 0.05) r = min(r, cuts[c2].w / along);
        }
        float3 v = dirs[q] * r * form_;
        p[q] = float3(v.x * cosine - v.y * sine, v.x * sine + v.y * cosine, v.z + sunk);
    }
    float3 flat_ = cross(p[1] - p[0], p[2] - p[0]);
    float3 middle = (p[0] + p[1] + p[2]) / 3.0 - float3(0.0, 0.0, sunk);
    flat_ = normalize(dot(flat_, middle) < 0.0 ? -flat_ : flat_ + 1.0e-6);
    float3 own = p[corner], world = float3(root, z) + own;

#ifdef SHADOW
    float3 toSun = normalize(float3(g_toLight[0].xy, max(g_toLight[0].z, 0.35)));
    if (dot(flat_, toSun) <= 0.0) return o; // the sides that the sun sees cover the whole shadow, and only once
    [branch] if (g_amount.w > 0.0 && u_shadowInfo.z > 0.0)
        if (sunVisible(float3(root, z + 1.5)) < 0.5) return o;
    float3 from = float3(root, z + 0.05);
    float above = dot(world - from, up);
    world -= above > 0.0 ? toSun * (above / max(dot(toSun, up), 0.2)) : up * above;
    float dark = g_amount.w > 0.0 && u_shadowInfo.z > 0.0 ? dot(u_shadowColor.rgb, float3(0.33, 0.33, 0.34)) : 0.6;
    o.color = dark.xxx;
#else
    float3 normal = normalize(lerp(flat_, normalize(middle / (form_ * form_)), round_ * 0.55));
    // Its colour is that of the ground, but greyer, lighter or darker
    o.ground = pictureAt(layer, root, 5.0).rgb * shade;
    float grey = max(dot(o.ground, float3(0.3, 0.59, 0.11)), 0.12 * shade);
    o.color = lerp(o.ground, grey * float3(1.04, 1.0, 0.94), 0.35 + 0.45 * nature.r + 0.30 * m.y) * (0.74 + 0.62 * m.x * m.x + 0.12 * nature.r);
    o.low = float2(saturate(own.z / (form_.z * 0.9)), nature.b + 0.35 * nature.g);
    o.normal = normal;
    [branch] if (g_amount.w > 0.0)
    {
        float3 spot = float3(root, z + size);
        [branch] if (u_shadowInfo.z > 0.0) o.sun = lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), sunVisible(spot));
        o.lamps = lampLight(spot, normal, 0.6);
    }
#endif
    o.grain = own / max(size, 0.25) * 2.2 + h * 50.0;
    float4 w = float4(world, 1.0);
    o.position = float4(dot(r_clip[0], w), dot(r_clip[1], w), dot(r_clip[2], w), dot(r_clip[3], w));
    return o;
}
)HLSL";

const char *kStonePixelHlsl = R"HLSL(
float grains(float3 at)
{
    int3 c = (int3)floor(at);
    float3 f = frac(at);
    f = f * f * (3.0 - 2.0 * f);
    float sum = 0.0;
    [unroll] for (int i = 0; i < 8; ++i)
    {
        int3 step_ = int3(i & 1, (i >> 1) & 1, i >> 2);
        float3 part = lerp(1.0 - f, f, (float3)step_);
        sum += unit3(mix3((uint3)(c + step_))).x * part.x * part.y * part.z;
    }
    return sum;
}
struct StoneIn
{
    float4 position : SV_POSITION;
    float3 color    : COLOR0;
    float3 grain    : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float3 sun      : TEXCOORD2;
    float3 lamps    : TEXCOORD3;
    float2 low      : TEXCOORD4;
    nointerpolation float3 ground : TEXCOORD5;
};
float4 main(StoneIn i) : SV_TARGET
{
    float3 color = i.color, normal = normalize(i.normal);
    float fine = saturate(1.5 - length(fwidth(i.grain)) * 1.5); // no noise that is smaller than a point
    [branch] if (fine > 0.0)
    {
        float3 at = i.grain * 3.1;
        float here = grains(at), small = grains(i.grain * 9.0 + 7.0), wide = grains(i.grain * 0.9 + 3.0);
        float3 slope = float3(grains(at + float3(0.35, 0, 0)), grains(at + float3(0, 0.35, 0)), grains(at + float3(0, 0, 0.35))) - here;
        normal = normalize(normal - slope * (0.9 * fine));
        color *= lerp(1.0, (0.62 + 0.22 * here + 0.26 * small + 0.28 * wide) * (1.0 - 0.45 * saturate(1.0 - abs(wide - 0.5) * 34.0) * saturate(small * 2.0 - 0.3)), fine); // spots and a crack
    }
    color = lerp(color, i.ground, saturate((normal.z - 0.55) * 3.0) * i.low.y * 0.9);            // what lies on it
    color = lerp(i.ground * 0.72, color, saturate(i.low.x * 1.6 + 0.15)) * lerp(0.6, 1.0, i.low.x); // earth and little light where it touches the ground
    return float4(saturate(color * (min(plainLight(normal), 1.25) * i.sun + i.lamps)), 1.0);
}
)HLSL";

const char *kStoneShadowPixelHlsl = R"HLSL(
float4 main(float4 position : SV_POSITION, float3 color : COLOR0) : SV_TARGET
{
    return float4(color, 1.0);
}
)HLSL";

const char *kGrassPixelHlsl = R"HLSL(
float4 main(GrassOut input) : SV_TARGET
{
    return float4(input.color, 1.0);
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

bool D3D11Grass::create(ID3D11Device *device, ID3D11DeviceContext *context, const D3D11SceneLight::Compiler &compile)
{
	release();
	m_device = device;
	m_context = context;
	m_compile = compile;
	return true;
}

void D3D11Grass::release()
{
	safeRelease(m_vs[0]);
	safeRelease(m_vs[1]);
	safeRelease(m_ps);
	safeRelease(m_layout);
	safeRelease(m_block);
	safeRelease(m_patches);
	safeRelease(m_pressedSRV);
	safeRelease(m_pressed);
	safeRelease(m_raster);
	safeRelease(m_depth);
	safeRelease(m_blend);
	for (ID3D11VertexShader *&shader : m_stoneVs)
	{
		safeRelease(shader);
	}
	safeRelease(m_stonePs);
	safeRelease(m_stoneShadowPs);
	safeRelease(m_shadowRaster);
	safeRelease(m_shadowDepth);
	safeRelease(m_shadowBlend);
	m_capacity = 0u;
	m_device = nullptr;
	m_context = nullptr;
	m_failed = false;
}

bool D3D11Grass::compile(const std::string &ground)
{
	if (m_vs[0] || m_failed)
	{
		return m_vs[0] != nullptr;
	}
	m_failed = true;
	const std::string base = ground + kGrassHlsl;
	std::vector<uint8_t> coarse, fine, ps;
	if (!m_compile("grass_vs", (base + kGrassVertexHlsl).c_str(), "vs_5_0", coarse) || !m_compile("grass_fine_vs", ("#define FINE 1\n" + base + kGrassVertexHlsl).c_str(), "vs_5_0", fine) ||
		!m_compile("grass_ps", (base + kGrassPixelHlsl).c_str(), "ps_5_0", ps))
	{
		fprintf(stderr, "[Definitive/D3D11] the shaders for the grass are not available\n");
		return false;
	}
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = static_cast<UINT>(sizeof(Block));
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	D3D11_TEXTURE2D_DESC picture = {};
	picture.Width = picture.Height = RHI::GfxGrass::kPressed;
	picture.MipLevels = picture.ArraySize = picture.SampleDesc.Count = 1u;
	picture.Format = DXGI_FORMAT_R8_UNORM;
	picture.Usage = D3D11_USAGE_DEFAULT;
	picture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	raster.MultisampleEnable = TRUE;
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	D3D11_BLEND_DESC blend = {};
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	const D3D11_INPUT_ELEMENT_DESC elements[2] = { { "POSITION", 0u, DXGI_FORMAT_R32G32B32A32_FLOAT, 3u, 0u, D3D11_INPUT_PER_INSTANCE_DATA, 1u },
		{ "TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT, 3u, 16u, D3D11_INPUT_PER_INSTANCE_DATA, 1u } };
	const bool ok = SUCCEEDED(m_device->CreateBuffer(&desc, nullptr, &m_block)) && SUCCEEDED(m_device->CreateTexture2D(&picture, nullptr, &m_pressed)) &&
		SUCCEEDED(m_device->CreateShaderResourceView(m_pressed, nullptr, &m_pressedSRV)) && SUCCEEDED(m_device->CreateRasterizerState(&raster, &m_raster)) &&
		SUCCEEDED(m_device->CreateDepthStencilState(&depth, &m_depth)) && SUCCEEDED(m_device->CreateBlendState(&blend, &m_blend)) &&
		SUCCEEDED(m_device->CreateInputLayout(elements, 2u, coarse.data(), coarse.size(), &m_layout)) && SUCCEEDED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_ps)) &&
		SUCCEEDED(m_device->CreateVertexShader(fine.data(), fine.size(), nullptr, &m_vs[1])) && SUCCEEDED(m_device->CreateVertexShader(coarse.data(), coarse.size(), nullptr, &m_vs[0]));
	if (!ok)
	{
		safeRelease(m_vs[0]);
		return false;
	}
	m_failed = false;

	// The grass is also drawn without the stones.
	raster.DepthBias = -40;
	raster.SlopeScaledDepthBias = -1.0f;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	D3D11_RENDER_TARGET_BLEND_DESC &multiply = blend.RenderTarget[0];
	multiply.BlendEnable = TRUE;
	multiply.SrcBlend = D3D11_BLEND_ZERO;
	multiply.DestBlend = D3D11_BLEND_SRC_COLOR;
	multiply.SrcBlendAlpha = D3D11_BLEND_ZERO;
	multiply.DestBlendAlpha = D3D11_BLEND_ONE;
	multiply.BlendOp = multiply.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	static constexpr const char *kDefines[StoneShaders] = { "#define FINE 1\n", "", "#define PEBBLE 1\n", "#define SHADOW 1\n" };
	static constexpr const char *kNames[StoneShaders] = { "stone_fine_vs", "stone_vs", "stone_pebble_vs", "stone_shadow_vs" };
	bool stones = m_compile("stone_ps", (base + kStonePixelHlsl).c_str(), "ps_5_0", ps) && SUCCEEDED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_stonePs)) &&
		m_compile("stone_shadow_ps", kStoneShadowPixelHlsl, "ps_5_0", ps) && SUCCEEDED(m_device->CreatePixelShader(ps.data(), ps.size(), nullptr, &m_stoneShadowPs)) &&
		SUCCEEDED(m_device->CreateRasterizerState(&raster, &m_shadowRaster)) && SUCCEEDED(m_device->CreateDepthStencilState(&depth, &m_shadowDepth)) &&
		SUCCEEDED(m_device->CreateBlendState(&blend, &m_shadowBlend));
	for (int i = 0; stones && i < StoneShaders; ++i)
	{
		stones = m_compile(kNames[i], (kDefines[i] + base + kStoneVertexHlsl).c_str(), "vs_5_0", coarse) && SUCCEEDED(m_device->CreateVertexShader(coarse.data(), coarse.size(), nullptr, &m_stoneVs[i]));
	}
	if (!stones)
	{
		fprintf(stderr, "[Definitive/D3D11] the shaders for the stones are not available\n");
		safeRelease(m_stonePs);
	}
	return true;
}

void D3D11Grass::drawStones(const RHI::GfxGrass &grass, uint32_t first)
{
	if (!m_stonePs || grass.stones == 0u || grass.numNearStones + grass.numFarStones == 0u)
	{
		return;
	}
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	const uint32_t firstFar = first + grass.numNearStones;
	m_context->PSSetShader(m_stoneShadowPs, nullptr, 0u);
	m_context->RSSetState(m_shadowRaster);
	m_context->OMSetDepthStencilState(m_shadowDepth, 0u);
	m_context->OMSetBlendState(m_shadowBlend, kFactor, 0xffffffffu);
	m_context->VSSetShader(m_stoneVs[StoneShadow], nullptr, 0u);
	m_context->DrawInstanced(grass.stones * 60u, grass.numNearStones + grass.numFarStones, 0u, first);

	m_context->PSSetShader(m_stonePs, nullptr, 0u);
	m_context->RSSetState(m_raster);
	m_context->OMSetDepthStencilState(m_depth, 0u);
	m_context->OMSetBlendState(m_blend, kFactor, 0xffffffffu);
	if (grass.numNearStones > 0u)
	{
		m_context->VSSetShader(m_stoneVs[StoneFine], nullptr, 0u);
		m_context->DrawInstanced(grass.stones * 240u, grass.numNearStones, 0u, first);
		m_context->VSSetShader(m_stoneVs[StonePebble], nullptr, 0u);
		m_context->DrawInstanced(grass.pebbles * 60u, grass.numNearStones, 0u, first);
	}
	if (grass.numFarStones > 0u)
	{
		m_context->VSSetShader(m_stoneVs[StoneCoarse], nullptr, 0u);
		m_context->DrawInstanced(grass.stones * 60u, grass.numFarStones, 0u, firstFar);
	}
}

bool D3D11Grass::draw(const RHI::GfxGrass &grass, const RHI::GfxGrassPatch *patches, uint32_t count, float heightScale, const std::string &ground, ID3D11ShaderResourceView *nature,
	ID3D11ShaderResourceView *cover, ID3D11ShaderResourceView *fog)
{
	if (!m_device || count == 0u || count != grass.numNear + grass.numFar + grass.numNearStones + grass.numFarStones || !nature || !cover || !fog || !compile(ground))
	{
		return false;
	}
	if (count > m_capacity)
	{
		safeRelease(m_patches);
		m_capacity = 0u;
		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = (count + count / 2u + 64u) * static_cast<UINT>(sizeof(RHI::GfxGrassPatch));
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(m_device->CreateBuffer(&desc, nullptr, &m_patches)))
		{
			return false;
		}
		m_capacity = desc.ByteWidth / static_cast<UINT>(sizeof(RHI::GfxGrassPatch));
	}
	Block block = {};
	std::memcpy(block.clip, grass.clip, sizeof(block.clip));
	std::memcpy(block.eye, grass.eye, sizeof(grass.eye));
	std::memcpy(block.wind, grass.wind, sizeof(grass.wind));
	block.size[0] = grass.patchSize;
	block.size[1] = grass.tallest;
	block.size[2] = 1.0f / grass.pressedCell;
	block.size[3] = static_cast<float>(grass.tufts);
	block.place[0] = grass.fogScale[0];
	block.place[1] = grass.fogScale[1];
	block.place[2] = heightScale * 32767.0f / 128.0f;
	block.stones[0] = static_cast<float>(grass.stones);
	block.stones[1] = static_cast<float>(grass.pebbles);
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(m_context->Map(m_block, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
	{
		return false;
	}
	std::memcpy(mapped.pData, &block, sizeof(block));
	m_context->Unmap(m_block, 0u);
	if (FAILED(m_context->Map(m_patches, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
	{
		return false;
	}
	std::memcpy(mapped.pData, patches, count * sizeof(RHI::GfxGrassPatch));
	m_context->Unmap(m_patches, 0u);
	if (grass.pressed)
	{
		m_context->UpdateSubresource(m_pressed, 0u, nullptr, grass.pressed, RHI::GfxGrass::kPressed, 0u);
	}

	m_context->IASetInputLayout(m_layout);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	const UINT stride = static_cast<UINT>(sizeof(RHI::GfxGrassPatch)), offset = 0u;
	m_context->IASetVertexBuffers(3u, 1u, &m_patches, &stride, &offset);
	m_context->PSSetShader(m_ps, nullptr, 0u);
	m_context->RSSetState(m_raster);
	m_context->OMSetDepthStencilState(m_depth, 0u);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(m_blend, kFactor, 0xffffffffu);
	m_context->VSSetConstantBuffers(6u, 1u, &m_block);
	// The shadow map is only bound for the pixels.
	ID3D11ShaderResourceView *shadow = nullptr;
	ID3D11SamplerState *compare = nullptr;
	m_context->PSGetShaderResources(6u, 1u, &shadow);
	m_context->PSGetSamplers(5u, 1u, &compare);
	m_context->VSSetShaderResources(6u, 1u, &shadow);
	m_context->VSSetSamplers(5u, 1u, &compare);
	safeRelease(shadow);
	safeRelease(compare);
	ID3D11ShaderResourceView *views[4] = { nature, cover, fog, m_pressedSRV };
	m_context->VSSetShaderResources(14u, 4u, views);
	drawStones(grass, grass.numNear + grass.numFar);
	const uint32_t blades = grass.tufts * 4u;
	m_context->PSSetShader(m_ps, nullptr, 0u);
	if (grass.numNear > 0u)
	{
		m_context->VSSetShader(m_vs[1], nullptr, 0u);
		m_context->DrawInstanced(blades * 15u, grass.numNear, 0u, 0u);
	}
	if (grass.numFar > 0u)
	{
		m_context->VSSetShader(m_vs[0], nullptr, 0u);
		m_context->DrawInstanced(blades * 3u, grass.numFar, 0u, grass.numNear);
	}
	ID3D11ShaderResourceView *none[4] = {};
	m_context->VSSetShaderResources(14u, 4u, none);
	m_context->VSSetShaderResources(6u, 1u, none);
	return true;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
