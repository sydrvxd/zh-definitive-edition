/*
**	Definitive Edition: Soft glow around bright parts of the picture, see W3DGlow.h.
**
**	The finished 3D picture is copied into a texture and reduced to a quarter of its size, where only the bright parts are
**	kept. This small picture is blurred several times and added to the original one.
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"
#include "W3DDevice/GameClient/W3DGlow.h"
#include "WW3D2/dx8wrapper.h"
#include "Common/OptionPreferences.h"
#include "GraphicsDriver/SceneShared.h"

namespace
{

IDirect3DTexture8 *s_scene = nullptr;
IDirect3DTexture8 *s_small[2] = { nullptr, nullptr };
DWORD s_brightShader = 0, s_blurShader = 0, s_states = 0;
D3DSURFACE_DESC s_sceneDesc;
Int s_width = 0, s_height = 0;
Bool s_failed = FALSE;

// Compiled pixel shaders, version 1.1
inline DWORD bits(float f) { DWORD d; memcpy(&d, &f, 4); return d; }
enum : DWORD
{
	PS11 = 0xFFFF0101, END = 0x0000FFFF, SUB = 3, MAD = 4, MUL = 5, DP3 = 8, TEX = 0x42, DEF = 0x51,
	DR = 0x800F0000, DT = 0xB00F0000, DC = 0xA00F0000, SR = 0x80E40000, ST = 0xB0E40000, SC = 0xA0E40000,
	SATURATE = 0x00100000, TIMES4 = 0x02000000
};

struct Vertex { float x, y, z, w; float uv[4][2]; };

// Draws the source over the whole target and reads it at four places, that are the given number of pixels away.
void drawPass(IDirect3DDevice8 *dev, IDirect3DTexture8 *source, Int sourceWidth, Int sourceHeight, Int width, Int height, Real distance)
{
	Vertex v[4];
	static const float offset[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
	for (Int i = 0; i < 4; ++i)
	{
		const float x = (float)(i & 1), y = (float)(i >> 1);
		v[i].x = x * width - 0.5f;
		v[i].y = y * height - 0.5f;
		v[i].z = 0.0f;
		v[i].w = 1.0f;
		for (Int t = 0; t < 4; ++t)
		{
			v[i].uv[t][0] = x + offset[t][0] * distance / sourceWidth;
			v[i].uv[t][1] = y + offset[t][1] * distance / sourceHeight;
		}
	}
	for (Int t = 0; t < 4; ++t)
		dev->SetTexture(t, source);
	dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex));
}

Bool create(IDirect3DDevice8 *dev, const D3DSURFACE_DESC &desc)
{
	s_sceneDesc = desc;
	s_width = std::max<Int>(desc.Width / 4, 1);
	s_height = std::max<Int>(desc.Height / 4, 1);
	if (FAILED(dev->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &s_scene)))
		return FALSE;
	for (Int i = 0; i < 2; ++i)
		if (FAILED(dev->CreateTexture(s_width, s_height, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &s_small[i])))
			return FALSE;

	const DWORD quarter = bits(0.25f);
	const DWORD blur[] = { PS11,
		DEF, DC | 0, quarter, quarter, quarter, quarter,
		TEX, DT | 0, TEX, DT | 1, TEX, DT | 2, TEX, DT | 3,
		MUL, DR | 0, ST | 0, SC | 0,
		MAD, DR | 0, ST | 1, SC | 0, SR | 0,
		MAD, DR | 0, ST | 2, SC | 0, SR | 0,
		MAD, DR | 0, ST | 3, SC | 0, SR | 0,
		END };
	const DWORD limit = bits(0.72f), gain = bits(0.90f);
	const DWORD bright[] = { PS11,
		DEF, DC | 0, quarter, quarter, quarter, quarter,
		DEF, DC | 1, bits(0.40f), bits(0.42f), bits(0.18f), 0,
		DEF, DC | 2, limit, limit, limit, limit,
		DEF, DC | 3, gain, gain, gain, gain,
		TEX, DT | 0, TEX, DT | 1, TEX, DT | 2, TEX, DT | 3,
		MUL, DR | 0, ST | 0, SC | 0,
		MAD, DR | 0, ST | 1, SC | 0, SR | 0,
		MAD, DR | 0, ST | 2, SC | 0, SR | 0,
		MAD, DR | 0, ST | 3, SC | 0, SR | 0,
		DP3, DR | SATURATE | 1, SR | 0, SC | 1,
		SUB, DR | SATURATE | 1, SR | 1, SC | 2,
		MUL, DR | SATURATE | TIMES4 | 1, SR | 1, SC | 3,
		MUL, DR | 0, SR | 0, SR | 1,
		END };
	return SUCCEEDED(dev->CreatePixelShader(blur, &s_blurShader)) && SUCCEEDED(dev->CreatePixelShader(bright, &s_brightShader))
		&& SUCCEEDED(dev->CreateStateBlock(D3DSBT_ALL, &s_states));
}

// Can be switched off for a slow computer with the line "Glow = no" in Options.ini.
Bool isWanted()
{
	static Int wanted = -1;
	static unsigned version = 0;
	if (version != Definitive::Graphics::pictureOptionsVersion())
	{
		version = Definitive::Graphics::pictureOptionsVersion();
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("Glow");
		wanted = (it == pref.end() || it->second.compareNoCase("no") != 0) && pref.getEnablePostProcessing(TRUE);
#ifdef ZHLAN_GLOW_TEST
		if (getenv("ZHLAN_NOGLOW")) wanted = 0;
#endif
	}
	return wanted != 0;
}

} // namespace

void W3DGlow::release()
{
	IDirect3DDevice8 *dev = DX8Wrapper::_Get_D3D_Device8();
	if (dev != nullptr)
	{
		if (s_brightShader) dev->DeletePixelShader(s_brightShader);
		if (s_blurShader) dev->DeletePixelShader(s_blurShader);
		if (s_states) dev->DeleteStateBlock(s_states);
	}
	s_brightShader = s_blurShader = s_states = 0;
	if (s_scene) { s_scene->Release(); s_scene = nullptr; }
	for (Int i = 0; i < 2; ++i)
		if (s_small[i]) { s_small[i]->Release(); s_small[i] = nullptr; }
	s_failed = FALSE;
}

void W3DGlow::render()
{
	IDirect3DDevice8 *dev = DX8Wrapper::_Get_D3D_Device8();
	if (dev == nullptr || s_failed || !isWanted())
		return;

	IDirect3DSurface8 *target = nullptr, *depth = nullptr, *scene = nullptr, *tiny[2] = { nullptr, nullptr };
	D3DSURFACE_DESC desc;
	if (FAILED(dev->GetRenderTarget(&target)) || target == nullptr)
		return;
	dev->GetDepthStencilSurface(&depth);
	target->GetDesc(&desc);

	Bool ready = s_scene != nullptr;
	if (ready && (desc.Width != s_sceneDesc.Width || desc.Height != s_sceneDesc.Height || desc.Format != s_sceneDesc.Format))
	{
		release();
		ready = FALSE;
	}
	if (!ready)
		ready = create(dev, desc);
	ready = ready && SUCCEEDED(s_scene->GetSurfaceLevel(0, &scene)) && SUCCEEDED(s_small[0]->GetSurfaceLevel(0, &tiny[0]))
		&& SUCCEEDED(s_small[1]->GetSurfaceLevel(0, &tiny[1])) && SUCCEEDED(dev->CopyRects(target, nullptr, 0, scene, nullptr));

	if (ready)
	{
		D3DVIEWPORT8 viewport;
		dev->GetViewport(&viewport);
		dev->CaptureStateBlock(s_states);

		dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX4);
		static const DWORD off[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_FOGENABLE, D3DRS_STENCILENABLE, D3DRS_LIGHTING, D3DRS_SPECULARENABLE };
		for (size_t i = 0; i < ARRAY_SIZE(off); ++i)
			dev->SetRenderState((D3DRENDERSTATETYPE)off[i], FALSE);
		dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
		dev->SetRenderState(D3DRS_COLORWRITEENABLE, 7); // the alpha of the picture belongs to the water
		for (DWORD t = 0; t < 4; ++t)
		{
			dev->SetTextureStageState(t, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
			dev->SetTextureStageState(t, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
			dev->SetTextureStageState(t, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
			dev->SetTextureStageState(t, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
			dev->SetTextureStageState(t, D3DTSS_MIPFILTER, D3DTEXF_NONE);
			dev->SetTextureStageState(t, D3DTSS_TEXCOORDINDEX, t);
			dev->SetTextureStageState(t, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
		}

		Int current = 0;
		ready = SUCCEEDED(dev->SetRenderTarget(tiny[current], nullptr));
		if (ready)
		{
			dev->SetPixelShader(s_brightShader);
			drawPass(dev, s_scene, desc.Width, desc.Height, s_width, s_height, 1.0f);
			dev->SetPixelShader(s_blurShader);
			static const Real distance[] = { 0.5f, 1.5f, 2.5f, 3.5f, 5.5f, 7.5f };
			for (size_t i = 0; i < ARRAY_SIZE(distance); ++i)
			{
				dev->SetTexture(0, nullptr);
				dev->SetTexture(1, nullptr);
				dev->SetTexture(2, nullptr);
				dev->SetTexture(3, nullptr);
				dev->SetRenderTarget(tiny[1 - current], nullptr);
				drawPass(dev, s_small[current], s_width, s_height, s_width, s_height, distance[i]);
				current = 1 - current;
			}
		}
		dev->SetRenderTarget(target, depth);
		dev->SetViewport(&viewport);
		if (ready)
		{
			// Bright places get less, so that nothing turns into a white spot.
			dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
			dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_INVDESTCOLOR);
			dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
			drawPass(dev, s_small[current], s_width, s_height, desc.Width, desc.Height, 0.5f);
		}
		dev->SetTexture(0, nullptr);
		dev->SetTexture(1, nullptr);
		dev->SetTexture(2, nullptr);
		dev->SetTexture(3, nullptr);
		dev->ApplyStateBlock(s_states);
	}
	for (Int i = 0; i < 2; ++i)
		if (tiny[i]) tiny[i]->Release();
	if (scene) scene->Release();
	if (depth) depth->Release();
	target->Release();
	if (!ready)
	{
		release();
		s_failed = TRUE; // until the next device reset
	}
#ifdef ZHLAN_GLOW_TEST
	static Bool told = FALSE;
	if (!told) { told = TRUE; if (FILE *f = fopen("glow.txt", "w")) { fprintf(f, "ready=%d %ux%u fmt=%d ms=%d\n", (int)ready, desc.Width, desc.Height, (int)desc.Format, (int)desc.MultiSampleType); fclose(f); } }
#endif
}
