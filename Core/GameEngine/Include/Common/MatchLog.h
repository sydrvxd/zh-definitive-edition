// Definitive Edition: The log of a match, to make the computer players better with matches of real players.
//
// Every match against the computer or in a network leaves one small file in the folder MatchLogs of the own data. It has the recording of the match (all orders,
// from which the same version of the game calculates the whole match again) and a list of what every player had, built and lost, which can be read with any
// version. Names, addresses and the time of day are left out. The file stays on this computer. The button on the score screen sends the match to the website, but only
// as numbers, see MatchShare.h. Tools/MatchLog/matchlog.py reads the files. "MatchLog = no" in Options.ini switches it off.
#pragma once

class Object;

void MatchLog_begin(Int mode, const AsciiString& recording, Int timeAt, Int slotsAt, const AsciiString& slots); ///< the header of the recording was written
void MatchLog_update(); ///< every logic frame
void MatchLog_object(char what, Int player, const Object* obj); ///< '+' built, '-' lost, 'x' destroyed by this player, 'c' captured by this player
void MatchLog_gained(const char* what, Int player, const AsciiString& name); ///< "science" or "upgrade"
void MatchLog_mark(const char* what); ///< something special happened in this frame
void MatchLog_end(); ///< the recording is complete and closed

void MatchLog_beginReplay(); ///< the same list for a recording that is calculated again, for a shared match the list must come from the game and not from the sender
bool MatchLog_endReplay(const char* path); ///< writes the lines into this file, null: throws them away
bool MatchLog_writeNumbers(const char* recording, const char* path); ///< for tests: what the button would send of this recording

bool MatchLog_canShare(); ///< there is a log of the match that just ended, or it will be there when the match was left
bool MatchLog_share(); ///< starts to send the match, see MatchShare_update. False when it cannot be shared: a map or a computer player that is not a part of the game
