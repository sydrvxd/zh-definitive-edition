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

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "D3D11TextureStream.h"

#include <windows.h>

#include <algorithm>
#include <array>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

namespace
{

constexpr uint32_t kSmallSize = 512u; // pictures up to this size stay whole
constexpr uint32_t kMostDropped = 2u; // two levels are fifteen of sixteen parts

struct Row
{
	uint32_t pitch = 0u;
	uint32_t count = 0u;
};

Row rowsOf(DXGI_FORMAT format, uint32_t width, uint32_t height)
{
	switch (format)
	{
	case DXGI_FORMAT_BC1_UNORM:
		return { (width + 3u) / 4u * 8u, (height + 3u) / 4u };
	case DXGI_FORMAT_BC2_UNORM:
	case DXGI_FORMAT_BC3_UNORM:
	case DXGI_FORMAT_BC7_UNORM:
		return { (width + 3u) / 4u * 16u, (height + 3u) / 4u };
	case DXGI_FORMAT_R8G8B8A8_UNORM:
		return { width * 4u, height };
	default:
		return {};
	}
}

bool isCompressed(DXGI_FORMAT format) { return format != DXGI_FORMAT_R8G8B8A8_UNORM; }

} // namespace

size_t D3D11TextureStream::bytes(const Source &source, uint32_t firstLevel)
{
	size_t sum = 0u;
	for (uint32_t level = firstLevel; level < source.levels; ++level)
	{
		const Row rows = rowsOf(source.format, (std::max)(1u, source.width >> level), (std::max)(1u, source.height >> level));
		sum += static_cast<size_t>(rows.pitch) * rows.count;
	}
	return sum;
}

uint32_t D3D11TextureStream::droppedLevels(const Source &source)
{
	uint32_t dropped = 0u;
	while (dropped < kMostDropped && dropped + 1u < source.levels && ((std::max)(source.width, source.height) >> dropped) > kSmallSize)
	{
		const uint32_t width = source.width >> (dropped + 1u), height = source.height >> (dropped + 1u);
		if (width == 0u || height == 0u || (isCompressed(source.format) && ((width | height) & 3u) != 0u))
		{
			break;
		}
		++dropped;
	}
	return dropped;
}

bool D3D11TextureStream::create(ID3D11Device *device, const Source &source, uint32_t firstLevel, ID3D11Texture2D *&texture, ID3D11ShaderResourceView *&view)
{
	std::array<D3D11_SUBRESOURCE_DATA, 16> levels = {};
	const uint32_t count = source.levels - firstLevel;
	const size_t whole = bytes(source, 0u);
	if (firstLevel >= source.levels || source.levels > levels.size() || whole == 0u || whole > source.size)
	{
		return false;
	}
	const uint8_t *at = source.data + (whole - bytes(source, firstLevel));
	for (uint32_t i = 0u; i < count; ++i)
	{
		const uint32_t level = firstLevel + i;
		const Row rows = rowsOf(source.format, (std::max)(1u, source.width >> level), (std::max)(1u, source.height >> level));
		levels[i].pSysMem = at;
		levels[i].SysMemPitch = rows.pitch;
		at += static_cast<size_t>(rows.pitch) * rows.count;
	}
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = (std::max)(1u, source.width >> firstLevel);
	desc.Height = (std::max)(1u, source.height >> firstLevel);
	desc.MipLevels = count;
	desc.ArraySize = 1u;
	desc.Format = source.format;
	desc.SampleDesc.Count = 1u;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	texture = nullptr;
	view = nullptr;
	if (FAILED(device->CreateTexture2D(&desc, levels.data(), &texture)) || !texture)
	{
		return false;
	}
	if (FAILED(device->CreateShaderResourceView(texture, nullptr, &view)))
	{
		texture->Release();
		texture = nullptr;
		return false;
	}
	return true;
}

void D3D11TextureStream::want(ID3D11Device *device, RHI::TextureHandle handle, uint32_t number, const Source &source)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_wanted.push_back({ handle, number, source });
	}
	if (!m_thread.joinable())
	{
		m_device = device;
		m_device->AddRef();
		m_stop = false;
		m_thread = std::thread([this] { run(); });
	}
	m_wake.notify_one();
}

bool D3D11TextureStream::takeFinished(Texture &texture)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	if (m_finished.empty())
	{
		return false;
	}
	texture = m_finished.front();
	m_finished.pop_front();
	return true;
}

void D3D11TextureStream::stop()
{
	if (m_thread.joinable())
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_stop = true;
		}
		m_wake.notify_one();
		m_thread.join();
	}
	for (Texture &texture : m_finished)
	{
		if (texture.texture)
		{
			texture.view->Release();
			texture.texture->Release();
		}
	}
	m_finished.clear();
	m_wanted.clear();
	if (m_device)
	{
		m_device->Release();
		m_device = nullptr;
	}
}

void D3D11TextureStream::run()
{
	// Windows puts slow threads on the small processors, and then a picture comes too late.
	THREAD_POWER_THROTTLING_STATE power = { THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0 };
	SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &power, sizeof(power));
	std::unique_lock<std::mutex> lock(m_mutex);
	for (;;)
	{
		m_wake.wait(lock, [this] { return m_stop || !m_wanted.empty(); });
		if (m_stop)
		{
			return;
		}
		const Wanted wanted = m_wanted.front();
		m_wanted.pop_front();
		lock.unlock();

		WIN32_MEMORY_RANGE_ENTRY range = { const_cast<uint8_t *>(wanted.source.data), wanted.source.size };
		PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0); // in one piece from the disk
		Texture texture;
		texture.handle = wanted.handle;
		texture.number = wanted.number;
		create(m_device, wanted.source, 0u, texture.texture, texture.view); // without success the small levels stay
		VirtualUnlock(const_cast<uint8_t *>(wanted.source.data), wanted.source.size); // documented: the pages leave the working set
		texture.ready = static_cast<uint32_t>(GetTickCount64());

		lock.lock();
		m_finished.push_back(texture);
	}
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
