// Definitive Edition: Looks for a new version on the website, loads its setup and starts it. Only the question for the newest version happens without the player,
// and that can be switched off. It says nothing about the player or the computer.
//
// The website has a small text with the version and with the address, the size and the SHA-256 of the setup. A signature (ECDSA with P-256) comes before it. The private
// key is neither on the website nor in the sources. So somebody who gets into the website or into the downloads cannot give another program to the players.
// An older version is never offered. Tools/Setup/update.ps1 writes the text, Tests/Setup/update.ps1 tests all of this.
#pragma once

#include <string>

namespace Definitive
{
namespace Platform
{

enum class UpdateState
{
	None, ///< nothing is known of a newer version
	Available,
	Loading,
	Ready, ///< the setup is there, and it is the right one
	NoConnection, ///< what is loaded so far is kept
	Damaged, ///< what was loaded is not the setup that was announced, it is deleted
	NoSpace,
};

struct UpdateNews
{
	std::string version; ///< with the number, for example 0.3.2-123456
	std::string address, hash;
	unsigned long long size = 0;
};

/// Reads the text of the website. False unless it has the signature of this key (x and y), the right form, and a version that is newer than the present one.
bool readUpdate(const std::string &text, const unsigned char (&key)[64], const std::string &present, UpdateNews &news);

/// Asks the website in the background, once in the life of the program. Does nothing when the setup did not install this game.
void lookForUpdate(const std::string &present);
UpdateState getUpdate(UpdateNews &news, int &percent);

void loadUpdate(); ///< in the background, goes on where the last time has ended
void stopUpdate(); ///< the state is Available again a moment later
bool startUpdate(); ///< when it is Ready. The setup waits until the game has closed, replaces it and starts it again.

} // namespace Platform
} // namespace Definitive
