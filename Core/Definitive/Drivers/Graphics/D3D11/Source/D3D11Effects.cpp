/*
**	Definitive Edition: Draws smoke, fire, dust, sparks and debris with Direct3D 11, see GraphicsDriver/Effects.h.
**
**	All pictures lie in one array of textures, so everything that is see-through gets drawn with one call, sorted from far to near,
**	no matter whether it covers (smoke) or only adds light (fire): the colors are multiplied by the cover beforehand.
*/

#include "D3D11Effects.h"
#include "SceneSharedHlsl.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <iterator>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

const char *const kCommon = R"HLSL(
struct Material { float4 rect; float4 sheet; float4 tint; float4 low; float4 mid; float4 high; float4 mean0; float4 mean1; uint4 flags; };
struct Fire { float4 pos; float4 color; };
cbuffer Effects : register(b0)
{
	float4 fx_view[3];
	float4 fx_proj[4];
	float4 fx_camera;   // position, time
	float4 fx_toSun;    // [3] = number of lights
	float4 fx_sun;
	float4 fx_ambient;  // [3] = the shared sun, shadow map and lamps are there
	float4 fx_size;     // of the picture in pixels, 1 / size
	float4 fx_toView;   // from the place on the screen to the direction, [2] and [3]: from depth to distance
	Fire fx_lights[48];
	float4 fx_clouds[128]; // two for each: middle, 1 / width of the pattern | strength, seed, how far it has rolled, 1 / height
};
cbuffer EffectMaterials : register(b1) { Material fx_materials[128]; };
float3 toView(float3 p) { float4 q = float4(p, 1); return float3(dot(fx_view[0], q), dot(fx_view[1], q), dot(fx_view[2], q)); }
float3 turnView(float3 d) { return float3(dot(fx_view[0].xyz, d), dot(fx_view[1].xyz, d), dot(fx_view[2].xyz, d)); }
float3 fromView(float3 v) { v -= float3(fx_view[0].w, fx_view[1].w, fx_view[2].w); return fx_view[0].xyz * v.x + fx_view[1].xyz * v.y + fx_view[2].xyz * v.z; }
float4 project(float3 v) { float4 q = float4(v, 1); return float4(dot(fx_proj[0], q), dot(fx_proj[1], q), dot(fx_proj[2], q), dot(fx_proj[3], q)); }
#ifdef PIXEL
#if SAMPLES > 1
Texture2DMS<float> fx_depth : register(t0);
float depthAt(float2 p) { return fx_depth.Load(int2(p), 0); }
#else
Texture2D<float> fx_depth : register(t0);
float depthAt(float2 p) { return fx_depth.Load(int3(p, 0)); }
#endif
float distanceAt(float2 p) { return fx_sun.w > 0 ? fx_toView.w / (depthAt(p) + fx_toView.z) : 1e9; } // along the line of sight, endless if the depth can not be read
float grain(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
#endif
)HLSL";

const char *const kSpriteVS = R"HLSL(
struct Input { float4 pos : TEXCOORD0; float4 color : COLOR0; float3 spin : TEXCOORD1; uint kind : TEXCOORD2; float4 more : TEXCOORD3; uint id : SV_VertexID; };
struct Output
{
	float4 position : SV_POSITION;
	float4 color : COLOR0;
	float4 uv : TEXCOORD0;                       // in the frame, distance, 1 / softness
	nointerpolation float4 frames : TEXCOORD1;   // corners of both frames
	nointerpolation float4 more : TEXCOORD2;     // blend, material, wear, cloud
	nointerpolation float3 sun : TEXCOORD3;      // direction in the picture
	nointerpolation float4 fire : TEXCOORD4;     // light of the fires around
	nointerpolation float3 fireDir : TEXCOORD5;
	float sunny : TEXCOORD6;                     // 0 = in the shadow of a building or a hill
};
float2 corner(Material m, float f) { float c = m.sheet.y; f = floor(f); return m.rect.xy + m.rect.zw * float2(fmod(f, c), floor(f / c)); }
Output main(Input v)
{
	Output o;
	Material m = fx_materials[v.kind & 255];
	float2 q = float2(v.id == 1 || v.id == 2 || v.id == 4 ? 1 : 0, v.id == 2 || v.id == 4 || v.id == 5 ? 1 : 0); // 0 1 2, 0 2 3
	if (v.id == 0 || v.id == 3) q = float2(0, 0);
	float2 k = float2(q.x - 0.5, 0.5 - q.y) * float2(1, v.more.x);
	float2 r = float2(k.x * v.spin.x - k.y * v.spin.y, k.x * v.spin.y + k.y * v.spin.x) * v.pos.w;
	bool flat = (v.kind & 256) != 0;
	float3 p = toView(flat ? v.pos.xyz + float3(r * 2, 0) : v.pos.xyz);
	if (!flat) p.xy += r;
	o.position = project(p);
	if ((v.kind & 1024) != 0) q.x = 1 - q.x;
	float n = m.sheet.z, f = v.spin.z;
	f = (m.flags.x & 4) != 0 ? fmod(f, n) : clamp(f, 0, n - 1);
	float g = floor(f) + 1; g = g < n ? g : ((m.flags.x & 4) != 0 ? 0 : n - 1);
	o.frames = float4(corner(m, f), corner(m, g));
	o.uv = float4(q, -p.z, 1 / max(v.more.y, 0.01));
	o.more = float4(frac(f), v.kind & 255, v.more.w, v.more.z);
	o.color = v.color;
	float3 s = flat ? float3(fx_toSun.xy, fx_toSun.z) : turnView(fx_toSun.xyz);
	float2 t = float2(s.x * v.spin.x + s.y * v.spin.y, s.y * v.spin.x - s.x * v.spin.y);
	if ((v.kind & 1024) != 0) t.x = -t.x;
	o.sun = float3(t, s.z);
	float3 sum = 0, dir = 0;
	bool lit = (m.flags.x & 1) != 0 && v.color.a > 0;
	o.sunny = 1;
	if (lit && fx_ambient.w > 0)
	{
		if (u_shadowInfo.z > 0)
			o.sunny = lerp(1, sunVisible(flat ? v.pos.xyz + float3(r, 1) : fromView(toView(v.pos.xyz) + float3(r * 0.6, 0))), u_shadowInfo.z);
		for (int k = 0; k < (int)u_lightInfo.x; ++k) // explosions and lamps
		{
			float3 d = u_lightPos[k].xyz - v.pos.xyz;
			float a = saturate((u_lightColor[k].w - length(d)) * u_lightPos[k].w) * 0.5;
			sum += u_lightColor[k].rgb * a; dir += d * (a * dot(u_lightColor[k].rgb, 0.33) / (length(d) + 1));
		}
	}
	if (lit)
		for (int i = 0; i < (int)fx_toSun.w; ++i)
		{
			float3 d = fx_lights[i].pos.xyz - v.pos.xyz;
			float a = saturate(1 - dot(d, d) * fx_lights[i].pos.w * 0.5); a *= a; // fx_lights.pos.w = 1 / radius^2
			sum += fx_lights[i].color.rgb * a; dir += d * (a * dot(fx_lights[i].color.rgb, 0.33) / (length(d) + 1));
		}
	sum *= 0.12; // only a hint, the smoke of the original is not lit at all
	o.fire = float4(sum / (1 + 8 * max(sum.r, max(sum.g, sum.b))), 0);
	s = flat ? dir : turnView(dir); s /= length(s) + 0.05;
	t = float2(s.x * v.spin.x + s.y * v.spin.y, s.y * v.spin.x - s.x * v.spin.y);
	if ((v.kind & 1024) != 0) t.x = -t.x;
	o.fireDir = float3(t, s.z);
	return o;
}
)HLSL";

const char *const kSpritePS = R"HLSL(
Texture2DArray fx_sheets : register(t1);
Texture2DArray<float2> fx_motion : register(t2);
Texture2D fx_behind : register(t3);
SamplerState fx_smooth : register(s0);
Texture3D fx_billows : register(t4);
SamplerState fx_repeat : register(s1);
struct Input
{
	float4 position : SV_POSITION;
	float4 color : COLOR0;
	float4 uv : TEXCOORD0;
	nointerpolation float4 frames : TEXCOORD1;
	nointerpolation float4 more : TEXCOORD2;
	nointerpolation float3 sun : TEXCOORD3;
	nointerpolation float4 fire : TEXCOORD4;
	nointerpolation float3 fireDir : TEXCOORD5;
	float sunny : TEXCOORD6;
};
float six(float3 d, float3 plus, float3 minus) { d *= abs(d); return dot(max(d, 0), plus) + dot(max(-d, 0), minus); }
float3 fireColor(Material m, float h) { return h < 0.125 ? m.low.rgb * (h * 8) : h < 0.5 ? lerp(m.low.rgb, m.mid.rgb, (h - 0.125) / 0.375) : lerp(m.mid.rgb, m.high.rgb, h * 2 - 1); }
// Billows of a whole cloud: x = light, y = how much thicker or thinner it is at this place, z = how much of the shading of the single puff remains.
// (Puffs above each other hide their dark lower sides, with full shading a cloud of many would be brighter than one of them.)
float3 billow(Input v)
{
	float4 a = fx_clouds[(uint)(v.more.w * 2 - 1.5)], b = fx_clouds[(uint)(v.more.w * 2 - 0.5)];
	float3 to = fx_view[2].xyz;
	float2 ray = (v.position.xy * fx_size.zw * float2(2, -2) + float2(-1, 1)) * fx_toView.xy;
	float far = max(-toView(a.xyz).z, 1), height = fromView(float3(ray * v.uv.z, -v.uv.z)).z - a.z;
	float3 d = fromView(float3(ray * far, -far)) - a.xyz; // at the distance of the middle: all puffs show the same billows, otherwise they would wipe each other out
	float3 u = d * a.w + frac(b.y * float3(0.37, 0.61, 0.83)) + to * b.z;
	float lod = log2(max(far * fx_toView.y * 2 * fx_size.w * a.w * 64, 1e-3));
	float4 n = fx_billows.SampleLevel(fx_repeat, u, max(lod, 0)), f = fx_billows.SampleLevel(fx_repeat, u * 2.63 + to * b.z * 1.7 + 0.37, max(lod + 1.4, 0));
	float thick = n.w * 0.70 + f.w * 0.30;
	float3 normal = normalize(to * 0.8 - (n.xyz * 2 - 1) * 0.62 - (f.xyz * 2 - 1) * 0.20), whole = normalize(d * a.w * 2 + to * 0.6);
	float sunny = 0.35 + 0.65 * v.sunny;
	// The mean of all parts is 1 from the lower to the upper end of the cloud: it stays as bright as the smoke of the original, only its billows get light and shadow.
	float light = 1 + b.x * (0.01 + (dot(normal, fx_toSun.xyz) - 0.90 * dot(to, fx_toSun.xyz)) * 0.36 * sunny + (normal.z - 0.90 * to.z) * 0.24 + (thick - 0.52) * 0.22 + (dot(whole, fx_toSun.xyz) - 0.68 * dot(to, fx_toSun.xyz)) * 0.04 * sunny); // sun from the side and sky from above
	float high = saturate(height * b.w + 0.25); // a little denser at the ground, a little thinner at the top
	return float3(clamp(light, 0.62, 1.32), lerp(1, exp2((thick - 0.5) * 1.8) * lerp(1.22, 0.92, high), b.x), 1 - 0.65 * b.x);
}
float4 main(Input v) : SV_TARGET
{
	Material m = fx_materials[(uint)(v.more.y + 0.5)];
	float fade = saturate((distanceAt(v.position.xy) - v.uv.z) * v.uv.w);
	clip(fade - 0.002);
	float2 a = v.frames.xy + v.uv.xy * m.rect.zw, b = v.frames.zw + v.uv.xy * m.rect.zw;
	float t = v.more.x, s = m.sheet.x;
	if (m.sheet.w > 0) // the gas moves on between the frames
	{
		float2 low = m.rect.zw * 0.03, high = m.rect.zw * 0.97;
		float2 ma = fx_motion.SampleLevel(fx_smooth, float3(a, s), 0), mb = fx_motion.SampleLevel(fx_smooth, float3(b, s), 0);
		a = v.frames.xy + clamp(v.uv.xy * m.rect.zw - ma * m.sheet.w * m.rect.zw * t, low, high);
		b = v.frames.zw + clamp(v.uv.xy * m.rect.zw + mb * m.sheet.w * m.rect.zw * (1 - t), low, high);
	}
	float4 x = lerp(fx_sheets.Sample(fx_smooth, float3(a, s)), fx_sheets.Sample(fx_smooth, float3(b, s)), t);
	float4 c;
	if ((m.flags.x & 3) == 0) // a picture with its own colors
	{
		float cover = saturate(x.a * m.mean1.z);
		c = float4(x.rgb * x.rgb * m.tint.rgb * v.color.rgb * (m.mean1.w * ((m.flags.x & 8) != 0 ? cover : 1)), cover * v.color.a);
	}
	else
	{
		float4 y = lerp(fx_sheets.Sample(fx_smooth, float3(a, s + 1)), fx_sheets.Sample(fx_smooth, float3(b, s + 1)), t);
		float cover = saturate(x.a * m.mean1.z), dense = lerp(m.low.a, m.mid.a, cover);
		cover = saturate(cover - v.more.z * (1 - cover) * 0.6);
#ifdef HEAT
		float2 bend = float2(x.r - x.g, x.b - y.r) * cover * v.color.a * fade;
		return float4(fx_behind.SampleLevel(fx_smooth, v.position.xy * fx_size.zw + bend * fx_size.zw * fx_size.y * 0.012, 0).rgb, 1);
#endif
		float3 plus = float3(x.r, x.b, y.a), minus = float3(x.g, y.r, y.g);
		float3 meanPlus = float3(m.mean0.x, m.mean0.z, m.mean1.x), meanMinus = float3(m.mean0.y, m.mean0.w, m.mean1.y);
		// The light is split into that of the whole cloud, which stays faint because the smoke of the original is not lit, and that of its lumps.
		float4 xs = fx_sheets.SampleBias(fx_smooth, float3(a, s), 3.5), ys = fx_sheets.SampleBias(fx_smooth, float3(a, s + 1), 3.5);
		float wide = max(six(v.sun, float3(xs.r, xs.b, ys.a), float3(xs.g, ys.r, ys.g)), 0.02);
		float lit = wide / max(six(v.sun, meanPlus, meanMinus), 0.02); // 1 on average, so the smoke is as bright as before
		float lump = clamp(six(v.sun, plus, minus) / wide, 0.4, 1.7);
		float d = (lit - 1) * m.tint.a * (0.35 + 0.65 * v.sunny);
		float3 k = 1;
		[branch] if (v.more.w > 0.5) k = billow(v);
		float3 L = max(1 + d * (d > 0 ? 0.25 : 0.5), 0.12) * max(1 + (lump - 1) * 1.5 * min(m.tint.a, 2) * k.z, 0.3) * dense * 1.03; // of many puffs one sees the bright upper sides
		L *= lerp(fx_ambient.rgb, fx_sun.rgb, saturate(lit * 0.5));
		if (v.sunny < 1) L *= lerp(lerp(u_shadowColor.rgb, 1, 0.4), 1, v.sunny); // smoke scatters light into the shadow, so it gets less dark than the ground
		L += v.fire.rgb * six(v.fireDir, plus, minus);
		[branch] if (v.more.w > 0.5)
		{
			L *= k.x;
			float there = cover * v.color.a, now = 1 - pow(max(1 - there, 1e-3), k.y);
			fade *= now / max(there, 1e-3);
		}
		float3 glow = lerp(fireColor(m, y.b), fireColor(m, ys.b), 0.35); // a soft core behind the fine flames
		c = float4((m.tint.rgb * L * cover + glow * m.mean1.w) * v.color.rgb, cover * v.color.a);
	}
	c *= fade;
	c.rgb += (grain(v.position.xy + frac(v.uv.z * 3.7) * 89) - 0.5) / 255 * saturate(max(c.r, max(c.g, c.b)) * 60); // no steps in wide, faint light
	return c;
}
)HLSL";

const char *const kLightVS = R"HLSL(
struct Output { float4 position : SV_POSITION; nointerpolation float4 light : TEXCOORD0; nointerpolation float3 color : TEXCOORD1; };
Output main(uint id : SV_VertexID, uint index : SV_InstanceID)
{
	Output o; Fire l = fx_lights[index];
	float r = 1 / sqrt(l.pos.w); float3 c = toView(l.pos.xyz);
	float2 q = float2(id == 1 || id == 2 || id == 4 ? 1 : -1, id == 2 || id == 4 || id == 5 ? 1 : -1);
	if (id == 3) q = float2(-1, -1);
	float near = max(-c.z - r, 2.0);
	float4 a = project(float3(c.xy + q * r * 1.2, -near)), b = project(float3(c.xy + q * r * 1.2, min(c.z - r, -near)));
	float2 pa = a.xy / a.w, pb = b.xy / b.w;
	o.position = float4(q.x > 0 ? max(pa.x, pb.x) : min(pa.x, pb.x), q.y > 0 ? max(pa.y, pb.y) : min(pa.y, pb.y), 0.5, 1);
	o.light = l.pos; o.color = l.color.rgb;
	return o;
}
)HLSL";

const char *const kLightPS = R"HLSL(
struct Input { float4 position : SV_POSITION; nointerpolation float4 light : TEXCOORD0; nointerpolation float3 color : TEXCOORD1; };
float3 placeAt(float2 p) { float z = distanceAt(p); return fromView(float3((p * fx_size.zw * float2(2, -2) + float2(-1, 1)) * fx_toView.xy * z, -z)); }
float4 main(Input v) : SV_TARGET
{
	float2 p = v.position.xy;
	float3 w = placeAt(p), d = v.light.xyz - w;
	float a = saturate(1 - dot(d, d) * v.light.w); a *= a;
	clip(a - 0.002);
	float3 r = placeAt(p + float2(1, 0)) - w, l = w - placeAt(p - float2(1, 0)), u = placeAt(p - float2(0, 1)) - w, e = w - placeAt(p + float2(0, 1));
	float3 n = normalize(cross(dot(r, r) < dot(l, l) ? r : l, dot(u, u) < dot(e, e) ? u : e));
	a *= 0.25 + 0.75 * saturate(dot(n, normalize(d + float3(0, 0, 0.01))));
	return float4(v.color * a, 0);
}
)HLSL";

const char *const kPieceVS = R"HLSL(
struct Input { float3 pos : POSITION; float3 normal : NORMAL; float4 r0 : TEXCOORD0; float4 r1 : TEXCOORD1; float4 r2 : TEXCOORD2; float4 color : COLOR0; };
struct Output { float4 position : SV_POSITION; float3 color : COLOR0; };
Output main(Input v)
{
	float4 p = float4(v.pos, 1); Output o;
	o.position = project(toView(float3(dot(v.r0, p), dot(v.r1, p), dot(v.r2, p))));
	float3 n = normalize(float3(dot(v.r0.xyz, v.normal), dot(v.r1.xyz, v.normal), dot(v.r2.xyz, v.normal)));
	o.color = v.color.rgb * (fx_ambient.rgb * (0.42 + 0.2 * n.z) + fx_sun.rgb * saturate(dot(n, fx_toSun.xyz)) * 0.75) * v.color.a;
	return o;
}
)HLSL";

const char *const kPiecePS = R"HLSL(
float4 main(float4 position : SV_POSITION, float3 color : COLOR0) : SV_TARGET { return float4(color, 1); }
)HLSL";

struct SceneBlock
{
	float view[3][4], proj[4][4], camera[4], toSun[4], sun[4], ambient[4], size[4], toView[4];
	struct { float pos[4], color[4]; } lights[Effects::MAX_LIGHTS];
	Effects::Cloud clouds[Effects::MAX_CLOUDS];
};

template <class T> void drop(T *&p)
{
	if (p != nullptr)
		p->Release();
	p = nullptr;
}

} // namespace

struct D3D11Effects::Impl
{
	bool tried = false, ready = false;
	ID3D11Texture2D *sheets = nullptr, *motion = nullptr;
	ID3D11ShaderResourceView *sheetsView = nullptr, *motionView = nullptr;
	ID3D11Texture3D *billows = nullptr;
	ID3D11ShaderResourceView *billowsView = nullptr;
	ID3D11Texture2D *depth = nullptr, *behind = nullptr; // depth is not owned
	ID3D11ShaderResourceView *depthView = nullptr, *behindView = nullptr;
	ID3D11DepthStencilView *readOnly = nullptr;
	D3D11_TEXTURE2D_DESC behindDesc = {};
	ID3D11VertexShader *spriteVS = nullptr, *lightVS = nullptr, *pieceVS = nullptr;
	ID3D11PixelShader *spritePS[2] = {}, *heatPS[2] = {}, *lightPS[2] = {}, *piecePS = nullptr;
	ID3D11InputLayout *spriteLayout = nullptr, *pieceLayout = nullptr;
	ID3D11Buffer *scene = nullptr, *materials = nullptr, *instances = nullptr, *shapes = nullptr;
	UINT instanceBytes = 0, instanceUsed = 0;
	ID3D11BlendState *over = nullptr, *solid = nullptr, *brighten = nullptr;
	ID3D11DepthStencilState *testOnly = nullptr, *testAndWrite = nullptr, *noTest = nullptr;
	ID3D11RasterizerState *raster = nullptr;
	ID3D11SamplerState *smooth = nullptr, *repeat = nullptr;

	bool create(ID3D11Device *device, const Compile &compile);
	bool useDepth(ID3D11Device *device, ID3D11DepthStencilView *view, UINT &samples);
	UINT append(ID3D11Device *device, ID3D11DeviceContext *context, const void *data, UINT bytes);
};

D3D11Effects::D3D11Effects() : m(new Impl) {}

D3D11Effects::~D3D11Effects()
{
	release();
	delete m;
}

void D3D11Effects::release()
{
	drop(m->sheetsView); drop(m->sheets); drop(m->motionView); drop(m->motion);
	drop(m->billowsView); drop(m->billows);
	drop(m->depthView); drop(m->readOnly); drop(m->behindView); drop(m->behind);
	drop(m->spriteVS); drop(m->lightVS); drop(m->pieceVS); drop(m->piecePS);
	for (int i = 0; i < 2; ++i) { drop(m->spritePS[i]); drop(m->heatPS[i]); drop(m->lightPS[i]); }
	drop(m->spriteLayout); drop(m->pieceLayout);
	drop(m->scene); drop(m->materials); drop(m->instances); drop(m->shapes);
	drop(m->over); drop(m->solid); drop(m->brighten); drop(m->testOnly); drop(m->testAndWrite); drop(m->noTest); drop(m->raster); drop(m->smooth); drop(m->repeat);
	*m = Impl();
}

bool D3D11Effects::loadSheets(ID3D11Device *device, const Effects::Sheets &sheets)
{
	UINT support = 0;
	if (device == nullptr || sheets.slices == 0 || device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0 ||
		FAILED(device->CheckFormatSupport(DXGI_FORMAT_BC7_UNORM, &support)) || !(support & D3D11_FORMAT_SUPPORT_TEXTURE2D))
		return false;
	std::vector<D3D11_SUBRESOURCE_DATA> pictures, motion;
	for (uint32_t s = 0; s < sheets.slices; ++s)
	{
		const void *const *data = sheets.data + s * (sheets.mips + 1);
		for (uint32_t i = 0; i < sheets.mips; ++i)
			pictures.push_back({ data[i], (std::max)(1u, (sheets.width >> i) / 4) * 16, 0 });
		motion.push_back({ data[sheets.mips], sheets.motionWidth * 2, 0 });
	}
	drop(m->sheetsView); drop(m->sheets); drop(m->motionView); drop(m->motion);
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = desc.Height = sheets.width;
	desc.MipLevels = sheets.mips;
	desc.ArraySize = sheets.slices;
	desc.Format = DXGI_FORMAT_BC7_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(device->CreateTexture2D(&desc, pictures.data(), &m->sheets)))
		return false;
	desc.Width = desc.Height = sheets.motionWidth;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R8G8_SNORM;
	if (FAILED(device->CreateTexture2D(&desc, motion.data(), &m->motion)) ||
		FAILED(device->CreateShaderResourceView(m->motion, nullptr, &m->motionView)) || FAILED(device->CreateShaderResourceView(m->sheets, nullptr, &m->sheetsView)))
	{
		drop(m->sheetsView); drop(m->sheets); drop(m->motionView); drop(m->motion);
		return false;
	}

	std::vector<std::vector<uint8_t>> cubes(1, std::vector<uint8_t>((const uint8_t *)sheets.billows, (const uint8_t *)sheets.billows + (size_t)sheets.billowWidth * sheets.billowWidth * sheets.billowWidth * 4));
	std::vector<D3D11_SUBRESOURCE_DATA> cubeData;
	for (uint32_t w = sheets.billowWidth; w > 2; w /= 2) // every size is the average of the one before
	{
		const uint32_t h = w / 2;
		std::vector<uint8_t> next((size_t)h * h * h * 4);
		const std::vector<uint8_t> &from = cubes.back();
		for (size_t i = 0; i < next.size(); ++i)
		{
			const size_t c = i & 3, x = i / 4 % h * 2, y = i / 4 / h % h * 2, z = i / 4 / h / h * 2;
			unsigned sum = 4;
			for (size_t k = 0; k < 8; ++k)
				sum += from[(((z + (k >> 2)) * w + y + (k >> 1 & 1)) * w + x + (k & 1)) * 4 + c];
			next[i] = (uint8_t)(sum / 8);
		}
		cubes.push_back(std::move(next));
	}
	for (size_t i = 0; i < cubes.size(); ++i)
		cubeData.push_back({ cubes[i].data(), (sheets.billowWidth >> i) * 4, (sheets.billowWidth >> i) * (sheets.billowWidth >> i) * 4 });
	drop(m->billowsView); drop(m->billows);
	const D3D11_TEXTURE3D_DESC cube = { sheets.billowWidth, sheets.billowWidth, sheets.billowWidth, (UINT)cubes.size(), DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
	return SUCCEEDED(device->CreateTexture3D(&cube, cubeData.data(), &m->billows)) && SUCCEEDED(device->CreateShaderResourceView(m->billows, nullptr, &m->billowsView));
}

bool D3D11Effects::Impl::create(ID3D11Device *device, const Compile &compile)
{
	tried = true;
	std::vector<uint8_t> code, spriteCode, pieceCode;
	const std::string common = getSceneSharedHlsl() + kCommon;
	if (!compile("effect_sprite_vs", (common + kSpriteVS).c_str(), "vs_4_1", spriteCode) || FAILED(device->CreateVertexShader(spriteCode.data(), spriteCode.size(), nullptr, &spriteVS)) ||
		!compile("effect_piece_vs", (common + kPieceVS).c_str(), "vs_4_0", pieceCode) || FAILED(device->CreateVertexShader(pieceCode.data(), pieceCode.size(), nullptr, &pieceVS)) ||
		!compile("effect_light_vs", (common + kLightVS).c_str(), "vs_4_0", code) || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, &lightVS)) ||
		!compile("effect_piece_ps", kPiecePS, "ps_4_0", code) || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &piecePS)))
		return false;
	for (int i = 0; i < 2; ++i)
	{
		const std::string pixel = std::string("#define PIXEL\n#define SAMPLES ") + (i ? "4\n" : "1\n") + getSceneSharedHlsl() + kCommon;
		if (!compile("effect_sprite_ps", (pixel + kSpritePS).c_str(), "ps_4_1", code) || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &spritePS[i])) ||
			!compile("effect_heat_ps", ("#define HEAT\n" + pixel + kSpritePS).c_str(), "ps_4_1", code) || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &heatPS[i])) ||
			!compile("effect_light_ps", (pixel + kLightPS).c_str(), "ps_4_1", code) || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &lightPS[i])))
			return false;
	}
	const D3D11_INPUT_CLASSIFICATION each = D3D11_INPUT_PER_INSTANCE_DATA;
	const D3D11_INPUT_ELEMENT_DESC sprite[] = {
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, each, 1 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, each, 1 },
		{ "TEXCOORD", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, each, 1 }, { "TEXCOORD", 2, DXGI_FORMAT_R32_UINT, 0, 44, each, 1 },
		{ "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, each, 1 } };
	const D3D11_INPUT_ELEMENT_DESC piece[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, each, 1 }, { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, each, 1 },
		{ "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, each, 1 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, each, 1 } };
	if (FAILED(device->CreateInputLayout(sprite, (UINT)std::size(sprite), spriteCode.data(), spriteCode.size(), &spriteLayout)) ||
		FAILED(device->CreateInputLayout(piece, (UINT)std::size(piece), pieceCode.data(), pieceCode.size(), &pieceLayout)))
		return false;

	D3D11_BUFFER_DESC buffer = { sizeof(SceneBlock), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
	if (FAILED(device->CreateBuffer(&buffer, nullptr, &scene)))
		return false;
	buffer.ByteWidth = sizeof(Effects::Material) * Effects::MAX_MATERIALS;
	if (FAILED(device->CreateBuffer(&buffer, nullptr, &materials)))
		return false;

	D3D11_BLEND_DESC blend = {};
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	if (FAILED(device->CreateBlendState(&blend, &solid)))
		return false;
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].BlendOp = blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	if (FAILED(device->CreateBlendState(&blend, &over)))
		return false;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_DEST_COLOR;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	if (FAILED(device->CreateBlendState(&blend, &brighten)))
		return false;

	D3D11_DEPTH_STENCIL_DESC depthDesc = {};
	depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	if (FAILED(device->CreateDepthStencilState(&depthDesc, &noTest)))
		return false;
	depthDesc.DepthEnable = TRUE;
	if (FAILED(device->CreateDepthStencilState(&depthDesc, &testOnly)))
		return false;
	depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	if (FAILED(device->CreateDepthStencilState(&depthDesc, &testAndWrite)))
		return false;

	D3D11_RASTERIZER_DESC rasterDesc = {};
	rasterDesc.FillMode = D3D11_FILL_SOLID;
	rasterDesc.CullMode = D3D11_CULL_NONE;
	rasterDesc.MultisampleEnable = TRUE;
	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	ready = SUCCEEDED(device->CreateRasterizerState(&rasterDesc, &raster)) && SUCCEEDED(device->CreateSamplerState(&sampler, &smooth));
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	ready = ready && SUCCEEDED(device->CreateSamplerState(&sampler, &repeat));
	return ready;
}

/// Makes the bound depth buffer readable, together with a view of it that can stay bound meanwhile.
bool D3D11Effects::Impl::useDepth(ID3D11Device *device, ID3D11DepthStencilView *view, UINT &samples)
{
	ID3D11Resource *resource = nullptr;
	view->GetResource(&resource);
	ID3D11Texture2D *texture = static_cast<ID3D11Texture2D *>(resource);
	D3D11_TEXTURE2D_DESC desc;
	texture->GetDesc(&desc);
	resource->Release(); // the view keeps it
	samples = desc.SampleDesc.Count;
	if (texture == depth && depthView != nullptr)
		return true;
	drop(depthView);
	drop(readOnly);
	depth = nullptr;
	if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS || !(desc.BindFlags & D3D11_BIND_SHADER_RESOURCE))
		return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	srv.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = 1;
	D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {};
	dsv.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	dsv.ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
	dsv.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
	if (FAILED(device->CreateShaderResourceView(texture, &srv, &depthView)) || FAILED(device->CreateDepthStencilView(texture, &dsv, &readOnly)))
	{
		drop(depthView);
		drop(readOnly);
		return false;
	}
	depth = texture; // the views keep it
	return true;
}

UINT D3D11Effects::Impl::append(ID3D11Device *device, ID3D11DeviceContext *context, const void *data, UINT bytes)
{
	if (instances == nullptr || bytes > instanceBytes)
	{
		drop(instances);
		instanceBytes = (std::max)(bytes * 2, 1024u * 1024u);
		instanceUsed = instanceBytes;
		const D3D11_BUFFER_DESC desc = { instanceBytes, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
		if (FAILED(device->CreateBuffer(&desc, nullptr, &instances)))
		{
			instanceBytes = 0;
			return ~0u;
		}
	}
	const bool wrap = instanceUsed + bytes > instanceBytes;
	const UINT offset = wrap ? 0 : instanceUsed;
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(context->Map(instances, 0, wrap ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &map)))
		return ~0u;
	memcpy(static_cast<uint8_t *>(map.pData) + offset, data, bytes);
	context->Unmap(instances, 0);
	instanceUsed = offset + ((bytes + 63) & ~63u);
	return offset;
}

bool D3D11Effects::draw(ID3D11Device *device, ID3D11DeviceContext *context, const Compile &compile, const Effects::Frame &frame)
{
	if (m->sheetsView == nullptr || (!m->ready && (m->tried || !m->create(device, compile))))
		return false;

	ID3D11RenderTargetView *target = nullptr;
	ID3D11DepthStencilView *depthTarget = nullptr;
	context->OMGetRenderTargets(1, &target, &depthTarget);
	if (target == nullptr || depthTarget == nullptr)
	{
		drop(target);
		drop(depthTarget);
		return false;
	}
	ID3D11Resource *picture = nullptr;
	target->GetResource(&picture);
	D3D11_TEXTURE2D_DESC pictureDesc;
	static_cast<ID3D11Texture2D *>(picture)->GetDesc(&pictureDesc);
	UINT samples = 1;
	const bool canReadDepth = m->useDepth(device, depthTarget, samples);
	const int ms = canReadDepth && samples > 1 ? 1 : 0;

	D3D11_MAPPED_SUBRESOURCE map;
	if (SUCCEEDED(context->Map(m->scene, 0, D3D11_MAP_WRITE_DISCARD, 0, &map)))
	{
		SceneBlock &b = *static_cast<SceneBlock *>(map.pData);
		memcpy(b.view, frame.view, sizeof(b.view));
		memcpy(b.proj, frame.proj, sizeof(b.proj));
		D3D11_VIEWPORT viewport = {};
		UINT one = 1;
		context->RSGetViewports(&one, &viewport);
		const uint32_t lights = (std::min)(frame.lightCount, (uint32_t)Effects::MAX_LIGHTS);
		for (int i = 0; i < 3; ++i)
		{
			b.camera[i] = frame.camera[i];
			b.toSun[i] = frame.toSun[i];
			b.sun[i] = frame.sunColor[i];
			b.ambient[i] = frame.ambient[i];
		}
		b.camera[3] = frame.time;
		b.toSun[3] = (float)lights;
		b.sun[3] = canReadDepth ? 1.0f : 0.0f;
		b.ambient[3] = currentScene() != nullptr ? 1.0f : 0.0f;
		b.size[0] = viewport.Width;
		b.size[1] = viewport.Height;
		b.size[2] = 1.0f / viewport.Width;
		b.size[3] = 1.0f / viewport.Height;
		b.toView[0] = 1.0f / frame.proj[0][0];
		b.toView[1] = 1.0f / frame.proj[1][1];
		b.toView[2] = frame.proj[2][2]; // depth = (p22 * z + p23) / -z with z = -distance: depth = -p22 + p23 / distance
		b.toView[3] = frame.proj[2][3];
		for (uint32_t i = 0; i < lights; ++i)
		{
			const Effects::Light &l = frame.lights[i];
			memcpy(b.lights[i].pos, l.pos, 12);
			b.lights[i].pos[3] = 1.0f / (l.radius * l.radius);
			memcpy(b.lights[i].color, l.color, 12);
			b.lights[i].color[3] = 0.0f;
		}
		memcpy(b.clouds, frame.clouds, sizeof(Effects::Cloud) * (std::min)(frame.cloudCount, (uint32_t)Effects::MAX_CLOUDS));
		context->Unmap(m->scene, 0);
	}
	if (SUCCEEDED(context->Map(m->materials, 0, D3D11_MAP_WRITE_DISCARD, 0, &map)))
	{
		memcpy(map.pData, frame.materials, sizeof(Effects::Material) * (std::min)(frame.materialCount, (uint32_t)Effects::MAX_MATERIALS));
		context->Unmap(m->materials, 0);
	}

	ID3D11Buffer *const constants[2] = { m->scene, m->materials };
	context->VSSetConstantBuffers(0, 2, constants);
	context->PSSetConstantBuffers(0, 2, constants);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->RSSetState(m->raster);
	ID3D11ShaderResourceView *shadowMap = nullptr; // D3D11SceneLight::bindShared binds it for pixel shaders only
	ID3D11SamplerState *shadowSampler = nullptr;
	context->PSGetShaderResources(6, 1, &shadowMap);
	context->PSGetSamplers(5, 1, &shadowSampler);
	context->VSSetShaderResources(6, 1, &shadowMap);
	context->VSSetSamplers(5, 1, &shadowSampler);
	drop(shadowMap);
	drop(shadowSampler);
	ID3D11ShaderResourceView *views[5] = {};
	context->PSSetShaderResources(0, 5, views);
	ID3D11SamplerState *const samplers[2] = { m->smooth, m->repeat };
	context->PSSetSamplers(0, 2, samplers);
	const float factor[4] = {};

	if (frame.pieceCounts != nullptr && frame.shapeVertexCount > 0)
	{
		if (m->shapes == nullptr)
		{
			const D3D11_BUFFER_DESC desc = { (UINT)(frame.shapeVertexCount * sizeof(Effects::PieceVertex)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA data = { frame.shapeVertices, 0, 0 };
			device->CreateBuffer(&desc, &data, &m->shapes);
		}
		uint32_t count = 0;
		for (uint32_t i = 0; i < frame.shapeCount; ++i)
			count += frame.pieceCounts[i];
		const UINT offset = count > 0 && m->shapes != nullptr ? m->append(device, context, frame.pieces, (UINT)(count * sizeof(Effects::Piece))) : ~0u;
		if (offset != ~0u)
		{
			ID3D11Buffer *const buffers[2] = { m->shapes, m->instances };
			const UINT strides[2] = { sizeof(Effects::PieceVertex), sizeof(Effects::Piece) }, offsets[2] = { 0, offset };
			context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
			context->IASetInputLayout(m->pieceLayout);
			context->VSSetShader(m->pieceVS, nullptr, 0);
			context->PSSetShader(m->piecePS, nullptr, 0);
			context->OMSetBlendState(m->solid, factor, 0xffffffffu);
			context->OMSetDepthStencilState(m->testAndWrite, 0);
			for (uint32_t i = 0, first = 0; i < frame.shapeCount; first += frame.pieceCounts[i++])
				if (frame.pieceCounts[i] > 0)
					context->DrawInstanced(frame.shapes[i].count, frame.pieceCounts[i], frame.shapes[i].first, first);
		}
	}

	if (canReadDepth)
		context->OMSetRenderTargets(1, &target, m->readOnly);
	views[0] = canReadDepth ? m->depthView : nullptr;
	views[1] = m->sheetsView;
	views[2] = m->motionView;
	context->PSSetShaderResources(0, 3, views);
	context->PSSetShaderResources(4, 1, &m->billowsView);

	if (frame.lightCount > 0 && canReadDepth)
	{
		context->IASetInputLayout(nullptr);
		context->VSSetShader(m->lightVS, nullptr, 0);
		context->PSSetShader(m->lightPS[ms], nullptr, 0);
		context->OMSetBlendState(m->brighten, factor, 0xffffffffu);
		context->OMSetDepthStencilState(m->noTest, 0);
		context->DrawInstanced(6, (std::min)(frame.lightCount, (uint32_t)Effects::MAX_LIGHTS), 0, 0);
	}

	context->IASetInputLayout(m->spriteLayout);
	context->VSSetShader(m->spriteVS, nullptr, 0);
	context->OMSetBlendState(m->over, factor, 0xffffffffu);
	context->OMSetDepthStencilState(m->testOnly, 0);
	const UINT stride = sizeof(Effects::Sprite);
	const auto drawSprites = [&](const Effects::Sprite *sprites, uint32_t count)
	{
		const UINT offset = count > 0 ? m->append(device, context, sprites, count * stride) : ~0u;
		if (offset == ~0u)
			return;
		context->IASetVertexBuffers(0, 1, &m->instances, &stride, &offset);
		context->DrawInstanced(6, count, 0, 0);
	};
	context->PSSetShader(m->spritePS[ms], nullptr, 0);
	drawSprites(frame.flat, frame.flatCount);
	if (frame.heatCount > 0)
	{
		if (m->behind == nullptr || m->behindDesc.Width != pictureDesc.Width || m->behindDesc.Height != pictureDesc.Height || m->behindDesc.Format != pictureDesc.Format)
		{
			drop(m->behindView);
			drop(m->behind);
			D3D11_TEXTURE2D_DESC desc = pictureDesc;
			desc.MipLevels = desc.ArraySize = 1;
			desc.SampleDesc = { 1, 0 };
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			desc.CPUAccessFlags = desc.MiscFlags = 0;
			if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &m->behind)))
				device->CreateShaderResourceView(m->behind, nullptr, &m->behindView);
			m->behindDesc = pictureDesc;
		}
		if (m->behindView != nullptr)
		{
			if (pictureDesc.SampleDesc.Count > 1)
				context->ResolveSubresource(m->behind, 0, picture, 0, pictureDesc.Format);
			else
				context->CopySubresourceRegion(m->behind, 0, 0, 0, 0, picture, 0, nullptr);
			context->PSSetShaderResources(3, 1, &m->behindView);
			context->PSSetShader(m->heatPS[ms], nullptr, 0);
			drawSprites(frame.heat, frame.heatCount);
			context->PSSetShader(m->spritePS[ms], nullptr, 0);
		}
	}
	drawSprites(frame.sprites, frame.spriteCount);

	memset(views, 0, sizeof(views));
	context->PSSetShaderResources(0, 5, views);
	context->VSSetShaderResources(6, 1, views);
	context->OMSetRenderTargets(1, &target, depthTarget);
	drop(target);
	drop(depthTarget);
	picture->Release();
	return true;
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
