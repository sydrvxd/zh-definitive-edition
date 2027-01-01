// Definitive Edition: A vertex or index buffer whose owner fills every place only once, and can fill a new one at any time, needs no copy in the main
// memory. The owner marks it after it was made and before it is filled. When the graphics card is lost, the content is gone: after the reset the owner
// throws the buffers away for which isBufferLost says yes. Drivers that do not know the mark keep their copy.
#pragma once

#include <d3d8.h>

namespace Definitive
{
namespace Graphics
{

inline constexpr GUID kBufferWithoutCopy = { 0x3f5b7c02, 0x91d4, 0x4e8a, { 0xb6, 0x27, 0x0c, 0xe5, 0x48, 0x9f, 0x13, 0x7d } };
inline constexpr DWORD kBufferKept = 1u;
inline constexpr DWORD kBufferLost = 2u;

template <class Buffer>
void markBufferWithoutCopy(Buffer *buffer)
{
	const DWORD state = kBufferKept;
	if (buffer)
	{
		buffer->SetPrivateData(kBufferWithoutCopy, &state, sizeof(state), 0u);
	}
}

template <class Buffer>
bool isBufferLost(Buffer *buffer)
{
	DWORD state = 0u;
	DWORD size = sizeof(state);
	return buffer && SUCCEEDED(buffer->GetPrivateData(kBufferWithoutCopy, &state, &size)) && state == kBufferLost;
}

} // namespace Graphics
} // namespace Definitive
