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

// Definitive Edition: pictures from archives. The archives are mapped into memory while the game runs, so every level of a picture can be
// fetched at any time. While nothing is drawn with a picture, only its small levels are on the graphics card. When something is drawn with
// it, a thread makes the whole picture, and until then (one to a few pictures of the screen) the small levels are seen.
#pragma once

#include "GraphicsDriver/IGfxBackend.h"

#include <d3d11.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11TextureStream
{
public:
	struct Source
	{
		uint32_t width = 0u;
		uint32_t height = 0u;
		uint32_t levels = 0u;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		const uint8_t *data = nullptr; // all levels one after the other, the largest first
		size_t size = 0u;
	};
	struct Texture
	{
		RHI::TextureHandle handle = RHI::kInvalidTexture;
		uint32_t number = 0u; // the handle may belong to another texture by the time this one is finished
		ID3D11Texture2D *texture = nullptr;
		ID3D11ShaderResourceView *view = nullptr;
		uint32_t ready = 0u; // milliseconds of the clock of Windows
	};

	~D3D11TextureStream() { stop(); }

	/// How many levels are left out while nothing is drawn with the picture. 0: it is small anyway or cannot be cut.
	static uint32_t droppedLevels(const Source &source);
	/// Bytes from the first level on, 0 if the format is unknown.
	static size_t bytes(const Source &source, uint32_t firstLevel);
	static bool create(ID3D11Device *device, const Source &source, uint32_t firstLevel, ID3D11Texture2D *&texture, ID3D11ShaderResourceView *&view);

	void want(ID3D11Device *device, RHI::TextureHandle handle, uint32_t number, const Source &source);
	bool takeFinished(Texture &texture);
	void stop();

private:
	struct Wanted
	{
		RHI::TextureHandle handle;
		uint32_t number;
		Source source;
	};

	void run();

	ID3D11Device *m_device = nullptr;
	std::thread m_thread;
	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::deque<Wanted> m_wanted;
	std::deque<Texture> m_finished;
	bool m_stop = false;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
