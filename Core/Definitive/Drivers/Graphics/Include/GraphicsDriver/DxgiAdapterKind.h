// Definitive Edition: whether a graphics card is integrated, dedicated or only software. Used by the Direct3D 11 driver to choose
// the card and by the options to choose the values of the first start.
#pragma once

#include <dxgi.h>

#include "GraphicsDriver/GpuSelection.h"

namespace Definitive
{
namespace Graphics
{

inline GpuDeviceKind classifyDxgiAdapter(const DXGI_ADAPTER_DESC1 &desc)
{
	if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u ||
		(desc.Flags & DXGI_ADAPTER_FLAG_REMOTE) != 0u)
	{
		return GpuDeviceKind::Cpu;
	}
	if (desc.VendorId == 0x8086u && desc.DedicatedVideoMemory <= (512ull * 1024ull * 1024ull))
	{
		return GpuDeviceKind::Integrated;
	}
	// AMD/ARM APUs allocate >= 512 MB carved-out UMA while shared RAM far exceeds dedicated VRAM.
	if ((desc.VendorId == 0x1002u || desc.VendorId == 0x5143u || desc.VendorId == 0x13B5u) &&
		desc.DedicatedVideoMemory <= (2048ull * 1024ull * 1024ull) &&
		desc.SharedSystemMemory > desc.DedicatedVideoMemory * 2ull)
	{
		return GpuDeviceKind::Integrated;
	}
	if (desc.DedicatedVideoMemory > (256ull * 1024ull * 1024ull))
	{
		return GpuDeviceKind::Discrete;
	}
	return GpuDeviceKind::Integrated;
}

} // namespace Graphics
} // namespace Definitive
