// Definitive Edition: see PackChecksum.h.

#include "Common/PackChecksum.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <map>

namespace
{
constexpr uint32_t kMesh = 0u; // the kind of the pieces of a model that hold surfaces

struct Hash // FNV-1a
{
	uint64_t value = 14695981039346656037ull;
	void add(const char *data, size_t size)
	{
		for (size_t i = 0; i < size; ++i)
			value = (value ^ static_cast<unsigned char>(data[i])) * 1099511628211ull;
	}
};

uint32_t bigEndian(const unsigned char *b)
{
	return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
}

uint64_t hashModel(std::ifstream &pack, uint32_t offset, uint32_t size)
{
	Hash hash;
	std::vector<char> content;
	const uint64_t end = uint64_t(offset) + size;
	for (uint64_t at = offset; at + 8u <= end;)
	{
		uint32_t head[2]; // kind, size with a mark in the highest bit
		if (!pack.seekg(static_cast<std::streamoff>(at)) || !pack.read(reinterpret_cast<char *>(head), sizeof(head)))
			break;
		const uint32_t length = head[1] & 0x7fffffffu;
		if (at + 8u + length > end)
			break;
		if (head[0] != kMesh)
		{
			content.resize(length);
			if (length > 0u && !pack.read(content.data(), length))
				break;
			hash.add(reinterpret_cast<const char *>(head), sizeof(head));
			hash.add(content.data(), content.size());
		}
		at += 8u + length;
	}
	pack.clear();
	return hash.value;
}

unsigned int readPacks(const std::vector<std::string> &packs)
{
	std::map<std::string, uint64_t> models;
	for (const std::string &path : packs)
	{
		std::ifstream pack(path, std::ios::binary);
		unsigned char head[16];
		if (!pack || !pack.read(reinterpret_cast<char *>(head), sizeof(head)) || memcmp(head, "BIG", 3) != 0)
			continue;
		struct Entry { std::string name; uint32_t offset, size; };
		std::vector<Entry> entries;
		for (uint32_t i = 0, count = bigEndian(head + 8); i < count; ++i)
		{
			unsigned char place[8];
			Entry entry;
			if (!pack.read(reinterpret_cast<char *>(place), sizeof(place)) || !std::getline(pack, entry.name, '\0'))
				break;
			for (char &c : entry.name)
				c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
			entry.offset = bigEndian(place);
			entry.size = bigEndian(place + 4);
			if (entry.name.size() > 4 && entry.name.compare(entry.name.size() - 4, 4, ".w3d") == 0)
				entries.push_back(std::move(entry));
		}
		for (const Entry &entry : entries)
			models[entry.name] = hashModel(pack, entry.offset, entry.size);
	}
	if (models.empty())
		return 0u;
	Hash all;
	for (const auto &model : models)
	{
		all.add(model.first.c_str(), model.first.size() + 1);
		all.add(reinterpret_cast<const char *>(&model.second), sizeof(model.second));
	}
	const unsigned int result = static_cast<unsigned int>(all.value ^ (all.value >> 32));
	fprintf(stderr, "[Packs] %d models, checksum %08X\n", static_cast<int>(models.size()), result);
	return result != 0u ? result : 1u;
}

std::shared_future<unsigned int> s_checksum;
}

void startPackChecksum(std::vector<std::string> packs)
{
	s_checksum = std::async(std::launch::async, [packs = std::move(packs)] { return readPacks(packs); }).share();
}

unsigned int getPackChecksum()
{
	return s_checksum.valid() ? s_checksum.get() : 0u;
}
