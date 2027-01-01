/*
**	Definitive Edition: Doubles the resolution of the 2D interface images with an edge directed interpolation
**	(directional cubic convolution), because they were made for 800x600 and look jagged on large screens.
**	Only used for drawing, has no influence on the game logic.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, version 3 or later.
*/

#pragma once

#include "Lib/EnlargePicture.h"
#include <map>
#include <d3d8.h>
#include <d3dx8.h>
#include "WW3D2/texture.h"
#include "WW3D2/dx8wrapper.h"

namespace smoothimage
{

// Replaces the picture of the texture by one with twice the size. Returns the picture that is used from now on.
inline IDirect3DTexture8 *improve(TextureClass *texture)
{
	IDirect3DTexture8 *old = texture->Peek_D3D_Texture();
	D3DSURFACE_DESC desc;
	if (old->GetLevelCount() != 1 || FAILED(old->GetLevelDesc(0, &desc)) || desc.Pool != D3DPOOL_MANAGED || desc.Width > 1024 || desc.Height > 1024 || desc.Width < 8 || desc.Height < 8)
		return old;

	// The game is a 32 bit program, leave enough memory for everything else.
	MEMORYSTATUSEX memory;
	memory.dwLength = sizeof(memory);
	if (!GlobalMemoryStatusEx(&memory) || memory.ullAvailVirtual < 800u * 1024u * 1024u)
		return old;

	IDirect3DDevice8 *device = DX8Wrapper::_Get_D3D_Device8();
	IDirect3DSurface8 *source = nullptr, *plain = nullptr;
	IDirect3DTexture8 *result = nullptr;
	D3DLOCKED_RECT rect;
	Pixels pixels(desc.Width, desc.Height);
	Bool ok = SUCCEEDED(old->GetSurfaceLevel(0, &source))
		&& SUCCEEDED(device->CreateImageSurface(desc.Width, desc.Height, D3DFMT_A8R8G8B8, &plain))
		&& SUCCEEDED(D3DXLoadSurfaceFromSurface(plain, nullptr, nullptr, source, nullptr, nullptr, D3DX_FILTER_NONE, 0))
		&& SUCCEEDED(plain->LockRect(&rect, nullptr, D3DLOCK_READONLY));
	if (ok)
	{
		for (int y = 0; y < pixels.h; ++y)
			for (int x = 0; x < pixels.w; ++x)
				pixels.set(y * pixels.w + x, ((const UnsignedInt *)((const char *)rect.pBits + y * rect.Pitch))[x]);
		plain->UnlockRect();
		ok = SUCCEEDED(device->CreateTexture(desc.Width * 2, desc.Height * 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &result))
			&& SUCCEEDED(result->LockRect(0, &rect, nullptr, 0));
	}
	if (ok)
	{
		enlarge(pixels, (UnsignedInt *)rect.pBits, rect.Pitch);
		result->UnlockRect(0);
		texture->Set_D3D_Base_Texture(result);
	}
	if (result) result->Release();
	if (plain) plain->Release();
	if (source) source->Release();
	return texture->Peek_D3D_Texture();
}

// Call before drawing. "enlargement" is the number of screen pixels per picture pixel, as an area.
inline void prepare(TextureClass *texture, Real screenArea, Real uvArea)
{
	static std::map<TextureClass *, IDirect3DTexture8 *> done; // a texture that was loaded again has a new picture

	if (texture == nullptr || texture->Is_Procedural())
		return;
	if (!texture->Is_Initialized())
		texture->Init();
	IDirect3DTexture8 *picture = texture->Peek_D3D_Texture();
	if (!texture->Is_Initialized() || picture == nullptr)
		return;
	const std::map<TextureClass *, IDirect3DTexture8 *>::const_iterator it = done.find(texture);
	if (it != done.end() && it->second == picture)
		return;
	D3DSURFACE_DESC desc;
	if (FAILED(picture->GetLevelDesc(0, &desc)) || screenArea < 1.4f * uvArea * desc.Width * desc.Height)
		return;
	done[texture] = improve(texture);
}

} // namespace smoothimage
