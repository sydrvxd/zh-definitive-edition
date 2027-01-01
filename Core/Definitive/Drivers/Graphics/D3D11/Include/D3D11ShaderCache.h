// Definitive Edition: keeps compiled shaders on the disk.
//
// Compiling takes two and a half seconds, most of it in the first two pictures of a match. The result only depends on the source, so it is stored
// under the number of the source and every later start reads it. Without the folder, or with a damaged file, the shader is compiled as before.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

bool loadCompiledShader(uint64_t key, std::vector<uint8_t> &code);
void saveCompiledShader(uint64_t key, const std::vector<uint8_t> &code);

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
