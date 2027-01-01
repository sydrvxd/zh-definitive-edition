// Definitive Edition: The packets of the repair of a match, see LanResyncPackets.h

#include "PreRTS.h"

#include "Common/LanResyncPackets.h"
#include "Compression.h"

#include <algorithm>

namespace LanResync
{
namespace
{
struct BlobHeader // in front of the compressed state
{
	UnsignedInt checksum, rawSize; // the checksum covers everything behind it
	Extra extra;
};
}

UnsignedInt checksum(const UnsignedByte* data, size_t size, UnsignedInt begin)
{
	UnsignedInt sum = begin;
	for (size_t i = 0; i < size; ++i)
		sum = (sum ^ data[i]) * 16777619u;
	return sum;
}

std::vector<UnsignedByte> writePacket(UnsignedInt kind, UnsignedInt frame, UnsignedInt total, UnsignedInt offset, UnsignedInt value, const UnsignedByte* data, UnsignedInt size)
{
	const Header header = { MAGIC, kind, frame, total, offset, value };
	std::vector<UnsignedByte> message(sizeof(header) + size);
	memcpy(message.data(), &header, sizeof(header));
	if (size > 0)
		memcpy(message.data() + sizeof(header), data, size);
	return message;
}

bool readPacket(const UnsignedByte* message, UnsignedInt length, Packet& packet)
{
	if (message == nullptr || length < sizeof(Header))
		return false;
	memcpy(&packet.header, message, sizeof(Header));
	packet.data = message + sizeof(Header);
	packet.size = length - (UnsignedInt)sizeof(Header);
	return packet.header.magic == MAGIC;
}

bool pack(std::vector<UnsignedByte>& blob, const std::vector<UnsignedByte>& raw, const Extra& extra)
{
	blob.clear();
	if (raw.empty() || raw.size() > MAX_STATE)
		return false;
	const Int maxSize = CompressionManager::getMaxCompressedSize((Int)raw.size(), COMPRESSION_ZLIB1);
	blob.resize(sizeof(BlobHeader) + maxSize);
	const Int size = CompressionManager::compressData(COMPRESSION_ZLIB1, const_cast<UnsignedByte*>(raw.data()), (Int)raw.size(), &blob[sizeof(BlobHeader)], maxSize);
	if (size <= 0 || sizeof(BlobHeader) + size > MAX_STATE)
	{
		blob.clear();
		return false;
	}
	blob.resize(sizeof(BlobHeader) + size);
	BlobHeader header = { 0, (UnsignedInt)raw.size(), extra };
	memcpy(blob.data(), &header, sizeof(header));
	header.checksum = checksum(&blob[sizeof(header.checksum)], blob.size() - sizeof(header.checksum));
	memcpy(blob.data(), &header, sizeof(header));
	return true;
}

bool unpack(std::vector<UnsignedByte>& raw, Extra& extra, const std::vector<UnsignedByte>& blob)
{
	BlobHeader header;
	raw.clear();
	if (blob.size() <= sizeof(header) || blob.size() > MAX_STATE)
		return false;
	memcpy(&header, blob.data(), sizeof(header));
	if (header.rawSize == 0 || header.rawSize > MAX_STATE || checksum(&blob[sizeof(header.checksum)], blob.size() - sizeof(header.checksum)) != header.checksum)
		return false;
	void* packed = const_cast<UnsignedByte*>(&blob[sizeof(header)]);
	const Int packedSize = (Int)(blob.size() - sizeof(header));
	// The decoders of some of the other kinds do not know the size of the target, a hostile state could overwrite the memory with them.
	if (CompressionManager::getCompressionType(packed, packedSize) != COMPRESSION_ZLIB1 || CompressionManager::getUncompressedSize(packed, packedSize) != (Int)header.rawSize)
		return false;
	raw.resize(header.rawSize);
	if (CompressionManager::decompressData(packed, packedSize, raw.data(), (Int)raw.size()) != (Int)raw.size())
	{
		raw.clear();
		return false;
	}
	extra = header.extra;
	return true;
}

void Incoming::reset()
{
	m_frame = m_missing = 0;
	m_data.clear();
	m_have.clear();
}

bool Incoming::add(const Packet& packet)
{
	const Header& header = packet.header;
	if (header.kind != KIND_DATA || header.frame < m_frame || header.frame == 0 || header.total == 0 || header.total > MAX_STATE || header.offset % CHUNK != 0
		|| header.offset >= header.total || packet.size != std::min(CHUNK, header.total - header.offset))
		return false;
	if (header.frame > m_frame)
	{
		m_frame = header.frame;
		m_data.assign(header.total, 0);
		m_missing = (header.total + CHUNK - 1) / CHUNK;
		m_have.assign(m_missing, 0);
	}
	else if (header.total != m_data.size())
		return false; // a player sends only one state for a frame, a lost packet of it would never come again

	const UnsignedInt number = header.offset / CHUNK;
	if (!m_have[number])
	{
		m_have[number] = 1;
		--m_missing;
		memcpy(&m_data[header.offset], packet.data, packet.size);
	}
	return true;
}

void Loaded::add(const Packet& packet)
{
	const Header& header = packet.header;
	if (header.kind != KIND_LOADED || header.frame < frame)
		return;
	if (header.frame > frame)
		mask = value = 0;
	frame = header.frame;
	mask |= header.total;
	if (header.value != 0)
		value = header.value;
}

bool isPlausibleFrame(UnsignedInt frame, UnsignedInt ownFrame, UnsignedInt maxFramesAhead)
{
	return frame != 0 && frame + maxFramesAhead >= ownFrame && frame <= ownFrame + maxFramesAhead;
}
}
