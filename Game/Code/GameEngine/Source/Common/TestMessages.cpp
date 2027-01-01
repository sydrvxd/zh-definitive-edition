// Definitive Edition: messages that are too long for one packet, as they arrive when a map is sent to the others.
// Role "messages" of -lanSelfTest, no match and no second computer is needed.
// - files of all sizes around 64 and 128 KB have to come out exactly as they went in
// - damaged and invented messages have to be refused, without waiting for ever and without a crash
// - all other kinds of messages: chat comes out like it went in, bodies that are cut off or invented are never read beyond their end

#include "PreRTS.h"

#include <vector>

#include "GameNetwork/NetCommandList.h"
#include "GameNetwork/NetCommandMsg.h"
#include "GameNetwork/NetCommandRef.h"
#include "GameNetwork/NetCommandWrapperList.h"
#include "GameNetwork/NetPacket.h"
#include "GameNetwork/NetPacketStructs.h"
#include "GameNetwork/networkutil.h"

namespace
{
using Bytes = std::vector<UnsignedByte>;

UnsignedInt s_random = 1;
UnsignedInt draw(UnsignedInt limit) // the numbers of the match stay as they are
{
	s_random = s_random * 1664525u + 1013904223u;
	return (s_random >> 8) % limit;
}

Bytes makeContent(UnsignedInt length)
{
	Bytes content(length + 1); // never empty, so that there is always an address
	for (UnsignedByte& value : content)
		value = static_cast<UnsignedByte>(draw(256));
	return content;
}

/// Cuts the file into packets like the sender does.
std::vector<TransportMessage> sendFile(Bytes& content, UnsignedInt length)
{
	NetFileCommandMsg* message = newInstance(NetFileCommandMsg);
	message->setPlayerID(1);
	message->setID(GenerateNextCommandID());
	message->setPortableFilename("maps/test/test.map");
	message->setFileData(content.data(), length);
	NetCommandRef* ref = NEW_NETCOMMANDREF(message);
	ref->setRelay(6);
	message->detach();

	std::vector<TransportMessage> packets;
	NetCommandList* chunks = NetPacket::ConstructBigCommandList(ref);
	for (NetCommandRef* chunk = chunks->getFirstMessage(); chunk != nullptr; chunk = chunk->getNext())
	{
		NetPacket packet;
		packet.addCommand(chunk);
		TransportMessage sent = {};
		sent.length = packet.getLength();
		memcpy(sent.data, packet.getData(), sent.length);
		packets.push_back(sent);
	}
	chunks->reset();
	deleteInstance(chunks);
	deleteInstance(ref);
	return packets;
}

void receive(NetCommandWrapperList* wrappers, TransportMessage& packet)
{
	NetPacket received(packet);
	NetCommandList* list = received.getCommandList();
	for (NetCommandRef* ref = list->getFirstMessage(); ref != nullptr; ref = ref->getNext())
	{
		if (ref->getCommand()->getNetCommandType() == NETCOMMANDTYPE_WRAPPER)
			wrappers->processWrapper(ref);
	}
	list->reset();
	deleteInstance(list);
}

/// How many files have come out and whether they are all like the content.
Int takeFiles(NetCommandWrapperList* wrappers, const Bytes& content, UnsignedInt length, bool& same)
{
	Int count = 0;
	NetCommandList* ready = wrappers->getReadyCommands();
	for (NetCommandRef* ref = ready->getFirstMessage(); ref != nullptr; ref = ref->getNext())
	{
		if (ref->getCommand()->getNetCommandType() != NETCOMMANDTYPE_FILE)
			continue;
		const NetFileCommandMsg* file = static_cast<const NetFileCommandMsg*>(ref->getCommand());
		++count;
		same = same && file->getFileLength() == length && ref->getRelay() == 6 && memcmp(file->getFileData(), content.data(), length) == 0;
	}
	ready->reset();
	deleteInstance(ready);
	return count;
}

/// Memory that ends where nothing may be read any more, so that one byte too many is a crash and not only a wrong number.
class EdgeMemory
{
public:
	EdgeMemory()
	{
#ifdef _WIN32
		m_start = static_cast<UnsignedByte*>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		DWORD before = 0;
		VirtualProtect(m_start + 4096, 4096, PAGE_NOACCESS, &before);
#else
		m_start = new UnsignedByte[4096];
#endif
	}
	~EdgeMemory()
	{
#ifdef _WIN32
		VirtualFree(m_start, 0, MEM_RELEASE);
#else
		delete[] m_start;
#endif
	}
	UnsignedByte* put(const Bytes& content)
	{
		UnsignedByte* at = m_start + 4096 - content.size();
		if (!content.empty())
			memcpy(at, content.data(), content.size());
		return at;
	}

private:
	UnsignedByte* m_start;
};

Bytes makeCommand(UnsignedByte kind, UnsignedByte player, const Bytes& body)
{
	Bytes command = { NetPacketFieldTypes::CommandType, kind, NetPacketFieldTypes::PlayerId, player, NetPacketFieldTypes::CommandId, 7, 0, NetPacketFieldTypes::Data };
	command.insert(command.end(), body.begin(), body.end());
	return command;
}

/// Bodies of all kinds, most of them wrong. Also what looks right for chat and commands of the match, but is cut off.
void testKinds(FILE* log)
{
	EdgeMemory memory;
	Int taken = 0, refused = 0;
	for (Int round = 0; round < 200000; ++round)
	{
		const UnsignedByte kind = static_cast<UnsignedByte>(draw(NETCOMMANDTYPE_DISCONNECTEND + 3));
		Bytes body(draw(3) == 0 ? draw(300) : draw(12));
		for (UnsignedByte& value : body)
			value = static_cast<UnsignedByte>(draw(2) == 0 ? draw(256) : draw(12));
		if (kind == NETCOMMANDTYPE_GAMECOMMAND && body.size() > sizeof(GameMessage::Type) && draw(4) != 0)
			body[sizeof(GameMessage::Type)] = static_cast<UnsignedByte>(draw(4));
		Bytes command = makeCommand(kind, static_cast<UnsignedByte>(draw(9)), body);
		if (draw(8) == 0)
			command.resize(draw(static_cast<UnsignedInt>(command.size())));

		NetCommandRef* ref = NetPacket::ConstructNetCommandMsgFromRawData(memory.put(command), static_cast<UnsignedInt>(command.size()));
		(ref != nullptr ? taken : refused)++;
		deleteInstance(ref);

		// The same in a packet, twice and with a repetition behind it
		TransportMessage sent = {};
		const size_t half = command.size();
		if (half * 2 + 3 <= MAX_PACKET_SIZE)
		{
			memcpy(sent.data, command.data(), half);
			memcpy(sent.data + half, command.data(), half);
			const UnsignedByte repeat[3] = { NetPacketFieldTypes::CommandType, static_cast<UnsignedByte>(draw(NETCOMMANDTYPE_DISCONNECTEND)), 'Z' };
			memcpy(sent.data + half * 2, draw(2) == 0 ? repeat : repeat + 2, draw(2) == 0 ? 3 : 1);
			sent.length = static_cast<Int>(half * 2 + 3);
			NetPacket packet(sent);
			NetCommandList* list = packet.getCommandList();
			list->reset();
			deleteInstance(list);
		}
	}
	fprintf(log, "MESSAGES invented: refused=%d taken=%d\n", refused, taken);
}

/// Chat of every length, alone and cut off by one byte
Int testChat(FILE* log)
{
	EdgeMemory memory;
	Int wrong = 0;
	for (Int length = 0; length < 200; ++length)
	{
		Bytes body(1, static_cast<UnsignedByte>(length));
		std::vector<WideChar> text;
		for (Int i = 0; i < length; ++i)
		{
			const UnsignedShort letter = static_cast<UnsignedShort>(32 + draw(900));
			text.push_back(letter);
			body.push_back(static_cast<UnsignedByte>(letter & 255));
			body.push_back(static_cast<UnsignedByte>(letter >> 8));
		}
		text.push_back(0);
		for (Int i = 0; i < 4; ++i)
			body.push_back(static_cast<UnsignedByte>(i + 1));
		Bytes command = makeCommand(NETCOMMANDTYPE_CHAT, 3, body);
		NetCommandRef* ref = NetPacket::ConstructNetCommandMsgFromRawData(memory.put(command), static_cast<UnsignedInt>(command.size()));
		const Bool same = ref != nullptr && ref->getCommand()->getPlayerID() == 3 &&
			static_cast<NetChatCommandMsg*>(ref->getCommand())->getText().compare(text.data()) == 0 && static_cast<NetChatCommandMsg*>(ref->getCommand())->getPlayerMask() == 0x04030201;
		deleteInstance(ref);
		command.pop_back();
		ref = NetPacket::ConstructNetCommandMsgFromRawData(memory.put(command), static_cast<UnsignedInt>(command.size()));
		if (!same || ref != nullptr)
			++wrong;
		deleteInstance(ref);
	}
	fprintf(log, "MESSAGES chat: wrong=%d\n", wrong);
	return wrong;
}
}

/// Writes the results into the file, true if everything is right.
bool TestMessages_run(FILE* log)
{
	std::vector<UnsignedInt> lengths = { 0, 1, 600, 5000, 1000000 };
	for (UnsignedInt around : { 65536u, 131072u })
	{
		for (UnsignedInt length = around - 80; length <= around + 8; ++length)
			lengths.push_back(length);
	}
	Int wrong = 0;
	for (UnsignedInt length : lengths)
	{
		Bytes content = makeContent(length);
		std::vector<TransportMessage> packets = sendFile(content, length);
		NetCommandWrapperList* wrappers = newInstance(NetCommandWrapperList);
		wrappers->init();
		for (size_t i = packets.size(); i-- > 0;) // the last one first, the order is not certain in a network
			receive(wrappers, packets[i]);
		bool same = true;
		if (takeFiles(wrappers, content, length, same) != 1 || !same)
		{
			++wrong;
			fprintf(log, "MESSAGES file of %u bytes is wrong\n", length);
		}
		deleteInstance(wrappers);
	}
	fprintf(log, "MESSAGES files=%d wrong=%d\n", static_cast<Int>(lengths.size()), wrong);

	// The head of the first packet and the head of the file behind it are changed, there are all the sizes and numbers.
	Int refused = 0, taken = 0;
	for (Int round = 0; round < 20000; ++round)
	{
		const UnsignedInt length = draw(700);
		Bytes content = makeContent(length);
		std::vector<TransportMessage> packets = sendFile(content, length);
		TransportMessage& first = packets.front();
		for (UnsignedInt changes = 1 + draw(3); changes > 0; --changes)
		{
			// Not the kinds of the commands: the other ones have readers of their own.
			UnsignedInt place = draw(first.length < 75 ? first.length : 75);
			if (first.data[place] == NETCOMMANDTYPE_WRAPPER || first.data[place] == NETCOMMANDTYPE_FILE)
				continue;
			if (place > 0 && first.data[place - 1] == 'T')
				continue;
			first.data[place] = draw(3) == 0 ? 0xFF : static_cast<UnsignedByte>(draw(256));
		}
		NetCommandWrapperList* wrappers = newInstance(NetCommandWrapperList);
		wrappers->init();
		for (TransportMessage& packet : packets)
			receive(wrappers, packet);
		bool same = true;
		(takeFiles(wrappers, content, length, same) == 0 ? refused : taken)++;
		deleteInstance(wrappers);
	}
	fprintf(log, "MESSAGES damaged: refused=%d taken=%d\n", refused, taken);
	wrong += testChat(log);
	testKinds(log);
	return wrong == 0;
}
