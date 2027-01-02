// Definitive Edition: Sends the match that just ended to the website, when the player wants that.
//
// What is sent is not the file of the log, but numbers only: map, settings, orders and checksums, see Tools/MatchLog/zhm.py for the form. There is no place for
// a text in it, so names, addresses, and what somebody wrote on a beacon cannot get into it. The server keeps only what fits this form exactly, and a match counts
// only when it comes out the same when it is calculated again. Without a connection the numbers stay in MatchLogs/Share, and go along with the next match that the
// player sends. Nothing is ever sent without the button.
#pragma once

#include <string>

enum class ShareResult
{
	Nothing, ///< nothing was sent
	Running,
	Accepted,
	Refused, ///< by the server
	Busy, ///< too many matches now, try it later
	NoConnection, ///< kept for the next time
};

std::string MatchShare_pack(const std::string& recording); ///< a recording without names as numbers, empty when it cannot be shared
bool MatchShare_send(const AsciiString& folder, const AsciiString& name, const std::string& numbers); ///< starts to send this and what is left in the folder
ShareResult MatchShare_update(); ///< in the main thread until it is not Running any more. The result of a run comes only once.
