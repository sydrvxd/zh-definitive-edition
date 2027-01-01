// Definitive Edition: broken and hostile packets of the repair of a match, see LanResyncPackets.h
#include <gtest/gtest.h>
#include <algorithm>
#include <random>
#include <vector>

#include "Common/LanResyncPackets.h"
#include "Compression.h"

namespace
{
using Bytes = std::vector<UnsignedByte>;

Bytes makeState(size_t size, unsigned seed = 1)
{
	std::mt19937 random(seed);
	Bytes raw(size);
	for (size_t i = 0; i < size; ++i)
		raw[i] = (UnsignedByte)(random() % 7 ? i / 50 : random());
	return raw;
}

const LanResync::Extra EXTRA = { 0xDEADBEEF, 5, 2, 12345 };

struct Message
{
	Bytes bytes;
	LanResync::Packet packet;
	Message(UnsignedInt kind, UnsignedInt frame, UnsignedInt total, UnsignedInt offset, UnsignedInt value, const Bytes& data = Bytes())
		: bytes(LanResync::writePacket(kind, frame, total, offset, value, data.data(), (UnsignedInt)data.size()))
	{
		EXPECT_TRUE(LanResync::readPacket(bytes.data(), (UnsignedInt)bytes.size(), packet));
	}
};

std::vector<Message> split(const Bytes& blob, UnsignedInt frame)
{
	std::vector<Message> messages;
	for (UnsignedInt offset = 0; offset < blob.size(); offset += LanResync::CHUNK)
		messages.emplace_back(LanResync::KIND_DATA, frame, (UnsignedInt)blob.size(), offset, 0,
			Bytes(blob.begin() + offset, blob.begin() + std::min<size_t>(blob.size(), offset + LanResync::CHUNK)));
	for (Message& message : messages) // the vector moved the bytes
		LanResync::readPacket(message.bytes.data(), (UnsignedInt)message.bytes.size(), message.packet);
	return messages;
}
}

TEST(LanResyncPackets, PacketKeepsAllValues)
{
	const Bytes data = { 1, 2, 3 };
	const Message message(LanResync::KIND_DATA, 7, 1000, 384, 99, data);
	EXPECT_EQ(message.packet.header.kind, 1u);
	EXPECT_EQ(message.packet.header.frame, 7u);
	EXPECT_EQ(message.packet.header.total, 1000u);
	EXPECT_EQ(message.packet.header.offset, 384u);
	EXPECT_EQ(message.packet.header.value, 99u);
	EXPECT_EQ(Bytes(message.packet.data, message.packet.data + message.packet.size), data);
}

TEST(LanResyncPackets, ShortOrForeignMessagesAreNoPackets)
{
	LanResync::Packet packet;
	Bytes good = LanResync::writePacket(LanResync::KIND_LOADED, 7, 1, 0, 2, nullptr, 0);
	EXPECT_FALSE(LanResync::readPacket(nullptr, 100, packet));
	for (UnsignedInt length = 0; length < good.size(); ++length)
		EXPECT_FALSE(LanResync::readPacket(good.data(), length, packet)) << length;
	EXPECT_TRUE(LanResync::readPacket(good.data(), (UnsignedInt)good.size(), packet));
	EXPECT_EQ(packet.size, 0u);
	good[0] ^= 1;
	EXPECT_FALSE(LanResync::readPacket(good.data(), (UnsignedInt)good.size(), packet));
}

TEST(LanResyncPackets, StateSurvivesPackingForAllSizes)
{
	for (size_t size : { 1, 2, 383, 384, 385, 5000, 3000000 })
	{
		const Bytes raw = makeState(size);
		Bytes blob, result;
		LanResync::Extra extra = {};
		ASSERT_TRUE(LanResync::pack(blob, raw, EXTRA)) << size;
		ASSERT_TRUE(LanResync::unpack(result, extra, blob)) << size;
		EXPECT_TRUE(result == raw) << size;
		EXPECT_EQ(extra.seed, EXTRA.seed);
		EXPECT_EQ(extra.defeated, EXTRA.defeated);
		EXPECT_EQ(extra.victorious, EXTRA.victorious);
		EXPECT_EQ(extra.endFrame, EXTRA.endFrame);
	}
}

TEST(LanResyncPackets, NothingAndTooMuchCannotBePacked)
{
	Bytes blob;
	EXPECT_FALSE(LanResync::pack(blob, Bytes(), EXTRA));
	EXPECT_FALSE(LanResync::pack(blob, Bytes(LanResync::MAX_STATE + 1), EXTRA));
	EXPECT_TRUE(blob.empty());
}

TEST(LanResyncPackets, EveryChangedByteIsNoticed)
{
	Bytes blob, result;
	LanResync::Extra extra;
	ASSERT_TRUE(LanResync::pack(blob, makeState(4000), EXTRA));
	for (size_t i = 0; i < blob.size(); ++i)
	{
		Bytes broken = blob;
		broken[i] ^= 0x10;
		EXPECT_FALSE(LanResync::unpack(result, extra, broken)) << i;
	}
}

TEST(LanResyncPackets, ShortenedAndLongerStatesAreRefused)
{
	Bytes blob, result;
	LanResync::Extra extra;
	ASSERT_TRUE(LanResync::pack(blob, makeState(4000), EXTRA));
	for (size_t size = 0; size < blob.size(); ++size)
		EXPECT_FALSE(LanResync::unpack(result, extra, Bytes(blob.begin(), blob.begin() + size))) << size;
	blob.push_back(0);
	EXPECT_FALSE(LanResync::unpack(result, extra, blob));
}

// Whoever wants to do harm can calculate a right checksum, so the content must be checked as well.
TEST(LanResyncPackets, HostileStateWithRightChecksumDoesNotHarm)
{
	Bytes blob;
	ASSERT_TRUE(LanResync::pack(blob, makeState(4000), EXTRA));
	const size_t content = 6 * sizeof(UnsignedInt);
	const auto isRefused = [](Bytes hostile) {
		const UnsignedInt sum = LanResync::checksum(&hostile[4], hostile.size() - 4);
		memcpy(&hostile[0], &sum, sizeof(sum));
		Bytes result;
		LanResync::Extra extra;
		return !LanResync::unpack(result, extra, hostile);
	};
	ASSERT_FALSE(isRefused(blob)); // the test itself calculates the checksum in the right way
	const auto withSizes = [&](UnsignedInt inFront, UnsignedInt inContent) {
		Bytes hostile = blob;
		memcpy(&hostile[4], &inFront, 4);
		memcpy(&hostile[content + 4], &inContent, 4);
		return hostile;
	};
	for (UnsignedInt size : { 0u, 1u, 3999u, 4001u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, LanResync::MAX_STATE + 1 })
	{
		EXPECT_TRUE(isRefused(withSizes(size, size))) << size;
		EXPECT_TRUE(isRefused(withSizes(4000, size))) << size;
		EXPECT_TRUE(isRefused(withSizes(size, 4000))) << size;
	}
	for (const char* kind : { "EAB", "EAH", "EAR", "NOX", "ZL9", "???" }) // decoders that were not made for hostile data
	{
		Bytes hostile = blob;
		memcpy(&hostile[content], kind, 4);
		EXPECT_TRUE(isRefused(hostile)) << kind;
	}
	std::mt19937 random(3);
	for (int round = 0; round < 3000; ++round)
	{
		Bytes hostile = blob;
		for (int i = 0; i < 4; ++i)
			hostile[content + 8 + random() % (hostile.size() - content - 8)] = (UnsignedByte)random();
		Bytes result;
		LanResync::Extra extra;
		const UnsignedInt sum = LanResync::checksum(&hostile[4], hostile.size() - 4);
		memcpy(&hostile[0], &sum, sizeof(sum));
		if (LanResync::unpack(result, extra, hostile))
			EXPECT_EQ(result.size(), 4000u); // whatever it is now, it stays inside of its memory
	}
}

TEST(LanResyncPackets, PacketsMayArriveInAnyOrderAndTwice)
{
	Bytes blob, raw;
	LanResync::Extra extra;
	const Bytes state = makeState(100000);
	ASSERT_TRUE(LanResync::pack(blob, state, EXTRA));
	std::vector<Message> messages = split(blob, 1506);
	ASSERT_GT(messages.size(), 20u);
	std::vector<size_t> order;
	for (size_t i = 0; i < messages.size(); ++i)
		order.insert(order.end(), { i, i });
	std::shuffle(order.begin(), order.end(), std::mt19937(5));
	LanResync::Incoming in;
	std::vector<bool> seen(messages.size());
	size_t numSeen = 0;
	for (size_t i : order)
	{
		EXPECT_EQ(in.isComplete(1506), numSeen == messages.size());
		EXPECT_TRUE(in.add(messages[i].packet));
		numSeen += !seen[i];
		seen[i] = true;
	}
	EXPECT_TRUE(in.isComplete(1506));
	EXPECT_FALSE(in.isComplete(1507));
	EXPECT_TRUE(in.getData() == blob);
	EXPECT_TRUE(LanResync::unpack(raw, extra, in.getData()));
	EXPECT_TRUE(raw == state);
	in.reset();
	EXPECT_FALSE(in.isComplete(1506));
	EXPECT_FALSE(in.isComplete(0));
}

TEST(LanResyncPackets, PacketsThatDoNotFitAreIgnored)
{
	const Bytes blob = makeState(1000), full(384, 7);
	std::vector<Message> messages = split(blob, 100);
	ASSERT_EQ(messages.size(), 3u);
	LanResync::Incoming in;
	EXPECT_FALSE(in.isComplete(0));
	EXPECT_TRUE(in.add(messages[0].packet));
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 99, 1000, 384, 0, full).packet)) << "older";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1001, 384, 0, full).packet)) << "other total size";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 383, 0, full).packet)) << "crooked offset";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 768, 0, full).packet)) << "last part too long";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 384, 0, Bytes(383)).packet)) << "part too short";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 384, 0).packet)) << "part without data";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 1152, 0, full).packet)) << "behind the end";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 100, 1000, 0xFFFFFF00u, 0, full).packet)) << "far behind the end";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_LOADED, 100, 1000, 384, 0, full).packet)) << "other kind";
	EXPECT_FALSE(in.add(Message(77, 100, 1000, 384, 0, full).packet)) << "unknown kind";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 101, 0, 0, 0).packet)) << "nothing";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 101, LanResync::MAX_STATE + 1, 0, 0, full).packet)) << "too much";
	EXPECT_FALSE(in.add(Message(LanResync::KIND_DATA, 0, 1000, 0, 0, full).packet)) << "frame 0";
	EXPECT_TRUE(in.add(messages[2].packet));
	EXPECT_TRUE(in.add(messages[1].packet));
	EXPECT_TRUE(in.isComplete(100));
	EXPECT_TRUE(in.getData() == blob);
}

TEST(LanResyncPackets, NextRepairStartsFromTheBeginning)
{
	const Bytes first = makeState(1000, 1), second = makeState(900, 2);
	LanResync::Incoming in;
	const std::vector<Message> a = split(first, 100), b = split(second, 300);
	EXPECT_TRUE(in.add(a[0].packet));
	EXPECT_TRUE(in.add(a[1].packet));
	EXPECT_TRUE(in.add(b[2].packet)); // the first repair was never finished
	EXPECT_FALSE(in.add(a[2].packet));
	EXPECT_TRUE(in.add(b[1].packet));
	EXPECT_FALSE(in.isComplete(300));
	EXPECT_TRUE(in.add(b[0].packet));
	EXPECT_FALSE(in.isComplete(100));
	EXPECT_TRUE(in.isComplete(300));
	EXPECT_TRUE(in.getData() == second);
}

TEST(LanResyncPackets, ReportsOfLoadedStatesAreCollected)
{
	LanResync::Loaded other;
	other.add(Message(LanResync::KIND_LOADED, 100, 1, 0, 0).packet);
	other.add(Message(LanResync::KIND_LOADED, 100, 4, 0, 0xABCD).packet);
	other.add(Message(LanResync::KIND_LOADED, 100, 2, 0, 0).packet);
	EXPECT_EQ(other.mask, 7u);
	EXPECT_EQ(other.value, 0xABCDu);
	other.add(Message(LanResync::KIND_LOADED, 99, 8, 0, 1).packet);
	other.add(Message(LanResync::KIND_DATA, 100, 8, 0, 1).packet);
	EXPECT_EQ(other.mask, 7u);
	EXPECT_EQ(other.value, 0xABCDu);
	other.add(Message(LanResync::KIND_LOADED, 200, 8, 0, 0).packet);
	EXPECT_EQ(other.frame, 200u);
	EXPECT_EQ(other.mask, 8u);
	EXPECT_EQ(other.value, 0u);
}

// A packet from the far future would make a computer refuse all real packets of that player.
TEST(LanResyncPackets, FramesFarAwayAreNotPlausible)
{
	EXPECT_TRUE(LanResync::isPlausibleFrame(1506, 1506, 128));
	EXPECT_TRUE(LanResync::isPlausibleFrame(1506, 1490, 128));
	EXPECT_TRUE(LanResync::isPlausibleFrame(1506, 1600, 128));
	EXPECT_TRUE(LanResync::isPlausibleFrame(5, 0, 128));
	EXPECT_FALSE(LanResync::isPlausibleFrame(1700, 1506, 128));
	EXPECT_FALSE(LanResync::isPlausibleFrame(1300, 1506, 128));
	EXPECT_FALSE(LanResync::isPlausibleFrame(0, 5, 128));
	EXPECT_FALSE(LanResync::isPlausibleFrame(0xFFFFFFFFu, 1506, 128));
	EXPECT_FALSE(LanResync::isPlausibleFrame(0xFFFFFFFFu, 5, 128));
}
