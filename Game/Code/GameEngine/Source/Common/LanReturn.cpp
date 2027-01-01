// Definitive Edition: A player can return into the running LAN match, see LanReturn.h

#include "PreRTS.h"

#include "Common/LanReturn.h"
#include "Common/LanResync.h"
#include "Common/LanSelfTest.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Registry.h"
#include "GameClient/DisconnectMenu.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/LANInterfaceDevice.h"
#include "GameNetwork/NetCommandMsg.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/networkutil.h"
#include "GameNetwork/Transport.h"

#include <ctime>
#include <filesystem>
#include <random>

namespace
{
const char* const KEY_MESSAGE = "definitive-key";
const UnsignedInt KEY_MAGIC = 0x31594B5A;
const UnsignedInt KEY_SIZE = 16;
const UnsignedInt MAX_TICKET = 16 * 1024;
const Int TICKET_AGE = 15 * 60;       // seconds without a sign of life, after that the others cannot wait any more
const UnsignedInt MIN_LOADING = 30000; // milliseconds that a player who is loading the map gets at least ...
const UnsignedInt MAX_GRANTED = 120000; // ... but not more than this in addition

enum Kind { KIND_ASK = 1, KIND_ANSWER, KIND_BEGIN, KIND_BEGUN };
enum Phase { PHASE_SEARCH, PHASE_LOADING, PHASE_READY };
enum Answer { ANSWER_FREE, ANSWER_BUSY, ANSWER_GONE };

#pragma pack(push, 1)
struct Packet // all kinds have the same size
{
	UnsignedByte signature[4];
	UnsignedByte kind, from, to, state; // state: phase or answer
	UnsignedByte nonce[8], challenge[8]; // chosen by the player who comes back and by the one who answers
	UnsignedInt session, frame, seconds;
	UnsignedShort runAhead, frameRate;
	UnsignedByte router, roster, absent, returning;
	UnsignedInt address[MAX_SLOTS];
	UnsignedShort port[MAX_SLOTS];
	UnsignedByte mac[16];
};
#pragma pack(pop)
static_assert(sizeof(Packet) <= MAX_PACKET_SIZE, "has to fit into one packet");

struct Ticket // everything that is needed to come back
{
	Int slot = -1, rate = 0;
	AsciiString options;
	UnsignedInt humans = 0, ip[MAX_SLOTS] = {};
	UnsignedShort port[MAX_SLOTS] = {};
	UnicodeString name[MAX_SLOTS];
	time_t time = 0;
};

// ------------------------------------------------------------------------------------------------ the checksum of the packets
class Sha256
{
public:
	void add(const void* data, size_t size)
	{
		const UnsignedByte* bytes = static_cast<const UnsignedByte*>(data);
		for (size_t i = 0; i < size; ++i)
		{
			m_block[m_size++ % 64] = bytes[i];
			if (m_size % 64 == 0)
				mix();
		}
	}

	void finish(UnsignedByte (&result)[32])
	{
		const UnsignedInt64 bits = m_size * 8;
		const UnsignedByte one = 0x80, zero = 0;
		add(&one, 1);
		while (m_size % 64 != 56)
			add(&zero, 1);
		for (Int i = 7; i >= 0; --i)
		{
			const UnsignedByte part = (UnsignedByte)(bits >> (i * 8));
			add(&part, 1);
		}
		for (Int j = 0; j < 32; ++j)
			result[j] = (UnsignedByte)(m_state[j / 4] >> (24 - j % 4 * 8));
	}

private:
	typedef unsigned long long UnsignedInt64;
	UnsignedInt m_state[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	UnsignedByte m_block[64];
	UnsignedInt64 m_size = 0;

	static UnsignedInt turn(UnsignedInt x, Int n) { return x >> n | x << (32 - n); }

	void mix()
	{
		static const UnsignedInt k[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
		UnsignedInt w[64], s[8];
		for (Int i = 0; i < 16; ++i)
			w[i] = (UnsignedInt)m_block[i * 4] << 24 | m_block[i * 4 + 1] << 16 | m_block[i * 4 + 2] << 8 | m_block[i * 4 + 3];
		for (Int j = 16; j < 64; ++j)
			w[j] = w[j - 16] + (turn(w[j - 15], 7) ^ turn(w[j - 15], 18) ^ w[j - 15] >> 3) + w[j - 7] + (turn(w[j - 2], 17) ^ turn(w[j - 2], 19) ^ w[j - 2] >> 10);
		memcpy(s, m_state, sizeof(s));
		for (Int n = 0; n < 64; ++n)
		{
			const UnsignedInt a = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[n] + w[n];
			const UnsignedInt b = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
			memmove(s + 1, s, 7 * sizeof(s[0]));
			s[4] += a;
			s[0] = a + b;
		}
		for (Int m = 0; m < 8; ++m)
			m_state[m] += s[m];
	}
};

void makeMac(const UnsignedByte (&key)[KEY_SIZE], const void* data, size_t size, UnsignedByte (&mac)[32])
{
	UnsignedByte pad[64] = {};
	memcpy(pad, key, KEY_SIZE);
	for (Int i = 0; i < 64; ++i)
		pad[i] ^= 0x36;
	Sha256 inner;
	inner.add(pad, 64);
	inner.add(data, size);
	inner.finish(mac);
	for (Int j = 0; j < 64; ++j)
		pad[j] ^= 0x36 ^ 0x5C;
	Sha256 outer;
	outer.add(pad, 64);
	outer.add(mac, 32);
	outer.finish(mac);
}

bool isEqual(const UnsignedByte* a, const UnsignedByte* b, size_t size) // takes the same time for all wrong values
{
	UnsignedByte difference = 0;
	for (size_t i = 0; i < size; ++i)
		difference |= a[i] ^ b[i];
	return difference == 0;
}

void fillRandom(UnsignedByte* data, size_t size) // from the operating system, never from the random numbers of the match
{
	std::random_device random;
	for (size_t i = 0; i < size; ++i)
		data[i] = (UnsignedByte)random();
}

// ------------------------------------------------------------------------------------------------ values
bool s_hasMatch = false; // a LAN match with a ticket is prepared or running
Ticket s_ticket;
UnsignedByte s_key[MAX_SLOTS][KEY_SIZE], s_secret[KEY_SIZE];
UnsignedInt s_keyMask = 0, s_savedKeys = 0, s_savedAt = 0, s_session = 0;
UnsignedInt s_warned = 0; // wrong keys are reported once for every player

// The players who wait:
UnsignedInt s_extra = 240000; // milliseconds in addition to the minute of the original game
UnsignedInt s_waitEnded = 0, s_told = 0, s_toldBack = 0;
UnsignedInt s_missingTime[MAX_SLOTS], s_missingFrame[MAX_SLOTS]; // how long and in which frame a player was missing at last
UnsignedInt s_waitUsed[MAX_SLOTS], s_granted[MAX_SLOTS], s_askedAt[MAX_SLOTS], s_readyAt[MAX_SLOTS], s_answeredAt[MAX_SLOTS], s_readyAddress[MAX_SLOTS];
UnsignedShort s_readyPort[MAX_SLOTS];
UnsignedByte s_otherNonce[MAX_SLOTS][8];
UnsignedInt s_readySince = 0, s_waitUntilFrame = 0;
UnsignedInt s_leftBehindAt = 0; // the others are in a newer session
bool s_hasPending = false; // a new session of another player
Packet s_pending;
UnsignedInt s_pendingAddress = 0;
UnsignedShort s_pendingPort = 0;
NetworkRestart s_restart; // the session that this computer began
UnsignedInt s_unconfirmed = 0, s_returning = 0, s_beginSentAt = 0;

// The player who comes back:
enum Mode { MODE_NONE, MODE_SEARCHING, MODE_OFFERED, MODE_ACCEPTED, MODE_LOADING, MODE_READY, MODE_RECEIVING };
Mode s_mode = MODE_NONE;
UnsignedInt s_modeSince = 0, s_askSentAt = 0, s_searchSince = 0;
Transport* s_search = nullptr;
UnsignedInt s_searchIP = 0;
UnsignedByte s_nonce[8], s_challenge[MAX_SLOTS][8];
UnsignedInt s_challengeMask = 0, s_heardAt[MAX_SLOTS];
Answer s_answer[MAX_SLOTS];
Int s_place = 0; // 0: somewhere else, 1: main menu, 2: LAN lobby
UnsignedInt s_placeSince = 0;
bool s_isDeclined = false, s_wasPushed = false;

// Only for the self test:
bool s_isTest = false, s_isTestReturn = false, s_hasWrongKey = false;

UnsignedInt getNow() { return std::max<UnsignedInt>(timeGetTime(), 1); } // 0 stands for never
bool isWithin(UnsignedInt since, UnsignedInt time) { return since != 0 && timeGetTime() - since < time; }

const WideChar* choose(const WideChar* english, const WideChar* german)
{
	return GetRegistryLanguage().compareNoCase("german") == 0 ? german : english;
}

AsciiString getFolder() { return TheGlobalData->getPath_UserData(); }

AsciiString getTicketPath()
{
	if (s_isTest && getenv("DEFINITIVE_USER_DATA") == nullptr) // a test must not touch the folder of the user
		return AsciiString::TheEmptyString;
	AsciiString path = getFolder();
	path.concat("Return.txt");
	return path;
}

void note(const char* format, ...) // for the search of errors, together with the repairs
{
	char text[256];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	text[sizeof(text) - 1] = 0;
	LanSelfTest_log(text);
	if (s_isTest || LanSelfTest_isActive())
		return;
	AsciiString path = getFolder();
	path.concat("Repairs.txt");
	if (FILE* file = fopen(path.str(), "a"))
	{
		const time_t now = time(nullptr);
		char when[32] = "";
		strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime(&now));
		fprintf(file, "%s %s\n", when, text);
		fclose(file);
	}
}

UnicodeString getName(Int slot)
{
	return s_ticket.name[slot].isEmpty() ? UnicodeString(L"?") : s_ticket.name[slot];
}

void setMode(Mode mode)
{
	s_mode = mode;
	s_modeSince = getNow();
	s_askSentAt = 0;
}

bool isReturning() { return s_mode >= MODE_LOADING; }
bool isInMatch() { return s_hasMatch && TheNetwork != nullptr && TheGameLogic->getGameMode() == GAME_LAN; }
bool isComingBack(Int slot) { return isWithin(s_askedAt[slot], 15000); }
bool isLeftBehind() { return isWithin(s_leftBehindAt, 5000); }

// ------------------------------------------------------------------------------------------------ the file
std::string toHex(const UnsignedByte* data, size_t size)
{
	std::string text;
	for (size_t i = 0; i < size; ++i)
	{
		text += "0123456789abcdef"[data[i] >> 4];
		text += "0123456789abcdef"[data[i] & 15];
	}
	return text;
}

bool fromHex(const std::string& text, std::vector<UnsignedByte>& data)
{
	if (text.size() % 2 != 0)
		return false;
	data.clear();
	for (size_t i = 0; i < text.size(); i += 2)
	{
		Int value = 0;
		for (size_t j = i; j < i + 2; ++j)
		{
			const char c = text[j];
			if (c >= '0' && c <= '9')
				value = value * 16 + c - '0';
			else if (c >= 'a' && c <= 'f')
				value = value * 16 + c - 'a' + 10;
			else
				return false;
		}
		data.push_back((UnsignedByte)value);
	}
	return true;
}

void deleteTicket()
{
	if (!getTicketPath().isEmpty())
		remove(getTicketPath().str());
}

void saveTicket()
{
	s_savedAt = getNow();
	s_savedKeys = s_keyMask;
	const AsciiString path = getTicketPath();
	if (path.isEmpty())
		return;
	AsciiString temporary = path;
	temporary.concat(".new"); // a crash while writing must not destroy the old one
	FILE* file = fopen(temporary.str(), "wb");
	if (file == nullptr)
		return;
	fprintf(file, "ZH Definitive Edition return 1\ntime %lld\nversion %08x %08x\nslot %d\nrate %d\n", (long long)time(nullptr), TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC, s_ticket.slot, s_ticket.rate);
	fprintf(file, "options %s\n", toHex((const UnsignedByte*)s_ticket.options.str(), s_ticket.options.getLength()).c_str());
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (!(s_ticket.humans & (1u << slot)))
			continue;
		std::vector<UnsignedByte> name;
		for (Int i = 0; i < s_ticket.name[slot].getLength(); ++i)
		{
			name.push_back((UnsignedByte)(s_ticket.name[slot].getCharAt(i) >> 8));
			name.push_back((UnsignedByte)s_ticket.name[slot].getCharAt(i));
		}
		fprintf(file, "player %d %08x %u %s %s\n", slot, s_ticket.ip[slot], s_ticket.port[slot], s_keyMask & (1u << slot) ? toHex(s_key[slot], KEY_SIZE).c_str() : "-", name.empty() ? "-" : toHex(name.data(), name.size()).c_str());
	}
	const bool ok = fprintf(file, "end\n") > 0;
	if (fclose(file) != 0 || !ok)
		return;
	std::error_code error;
	std::filesystem::rename(temporary.str(), path.str(), error);
}

// Also gets along with a file that somebody has changed or that is not complete.
bool loadTicket()
{
	const AsciiString path = getTicketPath();
	FILE* file = path.isEmpty() ? nullptr : fopen(path.str(), "rb");
	if (file == nullptr)
		return false;
	std::string text(MAX_TICKET + 1, 0);
	text.resize(fread(&text[0], 1, text.size(), file));
	fclose(file);
	if (text.size() > MAX_TICKET)
		return false;

	Ticket ticket;
	UnsignedInt keyMask = 0;
	bool isRight = false, isComplete = false;
	size_t begin = 0;
	for (Int number = 0; begin < text.size(); ++number)
	{
		const size_t end = std::min(text.find('\n', begin), text.size());
		const std::string line = text.substr(begin, end - begin);
		begin = end + 1;
		std::vector<UnsignedByte> data;
		long long when = 0;
		UnsignedInt exe = 0, ini = 0, ip = 0, port = 0;
		Int slot = -1, keyBegin = 0, keyEnd = 0, nameBegin = 0;
		if (number == 0 && line != "ZH Definitive Edition return 1")
			return false;
		if (sscanf(line.c_str(), "time %lld", &when) == 1)
			ticket.time = (time_t)when;
		else if (sscanf(line.c_str(), "version %x %x", &exe, &ini) == 2)
			isRight = exe == TheGlobalData->m_exeCRC && ini == TheGlobalData->m_iniCRC;
		else if (sscanf(line.c_str(), "slot %d", &ticket.slot) == 1 || sscanf(line.c_str(), "rate %d", &ticket.rate) == 1)
			continue;
		else if (line.compare(0, 8, "options ") == 0)
		{
			if (!fromHex(line.substr(8), data) || data.empty())
				return false;
			ticket.options = std::string(data.begin(), data.end()).c_str();
		}
		else if (sscanf(line.c_str(), "player %d %x %u %n%*s%n %n", &slot, &ip, &port, &keyBegin, &keyEnd, &nameBegin) == 3)
		{
			if (slot < 0 || slot >= MAX_SLOTS || keyBegin <= 0 || keyEnd <= keyBegin || nameBegin <= keyEnd || port > 0xFFFF)
				return false;
			ticket.humans |= 1u << slot;
			ticket.ip[slot] = ip;
			ticket.port[slot] = (UnsignedShort)port;
			if (fromHex(line.substr(keyBegin, keyEnd - keyBegin), data) && data.size() == KEY_SIZE)
			{
				memcpy(s_key[slot], data.data(), KEY_SIZE);
				keyMask |= 1u << slot;
			}
			if (fromHex(line.substr(nameBegin), data) && data.size() <= 128)
				for (size_t i = 0; i + 1 < data.size(); i += 2)
					ticket.name[slot].concat((WideChar)(data[i] << 8 | data[i + 1]));
		}
		else if (line == "end")
			isComplete = true;
	}
	const long long age = (long long)time(nullptr) - (long long)ticket.time;
	if (!isRight || !isComplete || age < -60 || age > TICKET_AGE || ticket.options.isEmpty() || ticket.slot < 0 || ticket.slot >= MAX_SLOTS
		|| !(ticket.humans & (1u << ticket.slot)) || (ticket.rate != BaseFps && ticket.rate != 60) || (keyMask & ~(1u << ticket.slot)) == 0)
		return false;
	s_ticket = ticket;
	s_keyMask = keyMask & ~(1u << ticket.slot);
	return true;
}

// ------------------------------------------------------------------------------------------------ packets
Packet makePacket(Kind kind, Int to, Int state)
{
	Packet packet;
	memset(&packet, 0, sizeof(packet));
	memcpy(packet.signature, Transport::returnSignature, sizeof(packet.signature));
	packet.kind = (UnsignedByte)kind;
	packet.from = (UnsignedByte)s_ticket.slot;
	packet.to = (UnsignedByte)to;
	packet.state = (UnsignedByte)state;
	packet.session = s_session;
	return packet;
}

void sendPacket(Packet& packet, UnsignedInt address, UnsignedShort port)
{
	Transport* transport = TheNetwork != nullptr ? TheNetwork->getTransport() : s_search;
	if (transport == nullptr || address == 0 || port == 0 || !(s_keyMask & (1u << packet.to)))
		return;
	UnsignedByte mac[32];
	makeMac(s_key[packet.to], &packet, offsetof(Packet, mac), mac);
	memcpy(packet.mac, mac, sizeof(packet.mac));
	transport->queueReturnPacket(address, port, (const UnsignedByte*)&packet, sizeof(packet));
}

// Needs no memory for the players who ask, and is worthless after the next session has begun.
void makeChallenge(Int slot, const UnsignedByte (&nonce)[8], UnsignedByte (&challenge)[8])
{
	UnsignedByte data[13], mac[32];
	data[0] = (UnsignedByte)slot;
	memcpy(data + 1, nonce, 8);
	memcpy(data + 9, &s_session, 4);
	makeMac(s_secret, data, sizeof(data), mac);
	memcpy(challenge, mac, 8);
}

void ask(UnsignedInt players, Phase phase)
{
	s_askSentAt = getNow();
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (!(players & s_keyMask & (1u << slot)))
			continue;
		const bool hasChallenge = (s_challengeMask & (1u << slot)) != 0;
		Packet packet = makePacket(KIND_ASK, slot, hasChallenge ? phase : PHASE_SEARCH);
		memcpy(packet.nonce, s_nonce, sizeof(packet.nonce));
		if (hasChallenge)
			memcpy(packet.challenge, s_challenge[slot], sizeof(packet.challenge));
		packet.address[0] = TheLAN && TheNetwork ? TheLAN->GetLocalIP() : s_searchIP; // nobody else can use the packet from another address
		packet.port[0] = NETWORK_BASE_PORT_NUMBER;
		sendPacket(packet, s_ticket.ip[slot], s_ticket.port[slot]);
	}
}

void receiveAsk(const Packet& packet, const TransportMessage& msg)
{
	const Int slot = packet.from;
	if (!isInMatch() || isReturning() || !TheNetwork->isLocalPlayerInGame())
		return;
	UnsignedByte challenge[8];
	makeChallenge(slot, packet.nonce, challenge);
	const bool isConnected = TheNetwork->isPlayerConnected(slot);
	if (isConnected && packet.state != PHASE_SEARCH && isEqual(challenge, packet.challenge, sizeof(challenge)) && packet.address[0] == msg.addr && packet.port[0] == msg.port)
	{
		s_askedAt[slot] = getNow();
		memcpy(s_otherNonce[slot], packet.nonce, sizeof(packet.nonce));
		if (packet.state == PHASE_READY)
		{
			s_readyAt[slot] = getNow();
			s_readyAddress[slot] = msg.addr;
			s_readyPort[slot] = msg.port;
		}
	}
	if (isWithin(s_answeredAt[slot], 250))
		return;
	s_answeredAt[slot] = getNow();
	const UnsignedInt missing = isConnected ? TheNetwork->getMissingTime(slot) : 0;
	Packet answer = makePacket(KIND_ANSWER, slot, !isConnected ? ANSWER_GONE : missing != 0 || isComingBack(slot) ? ANSWER_FREE : ANSWER_BUSY);
	memcpy(answer.nonce, packet.nonce, sizeof(answer.nonce));
	if (answer.state == ANSWER_FREE)
	{
		memcpy(answer.challenge, challenge, sizeof(answer.challenge));
		answer.seconds = std::max(0, LanReturn_getTimeLeft(slot, TheGlobalData->m_networkPlayerTimeoutTime - (Int)missing)) / 1000;
	}
	sendPacket(answer, msg.addr, msg.port);
}

void receiveAnswer(const Packet& packet)
{
	const Int slot = packet.from;
	if (packet.state > ANSWER_GONE || !isEqual(packet.nonce, s_nonce, sizeof(s_nonce)))
		return;
	if (s_mode == MODE_NONE || s_mode == MODE_RECEIVING) // see askMissing
	{
		if (!isInMatch())
			return;
		if (packet.state == ANSWER_GONE && !(s_waitEnded & (1u << slot)))
		{
			note("Player %d goes on without this computer", slot + 1);
			s_waitEnded |= 1u << slot;
		}
		if (packet.state != ANSWER_FREE || packet.session <= s_session)
			return;
		s_leftBehindAt = getNow();
	}
	s_heardAt[slot] = getNow();
	s_answer[slot] = (Answer)packet.state;
	if (packet.state == ANSWER_FREE)
	{
		memcpy(s_challenge[slot], packet.challenge, sizeof(s_challenge[slot]));
		s_challengeMask |= 1u << slot;
	}
}

void receiveBegin(const Packet& packet, const TransportMessage& msg)
{
	if (TheNetwork == nullptr || !s_hasMatch || (isReturning() ? s_mode == MODE_LOADING : !isInMatch()))
		return;
	if (packet.session <= s_session)
	{
		if (packet.session == s_session && s_session != 0) // the confirmation was lost
		{
			Packet answer = makePacket(KIND_BEGUN, packet.from, 0);
			sendPacket(answer, msg.addr, msg.port);
		}
		return;
	}
	if (isReturning() && s_session == 0 && !isEqual(packet.nonce, s_nonce, sizeof(s_nonce))) // from an earlier return
		return;
	if (s_hasPending && s_pending.session >= packet.session)
		return;

	const UnsignedInt from = 1u << packet.from, own = 1u << s_ticket.slot;
	bool ok = packet.runAhead >= MIN_RUNAHEAD && packet.runAhead <= MAX_FRAMES_AHEAD / 2 && packet.frameRate >= 1 && packet.frameRate <= 120
		&& packet.router == packet.from && (packet.roster & from) && !(packet.roster & ~s_ticket.humans) && !(packet.absent & ~packet.roster) && !(packet.absent & (from | own))
		&& !(packet.returning & ~packet.roster) && !(packet.returning & packet.absent) && packet.frame > 0 && packet.frame < 0x10000000;
	if (!isReturning())
		ok = ok && packet.frame + MAX_FRAMES_AHEAD >= TheGameLogic->getFrame() && packet.frame <= TheGameLogic->getFrame() + MAX_FRAMES_AHEAD && (!(packet.returning & own) || isLeftBehind());
	if (!ok)
	{
		note("Return: player %d sent values that make no sense", packet.from + 1);
		return;
	}
	s_pending = packet;
	s_pendingAddress = msg.addr;
	s_pendingPort = msg.port;
	s_hasPending = true; // the connections are in use at the moment, LanReturn_update does the rest
}

// ------------------------------------------------------------------------------------------------ the new session
void showLine(const UnicodeString& text)
{
	TheInGameUI->messageNoFormat(text);
	if (TheDisconnectMenu)
		TheDisconnectMenu->showChat(text);
}

void applyRestart(const NetworkRestart& restart, Int source, UnsignedInt returning)
{
	note("Return: session %u from player %d in logic frame %u, players %02X, missing %02X, returning %02X", restart.session, source + 1, restart.frame, restart.roster, restart.absent, returning);
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (restart.absent & (1u << slot)) // the time goes on after the new session has begun
			s_waitUsed[slot] = std::min(s_extra, s_waitUsed[slot] + TheNetwork->getMissingTime(slot));
		else
			s_askedAt[slot] = 0;
		s_missingTime[slot] = 0;
		s_readyAt[slot] = 0;
		if (restart.roster & (1u << slot) && restart.address[slot] != 0)
		{
			s_ticket.ip[slot] = restart.address[slot];
			s_ticket.port[slot] = restart.port[slot];
		}
	}
	const bool wasReturning = isReturning();
	s_session = restart.session;
	s_returning = returning;
	s_waitUntilFrame = restart.frame + restart.runAhead + 1;
	s_readySince = 0;
	s_leftBehindAt = 0;
	s_challengeMask = 0;
	s_savedAt = 0;
	TheNetwork->closeDisconnectScreen();
	TheNetwork->restart(restart);
	LanResync_beginReturn(restart.frame, source, restart.absent);
	if (wasReturning)
	{
		for (Int i = 0; i < MAX_SLOTS; ++i)
			if (TheGameInfo && TheGameInfo->getSlot(i) && TheGameInfo->getSlot(i)->isHuman() && !(restart.roster & (1u << i)))
				TheGameInfo->getSlot(i)->markAsDisconnected();
		setMode(MODE_RECEIVING);
	}
	else
		TheInGameUI->messageNoFormat(UnicodeString(choose(L"The match continues in a moment ...", L"Das Spiel geht gleich weiter ...")));
}

void beginSession(UnsignedInt ready)
{
	NetworkRestart& restart = s_restart;
	memset(&restart, 0, sizeof(restart));
	UnsignedInt lost = 0;
	TheNetwork->prepareRestart(restart, lost);
	restart.session = ((s_session >> 3) + 1) << 3 | (MAX_SLOTS - 1 - s_ticket.slot); // if two begin at the same time, the player with the lower number wins
	const UnsignedInt returning = (ready | (s_returning & ~LanResync_getLoadedMask())) & restart.roster & ~(1u << s_ticket.slot);
	s_unconfirmed = 0;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		const UnsignedInt bit = 1u << slot;
		if (slot == s_ticket.slot)
			continue;
		if (ready & bit)
		{
			restart.address[slot] = s_readyAddress[slot];
			restart.port[slot] = s_readyPort[slot];
		}
		else if ((restart.roster & bit) && TheNetwork->getMissingTime(slot) > 0)
			restart.absent |= bit;
		if (restart.address[slot] != 0 && !(restart.absent & bit)) // also those who are just leaving
			s_unconfirmed |= bit;
	}
	s_beginSentAt = 0;
	applyRestart(restart, s_ticket.slot, returning & ~restart.absent);
	for (Int victim = 0; victim < MAX_SLOTS; ++victim)
		if (lost & (1u << victim))
			TheNetwork->destroyPlayer(victim);
}

void sendBegin()
{
	s_beginSentAt = getNow();
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (!(s_unconfirmed & (1u << slot)))
			continue;
		Packet packet = makePacket(KIND_BEGIN, slot, 0);
		memcpy(packet.nonce, s_otherNonce[slot], sizeof(packet.nonce));
		packet.frame = s_restart.frame;
		packet.runAhead = (UnsignedShort)s_restart.runAhead;
		packet.frameRate = (UnsignedShort)s_restart.frameRate;
		packet.router = (UnsignedByte)s_restart.router;
		packet.roster = (UnsignedByte)s_restart.roster;
		packet.absent = (UnsignedByte)s_restart.absent;
		packet.returning = (UnsignedByte)(s_returning & ~s_restart.absent);
		memcpy(packet.address, s_restart.address, sizeof(packet.address));
		memcpy(packet.port, s_restart.port, sizeof(packet.port));
		sendPacket(packet, s_restart.address[slot], s_restart.port[slot]);
	}
}

void fail(const WideChar* english, const WideChar* german);

void applyPending()
{
	s_hasPending = false;
	const Packet& packet = s_pending;
	if (packet.session <= s_session)
		return;
	if (!(packet.roster & (1u << s_ticket.slot))) // the others go on without this computer
	{
		note("Return: player %d begins a session without this computer", packet.from + 1);
		if (isReturning())
			fail(L"The other players have already continued without you.", L"Die anderen Spieler haben schon ohne dich weitergespielt.");
		else if (TheNetwork->isLocalPlayerInGame())
			TheNetwork->quitGame();
		else
			TheNetwork->leaveNow();
		return;
	}
	if (!isReturning() && !TheNetwork->isLocalPlayerInGame())
		return;

	NetworkRestart restart, own;
	memset(&own, 0, sizeof(own));
	UnsignedInt lost = 0;
	TheNetwork->prepareRestart(own, lost);
	restart = own;
	restart.session = packet.session;
	restart.frame = packet.frame;
	restart.runAhead = packet.runAhead;
	restart.frameRate = packet.frameRate;
	restart.router = packet.router;
	restart.roster = packet.roster;
	restart.absent = packet.absent;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (slot != s_ticket.slot && (packet.returning & (1u << slot | 1u << s_ticket.slot)) && packet.address[slot] != 0) // the others know each other
		{
			restart.address[slot] = packet.address[slot];
			restart.port[slot] = packet.port[slot];
		}
	}
	restart.address[packet.from] = s_pendingAddress; // where it really comes from
	restart.port[packet.from] = s_pendingPort;
	s_unconfirmed = 0;
	const UnsignedInt address = s_pendingAddress;
	const UnsignedShort port = s_pendingPort;
	const Int from = packet.from;
	applyRestart(restart, from, packet.returning);
	Packet answer = makePacket(KIND_BEGUN, from, 0);
	sendPacket(answer, address, port);
}

// ------------------------------------------------------------------------------------------------ the match
void sendKeys()
{
	for (Int slot = s_ticket.slot + 1; slot < MAX_SLOTS; ++slot)
	{
		const UnsignedInt bit = 1u << slot;
		if (!(s_ticket.humans & bit) || (s_keyMask & bit) || !TheNetwork->isPlayerConnected(slot))
			continue;
		fillRandom(s_key[slot], KEY_SIZE);
		s_keyMask |= bit;
		UnsignedByte data[4 + KEY_SIZE];
		memcpy(data, &KEY_MAGIC, 4);
		memcpy(data + 4, s_key[slot], KEY_SIZE);
		NetFileCommandMsg* msg = newInstance(NetFileCommandMsg);
		msg->setPlayerID(s_ticket.slot);
		msg->setID(GenerateNextCommandID());
		msg->setPortableFilename(KEY_MESSAGE);
		msg->setFileData(data, sizeof(data));
		TheNetwork->sendDirect(msg, (UnsignedByte)bit);
		msg->detach();
	}
}

// The player who may end the waiting: the host, or the next one if the host is missing.
Int getActingHost()
{
	Int host = 0;
	while (host < MAX_SLOTS && (!TheNetwork->isPlayerConnected(host) || TheNetwork->getMissingTime(host) > 0))
		++host;
	return host;
}

void updateWaiting()
{
	const UnsignedInt frame = TheGameLogic->getFrame();
	UnsignedInt missing = 0, ready = 0, players = 1u << s_ticket.slot;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		const UnsignedInt bit = 1u << slot;
		if (slot == s_ticket.slot || !TheNetwork->isPlayerConnected(slot))
			continue;
		players |= bit;
		const UnsignedInt time = TheNetwork->getMissingTime(slot);
		if (time > 0)
		{
			missing |= bit;
			s_missingTime[slot] = time;
			s_missingFrame[slot] = frame;
		}
		else if (s_missingTime[slot] > 0)
		{
			// The others gave this computer some more frames and the window was closed for a moment. That is no sign of life of the
			// player who is missing: the time goes on and the host does not have to decide again.
			s_waitUsed[slot] = std::min(s_extra, s_waitUsed[slot] + s_missingTime[slot]);
			s_missingTime[slot] = 0;
			if (!(s_waitEnded & bit))
				s_told &= ~bit; // the window has forgotten the text
		}
		else if (frame > s_waitUntilFrame && frame > s_missingFrame[slot] + MAX_FRAMES_AHEAD && !isComingBack(slot))
			LanReturn_onAlive(slot); // nobody has commands of a missing player for so many frames
		if (isWithin(s_readyAt[slot], 2000))
			ready |= bit;

		UnicodeString text;
		if (time > 0 && !(s_told & bit))
		{
			s_told |= bit;
			if (LanReturn_isWaitingLong())
			{
				note("Player %d is missing in logic frame %u", slot + 1, frame);
				text.format(choose(L"%ls is missing (crash or lost connection). The match waits up to %d minutes.", L"%ls fehlt (Absturz oder Verbindung verloren). Das Spiel wartet bis zu %d Minuten."),
					getName(slot).str(), (Int)(TheGlobalData->m_networkPlayerTimeoutTime + s_extra - s_waitUsed[slot] + 59999) / 60000);
				showLine(text);
				const Int host = getActingHost();
				if (host == s_ticket.slot)
					text = choose(L"You can stop waiting with the button next to the name.", L"Du kannst das Warten mit dem Knopf neben dem Namen beenden.");
				else
					text.format(choose(L"%ls can stop waiting with the button next to the name.", L"%ls kann das Warten mit dem Knopf neben dem Namen beenden."), getName(host).str());
				showLine(text);
			}
		}
		if (isComingBack(slot) && !(s_toldBack & bit))
		{
			s_toldBack |= bit;
			note("Player %d is coming back", slot + 1);
			text.format(choose(L"%ls is coming back.", L"%ls kommt zur\u00fcck."), getName(slot).str());
			showLine(text);
		}
	}

	if (isLeftBehind() || (ready == 0 && !LanResync_isSourceLost()))
	{
		s_readySince = 0;
		return;
	}
	if (s_readySince == 0)
		s_readySince = getNow();
	const UnsignedInt withState = players & ~missing & ~ready & ~(s_returning & ~LanResync_getLoadedMask());
	if (LanResync_getBest(withState) == s_ticket.slot || !isWithin(s_readySince, 5000)) // whoever should do it does not seem to know
		beginSession(ready);
}

// Normally nobody who is silent can hear this. After a cut connection it is different, then the others may be in a newer session.
void askMissing()
{
	UnsignedInt missing = 0;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (TheNetwork->getMissingTime(slot) > 0)
			missing |= 1u << slot;
	if (missing != 0 && !isWithin(s_askSentAt, isLeftBehind() ? 250 : 1000))
		ask(missing, isLeftBehind() ? PHASE_READY : PHASE_SEARCH);
}

void updateMatch()
{
	if (s_hasPending)
		applyPending();
	if (isInMatch() && TheNetwork->isLocalPlayerInGame() && s_mode != MODE_LOADING && s_mode != MODE_READY)
		askMissing();
	if (!isInMatch() || isReturning() || !TheNetwork->isLocalPlayerInGame())
		return;
	sendKeys();
	if (s_keyMask != 0 && (s_savedAt == 0 || s_savedKeys != s_keyMask || !isWithin(s_savedAt, 30000)))
		saveTicket();
	updateWaiting();
}

// ------------------------------------------------------------------------------------------------ the way back
bool isOwnAddress(UnsignedInt address) { return s_isTest || LANInterfaceDevice::isLocalHostAddress(address); } // tests use many addresses of the same computer

void closeSearch()
{
	delete s_search;
	s_search = nullptr;
}

bool openSearch()
{
	fillRandom(s_nonce, sizeof(s_nonce));
	s_challengeMask = 0;
	std::fill(s_heardAt, s_heardAt + MAX_SLOTS, 0);
	s_session = 0;
	s_searchIP = isOwnAddress(s_ticket.ip[s_ticket.slot]) ? s_ticket.ip[s_ticket.slot] : 0;
	s_search = NEW Transport;
	if (!s_search->init(s_searchIP, NETWORK_BASE_PORT_NUMBER))
	{
		closeSearch();
		return false;
	}
	s_searchSince = getNow();
	return true;
}

void updateSearch()
{
	if (s_search == nullptr)
		return;
	s_search->doRecv();
	for (size_t i = 0; i < ARRAY_SIZE(s_search->m_inBuffer) && s_search->m_inBuffer[i].length > 0; ++i)
	{
		LanReturn_receive(s_search->m_inBuffer[i]);
		s_search->m_inBuffer[i].length = 0;
	}
	if (!isWithin(s_askSentAt, isWithin(s_searchSince, 30000) ? 1000 : 5000))
		ask(~0u, PHASE_SEARCH);
	s_search->doSend();
}

bool hasAnswer(Answer answer, UnsignedInt time)
{
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		if (isWithin(s_heardAt[slot], time) && s_answer[slot] == answer)
			return true;
	return false;
}

void stopReturn()
{
	closeSearch();
	setMode(MODE_NONE);
	s_hasMatch = false;
	s_hasPending = false;
	s_challengeMask = 0;
}

void fail(const WideChar* english, const WideChar* german)
{
	note("Return: not possible, %ls", english);
	stopReturn();
	LanResync_reset();
	if (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
	{
		TheGameLogic->clearGameData(FALSE); // also deletes the network
		TheShell->showShell();
	}
	if (!TheGlobalData->m_headless)
		MessageBoxOk(UnicodeString(choose(L"Return to the match", L"Zur\u00fcck ins Spiel")), UnicodeString(choose(english, german)), nullptr);
}

void onYes()
{
	if (s_mode != MODE_OFFERED)
		return;
	setMode(MODE_ACCEPTED);
	s_wasPushed = false;
}

void onNo()
{
	if (s_mode != MODE_OFFERED)
		return;
	s_isDeclined = true; // asked again when the LAN lobby is opened
	stopReturn();
}

void startReturn()
{
	const UnsignedInt ownIP = s_ticket.ip[s_ticket.slot];
	if (TheLAN->GetLocalIP() != ownIP && isOwnAddress(ownIP))
		TheLAN->SetLocalIP(ownIP);

	LANGameInfo* game = NEW LANGameInfo;
	game->enterGame();
	bool ok = ParseAsciiStringToGameInfo(game, s_ticket.options, s_ticket.rate) != FALSE;
	game->setName(s_ticket.name[0]);
	game->setSimulationRate(s_ticket.rate);
	for (Int slot = 0; slot < MAX_SLOTS && ok; ++slot)
	{
		LANGameSlot* player = game->getLANSlot(slot);
		ok = (s_ticket.humans & (1u << slot)) != 0 == (player->isHuman() != FALSE);
		if (!ok || !player->isHuman())
			continue;
		player->setName(s_ticket.name[slot]);
		player->setIP(slot == s_ticket.slot ? TheLAN->GetLocalIP() : s_ticket.ip[slot]);
		player->setPort(s_ticket.port[slot]);
		player->setMapAvailability(TRUE);
		player->setAccept();
	}
	ok = ok && game->getLocalSlotNum() == s_ticket.slot;

	closeSearch(); // the match uses the same port
	s_hasMatch = true;
	setMode(MODE_LOADING);
	if (!ok || !TheLAN->OnGameReturn(game))
	{
		delete game;
		fail(L"The options or the map of the match do not fit any more.", L"Die Einstellungen oder die Karte des Spiels passen nicht mehr.");
		return;
	}
	note("Return: player %d loads the map", s_ticket.slot + 1);
}

Int getPlace()
{
	if (s_isTestReturn)
		return TheLAN != nullptr ? 2 : 0;
	if (LanSelfTest_isActive() && TheGlobalData->m_headless)
		return 0;
	if (!TheShell->isShellActive() || TheShell->top() == nullptr || (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame()))
		return 0;
	const AsciiString name = TheShell->top()->getFilename();
	return name.compareNoCase("Menus/MainMenu.wnd") == 0 ? 1 : name.compareNoCase("Menus/LanLobbyMenu.wnd") == 0 && TheLAN != nullptr ? 2 : 0;
}

void updateMenu()
{
	const Int place = getPlace();
	if (place != s_place)
	{
		s_place = place;
		s_placeSince = getNow();
		if (place == 2)
			s_isDeclined = false;
	}
	if (place == 0)
	{
		if (s_mode == MODE_SEARCHING)
			stopReturn();
		return;
	}

	if (s_mode == MODE_NONE)
	{
		static UnsignedInt triedAt = 0;
		if (s_isDeclined || isWithin(s_placeSince, 1000) || (triedAt != 0 && (Int)(s_placeSince - triedAt) < 0))
			return; // once for every visit of a menu
		triedAt = getNow();
		if (!loadTicket())
			return;
		if (s_hasWrongKey)
			for (Int slot = 0; slot < MAX_SLOTS; ++slot)
				s_key[slot][0] ^= 1;
		if (openSearch())
			setMode(MODE_SEARCHING);
		return;
	}

	updateSearch();
	const bool isFree = hasAnswer(ANSWER_FREE, 7000), isBusy = hasAnswer(ANSWER_BUSY, 7000), isGone = hasAnswer(ANSWER_GONE, 7000);
	if (s_mode == MODE_SEARCHING)
	{
		if (isGone && !isFree && !isBusy && !isWithin(s_modeSince, 3000))
		{
			note("Return: the match goes on without this player");
			deleteTicket();
			stopReturn();
		}
		else if (isFree && s_isTestReturn)
			setMode(MODE_ACCEPTED);
		else if (isFree && TheShell->isAnimFinished())
		{
			UnicodeString text, names;
			for (Int slot = 0; slot < MAX_SLOTS; ++slot)
				if (slot != s_ticket.slot && (s_ticket.humans & (1u << slot)))
				{
					if (!names.isEmpty())
						names.concat(L", ");
					names.concat(getName(slot));
				}
			text.format(choose(L"Your last match with %ls is still running and waits for you. Do you want to return?", L"Dein letztes Spiel mit %ls l\u00e4uft noch und wartet auf dich. M\u00f6chtest du zur\u00fcckkehren?"), names.str());
			setMode(MODE_OFFERED);
			MessageBoxYesNo(UnicodeString(choose(L"Return to the match", L"Zur\u00fcck ins Spiel")), text, onYes, onNo);
		}
		else if (!isWithin(s_searchSince, TICKET_AGE * 1000))
			stopReturn();
	}
	else if (s_mode == MODE_ACCEPTED)
	{
		if (!isFree && !isWithin(s_modeSince, 15000))
			fail(L"The match has ended or cannot be reached.", L"Das Spiel ist zu Ende oder nicht erreichbar.");
		else if (place == 1 && !s_wasPushed)
		{
			s_wasPushed = true;
			TheShell->push("Menus/LanLobbyMenu.wnd"); // from there on everything is like in a normal match
		}
		else if (place == 2 && isFree && !isWithin(s_placeSince, 1500) && TheLAN->GetMyGame() == nullptr && (s_isTestReturn || TheShell->isAnimFinished()))
			startReturn();
		else if (!isWithin(s_modeSince, 40000))
			fail(L"The match has ended or cannot be reached.", L"Das Spiel ist zu Ende oder nicht erreichbar.");
	}
}

void updateReturn()
{
	if (TheNetwork == nullptr) // left while the map was loaded
	{
		stopReturn();
		return;
	}
	if (s_mode == MODE_LOADING)
		return;
	for (GameMessage* msg = TheCommandList->getFirstMessage(); msg != nullptr; msg = msg->next())
		if (msg->getType() == GameMessage::MSG_CLEAR_GAME_DATA)
		{
			note("Return: cancelled");
			stopReturn();
			LanResync_reset();
			TheGameLogic->clearGameData(FALSE);
			TheShell->showShell();
			return;
		}
	if (s_mode == MODE_READY)
	{
		const bool isWaitedFor = hasAnswer(ANSWER_FREE, 20000) || hasAnswer(ANSWER_BUSY, 20000);
		if (!isWaitedFor && !isWithin(s_modeSince, hasAnswer(ANSWER_GONE, 5000) ? 5000 : 45000))
			fail(L"The match has ended or cannot be reached.", L"Das Spiel ist zu Ende oder nicht erreichbar.");
		else if (!isWithin(s_modeSince, 180000))
			fail(L"The other players do not send the match.", L"Die anderen Spieler schicken das Spiel nicht.");
	}
	else if (LanResync_isSourceLost() || !LanResync_isActive())
	{
		if (!isWithin(s_modeSince, 90000)) // somebody else could begin a new session
			fail(L"The connection to the other players was lost.", L"Die Verbindung zu den anderen Spielern ist abgebrochen.");
	}
	else
		s_modeSince = getNow();
}
}

// ------------------------------------------------------------------------------------------------ called by the game
void LanReturn_onNetworkInit()
{
	s_hasPending = false;
	s_waitEnded = s_told = s_toldBack = s_unconfirmed = s_returning = s_readySince = s_waitUntilFrame = s_warned = 0;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		s_missingTime[slot] = s_missingFrame[slot] = s_waitUsed[slot] = s_granted[slot] = s_askedAt[slot] = s_readyAt[slot] = s_answeredAt[slot] = 0;
	fillRandom(s_secret, sizeof(s_secret));
	s_leftBehindAt = 0;
	s_session = 0;
	s_savedAt = 0;
	if (s_mode == MODE_LOADING)
		return;
	stopReturn(); // the search uses the port of the match
	fillRandom(s_nonce, sizeof(s_nonce));
	s_keyMask = 0;
}

void LanReturn_onNetworkEnd()
{
	if (s_hasMatch)
		deleteTicket();
	s_hasMatch = false;
}

void LanReturn_onUserList(const GameInfo* game, Transport* transport)
{
	if (s_mode == MODE_LOADING)
	{
		transport->setMuted(TRUE); // the others are in another session
		return;
	}
	s_hasMatch = false;
	if (TheLAN == nullptr || TheLAN->GetMyGame() != game || game->getLocalSlotNum() < 0)
		return;
	s_ticket = Ticket();
	s_ticket.options = GameInfoToAsciiString(game);
	s_ticket.slot = game->getLocalSlotNum();
	s_ticket.rate = getNetworkSimulationRate();
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		const GameSlot* player = game->getConstSlot(slot);
		if (!player->isHuman())
			continue;
		s_ticket.humans |= 1u << slot;
		s_ticket.ip[slot] = player->getIP();
		s_ticket.port[slot] = player->getPort();
		s_ticket.name[slot] = player->getName();
	}
	s_hasMatch = !s_ticket.options.isEmpty();
}

bool LanReturn_receive(const TransportMessage& msg)
{
	if (!Transport::isReturnPacket(msg))
		return false;
	Packet packet;
	if (msg.length != sizeof(packet))
		return true;
	memcpy(&packet, msg.data, sizeof(packet));
	if ((!s_hasMatch && s_search == nullptr) || packet.to != s_ticket.slot || packet.from >= MAX_SLOTS || !(s_keyMask & (1u << packet.from)))
		return true;
	UnsignedByte mac[32];
	makeMac(s_key[packet.from], &packet, offsetof(Packet, mac), mac);
	if (!isEqual(mac, packet.mac, sizeof(packet.mac)))
	{
		if (!(s_warned & (1u << packet.from)))
			note("Return: a packet with a wrong key in the name of player %d was ignored", packet.from + 1);
		s_warned |= 1u << packet.from;
		return true;
	}
	switch (packet.kind)
	{
	case KIND_ASK:
		receiveAsk(packet, msg);
		break;
	case KIND_ANSWER:
		receiveAnswer(packet);
		break;
	case KIND_BEGIN:
		receiveBegin(packet, msg);
		break;
	case KIND_BEGUN:
		if (packet.session == s_session)
			s_unconfirmed &= ~(1u << packet.from);
		break;
	}
	return true;
}

bool LanReturn_receiveKey(NetFileCommandMsg* msg)
{
	if (msg->getPortableFilename() != KEY_MESSAGE)
		return false;
	const UnsignedInt slot = msg->getPlayerID();
	UnsignedInt magic = 0;
	if (msg->getFileLength() != sizeof(magic) + KEY_SIZE || !s_hasMatch || isReturning() || slot >= MAX_SLOTS || (Int)slot >= s_ticket.slot
		|| !(s_ticket.humans & (1u << slot)) || (s_keyMask & (1u << slot))) // only the first key counts
		return true;
	memcpy(&magic, msg->getFileData(), sizeof(magic));
	if (magic != KEY_MAGIC)
		return true;
	memcpy(s_key[slot], msg->getFileData() + sizeof(magic), KEY_SIZE);
	s_keyMask |= 1u << slot;
	return true;
}

void LanReturn_service()
{
	if (s_mode == MODE_LOADING && !isWithin(s_askSentAt, 1000))
		ask(~0u, PHASE_LOADING);
	else if (s_mode == MODE_READY && !isWithin(s_askSentAt, 250))
		ask(~0u, PHASE_READY);
	if (s_unconfirmed != 0 && s_hasMatch && !isWithin(s_beginSentAt, 250))
	{
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
			if ((s_restart.roster & (1u << slot)) ? !TheNetwork->isPlayerConnected(slot) : TheGameLogic->getFrame() > s_waitUntilFrame + 300)
				s_unconfirmed &= ~(1u << slot);
		sendBegin();
	}
}

void LanReturn_update()
{
	if (isReturning())
		updateReturn();
	if (TheNetwork != nullptr)
		updateMatch();
	else if (s_mode < MODE_LOADING)
		updateMenu();
}

bool LanReturn_onMapLoaded()
{
	if (s_mode != MODE_LOADING)
		return false;
	setMode(MODE_READY);
	note("Return: the map is loaded");
	if (!TheGlobalData->m_headless)
		TheInGameUI->messageNoFormat(UnicodeString(choose(L"Waiting for the state of the match ...", L"Warte auf den Stand des Spiels ...")));
	return true;
}

bool LanReturn_isHolding() { return s_mode == MODE_READY; }
bool LanReturn_isBehind(Int slot) { return (s_unconfirmed & (1u << slot)) != 0; }
bool LanReturn_isWaitingLong() { return s_extra > 0 && isInMatch(); }

bool LanReturn_isAnybodyMissing()
{
	for (Int slot = 0; slot < MAX_SLOTS && isInMatch(); ++slot)
		if (TheNetwork->getMissingTime(slot) > 0)
			return true;
	return false;
}

Int LanReturn_getTimeLeft(Int slot, Int timeLeft)
{
	if (!LanReturn_isWaitingLong() || slot < 0 || slot >= MAX_SLOTS || (s_waitEnded & (1u << slot)))
		return timeLeft;
	timeLeft += (Int)(s_extra - s_waitUsed[slot] + s_granted[slot]);
	if (isComingBack(slot) && timeLeft < (Int)MIN_LOADING)
	{
		const UnsignedInt more = std::min((UnsignedInt)((Int)MIN_LOADING - timeLeft), MAX_GRANTED - s_granted[slot]);
		s_granted[slot] += more;
		timeLeft += (Int)more;
	}
	return timeLeft;
}

void LanReturn_onVote(Int slot, Int fromSlot)
{
	if (!LanReturn_isWaitingLong() || slot < 0 || slot >= MAX_SLOTS || TheNetwork->getMissingTime(slot) == 0)
		return;
	if (fromSlot != getActingHost() || (s_waitEnded & (1u << slot)))
		return;
	s_waitEnded |= 1u << slot;
	note("The host does not wait for player %d any longer", slot + 1);
}

void LanReturn_onAlive(Int slot)
{
	if (slot < 0 || slot >= MAX_SLOTS)
		return;
	s_waitEnded &= ~(1u << slot);
	s_told &= ~(1u << slot);
	s_toldBack &= ~(1u << slot);
	s_waitUsed[slot] = s_granted[slot] = s_missingTime[slot] = s_missingFrame[slot] = 0;
}

void LanReturn_onFailed()
{
	if (isReturning())
		fail(L"The state of the match could not be loaded.", L"Der Stand des Spiels konnte nicht geladen werden.");
}

void LanReturn_onFinished()
{
	note("Return: finished in logic frame %u", TheGameLogic->getFrame());
	const bool wasReturning = isReturning();
	if (wasReturning)
		setMode(MODE_NONE);
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (!(s_returning & (1u << slot)) || slot == s_ticket.slot)
			continue;
		LanReturn_onAlive(slot);
		UnicodeString text;
		text.format(choose(L"%ls is back, the match goes on.", L"%ls ist wieder da, das Spiel geht weiter."), getName(slot).str());
		TheInGameUI->messageNoFormat(text);
	}
	if (wasReturning)
		TheInGameUI->messageNoFormat(UnicodeString(choose(L"You are back in the match.", L"Du bist wieder im Spiel.")));
	s_returning = 0;
}

void LanReturn_configureTest(bool isReturning, bool hasWrongKey, Int seconds)
{
	s_isTest = true;
	s_isTestReturn = isReturning;
	s_hasWrongKey = hasWrongKey;
	s_extra = seconds * 1000u;
}
