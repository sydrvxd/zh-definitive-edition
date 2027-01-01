/*
**	Definitive Edition: Pictures of the interface that have more pixels than the place they are drawn in are reduced once
**	with a good filter to exactly this size. Then every pixel of the screen shows its own pixel of the picture, sharp and
**	without flicker, whatever the resolution is. The reduced copies are kept as long as they are used.
**	Only used for drawing, has no influence on the game logic.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, version 3 or later.
*/

#pragma once

#include "W3DDevice/GameClient/W3DSmoothImage.h"
#include "WW3D2/ww3d.h"
#include <cmath>
#include <tuple>

namespace sizedimage
{

// The weights for one side of a picture (Lanczos with two lobes).
struct Weights { int first; std::vector<float> values; };
inline std::vector<Weights> resizeSide(int from, int to)
{
	const float step = (float)from / to, reach = std::max(step, 1.0f);
	std::vector<Weights> result(to);
	for (int i = 0; i < to; ++i)
	{
		const float center = (i + 0.5f) * step;
		const int first = std::max((int)floorf(center - 2.0f * reach), 0), last = std::min((int)ceilf(center + 2.0f * reach), from);
		float sum = 0.0f;
		result[i].first = first;
		for (int j = first; j < last; ++j)
		{
			const float x = 3.14159265f * (j + 0.5f - center) / reach;
			const float weight = fabsf(x) < 1e-3f ? 1.0f : fabsf(x) >= 6.2831853f ? 0.0f : 2.0f * sinf(x) * sinf(x * 0.5f) / (x * x);
			result[i].values.push_back(weight);
			sum += weight;
		}
		for (size_t j = 0; j < result[i].values.size(); ++j)
			result[i].values[j] /= sum;
	}
	return result;
}

// A part of a texture with another size. Transparent pixels do not change the color of their neighbors.
inline IDirect3DTexture8 *resize(IDirect3DTexture8 *picture, const RECT &part, int width, int height)
{
	IDirect3DDevice8 *device = DX8Wrapper::_Get_D3D_Device8();
	IDirect3DSurface8 *source = nullptr, *plain = nullptr;
	IDirect3DTexture8 *result = nullptr;
	D3DLOCKED_RECT rect;
	const int partWidth = part.right - part.left, partHeight = part.bottom - part.top;
	std::vector<float> lines((size_t)width * partHeight * 4);
	const auto forRows = [&](int rows, const auto &func) {
		if ((size_t)partWidth * partHeight < 60000)
			func(0, rows);
		else
			smoothimage::forRows(rows, func);
	};

	bool ok = SUCCEEDED(picture->GetSurfaceLevel(0, &source))
		&& SUCCEEDED(device->CreateImageSurface(partWidth, partHeight, D3DFMT_A8R8G8B8, &plain))
		&& SUCCEEDED(D3DXLoadSurfaceFromSurface(plain, nullptr, nullptr, source, nullptr, &part, D3DX_FILTER_NONE, 0))
		&& SUCCEEDED(plain->LockRect(&rect, nullptr, D3DLOCK_READONLY));
	if (ok)
	{
		const std::vector<Weights> columns = resizeSide(partWidth, width);
		forRows(partHeight, [&](int from, int to) {
			for (int y = from; y < to; ++y)
			{
				const unsigned char *line = (const unsigned char *)rect.pBits + y * rect.Pitch;
				float *out = &lines[(size_t)y * width * 4];
				for (int x = 0; x < width; ++x, out += 4)
				{
					const unsigned char *in = line + columns[x].first * 4;
					for (const float weight : columns[x].values)
					{
						const float a = in[3] * weight;
						for (int c = 0; c < 3; ++c)
							out[c] += in[c] * a;
						out[3] += a;
						in += 4;
					}
				}
			}
		});
		plain->UnlockRect();
		ok = SUCCEEDED(device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &result))
			&& SUCCEEDED(result->LockRect(0, &rect, nullptr, 0));
	}
	if (ok)
	{
		const std::vector<Weights> rows = resizeSide(partHeight, height);
		forRows(height, [&](int from, int to) {
			std::vector<float> sum((size_t)width * 4);
			for (int y = from; y < to; ++y)
			{
				std::fill(sum.begin(), sum.end(), 0.0f);
				for (size_t j = 0; j < rows[y].values.size(); ++j)
				{
					const float weight = rows[y].values[j], *in = &lines[(size_t)(rows[y].first + j) * width * 4];
					for (int i = 0; i < width * 4; ++i)
						sum[i] += in[i] * weight;
				}
				unsigned char *out = (unsigned char *)rect.pBits + y * rect.Pitch;
				for (int i = 0; i < width * 4; i += 4)
				{
					const float a = std::clamp(sum[i + 3], 0.0f, 255.0f), f = a > 0.5f ? 1.0f / sum[i + 3] : 0.0f;
					for (int c = 0; c < 3; ++c)
						out[i + c] = (unsigned char)std::clamp(sum[i + c] * f + 0.5f, 0.0f, 255.0f);
					out[i + 3] = (unsigned char)(a + 0.5f);
				}
			}
		});
		result->UnlockRect(0);
	}
	else if (result)
	{
		result->Release();
		result = nullptr;
	}
	if (plain) plain->Release();
	if (source) source->Release();
	return result;
}

} // namespace sizedimage

class SizedImages
{
public:
	void clear()
	{
		for (Copies::iterator i = m_copies.begin(); i != m_copies.end(); ++i)
			REF_PTR_RELEASE(i->second.texture);
		m_copies.clear();
	}

	// Returns the copy with exactly this size, or nothing if the texture itself has to be drawn.
	TextureClass *find(TextureClass *texture, const Region2D &uv, int width, int height)
	{
		IDirect3DTexture8 *picture = texture->Peek_D3D_Texture();
		D3DSURFACE_DESC desc;
		if (picture == nullptr || !texture->Is_Initialized() || texture->Is_Procedural() || width < 2 || height < 2 || FAILED(picture->GetLevelDesc(0, &desc)))
			return nullptr;
		RECT part;
		part.left = lroundf(uv.lo.x * desc.Width);
		part.top = lroundf(uv.lo.y * desc.Height);
		part.right = lroundf(uv.hi.x * desc.Width);
		part.bottom = lroundf(uv.hi.y * desc.Height);
		const int partWidth = part.right - part.left, partHeight = part.bottom - part.top;
		if (part.left < 0 || part.top < 0 || part.right > (LONG)desc.Width || part.bottom > (LONG)desc.Height || partWidth < 2 || partHeight < 2)
			return nullptr;
		if (partWidth * 100 < width * 102 && partHeight * 100 < height * 102)
			return nullptr; // not enough pixels anyway

		const unsigned now = WW3D::Get_Sync_Time(), frame = WW3D::Get_Frame_Count();
		if (frame != m_frame)
		{
			m_frame = frame;
			m_made = 0;
			if (now - m_cleaned > 5000)
				clean(now);
		}
		Copy &copy = m_copies[Key(texture, part.left, part.top, part.right, part.bottom, width, height)];
		if (copy.picture != picture) // new, or the texture was loaded again
		{
			REF_PTR_RELEASE(copy.texture);
			copy.picture = picture;
			copy.frame = frame;
			copy.draws = 0;
		}
		// something that changes its size all the time is not worth a copy
		if (copy.texture == nullptr && copy.draws < 100 && m_made < 6 && (copy.draws > 0 || frame != copy.frame))
		{
			copy.draws = 100;
			++m_made;
			if (IDirect3DTexture8 *exact = sizedimage::resize(picture, part, width, height))
			{
				copy.texture = NEW_REF(TextureClass, (exact));
				exact->Release();
				copy.texture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
				copy.texture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
			}
		}
		copy.used = now;
		return copy.texture;
	}

private:
	typedef std::tuple<TextureClass *, LONG, LONG, LONG, LONG, int, int> Key;
	struct Copy
	{
		TextureClass *texture = nullptr;
		IDirect3DTexture8 *picture = nullptr;
		unsigned used = 0, frame = 0;
		int draws = 0;
	};
	typedef std::map<Key, Copy> Copies;

	void clean(unsigned now)
	{
		m_cleaned = now;
		for (Copies::iterator i = m_copies.begin(); i != m_copies.end(); )
			if (now - i->second.used > 20000)
			{
				REF_PTR_RELEASE(i->second.texture);
				i = m_copies.erase(i);
			}
			else
				++i;
	}

	Copies m_copies;
	unsigned m_frame = 0, m_cleaned = 0;
	int m_made = 0;
};
