// Definitive Edition: keeps compiled shaders on the disk, see D3D11ShaderCache.h.

#include "D3D11ShaderCache.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{
namespace
{

constexpr char kMagic[8] = { 'Z', 'H', 'S', 'H', 'A', 'D', '0', '1' };
constexpr uint64_t kMaxCodeBytes = 4u * 1024u * 1024u;
constexpr size_t kMaxFiles = 600u; // one version of the game has less than a hundred

struct Header
{
	char magic[8];
	uint64_t key;
	uint64_t size;
	uint64_t check;
};

uint64_t checksum(const uint8_t *data, size_t size)
{
	uint64_t h = 14695981039346656037ull;
	for (size_t i = 0u; i < size; ++i)
	{
		h = (h ^ data[i]) * 1099511628211ull;
	}
	return h;
}

std::wstring environment(const wchar_t *name)
{
	wchar_t value[1024];
	const DWORD length = GetEnvironmentVariableW(name, value, 1024u);
	return length > 0u && length < 1024u ? std::wstring(value, length) : std::wstring();
}

// Not among the documents of the user, because this folder can be deleted at any time. Tests have their own.
std::filesystem::path findFolder()
{
	const std::wstring test = environment(L"DEFINITIVE_USER_DATA");
	if (!test.empty())
	{
		return std::filesystem::path(test) / L"Shaders";
	}
	const std::wstring local = environment(L"LOCALAPPDATA");
	return local.empty() ? std::filesystem::path() : std::filesystem::path(local) / L"ZH Definitive Edition" / L"Shaders";
}

const std::filesystem::path &folder()
{
	static const std::filesystem::path found = findFolder();
	return found;
}

std::filesystem::path fileOf(uint64_t key)
{
	wchar_t name[32];
	std::swprintf(name, 32u, L"%016llx.dxbc", static_cast<unsigned long long>(key));
	return folder() / name;
}

// Makes the folder, and empties it when many versions of the game have left their shaders there.
bool prepareFolder()
{
	std::error_code error;
	std::filesystem::create_directories(folder(), error);
	if (!std::filesystem::is_directory(folder(), error))
	{
		return false;
	}
	std::vector<std::filesystem::path> files;
	for (std::filesystem::directory_iterator it(folder(), error), end; !error && it != end; it.increment(error))
	{
		const std::filesystem::path extension = it->path().extension();
		if (extension == L".dxbc" || extension == L".tmp")
		{
			files.push_back(it->path());
		}
	}
	if (files.size() > kMaxFiles)
	{
		for (const std::filesystem::path &file : files)
		{
			std::filesystem::remove(file, error);
		}
	}
	return true;
}

} // namespace

bool loadCompiledShader(uint64_t key, std::vector<uint8_t> &code)
{
	if (folder().empty())
	{
		return false;
	}
	std::ifstream file(fileOf(key), std::ios::binary);
	Header header = {};
	if (!file || !file.read(reinterpret_cast<char *>(&header), sizeof(header)) || std::memcmp(header.magic, kMagic, sizeof(kMagic)) != 0 ||
		header.key != key || header.size == 0u || header.size > kMaxCodeBytes)
	{
		return false;
	}
	std::vector<uint8_t> read(static_cast<size_t>(header.size));
	if (!file.read(reinterpret_cast<char *>(read.data()), static_cast<std::streamsize>(read.size())) || checksum(read.data(), read.size()) != header.check)
	{
		return false;
	}
	code.swap(read);
	return true;
}

void saveCompiledShader(uint64_t key, const std::vector<uint8_t> &code)
{
	if (folder().empty() || code.empty() || code.size() > kMaxCodeBytes)
	{
		return;
	}
	static const bool isReady = prepareFolder();
	if (!isReady)
	{
		return;
	}
	Header header = {};
	std::memcpy(header.magic, kMagic, sizeof(kMagic));
	header.key = key;
	header.size = code.size();
	header.check = checksum(code.data(), code.size());

	// Another running game never sees half a file: it gets its name when it is complete.
	const std::filesystem::path target = fileOf(key);
	std::filesystem::path unfinished = target;
	unfinished += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
	std::error_code error;
	bool isWritten = false;
	{
		std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char *>(&header), sizeof(header));
		file.write(reinterpret_cast<const char *>(code.data()), static_cast<std::streamsize>(code.size()));
		file.close();
		isWritten = !file.fail();
	}
	if (isWritten)
	{
		std::filesystem::rename(unfinished, target, error);
	}
	if (!isWritten || error)
	{
		std::filesystem::remove(unfinished, error);
	}
}

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
