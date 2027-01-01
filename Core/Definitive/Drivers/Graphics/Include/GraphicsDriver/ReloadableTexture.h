/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// A texture that its owner can make again needs no copy in the main memory once it is on the graphics card. The owner marks it,
// the Direct3D 8 front end drops the copy. When the graphics card is lost, the content is gone, and after the reset the owner
// has to load or draw the marked textures again for which isTextureLost says yes. Other drivers only keep the mark.
// When the processor wants to read a marked texture later, its content comes from the owner again (its file) and not from the
// graphics card: for that the processor would have to wait until the card has drawn everything that was ordered before.
#pragma once

#include <d3d8.h>

#include <algorithm>
#include <string>

namespace Definitive
{
namespace Graphics
{

inline constexpr GUID kReloadableTexture = { 0x7d0c3a51, 0x2b8e, 0x4c6f, { 0x9a, 0x14, 0x5e, 0xd3, 0x60, 0xb7, 0x21, 0xc8 } };
inline constexpr DWORD kTextureReloadable = 1u;
inline constexpr DWORD kTextureLost = 2u;

inline void markReloadableTexture(IDirect3DTexture8 *texture)
{
	const DWORD state = kTextureReloadable;
	texture->SetPrivateData(kReloadableTexture, &state, sizeof(state), 0u);
}

inline bool isTextureLost(IDirect3DTexture8 *texture)
{
	DWORD state = 0u;
	DWORD size = sizeof(state);
	return texture && SUCCEEDED(texture->GetPrivateData(kReloadableTexture, &state, &size)) && state == kTextureLost;
}

// Gives the content of a marked texture once more in a new texture of the same size and format, or nullptr. The caller releases it.
using TextureContentSource = IDirect3DTexture8 *(*)(IDirect3DTexture8 *texture, std::string &name);
inline TextureContentSource textureContentSource = nullptr;

// Makes a compressed texture whose levels, one after the other, lie in an archive that stays in memory while the game runs. It needs no copy,
// and while nothing is drawn with it only its small levels are on the graphics card. nullptr: make it as usual.
using TextureFromArchive = IDirect3DTexture8 *(*)(IDirect3DDevice8 *device, UINT width, UINT height, UINT levels, D3DFORMAT format, const unsigned char *data, size_t size);
inline TextureFromArchive createTextureFromArchive = nullptr;

// How often the processor wanted the content of a texture whose copy was gone. In a running match nothing may come from the
// card, Tests/Lan/fps.ps1 checks it.
struct TextureFetches
{
	unsigned count = 0;
	double ms = 0.0;
	double longestMs = 0.0;
	std::string names;

	void add(const std::string &name, double time)
	{
		++count;
		ms += time;
		longestMs = (std::max)(longestMs, time);
		if (names.size() < 2000u)
		{
			names += (names.empty() ? "" : " ") + name + ":" + std::to_string(time).substr(0, 5) + "ms";
		}
	}
};
inline TextureFetches textureFetchesFromCard;
inline TextureFetches textureFetchesFromFile;

} // namespace Graphics
} // namespace Definitive
