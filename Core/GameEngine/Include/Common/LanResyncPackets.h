// Definitive Edition: The packets of the repair of a match, see LanResync.h.
// Nothing here needs a running game, so that broken and hostile packets can be tested alone (Tests/Google/Core/GameEngine/Common/LanResyncPacketsTest.cpp).
#pragma once

#include "Lib/BaseType.h"
#include <vector>

namespace LanResync
{
const UnsignedInt MAGIC = 0x364E5953;
const UnsignedInt CHUNK = 384; // fits into one packet together with all headers
const UnsignedInt MAX_STATE = 64 * 1024 * 1024;

enum Kind { KIND_DATA = 1, KIND_LOADED = 2 };

struct Header
{
	UnsignedInt magic, kind, frame, total, offset, value;
};

struct Packet
{
	Header header;
	const UnsignedByte* data;
	UnsignedInt size;
};

/// Values that are not a part of a saved game. The checksum covers them too.
struct Extra
{
	UnsignedInt seed, defeated, victorious, endFrame;
};

UnsignedInt checksum(const UnsignedByte* data, size_t size, UnsignedInt begin = 2166136261u);

std::vector<UnsignedByte> writePacket(UnsignedInt kind, UnsignedInt frame, UnsignedInt total, UnsignedInt offset, UnsignedInt value, const UnsignedByte* data, UnsignedInt size);
bool readPacket(const UnsignedByte* message, UnsignedInt length, Packet& packet); ///< false: this is no packet of the repair

/// Compresses the state. The result is what gets sent.
bool pack(std::vector<UnsignedByte>& blob, const std::vector<UnsignedByte>& raw, const Extra& extra);
/// Trusts nothing in the blob. false: it is damaged, raw and extra are not usable then
bool unpack(std::vector<UnsignedByte>& raw, Extra& extra, const std::vector<UnsignedByte>& blob);

/// The state of one other player, on its way to this computer in many packets and in any order.
class Incoming
{
public:
	void reset();
	bool add(const Packet& packet); ///< false: the packet does not fit and was ignored
	bool isComplete(UnsignedInt frame) const { return m_frame == frame && m_missing == 0 && !m_data.empty(); }
	UnsignedInt getFrame() const { return m_frame; }
	const std::vector<UnsignedByte>& getData() const { return m_data; }

private:
	UnsignedInt m_frame = 0, m_missing = 0;
	std::vector<UnsignedByte> m_data;
	std::vector<UnsignedByte> m_have;
};

/// What another player reported: which players have loaded the state of this frame and the checksum afterwards.
struct Loaded
{
	UnsignedInt frame = 0, mask = 0, value = 0;
	void add(const Packet& packet);
};

/// Packets for a logic frame that is far away from the own one can only be damaged or hostile. They would block the real ones.
bool isPlausibleFrame(UnsignedInt frame, UnsignedInt ownFrame, UnsignedInt maxFramesAhead);
}
