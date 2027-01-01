// Definitive Edition: A player whose game crashed or whose connection was lost can return into the running LAN match.
//
// Start of a match   Every pair of players shares one random key. The player with the lower number makes it and sends it
//                    once. Each computer keeps its keys, the options of the match and the addresses in the file Return.txt
//                    and deletes that file when the match is left in the normal way. After a crash it is still there.
// Somebody is gone   The lockstep stops anyway. The others see the name and the time left (5 minutes) in the window of the
//                    original game instead of dropping the player after one minute. The vote of the original game works as
//                    before, and the vote of the host alone ends the long waiting, then the old minute counts.
// The return         The game that was started again asks the addresses in the file (ASK). Whoever still plays answers
//                    with the time left and a number that has to be repeated later (ANSWER), so recorded packets are
//                    worthless. The player is asked, then the map is loaded like at the start of a match. After that the
//                    player with the lowest number who is there and has a state, normally the host, sends BEGIN.
// BEGIN              All computers throw away their connections, commands on the way and frame counters and begin a new
//                    session from the logic frame of the sender. Packets of a session carry its number in the header, so
//                    nothing old can get in. Then all load the state of the sender with the mechanism of LanResync.
//                    Commands that a player gave but that were not executed yet are given again.
// Left behind        A player who was only cut off for a while could miss a new session. That computer asks all players who are
//                    silent, notices their higher session number and comes back in the same way, without loading the map.
// All packets of the return have a fixed size and end with a checksum made from the shared key (HMAC-SHA-256). The key
// itself is never sent again. The network and the rules of the lockstep do not change while nobody is missing.
#pragma once

#include "GameNetwork/NetworkDefs.h"

class GameInfo;
class NetFileCommandMsg;
class Transport;

struct NetworkRestart // all computers begin a new session with these values
{
	UnsignedInt session, frame, roster, absent; // roster: a bit for every human player who still belongs to the match, absent: those of them who are missing now
	Int runAhead, frameRate, router;
	UnsignedInt address[MAX_SLOTS];
	UnsignedShort port[MAX_SLOTS];
};

void LanReturn_onNetworkInit(); ///< a new network match may begin
void LanReturn_onNetworkEnd(); ///< the match was left in the normal way
void LanReturn_onUserList(const GameInfo* game, Transport* transport); ///< the players and options of the match are known
void LanReturn_update(); ///< once per main loop, outside of all other updates
void LanReturn_service(); ///< whenever the network sends and receives, also while a map is loaded
bool LanReturn_receive(const TransportMessage& msg); ///< true: the packet belongs to the return
bool LanReturn_receiveKey(NetFileCommandMsg* msg); ///< true: the message was a key
bool LanReturn_onMapLoaded(); ///< true: do not wait for the other players
bool LanReturn_isHolding(); ///< the map is loaded, but the others have not begun the new session yet
bool LanReturn_isBehind(Int slot); ///< this player has not confirmed the new session yet
bool LanReturn_isAnybodyMissing();
bool LanReturn_isWaitingLong(); ///< missing players get more time in this match
Int LanReturn_getTimeLeft(Int slot, Int timeLeft); ///< until a player is dropped, timeLeft: by the rules of the original game, milliseconds
void LanReturn_onVote(Int slot, Int fromSlot); ///< a player does not want to wait any longer
void LanReturn_onAlive(Int slot); ///< a missing player is there again without any help
void LanReturn_onFailed(); ///< the state could not be loaded
void LanReturn_onFinished(); ///< everybody has the same state
void LanReturn_configureTest(bool isReturning, bool hasWrongKey, Int seconds); ///< only for LanSelfTest, seconds: additional waiting time
