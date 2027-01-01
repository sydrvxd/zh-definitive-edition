// Definitive Edition: light for every pixel with relief, gloss and reflections, shadow map, local lights on the ground
// and ambient occlusion for the Direct3D 11 driver.

#include "D3D11SceneLight.h"
#include "SceneSharedHlsl.h"
#include "D3D11Shaders.h"

#include <algorithm>
#include <cmath>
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

// The rules for the pictures and for cloth are in MATERIAL.md of the model builders:
//   relief picture "<texture>_nrm": RGB = normal in the space of the texture (green = up in the picture), A = gloss
//   "<texture>_mat": which fine detail lies on it near the camera, see materialDetail()
//   cloth: second pair of texture coordinates, U = how freely the point moves (0 = fixed), V = distance from the fixed edge
const char *kClothHlsl = R"HLSL(
// How far the cloth is pushed to the side. dist: way from the fixed edge along the cloth, free: 0 = fixed, length: of the whole cloth
// params: time in seconds, phase (different for every object), distance at the beginning of this piece, strength
float clothWave(float dist, float free, float length, float4 params)
{
    float along = (dist + params.z) / max(length, 0.01);
    float t = params.x, p = params.y;
    float gust = 0.72 + 0.2 * sin(0.43 * t + p) + 0.08 * sin(1.13 * t + 2.3 * p);
    float wave = 0.62 * sin(5.6 * along - 2.7 * t + p) + 0.27 * sin(10.3 * along - 4.3 * t + 1.7 * p) + 0.18 * sin(0.9 * t + 0.6 * p + 1.5 * along);
    return 0.115 * length * params.w * free * gust * wave;
}
)HLSL";

const char *kLitSurfaceHlsl = R"HLSL(
struct D3D11Light
{
    uint4  meta;
    float4 position;
    float4 direction;
    float4 diffuse;
    float4 ambient;
    float4 specular;
    float4 attenuation;
    float4 spotAngles;
};

cbuffer VertexUniforms : register(b2) // the same values as in the vertex shader
{
    column_major float4x4 u_world;
    column_major float4x4 u_view;
    column_major float4x4 u_projection;
    column_major float4x4 u_worldView;
    column_major float4x4 u_worldViewProj;
    column_major float4x4 u_normalMatrix;
    column_major float4x4 u_textureMatrices[4];
    uint4                 u_texCoordIndex;
    uint4                 u_texTransformFlags;
    float4                u_viewport;
    float4                u_materialDiffuse;
    float4                u_materialAmbient;
    float4                u_materialSpecular;
    float4                u_materialEmissive;
    float4                u_globalAmbient;
    uint4                 u_lightFlags;
    uint4                 u_materialSources;
    uint4                 u_fogFlags;
    float4                u_fogParams;
    uint4                 u_miscFlags;
    float4                u_clipPlanes[6];
    D3D11Light            u_lights[8];
    float4                u_cloth[2];
};
//SCENE
#ifdef DE_RELIEF
Texture2D u_relief : register(t5);
Texture2D u_material : register(t20); // number of the material, scale, direction, strength; a missing picture gives 0 everywhere
#endif

struct LitSurface
{
    float4 color;   // goes into the combiner in place of the light of the vertices
    float3 shine;   // light that is reflected at the surface, linear
    float  keep;    // what is left of the colour of the texture (metal has less)
};

// Light that comes from a direction of the surroundings: sky with some soft clouds, bright horizon, ground.
float3 surroundings(float3 dir, float rough)
{
    float soft = 0.05 + 0.75 * rough;
    float cloud = sin(3.1 * dir.x + 1.3 * sin(2.3 * dir.y + 1.0)) * sin(3.7 * dir.y + 1.1 * sin(2.9 * dir.x)) * (1.0 - rough);
    float3 sky = lerp(u_horizon.rgb, u_sky.rgb, sqrt(saturate(dir.z)));
    sky = lerp(sky, u_horizon.rgb, 0.45 * smoothstep(-0.1, 0.7, cloud));
    return lerp(u_ground.rgb, sky, smoothstep(-soft, soft, dir.z));
}

#ifdef DE_RELIEF
// The fine detail of the material at this place, its lean in the directions of the texture.
float4 materialDetail(float2 uv, float2 uvx, float2 uvy, float footprint, float strength)
{
    float4 result = float4(0.0, 0.0, 0.0, 0.0);
    [branch] if (detailNear(footprint) > 0.0)
    {
        uint width, height;
        u_material.GetDimensions(width, height);
        [branch] if (width > 0u)
        {
            float4 material = u_material.Load(int3(int2(frac(uv) * float2(width, height)), 0)); // no filter: numbers cannot be mixed
            uint layer = (uint)(material.r * 255.0 + 0.5);
            [branch] if (material.a > 0.0 && layer < 32u)
            {
                float units = exp2(material.g * 255.0 / 16.0) ; // that the whole width of the texture would cover
                float2 along;
                sincos(material.b * (255.0 / 256.0 * 6.2831853), along.y, along.x);
                float2x2 turn = float2x2(along, float2(-along.y, along.x)) * units;
                float2 up = float2(1.0, -1.0);
                result = fineDetail(mul(turn, uv * up), mul(turn, uvx * up), mul(turn, uvy * up), layer, footprint) * (material.a * strength);
                result.xy = along * result.x + float2(-along.y, along.x) * result.y;
            }
        }
    }
    return result;
}
#endif

#ifdef DE_RELIEF
// Water in a basin of a building: small waves that cross each other and come back from the walls. The model marks it with the full gloss 1.0
// in the relief picture and has the floor of the basin in its colour picture. Waves smaller than two pixels are left out.
// xy lean of the surface, z how much the light is gathered on the floor (-1 .. 1). Whole hundredths as speed, u_wind.w jumps back after 200 pi.
float3 basinWaves(float2 p, float t, float footprint)
{
    static const float4 kWaves[8] = { // direction * 2 pi / length, speed, lean
        float4( 1.32,  0.55, 2.90, 0.050), float4(-0.61,  1.58, 3.16, 0.050), float4(-1.98, -0.94, 3.60, 0.045), float4( 2.45, -1.71, 4.21, 0.040),
        float4( 1.06, -3.40, 4.59, 0.036), float4(-3.92,  1.83, 5.06, 0.032), float4( 3.61,  4.22, 5.73, 0.026), float4(-4.75, -4.98, 6.37, 0.022) };
    float3 sum = float3(0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 8; ++i)
    {
        float k = length(kWaves[i].xy);
        float2 way = kWaves[i].xy / k;
        float a = dot(kWaves[i].xy, p) + kWaves[i].z * t + 1.7 * i;
        float visible = saturate(2.0 - k * footprint * 0.64);
        float s, c;
        sincos(a, s, c);
        sum += float3(way * c, s) * (kWaves[i].w * visible);
    }
    return float3(sum.xy, sum.z * 5.0);
}
#endif

// Metal has no colour of its own, it shows what is around it: a calm sky, the bright haze above the horizon, the glow around the sun
// and the dark ground. With more contrast than for paint and stone, otherwise gold looks like yellow paint. On average a dome is as
// bright as with the painted surface before. warm: 1 for gold and copper, 0 for steel
float3 metalSurroundings(float3 dir, float rough, float3 sunColor, float warm)
{
    float soft = 0.05 + 0.75 * rough;
    float cloud = sin(3.1 * dir.x + 1.3 * sin(2.3 * dir.y + 1.0)) * sin(3.7 * dir.y + 1.1 * sin(2.9 * dir.x)) * (1.0 - rough);
    float3 sky = lerp(u_sky.rgb, dot(u_sky.rgb, float3(0.3, 0.59, 0.11)).xxx, 0.55) * lerp(float3(1.07, 1.07, 1.07), float3(1.50, 1.12, 0.85), warm); // gold stays warm under a blue sky
    float haze = saturate(dir.z) / (0.36 + 0.5 * rough);
    sky = lerp(sky, u_horizon.rgb * lerp(float3(1.70, 1.70, 1.70), float3(2.10, 1.80, 1.38), warm), exp(-haze * haze));
    float glow = saturate(dot(dir, u_sun.xyz));
    float glow2 = glow * glow;
    sky += sunColor * float3(0.70, 0.64, 0.55) * (glow2 * glow2 * glow);
    sky = lerp(sky, u_horizon.rgb * 1.2, 0.35 * smoothstep(-0.1, 0.7, cloud));
    return lerp(u_ground.rgb * 0.82, sky, smoothstep(-soft, soft, dir.z));
}

LitSurface lightSurface(PSInput input, float2 uv0)
{
    LitSurface result;
    float3 position = input.viewPos.xyz;
    float3 vertexNormal = input.viewNormal.xyz;
    float nLen = length(vertexNormal);
    vertexNormal = (nLen > 1.0e-6) ? vertexNormal / nLen : float3(0.0, 0.0, 1.0);
    float3 dpx = ddx(position), dpy = ddy(position);

    if ((u_fogFlags.w & 512u) != 0u) // the normal follows the wave of the cloth
    {
        float wave = clothWave(input.viewPos.w, input.viewNormal.w, u_cloth[0].w, u_cloth[1]);
        float3 across = mul((float3x3)u_worldView, u_cloth[0].xyz);
        float dhx = ddx(wave), dhy = ddy(wave);
        float3 rx = dpx - across * dhx, ry = dpy - across * dhy; // the cloth at rest
        float3 gx = cross(ry, vertexNormal), gy = cross(vertexNormal, rx);
        float area = dot(rx, gx);
        if (abs(area) > 1.0e-12)
        {
            float3 slope = (gx * dhx + gy * dhy) / area;
            vertexNormal = normalize(vertexNormal - slope * dot(vertexNormal, across));
        }
    }

    float3 normal = vertexNormal;
    float gloss = 0.0;
#ifdef DE_RELIEF
    float4 relief = u_relief.Sample(u_samp0, uv0);
    float3 bump = relief.xyz * 2.0 - 1.0;
    float2 dux = ddx(uv0), duy = ddy(uv0);
    float4 detail = materialDetail(uv0, dux, duy, max(length(dpx), length(dpy)), (u_fogFlags.w & 1024u) != 0u ? 0.35 : 1.0); // snow
    bump.xy = (bump.xy + detail.xy * max(bump.z, 0.05)) * u_shadowColor.w;
    float3 tx = cross(dpy, vertexNormal), ty = cross(vertexNormal, dpx);
    float side = dot(dpx, tx) < 0.0 ? -1.0 : 1.0;
    float3 tangent = (tx * dux.x + ty * duy.x) * side;
    float3 down = (tx * dux.y + ty * duy.y) * side; // v grows downwards in the picture
    float scale = max(dot(tangent, tangent), dot(down, down));
    if (scale > 1.0e-20)
    {
        scale = rsqrt(scale);
        normal = normalize(tangent * scale * bump.x - down * scale * bump.y + vertexNormal * max(bump.z, 0.05));
    }
    gloss = relief.a * ((u_fogFlags.w & 1024u) != 0u ? 0.35 : 1.0); // snow
#endif

    float3x3 toView = (float3x3)u_view;
    float3 world = mul(position - float3(u_view._m03, u_view._m13, u_view._m23), toView);
#ifdef DE_RELIEF
    float basin = 0.0; // brightness of the floor of a basin with water
    [branch] if (gloss > 0.985 && dot(vertexNormal, float3(u_view._m02, u_view._m12, u_view._m22)) > 0.9)
    {
        float footprint = max(length(dpx), length(dpy));
        float3 wave = basinWaves(world.xy, u_wind.w, footprint);
        normal = normalize(mul((float3x3)u_view, float3(-wave.xy, 1.0)));
        // the waves gather the light in a net of bright lines on the floor, a second look from the side makes the lines thin
        float net = basinWaves(world.xy * 1.13 + wave.xy * 5.0 + 7.0, u_wind.w, footprint).z + wave.z;
        basin = 0.80 + 0.95 * exp2(-22.0 * net * net);
        // and bend the view of the floor
        float2 wx = mul(dpx, toView).xy, wy = mul(dpy, toView).xy;
        float area = wx.x * wy.y - wx.y * wy.x;
        if (abs(area) > 1.0e-9)
        {
            float2 bend = wave.xy * 1.6;
            float2 pixels = float2(bend.x * wy.y - bend.y * wy.x, wx.x * bend.y - wx.y * bend.x) / area;
            static const float3 kBright = float3(0.3, 0.59, 0.11);
            float there = dot(u_tex0.SampleGrad(u_samp0, uv0 + dux * pixels.x + duy * pixels.y, dux, duy).rgb, kBright);
            basin *= clamp(there / max(dot(u_tex0.SampleGrad(u_samp0, uv0, dux, duy).rgb, kBright), 0.02), 0.6, 1.6);
        }
        gloss = 0.93;
        detail = float4(0.0, 0.0, 0.0, 0.0);
    }
#endif
    float3 worldNormal = mul(normal, toView);
    float3 worldVertexNormal = mul(vertexNormal, toView);
    float eyeLen = length(position);
    float3 toEye = -position / max(eyeLen, 1.0e-6);

    // the lights of Direct3D 8, but for every pixel
    float3 direct = float3(0.0, 0.0, 0.0);
    float3 sunColor = float3(0.0, 0.0, 0.0), sunDir = float3(0.0, 0.0, 1.0);
    [loop] for (int i = 0; i < 4; ++i)
    {
        if (u_lights[i].meta.y == 0u) continue;
        float3 hit;
        float strength = 1.0;
        if (u_lights[i].meta.x == 3u)
        {
            hit = -normalize(mul(toView, u_lights[i].direction.xyz));
            if (i == 0) { sunDir = hit; sunColor = u_lights[i].diffuse.rgb; }
        }
        else
        {
            hit = mul(u_view, float4(u_lights[i].position.xyz, 1.0)).xyz - position;
            float dist = length(hit);
            hit /= max(dist, 1.0e-6);
            float d = u_lights[i].attenuation.x + dist * u_lights[i].attenuation.y + dist * dist * u_lights[i].attenuation.z;
            strength = (dist > u_lights[i].attenuation.w || d <= 0.0) ? 0.0 : 1.0 / d;
        }
        direct += u_lights[i].diffuse.rgb * (strength * max(dot(normal, hit), 0.0));
    }

    // In the original everything behind an object is darkened by the same factor, the side of the object that is turned away from the sun too.
    float sunlit = 1.0;
    if (u_shadowInfo.z > 0.0)
    {
        float facing = dot(worldVertexNormal, u_sun.xyz);
        sunlit = smoothstep(-0.02, 0.09, facing); // narrow: a wider one takes light from the half of a dome that the sun still reaches
        if (sunlit > 0.0)
        {
            sunlit *= sunVisibleSoft(world + worldVertexNormal * (u_shadowInfo.y * (1.0 + 2.0 * saturate(1.0 - facing))), worldVertexNormal);
        }
        sunlit = lerp(1.0, sunlit, u_shadowInfo.z);
    }
    float3 shade = lerp(u_shadowColor.rgb, float3(1.0, 1.0, 1.0), sunlit);
    float3 base = input.matBase.rgb;
#ifdef DE_RELIEF
    base *= (0.72 + 0.28 * worldNormal.z) / (0.72 + 0.28 * worldVertexNormal.z); // the relief is also visible where no sun is
#endif
    float3 light = (base + input.matDiffuse.rgb * direct) * shade;

    // explosions and lamps
    float3 localShine = float3(0.0, 0.0, 0.0);
    int count = (int)u_lightInfo.x;
#ifdef DE_RELIEF
    float rough = 1.0 - saturate(gloss + detail.w * smoothstep(0.02, 0.2, gloss)); // the kind of the material still follows from the gloss of the relief picture
#else
    float rough = 1.0;
#endif
    float alpha = max(rough * rough, 0.03), alpha2 = alpha * alpha;
    float3 worldEye = mul(toEye, toView);
    [loop] for (int k = 0; k < count; ++k)
    {
        float3 hit = u_lightPos[k].xyz - world;
        float dist = length(hit);
        float strength = saturate((u_lightColor[k].w - dist) * u_lightPos[k].w);
        if (strength <= 0.0) continue;
        hit /= max(dist, 1.0e-4);
        float ndl = saturate(dot(worldNormal, hit) * 0.85 + 0.15);
        light += input.matDiffuse.rgb * u_lightColor[k].rgb * (strength * ndl);
#ifdef DE_RELIEF
        float3 halfway = normalize(hit + worldEye);
        float nh = saturate(dot(worldNormal, halfway));
        float dk = nh * nh * (alpha2 - 1.0) + 1.0;
        localShine += u_lightColor[k].rgb * u_lightColor[k].rgb * (strength * saturate(dot(worldNormal, hit)) * min(0.25 * alpha2 / (dk * dk), 12.0));
#endif
    }
    result.color = float4(saturate(light), input.color.a);
    result.shine = float3(0.0, 0.0, 0.0);
    result.keep = 1.0;

#ifdef DE_RELIEF
    if (u_sky.w > 0.0 && gloss > 0.02)
    {
        float3 albedo = u_tex0.Sample(u_samp0, uv0).rgb;
        float bright = dot(albedo, float3(0.3, 0.59, 0.11));
        float clear = smoothstep(0.76, 0.82, gloss) * saturate(smoothstep(-0.02, 0.02, albedo.b - albedo.r) + 1.0 - smoothstep(0.10, 0.14, bright));
        float metal = smoothstep(0.5, 0.6, gloss) * (1.0 - clear);
        float warm = saturate((albedo.r - albedo.b) * 4.0); // gold, brass and copper
        float3 mirror = lerp(lerp(float3(0.04, 0.04, 0.04), float3(0.16, 0.16, 0.16), clear), albedo * lerp(albedo * 0.70 + 0.40, albedo * 1.05, warm), metal); // warm metal in its full colour, otherwise a dome gets as pale as straw

        float nv = saturate(dot(normal, toEye));
        float grazing = pow(1.0 - nv, 5.0) * gloss;
        float3 fresnel = mirror + (max(float3(gloss, gloss, gloss), mirror) - mirror) * grazing * 0.6;
        float3 reflectedDir = mul(reflect(-toEye, normal), toView);
        float3 around = lerp(surroundings(reflectedDir, rough), metalSurroundings(reflectedDir, rough, sunColor, warm), metal);
        float3 env = around * fresnel * smoothstep(0.12, 0.5, gloss) * lerp(0.55, 1.0, sunlit);

        float nl = saturate(dot(normal, sunDir));
        float3 h = normalize(sunDir + toEye);
        float nh = saturate(dot(normal, h));
        float d = nh * nh * (alpha2 - 1.0) + 1.0;
        float glint = min(0.25 * alpha2 / (d * d), 14.0) * nl / max(nl * nv * 2.0 + 0.4, 0.4);
        float3 sunShine = sunColor * sunColor * fresnel * (glint * sunlit);

        result.shine = (env + sunShine + localShine * fresnel) * u_sky.w;
        result.keep = 1.0 - 0.3 * clear - metal * lerp(0.45, 0.8, smoothstep(0.55, 0.85, gloss)); // worn metal keeps some of the colour of the picture
    }
    result.keep *= 1.0 + detail.z;
    if (basin > 0.0) result.keep *= basin;
#endif
    return result;
}

float3 addShine(float3 color, LitSurface lit)
{
#ifdef DE_RELIEF
    color *= lit.keep;
    return saturate(sqrt(color * color + lit.shine));
#else
    return color;
#endif
}
)HLSL";

const char *kScreenVertexHlsl = R"HLSL(
float4 main(uint id : SV_VertexID) : SV_POSITION
{
    return float4(id == 1u ? 3.0 : -1.0, id == 2u ? -3.0 : 1.0, 0.0, 1.0);
}
)HLSL";

const char *kScreenHlsl = R"HLSL(
cbuffer Screen : register(b4)
{
    float4 s_view[3];    // rows of the view matrix
    float4 s_project;    // P11, P22, P13, P23
    float4 s_depth;      // P33, P34, P43
    float4 s_viewport;   // x, y, width, height
    float4 s_size;       // of the half picture, 1 / size
    float4 s_occlusion;  // radius, strength, darkest
    float4 s_direction;
};
#ifdef FOUR_SAMPLES
Texture2DMS<float, 4> u_depth : register(t0);
float sceneDepth(int2 at, int index) { return u_depth.Load(at, index); }
#else
Texture2D<float> u_depth : register(t0);
float sceneDepth(int2 at, int index) { return u_depth.Load(int3(at, 0)); }
#endif

float viewDepth(float depth) // distance along the view, positive
{
    float z = s_depth.y / (depth * s_depth.z - s_depth.x);
    return abs(z);
}

// The camera of W3D looks along -z. The picture of Direct3D 8 lies half a pixel away from that of Direct3D 11.
float3 viewPosition(float2 pixel, float distance)
{
    float2 ndc = ((pixel - 0.5 - s_viewport.xy) / s_viewport.zw) * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float z = sign(s_depth.z) * distance; // w = P43 * z is positive in front of the camera
    float w = s_depth.z * z;
    return float3((ndc.x * w - s_project.z * z) / s_project.x, (ndc.y * w - s_project.w * z) / s_project.y, z);
}
)HLSL";

// The blending can only double the ground. An explosion at night makes it four times as bright and more, so the pass is drawn up to
// three times then; s_direction.x is the number of the part.
const char *kGroundPixelHlsl = R"HLSL(
float3 groundLight() // on flat ground without the lamps, the same as in drawGroundLight()
{
    float3 own = max(u_sunColor.rgb * saturate(u_sun.z) + u_ambient.rgb, 0.04);
    return own * (u_lightInfo.y * 3.0 / dot(own, 1.0));
}
float4 main(float4 pixel : SV_POSITION) : SV_TARGET
{
    float depth = sceneDepth(int2(pixel.xy), 0);
    float3 view = viewPosition(pixel.xy, viewDepth(depth));
    float3 moved = view - float3(s_view[0].w, s_view[1].w, s_view[2].w);
    float3 world = s_view[0].xyz * moved.x + s_view[1].xyz * moved.y + s_view[2].xyz * moved.z;
    float3 normal = cross(ddy(world), ddx(world));
    float len = length(normal);
    normal = (len > 1.0e-12) ? normal / len : float3(0.0, 0.0, 1.0);
    if (normal.z < 0.0) normal = -normal;
    normal = normalize(normal + float3(0.0, 0.0, 1.0)); // the ground consists of big triangles, their edges must not be seen
    if (depth >= 1.0) return float4(0.5, 0.5, 0.5, 1.0);

    float3 lamps = lampLight(world, normal, 1.0); // as in the original a lamp has half of its light for every direction
    if (s_direction.x > 0.0 && dot(lamps, 1.0) <= 0.0) discard;
    float3 factor = shadowFactor(world + float3(0.0, 0.0, u_shadowInfo.y), normal);

    // The picture is multiplied, so the lamps are measured against the light that the ground has already. That one is blue at night.
    float3 own = groundLight();
    // The original adds the light of the lamp until the ground is as bright as its texture. That is much at night and nothing by day,
    // so a lamp may also double the ground, and its colour stays the same at that limit.
    float3 original = clamp(1.0 - own * factor, 0.0, lamps) / own;
    float3 room = (2.0 - factor) * own / max(lamps, 1.0e-4);
    factor += max(original, lamps / own * saturate(min(room.r, min(room.g, room.b))));
    if (s_direction.x > 0.0) factor = max(factor * exp2(-s_direction.x), 1.0);
    return float4(saturate(factor * 0.5), 1.0);
}
)HLSL";

// Ambient occlusion: how much of the surroundings of a point is covered by things near to it (after McGuire et al., "Scalable Ambient Obscurance").
const char *kHalfDepthPixelHlsl = R"HLSL(
float main(float4 pixel : SV_POSITION) : SV_TARGET
{
    int2 at = int2(pixel.xy) * 2;
    float d = sceneDepth(at + int2(s_viewport.xy), 0);
    return d >= 1.0 ? 1.0e6 : viewDepth(d);
}
)HLSL";

const char *kOcclusionPixelHlsl = R"HLSL(
Texture2D<float> u_half : register(t1);
float3 halfPosition(int2 at)
{
    at = clamp(at, int2(0, 0), int2(s_size.xy) - 1);
    return viewPosition(float2(at) * 2.0 + s_viewport.xy + 0.5, u_half.Load(int3(at, 0)));
}
float main(float4 pixel : SV_POSITION) : SV_TARGET
{
    int2 at = int2(pixel.xy);
    float3 p = halfPosition(at);
    if (abs(p.z) > 9.0e5) return 1.0;
    float3 l = p - halfPosition(at - int2(1, 0)), r = halfPosition(at + int2(1, 0)) - p;
    float3 u = p - halfPosition(at - int2(0, 1)), d = halfPosition(at + int2(0, 1)) - p;
    float3 n = normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(u.z) < abs(d.z) ? u : d));
    if (dot(n, p) > 0.0) n = -n;

    float radius = s_occlusion.x;
    float pixels = min(radius * s_project.x * s_size.x * 0.5 / abs(p.z), 90.0); // radius in the half picture
    if (pixels < 1.5) return 1.0;
    static const float kOrder[16] = { 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 };
    float turn = kOrder[(at.x & 3) + 4 * (at.y & 3)] * (6.2831853 / 16.0);
    float sum = 0.0, wide = radius * radius;
    const int samples = 14;
    for (int i = 0; i < samples; ++i)
    {
        float part = (i + 0.5) / samples;
        float a = turn + part * (6.2831853 * 5.0);
        float2 dir = float2(cos(a), sin(a));
        float reach = max(part * part * pixels, 1.0 + part * 2.0); // more samples near to the point: joints and small steps
        float3 v = halfPosition(at + int2(round(dir * reach))) - p;
        float vv = dot(v, v), vn = dot(v, n);
        float inside = saturate(1.0 - vv / wide);
        sum += inside * inside * saturate((vn - 0.04 - 0.0006 * abs(p.z)) / sqrt(vv + 0.02));
    }
    float open = saturate(1.0 - s_occlusion.y * sum * (2.6 / samples));
    return open;
}
)HLSL";

const char *kBlurPixelHlsl = R"HLSL(
Texture2D<float> u_half : register(t1);
Texture2D<float> u_open : register(t2);
float main(float4 pixel : SV_POSITION) : SV_TARGET
{
    int2 at = int2(pixel.xy), last = int2(s_size.xy) - 1;
    float z = u_half.Load(int3(at, 0));
    float sum = u_open.Load(int3(at, 0)), weight = 1.0;
    float limit = 0.35 + 0.004 * z;
    [unroll] for (int i = -3; i <= 3; ++i)
    {
        if (i == 0) continue;
        int2 q = clamp(at + int2(s_direction.xy) * i, int2(0, 0), last);
        float w = saturate(1.0 - abs(u_half.Load(int3(q, 0)) - z) / (limit * (1.0 + 0.5 * abs(i)))) * (1.0 - abs(i) * 0.18);
        sum += u_open.Load(int3(q, 0)) * w;
        weight += w;
    }
    return sum / weight;
}
)HLSL";

const char *kApplyPixelHlsl = R"HLSL(
Texture2D<float> u_half : register(t1);
Texture2D<float> u_open : register(t2);
float4 main(float4 pixel : SV_POSITION) : SV_TARGET
{
    float2 at = (pixel.xy - s_viewport.xy) * 0.5 - 0.25; // the half picture was taken from every second pixel
    int2 corner = int2(floor(at)), last = int2(s_size.xy) - 1;
    float2 part = at - corner;
    float4 z, open;
    float4 near4 = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), (1.0 - part.x) * part.y, part.x * part.y) + 0.02;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        int3 q = int3(clamp(corner + int2(i & 1, i >> 1), int2(0, 0), last), 0);
        z[i] = u_half.Load(q);
        open[i] = u_open.Load(q);
    }
    float result = 0.0;
#ifdef FOUR_SAMPLES
    const int samples = 4;
#else
    const int samples = 1;
#endif
    [unroll] for (int s = 0; s < samples; ++s)
    {
        float d = sceneDepth(int2(pixel.xy), s);
        if (d >= 1.0) { result += 1.0; continue; }
        float own = viewDepth(d);
        float4 w = near4 / (0.05 + 0.002 * own + abs(z - own));
        result += dot(w, open) / dot(w, float4(1.0, 1.0, 1.0, 1.0));
    }
    result = lerp(s_occlusion.z, 1.0, result / samples);
    return float4(result, result, result, 1.0);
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

const char *getClothHlsl()
{
	return kClothHlsl;
}

const char *getLitSurfaceHlsl()
{
	static const std::string source = [] {
		std::string text = kLitSurfaceHlsl;
		const std::string mark = "//SCENE\n";
		text.replace(text.find(mark), mark.size(), getSceneSharedHlsl());
		return text;
	}();
	return source.c_str();
}

bool D3D11SceneLight::create(ID3D11Device *device, ID3D11DeviceContext *context, const Compiler &compile)
{
	release();
	if (!device || !context || device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
	{
		return false;
	}
	m_device = device;
	m_context = context;

	auto pixelShader = [&](const char *tag, const std::string &source, ID3D11PixelShader *&shader) {
		std::vector<uint8_t> dxbc;
		if (!compile(tag, source.c_str(), "ps_5_0", dxbc) || FAILED(device->CreatePixelShader(dxbc.data(), dxbc.size(), nullptr, &shader)))
		{
			fprintf(stderr, "[Definitive/D3D11] effect shader %s is not available\n", tag);
			safeRelease(shader);
			return false;
		}
		return true;
	};
	bool ok = true;
	for (int relief = 0; relief < 2; ++relief)
	{
		ok = pixelShader(relief ? "lit_relief_full" : "lit_full", getLitPixelShaderHlsl(true, relief != 0), m_lit[0][relief]) && ok;
		ok = pixelShader(relief ? "lit_relief" : "lit", getLitPixelShaderHlsl(false, relief != 0), m_lit[1][relief]) && ok;
		ok = pixelShader(relief ? "lit_relief_tex0" : "lit_tex0", getLitTex0PixelShaderHlsl(relief != 0), m_lit[2][relief]) && ok;
	}
	for (int four = 0; four < 2; ++four)
	{
		const std::string screen = std::string(four ? "#define FOUR_SAMPLES 1\n" : "") + kScreenHlsl;
		ok = pixelShader(four ? "ground4" : "ground", screen + getSceneSharedHlsl() + kGroundPixelHlsl, m_groundPS[four]) && ok;
		ok = pixelShader(four ? "half_depth4" : "half_depth", screen + kHalfDepthPixelHlsl, m_halfDepthPS[four]) && ok;
		ok = pixelShader(four ? "apply_ao4" : "apply_ao", screen + kApplyPixelHlsl, m_applyPS[four]) && ok;
	}
	ok = pixelShader("ao", std::string(kScreenHlsl) + kOcclusionPixelHlsl, m_occlusionPS) && ok;
	pixelShader("water", getWaterPixelShaderHlsl(), m_waterPS); // without it the water of the original is drawn
	ok = pixelShader("ao_blur", std::string(kScreenHlsl) + kBlurPixelHlsl, m_blurPS) && ok;
	std::vector<uint8_t> dxbc;
	ok = ok && compile("screen_vs", kScreenVertexHlsl, "vs_4_0", dxbc) && SUCCEEDED(device->CreateVertexShader(dxbc.data(), dxbc.size(), nullptr, &m_screenVS));

	auto constantBuffer = [&](size_t size, ID3D11Buffer *&buffer) {
		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = static_cast<UINT>(size);
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		return SUCCEEDED(device->CreateBuffer(&desc, nullptr, &buffer));
	};
	ok = ok && constantBuffer(sizeof(SceneBlock), m_sceneCB) && constantBuffer(sizeof(ScreenBlock), m_screenCB);

	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(device->CreateSamplerState(&sampler, &m_shadowSampler));

	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	ok = ok && SUCCEEDED(device->CreateRasterizerState(&raster, &m_screenRasterizer));
	raster.DepthClipEnable = FALSE; // what lies nearer to the sun than the map reaches still throws its shadow
	raster.DepthBias = 32;
	raster.SlopeScaledDepthBias = 1.6f;
	raster.DepthBiasClamp = 0.01f;
	ok = ok && SUCCEEDED(device->CreateRasterizerState(&raster, &m_shadowRasterizer));

	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
	ok = ok && SUCCEEDED(device->CreateDepthStencilState(&depth, &m_noDepth));

	D3D11_BLEND_DESC blend = {};
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_DEST_COLOR;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
	blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blendGround));
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
	ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &m_blendMultiply));

	if (!ok)
	{
		release();
		return false;
	}
	sampler = {};
	sampler.Filter = D3D11_FILTER_ANISOTROPIC;
	sampler.MaxAnisotropy = 4u;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	bool water = m_waterPS && SUCCEEDED(device->CreateSamplerState(&sampler, &m_waveSampler));
	device->CreateSamplerState(&sampler, &m_detailSampler);
	sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	water = water && SUCCEEDED(device->CreateSamplerState(&sampler, &m_copySampler));
	if (!water)
	{
		safeRelease(m_waterPS);
	}
	m_ready = true;
	return true;
}

void D3D11SceneLight::release()
{
	releaseTargets();
	for (auto &pair : m_lit)
		for (ID3D11PixelShader *&shader : pair)
			safeRelease(shader);
	for (int i = 0; i < 2; ++i)
	{
		safeRelease(m_groundPS[i]);
		safeRelease(m_halfDepthPS[i]);
		safeRelease(m_applyPS[i]);
	}
	safeRelease(m_occlusionPS);
	safeRelease(m_blurPS);
	safeRelease(m_waterPS);
	safeRelease(m_wavesSRV);
	safeRelease(m_wavesTexture);
	safeRelease(m_waveSampler);
	safeRelease(m_detailSampler);
	safeRelease(m_detailsSRV);
	safeRelease(m_copySampler);
	m_waterSeen = m_waterReady = false;
	safeRelease(m_screenVS);
	safeRelease(m_sceneCB);
	safeRelease(m_screenCB);
	safeRelease(m_shadowSRV);
	safeRelease(m_shadowDSV);
	safeRelease(m_shadowTexture);
	safeRelease(m_shadowSampler);
	safeRelease(m_shadowRasterizer);
	safeRelease(m_screenRasterizer);
	safeRelease(m_noDepth);
	safeRelease(m_blendGround);
	safeRelease(m_blendMultiply);
	m_shadowSize = 0u;
	m_boundRelief = m_boundMaterial = nullptr;
	m_ready = m_hasScene = m_shadowMapActive = m_shadowMapValid = false;
	m_device = nullptr;
	m_context = nullptr;
}

void D3D11SceneLight::releaseTargets()
{
	releaseTarget(m_halfDepth);
	releaseTarget(m_occlusion[0]);
	releaseTarget(m_occlusion[1]);
	releaseTarget(m_sceneCopy);
	m_waterReady = false;
	m_halfWidth = m_halfHeight = 0u;
}

void D3D11SceneLight::releaseTarget(Target &target)
{
	safeRelease(target.srv);
	safeRelease(target.rtv);
	safeRelease(target.texture);
}

bool D3D11SceneLight::createTarget(Target &target, uint32_t width, uint32_t height, DXGI_FORMAT format)
{
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1u;
	desc.ArraySize = 1u;
	desc.Format = format;
	desc.SampleDesc.Count = 1u;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &target.texture)) ||
		FAILED(m_device->CreateRenderTargetView(target.texture, nullptr, &target.rtv)) ||
		FAILED(m_device->CreateShaderResourceView(target.texture, nullptr, &target.srv)))
	{
		releaseTarget(target);
		return false;
	}
	return true;
}

bool D3D11SceneLight::upload(ID3D11Buffer *buffer, const void *data, size_t size)
{
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(m_context->Map(buffer, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped)))
	{
		return false;
	}
	std::memcpy(mapped.pData, data, size);
	m_context->Unmap(buffer, 0u);
	return true;
}

void D3D11SceneLight::bindShared(ID3D11Buffer *vertexUniforms)
{
	if (!m_ready)
	{
		return;
	}
	ID3D11Buffer *buffers[3] = { vertexUniforms, m_sceneCB, m_screenCB };
	m_context->PSSetConstantBuffers(2u, 3u, buffers);
	m_context->VSSetConstantBuffers(3u, 1u, &m_sceneCB);
	m_context->PSSetSamplers(5u, 1u, &m_shadowSampler);
	ID3D11ShaderResourceView *views[2] = { m_boundRelief, m_shadowMapActive ? nullptr : m_shadowSRV };
	m_context->PSSetShaderResources(5u, 2u, views);
	ID3D11ShaderResourceView *details[2] = { m_detailsSRV, m_boundMaterial };
	m_context->PSSetShaderResources(19u, 2u, details);
	m_context->PSSetSamplers(10u, 1u, &m_detailSampler);
	bindWater();
}

ID3D11PixelShader *D3D11SceneLight::litShader(uint8_t combinerVariant, bool relief) const
{
	const size_t index = combinerVariant == RHI::kGfxCombinerVariant_Full ? 0u : combinerVariant == RHI::kGfxCombinerVariant_FastTex0Mod ? 2u : 1u;
	return m_lit[index][relief ? 1 : 0];
}

bool D3D11SceneLight::setFineDetails(const uint8_t *const *layers, uint32_t count, uint32_t size)
{
	if (!m_ready || !layers || count == 0u || count > 32u || size < 4u || (size & (size - 1u)) != 0u)
	{
		return false;
	}
	std::vector<D3D11_SUBRESOURCE_DATA> data;
	uint32_t levels = 1u;
	while ((size >> levels) != 0u)
	{
		++levels;
	}
	// BC7 in the mode 6 with 128 in every channel: a layer without a file changes nothing
	uint64_t flat[2] = { 1ull << 6, 0ull };
	for (int i = 0; i < 8; ++i)
	{
		flat[0] |= 64ull << (7 + 7 * i);
	}
	std::vector<uint64_t> flatLevel(static_cast<size_t>(size / 4u) * (size / 4u) * 2u);
	for (size_t i = 0u; i < flatLevel.size(); ++i)
	{
		flatLevel[i] = flat[i & 1u];
	}
	for (uint32_t layer = 0u; layer < count; ++layer)
	{
		const uint8_t *at = layers[layer];
		for (uint32_t level = 0u; level < levels; ++level)
		{
			const uint32_t blocks = ((std::max)(size >> level, 1u) + 3u) / 4u;
			data.push_back({ at ? at : reinterpret_cast<const uint8_t *>(flatLevel.data()), blocks * 16u, 0u });
			at = at ? at + static_cast<size_t>(blocks) * blocks * 16u : nullptr;
		}
	}
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = desc.Height = size;
	desc.MipLevels = levels;
	desc.ArraySize = count;
	desc.Format = DXGI_FORMAT_BC7_UNORM;
	desc.SampleDesc.Count = 1u;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
	view.Format = desc.Format;
	view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; // also with one layer
	view.Texture2DArray.MipLevels = levels;
	view.Texture2DArray.ArraySize = count;
	ID3D11Texture2D *texture = nullptr;
	ID3D11ShaderResourceView *srv = nullptr;
	const bool ok = SUCCEEDED(m_device->CreateTexture2D(&desc, data.data(), &texture)) && SUCCEEDED(m_device->CreateShaderResourceView(texture, &view, &srv));
	safeRelease(texture);
	if (ok)
	{
		safeRelease(m_detailsSRV);
		m_detailsSRV = srv;
		m_context->PSSetShaderResources(19u, 1u, &m_detailsSRV);
	}
	return ok;
}

void D3D11SceneLight::bindMaterial(ID3D11ShaderResourceView *material)
{
	if (m_boundMaterial != material)
	{
		m_boundMaterial = material;
		m_context->PSSetShaderResources(20u, 1u, &material);
	}
}

void D3D11SceneLight::bindRelief(ID3D11ShaderResourceView *relief)
{
	if (m_boundRelief != relief)
	{
		m_boundRelief = relief;
		m_context->PSSetShaderResources(5u, 1u, &relief);
	}
}

void D3D11SceneLight::setScene(const RHI::GfxScene *scene)
{
	m_hasScene = m_ready && scene != nullptr;
	m_halfDepthDrawn = m_waterReady = false;
	if (!m_hasScene)
	{
		return;
	}
	SceneBlock &b = m_scene;
	std::memcpy(b.toShadow, scene->toShadow, sizeof(b.toShadow));
	b.shadowInfo[0] = 1.0f / static_cast<float>((std::max)(m_shadowSize, 1u));
	b.shadowInfo[1] = scene->shadowTexel;
	b.shadowInfo[2] = m_shadowMapValid ? scene->shadowStrength : 0.0f;
	b.shadowInfo[3] = m_shadowSize > 2048u ? 1.0f : 0.0f; // the small map is for weak computers
	auto linear = [](const float *from, float *to) {
		for (int i = 0; i < 3; ++i)
			to[i] = from[i] * from[i];
	};
	std::memcpy(b.shadowColor, scene->shadowColor, sizeof(float) * 3);
	b.shadowColor[3] = scene->relief;
	std::memcpy(b.sun, scene->toSun, sizeof(float) * 3);
	linear(scene->skyColor, b.sky);
	b.sky[3] = scene->shine;
	linear(scene->horizonColor, b.horizon);
	linear(scene->groundColor, b.ground);
	const uint32_t count = (std::min)(scene->numLights, RHI::GfxScene::kMaxLights);
	b.lightInfo[0] = static_cast<float>(count);
	b.lightInfo[1] = (std::max)(scene->groundLevel, 0.1f);
	std::memcpy(b.sunColor, scene->sunColor, sizeof(float) * 3);
	std::memcpy(b.ambient, scene->ambientColor, sizeof(float) * 3);
	b.wind[0] = scene->wind.direction[0];
	b.wind[1] = scene->wind.direction[1];
	b.wind[2] = scene->wind.strength;
	b.wind[3] = scene->wind.seconds;
	for (uint32_t i = 0u; i < count; ++i)
	{
		const RHI::GfxSceneLight &light = scene->lights[i];
		std::memcpy(b.lightPos[i], light.position, sizeof(float) * 3);
		b.lightPos[i][3] = 1.0f / (std::max)(light.farRadius - light.nearRadius, 0.1f);
		std::memcpy(b.lightColor[i], light.color, sizeof(float) * 3);
		b.lightColor[i][3] = light.farRadius;
	}
	upload(m_sceneCB, &b, sizeof(b));
}

bool D3D11SceneLight::beginShadowMap(uint32_t size)
{
	if (!m_ready || m_shadowMapActive)
	{
		return false;
	}
	if (m_shadowSize != size)
	{
		safeRelease(m_shadowSRV);
		safeRelease(m_shadowDSV);
		safeRelease(m_shadowTexture);
		m_shadowMapValid = false;
		m_shadowSize = 0u;
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = desc.Height = size;
		desc.MipLevels = 1u;
		desc.ArraySize = 1u;
		desc.Format = DXGI_FORMAT_R32_TYPELESS;
		desc.SampleDesc.Count = 1u;
		desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {};
		dsv.Format = DXGI_FORMAT_D32_FLOAT;
		dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = DXGI_FORMAT_R32_FLOAT;
		srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1u;
		if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_shadowTexture)) ||
			FAILED(m_device->CreateDepthStencilView(m_shadowTexture, &dsv, &m_shadowDSV)) ||
			FAILED(m_device->CreateShaderResourceView(m_shadowTexture, &srv, &m_shadowSRV)))
		{
			safeRelease(m_shadowSRV);
			safeRelease(m_shadowDSV);
			safeRelease(m_shadowTexture);
			return false;
		}
		m_shadowSize = size;
	}
	ID3D11ShaderResourceView *none = nullptr;
	m_context->PSSetShaderResources(6u, 1u, &none);
	m_context->OMSetRenderTargets(0u, nullptr, m_shadowDSV);
	m_context->ClearDepthStencilView(m_shadowDSV, D3D11_CLEAR_DEPTH, 1.0f, 0u);
	const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size), 0.0f, 1.0f };
	m_context->RSSetViewports(1u, &viewport);
	m_shadowMapActive = true;
	return true;
}

void D3D11SceneLight::endShadowMap()
{
	if (!m_shadowMapActive)
	{
		return;
	}
	m_shadowMapActive = false;
	m_shadowMapValid = true;
	m_context->OMSetRenderTargets(0u, nullptr, nullptr);
	m_context->PSSetShaderResources(6u, 1u, &m_shadowSRV);
}

void D3D11SceneLight::fillScreenBlock(ScreenBlock &block, const RHI::GfxSceneCamera &camera) const
{
	// the matrices come in the order of Direct3D 8: rows, vectors are multiplied from the left
	const float *v = camera.view, *p = camera.projection;
	for (int row = 0; row < 3; ++row)
		for (int col = 0; col < 4; ++col)
			block.viewRows[row][col] = v[col * 4 + row];
	block.project[0] = p[0];
	block.project[1] = p[5];
	block.project[2] = p[8];
	block.project[3] = p[9];
	block.depth[0] = p[10];
	block.depth[1] = p[14];
	block.depth[2] = p[11];
	block.viewport[0] = static_cast<float>(camera.viewport.x);
	block.viewport[1] = static_cast<float>(camera.viewport.y);
	block.viewport[2] = static_cast<float>(camera.viewport.width);
	block.viewport[3] = static_cast<float>(camera.viewport.height);
}

void D3D11SceneLight::prepareScreenPass(const D3D11_VIEWPORT &viewport)
{
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_screenVS, nullptr, 0u);
	m_context->RSSetState(m_screenRasterizer);
	m_context->RSSetViewports(1u, &viewport);
	m_context->OMSetDepthStencilState(m_noDepth, 0u);
}

void D3D11SceneLight::screenPass(ID3D11RenderTargetView *target, ID3D11PixelShader *shader, ID3D11BlendState *blend, std::initializer_list<ID3D11ShaderResourceView *> inputs)
{
	ID3D11ShaderResourceView *none[3] = {};
	m_context->PSSetShaderResources(0u, 3u, none);
	m_context->OMSetRenderTargets(1u, &target, nullptr);
	static constexpr float kFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	m_context->OMSetBlendState(blend, kFactor, 0xffffffffu);
	m_context->PSSetShaderResources(0u, static_cast<UINT>(inputs.size()), inputs.begin());
	m_context->PSSetShader(shader, nullptr, 0u);
	m_context->Draw(3u, 0u);
	m_context->PSSetShaderResources(0u, 3u, none);
}

bool D3D11SceneLight::drawGroundLight(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, const RHI::GfxSceneCamera &camera)
{
	if (!m_hasScene || !target || !depth || (m_scene.shadowInfo[2] <= 0.0f && m_scene.lightInfo[0] <= 0.0f))
	{
		return false;
	}
	// How many times the ground has to be doubled until a lamp makes it as bright as its texture.
	float own[3], sum = 0.0f, darkest = 1.0f;
	for (int i = 0; i < 3; ++i)
	{
		own[i] = (std::max)(m_scene.sunColor[i] * std::clamp(m_scene.sun[2], 0.0f, 1.0f) + m_scene.ambient[i], 0.04f);
		sum += own[i];
	}
	for (float o : own)
	{
		darkest = (std::min)(darkest, o * m_scene.lightInfo[1] * 3.0f / sum);
	}
	const int parts = m_scene.lightInfo[0] <= 0.0f || darkest > 0.45f ? 1 : darkest > 0.23f ? 2 : 3;

	for (int part = 0; part < parts; ++part)
	{
		ScreenBlock block = {};
		fillScreenBlock(block, camera);
		block.direction[0] = static_cast<float>(part);
		if (!upload(m_screenCB, &block, sizeof(block)))
		{
			return part > 0;
		}
		if (part == 0)
		{
			prepareScreenPass({ block.viewport[0], block.viewport[1], block.viewport[2], block.viewport[3], 0.0f, 1.0f });
		}
		screenPass(target, m_groundPS[samples > 1u ? 1 : 0], m_blendGround, { depth });
	}
	return true;
}

/// The depth of every second pixel as distance along the view, for ambient occlusion and for the reflections in the water.
bool D3D11SceneLight::drawHalfDepth(ScreenBlock &block, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height)
{
	const uint32_t halfWidth = (std::max)(1u, (width + 1u) / 2u), halfHeight = (std::max)(1u, (height + 1u) / 2u);
	if (m_halfWidth != halfWidth || m_halfHeight != halfHeight)
	{
		releaseTargets();
		if (!createTarget(m_halfDepth, halfWidth, halfHeight, DXGI_FORMAT_R32_FLOAT) ||
			!createTarget(m_occlusion[0], halfWidth, halfHeight, DXGI_FORMAT_R8_UNORM) ||
			!createTarget(m_occlusion[1], halfWidth, halfHeight, DXGI_FORMAT_R8_UNORM))
		{
			releaseTargets();
			return false;
		}
		m_halfWidth = halfWidth;
		m_halfHeight = halfHeight;
	}
	const float usedWidth = std::floor(block.viewport[2] * 0.5f), usedHeight = std::floor(block.viewport[3] * 0.5f);
	block.size[0] = usedWidth;
	block.size[1] = usedHeight;
	block.size[2] = 1.0f / usedWidth;
	block.size[3] = 1.0f / usedHeight;
	upload(m_screenCB, &block, sizeof(block));
	prepareScreenPass({ 0.0f, 0.0f, usedWidth, usedHeight, 0.0f, 1.0f });
	if (!m_halfDepthDrawn)
	{
		ID3D11ShaderResourceView *none = nullptr;
		m_context->PSSetShaderResources(17u, 1u, &none);
		screenPass(m_halfDepth.rtv, m_halfDepthPS[samples > 1u ? 1 : 0], nullptr, { depth });
		m_halfDepthDrawn = true;
	}
	return true;
}

bool D3D11SceneLight::drawOcclusion(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height,
	const RHI::GfxSceneCamera &camera, const RHI::GfxOcclusionParams &params)
{
	if (!m_ready || !target || !depth)
	{
		return false;
	}
	ScreenBlock block = {};
	fillScreenBlock(block, camera);
	block.occlusion[0] = params.radius;
	block.occlusion[1] = params.strength;
	block.occlusion[2] = params.darkest;
	block.direction[0] = 1.0f;
	if (!drawHalfDepth(block, depth, samples, width, height))
	{
		return false;
	}
	const int four = samples > 1u ? 1 : 0;
	screenPass(m_occlusion[0].rtv, m_occlusionPS, nullptr, { nullptr, m_halfDepth.srv });
	screenPass(m_occlusion[1].rtv, m_blurPS, nullptr, { nullptr, m_halfDepth.srv, m_occlusion[0].srv });
	block.direction[0] = 0.0f;
	block.direction[1] = 1.0f;
	upload(m_screenCB, &block, sizeof(block));
	screenPass(m_occlusion[0].rtv, m_blurPS, nullptr, { nullptr, m_halfDepth.srv, m_occlusion[1].srv });
	const D3D11_VIEWPORT full = { block.viewport[0], block.viewport[1], block.viewport[2], block.viewport[3], 0.0f, 1.0f };
	m_context->RSSetViewports(1u, &full);
	screenPass(target, m_applyPS[four], m_blendMultiply, { depth, m_halfDepth.srv, m_occlusion[0].srv });
	return true;
}

void D3D11SceneLight::bindWater()
{
	if (m_waterPS)
	{
		ID3D11ShaderResourceView *views[3] = { m_sceneCopy.srv, m_halfDepth.srv, m_wavesSRV };
		m_context->PSSetShaderResources(16u, 3u, views);
		ID3D11SamplerState *samplers[2] = { m_waveSampler, m_copySampler };
		m_context->PSSetSamplers(8u, 2u, samplers);
	}
}

/// The slope of small waves as a picture that can be repeated: many waves of all lengths, most of them along the wind. Always the same picture.
bool D3D11SceneLight::createWaves()
{
	if (m_wavesSRV)
	{
		return true;
	}
	constexpr int kSize = 256;
	std::vector<float> level(kSize * kSize * 3, 0.0f);
	uint32_t random = 20261229u;
	auto next = [&random] {
		random = random * 1664525u + 1013904223u;
		return static_cast<float>(random >> 8) / 16777216.0f;
	};
	std::array<float, kSize> sine = {};
	for (int i = 0; i < kSize; ++i)
		sine[i] = std::sin(6.2831853f * static_cast<float>(i) / kSize);
	for (int wave = 0; wave < 90; ++wave)
	{
		const float length = 3.0f + 27.0f * next() * next(), angle = (next() + next() + next() - 1.5f) * 2.0f;
		const int kx = static_cast<int>(std::lround(length * std::cos(angle))), ky = static_cast<int>(std::lround(length * std::sin(angle)));
		if (kx == 0 && ky == 0)
		{
			continue;
		}
		const float k = std::sqrt(static_cast<float>(kx * kx + ky * ky)), height = std::pow(k, -0.35f);
		const int start = static_cast<int>(next() * kSize);
		for (int y = 0; y < kSize; ++y)
			for (int x = 0; x < kSize; ++x)
			{
				const float s = sine[static_cast<unsigned>(kx * x + ky * y + start) & (kSize - 1)] * height;
				level[(y * kSize + x) * 3] += s * static_cast<float>(kx) / k;
				level[(y * kSize + x) * 3 + 1] += s * static_cast<float>(ky) / k;
			}
	}
	float sum = 0.0f;
	for (int i = 0; i < kSize * kSize; ++i)
		sum += level[i * 3] * level[i * 3] + level[i * 3 + 1] * level[i * 3 + 1];
	const float scale = 1.0f / std::sqrt(sum / (kSize * kSize));
	for (int i = 0; i < kSize * kSize; ++i)
	{
		float *p = &level[i * 3];
		p[0] = std::clamp(p[0] * scale, -3.0f, 3.0f);
		p[1] = std::clamp(p[1] * scale, -3.0f, 3.0f);
		p[2] = std::min(p[0] * p[0] + p[1] * p[1], 8.0f);
	}
	std::vector<std::vector<int8_t>> pictures;
	std::vector<D3D11_SUBRESOURCE_DATA> data;
	for (int size = kSize; size > 0; size /= 2)
	{
		std::vector<int8_t> picture(size * size * 4);
		for (int i = 0; i < size * size; ++i)
		{
			picture[i * 4] = static_cast<int8_t>(std::lround(level[i * 3] / 3.0f * 127.0f));
			picture[i * 4 + 1] = static_cast<int8_t>(std::lround(level[i * 3 + 1] / 3.0f * 127.0f));
			picture[i * 4 + 2] = static_cast<int8_t>(std::lround(level[i * 3 + 2] / 8.0f * 127.0f));
		}
		pictures.push_back(std::move(picture));
		std::vector<float> half((size / 2) * (size / 2) * 3);
		for (int y = 0; y < size / 2; ++y)
			for (int x = 0; x < size / 2; ++x)
				for (int c = 0; c < 3; ++c)
					half[(y * (size / 2) + x) * 3 + c] = 0.25f * (level[(y * 2 * size + x * 2) * 3 + c] + level[(y * 2 * size + x * 2 + 1) * 3 + c] +
						level[((y * 2 + 1) * size + x * 2) * 3 + c] + level[((y * 2 + 1) * size + x * 2 + 1) * 3 + c]);
		level = std::move(half);
		data.push_back({ nullptr, static_cast<UINT>(size * 4), 0u });
	}
	for (size_t i = 0; i < data.size(); ++i)
		data[i].pSysMem = pictures[i].data();
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = desc.Height = kSize;
	desc.MipLevels = static_cast<UINT>(data.size());
	desc.ArraySize = 1u;
	desc.Format = DXGI_FORMAT_R8G8B8A8_SNORM;
	desc.SampleDesc.Count = 1u;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	return SUCCEEDED(m_device->CreateTexture2D(&desc, data.data(), &m_wavesTexture)) &&
		SUCCEEDED(m_device->CreateShaderResourceView(m_wavesTexture, nullptr, &m_wavesSRV));
}

bool D3D11SceneLight::prepareWater(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height,
	const RHI::GfxSceneCamera &camera)
{
	const bool wanted = m_waterSeen;
	m_waterSeen = false;
	if (!m_hasScene || !m_waterPS || m_scene.sky[3] <= 0.0f || !target)
	{
		return false;
	}
	if (!wanted)
	{
		// the first picture with water: waves, but nothing of the scene in them
		m_waterReady = false;
		return false;
	}
	if (!createWaves())
	{
		safeRelease(m_waterPS);
		return false;
	}
	ScreenBlock block = {};
	fillScreenBlock(block, camera);
	bool changed = false;
	if (depth)
	{
		ID3D11Resource *scene = nullptr;
		target->GetResource(&scene);
		D3D11_RENDER_TARGET_VIEW_DESC view = {};
		target->GetDesc(&view);
		if (m_sceneCopy.texture)
		{
			D3D11_TEXTURE2D_DESC have = {};
			m_sceneCopy.texture->GetDesc(&have);
			if (have.Width != width || have.Height != height || have.Format != view.Format)
				releaseTarget(m_sceneCopy);
		}
		if (m_sceneCopy.texture || createTarget(m_sceneCopy, width, height, view.Format))
		{
			block.occlusion[0] = 1.0f / static_cast<float>(width);
			block.occlusion[1] = 1.0f / static_cast<float>(height);
			block.occlusion[2] = 1.0f;
			if (!drawHalfDepth(block, depth, samples, width, height))
				block.occlusion[2] = 0.0f;
			changed = true;
			if (samples > 1u)
				m_context->ResolveSubresource(m_sceneCopy.texture, 0u, scene, 0u, view.Format);
			else
				m_context->CopySubresourceRegion(m_sceneCopy.texture, 0u, 0u, 0u, 0u, scene, 0u, nullptr);
		}
		safeRelease(scene);
	}
	upload(m_screenCB, &block, sizeof(block));
	bindWater();
	m_waterReady = true;
	return changed;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
