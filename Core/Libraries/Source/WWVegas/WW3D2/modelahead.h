/*
**	Definitive Edition: Prepares model files on other threads, before the match needs them.
**
**	The curved parts of the old models are rounded when a mesh is read (modelsmooth.h). For a building with all its states that is most of the
**	time that its first appearance costs. The threads here do it ahead of time, and they also fetch the files from the disk.
**	The result is the same as without them: the main thread takes a finished mesh or, if it is not finished, does the work itself.
*/
#pragma once

#include "modelsmooth.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace modelahead
{

// All of these are only called by the main thread.
void add(const char * name, const void * file, size_t size, bool first = false); // a whole .w3d file in memory that stays valid until stop()
void touch(const void * data, size_t size);                  // a picture in memory that stays valid until stop(): fetches it from the disk
void addedAll();                                             // the threads end when everything is prepared
void stop();                                                 // forgets everything and waits for the threads

enum State { UNKNOWN, WAITING, READY };
State stateOf(const char * name);   // READY: all meshes of the file are finished
bool isAlone(const char * name);    // READY and it only defines models, skeletons and movements that carry the name of the file
bool startsForeign(const char * name); // another file of the list defines something with this name
size_t waitingBytes();              // memory that finished meshes use

// What a file uses from other files. Only asked for if the file is READY, and only once.
struct Need
{
	enum Kind { MODEL, SKELETON, TEXTURE } kind;
	std::string name; // small letters, as it stands in the file
	bool operator < (const Need & other) const { return kind != other.kind ? kind < other.kind : name < other.name; }
};
std::vector<Need> takeNeeds(const char * name);
void finished(const char * name);    // nobody needs the file any more, its memory is given back

// Between these two the meshes of the file are asked for in their order.
void beginFile(const void * file);
void endFile();
bool round(const uint8_t * mesh, size_t size, modelsmooth::Bytes & result); // the content of a W3D_CHUNK_MESH; true if it has rounded parts now, they are in result

} // namespace modelahead
