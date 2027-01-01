// Definitive Edition: do two computers have the same models?
//
// The match reads some places from the models: where a shot leaves the barrel, where soldiers come out of a house, how long a movement
// takes. With different packs two computers would therefore drift apart after a while. The checksum covers exactly that part of the packs
// (skeletons, movements, the list of the parts). Pictures and the shape of the surfaces may be different.
#pragma once

#include <string>
#include <vector>

/// Reads the packs in the order in which they are loaded, later ones replace the files of earlier ones. Runs in the background.
void startPackChecksum(std::vector<std::string> packs);

/// 0 if there are no packs with models. Waits until the packs have been read.
unsigned int getPackChecksum();
