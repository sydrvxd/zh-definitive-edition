/*
**	Definitive Edition: Prepares model files on other threads, before the match needs them. See modelahead.h.
*/
#include "modelahead.h"

#include "Definitive/Diagnostics/Stalls.h"
#include "WWLib/mappedpages.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace modelahead
{

using modelsmooth::Bytes;

namespace
{

struct Mesh
{
	size_t size = 0;      // of the mesh in the file
	bool done = false, changed = false;
	Bytes data;           // only if it was changed
};

struct File
{
	std::string name;     // small letters, without .w3d
	const uint8_t * at = nullptr;
	size_t size = 0;
	std::vector<Mesh> meshes;
	std::vector<std::string> foreign; // names in this file that belong to other files
	std::vector<Need> needs;
	bool ready = false, taken = false;
	bool first = false;   // the main thread waits for this one, so it does not count how much is finished already
};
typedef std::shared_ptr<File> FilePtr;

const size_t MOST_BYTES = 64u << 20; // the threads wait when so much is finished and not used

std::mutex s_mutex;
std::condition_variable s_wake;
std::deque<FilePtr> s_queue;
std::deque<std::pair<const uint8_t *, size_t> > s_touch;
std::unordered_map<std::string, FilePtr> s_byName;
std::unordered_map<const void *, FilePtr> s_byAddress;
std::unordered_map<std::string, int> s_foreign;
std::vector<std::thread> s_threads;
size_t s_bytes = 0;
std::atomic<bool> s_stop = false;
bool s_addedAll = false;

bool canTake() { return !s_queue.empty() && (s_bytes < MOST_BYTES || s_queue.front()->first); }

FilePtr s_open;           // main thread: the file that is read now
size_t s_nextMesh = 0;

std::string lower(const char * name, size_t length)
{
	std::string s(name, strnlen(name, length));
	for (char & c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

std::string baseName(const char * name)
{
	std::string s = lower(name, 260);
	const size_t dot = s.find('.');
	return dot == std::string::npos ? s : s.substr(0, dot);
}

bool isRounded(const uint8_t * mesh, size_t size)
{
	// The game logic measures the parts of the bridges, therefore they must stay exactly as they are.
	const size_t name = 8 + 8, nameLength = 16;
	return size > name + 2 * nameLength && _strnicmp((const char *)mesh + name, "BRIDGE", 6) != 0
		&& _strnicmp((const char *)mesh + name + nameLength, "NSCC", 4) != 0 // the new models are already round, also the parts in the colour of the player,
		&& std::search(mesh, mesh + size, "nscc", "nscc" + 4) == mesh + size; // which do not use the picture of their model
}

// Calls what(id, content, size) for every chunk in a row.
template <typename What> void forChunks(const uint8_t * p, size_t size, What what)
{
	while (size >= 8)
	{
		const uint32_t id = modelsmooth::get32(p);
		const size_t length = modelsmooth::get32(p + 4) & 0x7fffffffu;
		p += 8;
		size -= 8;
		if (length > size)
			return;
		what(id, p, length);
		p += length;
		size -= length;
	}
}

// What a chunk of a file defines: the part of the name that has to be the name of the file.
void checkNames(File & file, uint32_t id, const uint8_t * p, size_t size, std::vector<std::string> & foreign)
{
	enum { MESH = 0x000, HIERARCHY = 0x100, ANIMATION = 0x200, COMPRESSED_ANIMATION = 0x280, HLOD = 0x700, BOX = 0x740 };
	const uint8_t * h = p + (id == BOX ? 0 : 8); // the first chunk inside is the header, a box has none
	const size_t left = size < (size_t)(h - p) ? 0 : size - (h - p);
	std::string name;
	if (id == MESH && left >= 40)
	{
		name = lower((const char *)h + 24, 16); // the object that the mesh is a part of
		if (name.empty())
			name = lower((const char *)h + 8, 16);
	}
	else if ((id == HIERARCHY || id == ANIMATION || id == COMPRESSED_ANIMATION) && left >= 20)
		name = lower((const char *)h + 4, 16);
	else if (id == HLOD && left >= 24)
		name = lower((const char *)h + 8, 16);
	else if (id == BOX && left >= 40)
	{
		name = lower((const char *)h + 8, 32);
		name = name.substr(0, name.find('.'));
	}
	else
		name = "?"; // particles, lights and other rare things
	if (name != file.name)
		foreign.push_back(name);
}

// The parts of a model that lie in other files, and the pictures of the meshes.
void findNeeds(const File & file, uint32_t id, const uint8_t * p, size_t size, std::set<Need> & needs)
{
	enum { MESH = 0x000, PRELIT_FIRST = 0x023, PRELIT_LAST = 0x026, TEXTURES = 0x030, TEXTURE = 0x031, TEXTURE_NAME = 0x032,
		HLOD = 0x700, HLOD_HEADER = 0x701, LOD_ARRAY = 0x702, SUB_OBJECT = 0x704, AGGREGATE_ARRAY = 0x705 };
	switch (id)
	{
		case MESH: case TEXTURES: case TEXTURE: case HLOD: case LOD_ARRAY: case AGGREGATE_ARRAY: case PRELIT_FIRST: case PRELIT_FIRST + 1:
		case PRELIT_FIRST + 2: case PRELIT_LAST:
			forChunks(p, size, [&](uint32_t inner, const uint8_t * q, size_t length) {
				if (inner != MESH)
					findNeeds(file, inner, q, length, needs);
			});
			break;
		case TEXTURE_NAME:
			needs.insert(Need{ Need::TEXTURE, lower((const char *)p, size) });
			break;
		case HLOD_HEADER:
			if (size >= 40 && p[24] != 0 && lower((const char *)p + 24, 16) != file.name)
				needs.insert(Need{ Need::SKELETON, lower((const char *)p + 24, 16) });
			break;
		case SUB_OBJECT:
			if (size >= 36)
			{
				const std::string name = lower((const char *)p + 4, 32);
				if (name.substr(0, name.find('.')) != file.name)
					needs.insert(Need{ Need::MODEL, name });
			}
			break;
	}
}

// The main thread shall not wait for a single page when it creates the model.
void readPages(const uint8_t * p, size_t size)
{
	volatile uint8_t sum = 0;
	for (size_t i = 0; i < size && !s_stop; i += 4096)
		sum = sum + p[i];
}

void work()
{
	// Below the match and the picture, but not only on the small processors: Windows puts slow threads there, and then a model comes too late.
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	THREAD_POWER_THROTTLING_STATE power = { THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0 };
	SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &power, sizeof(power));

	std::unique_lock<std::mutex> lock(s_mutex);
	while (true)
	{
		s_wake.wait(lock, [] { return s_stop || canTake() || !s_touch.empty() || (s_queue.empty() && s_addedAll); });
		if (s_stop)
			return;
		if (!canTake())
		{
			if (s_touch.empty())
				return;
			const auto data = s_touch.front();
			s_touch.pop_front();
			lock.unlock();
			mappedpages::fetch(data.first, data.second);
			lock.lock();
			continue;
		}
		const FilePtr file = s_queue.front();
		s_queue.pop_front();
		if (file->taken)
			continue;
		lock.unlock();

		// Reading the file for the first time may take long, because it still lies on the disk.
		mappedpages::fetch(file->at, file->size);
		std::vector<std::pair<const uint8_t *, size_t> > meshes;
		std::vector<std::string> foreign;
		std::set<Need> needs;
		forChunks(file->at, file->size, [&](uint32_t id, const uint8_t * p, size_t size) {
			if (id == 0)
				meshes.push_back(std::make_pair(p, size));
			checkNames(*file, id, p, size, foreign);
			findNeeds(*file, id, p, size, needs);
		});
		readPages(file->at, file->size);

		lock.lock();
		file->meshes.resize(meshes.size());
		for (size_t i = 0; i < meshes.size() && !file->taken && !s_stop; ++i)
		{
			lock.unlock();
			Bytes data;
			bool changed = false;
			if (isRounded(meshes[i].first, meshes[i].second))
			{
				data.assign(meshes[i].first, meshes[i].first + meshes[i].second);
				changed = modelsmooth::process(data);
			}
			lock.lock();
			if (file->taken)
				break;
			Mesh & mesh = file->meshes[i];
			mesh.size = meshes[i].second;
			mesh.changed = changed;
			mesh.done = true;
			if (changed)
			{
				s_bytes += data.size();
				mesh.data.swap(data);
			}
		}
		if (!file->taken && !s_stop)
		{
			for (const std::string & name : foreign)
				++s_foreign[name];
			file->foreign.swap(foreign);
			file->needs.assign(needs.begin(), needs.end());
			file->ready = true;
		}
	}
}

// Nobody needs the finished meshes of this file any more. With the lock.
void forget(const FilePtr & file)
{
	if (!file->taken)
		mappedpages::release(file->at, file->size);
	file->taken = true;
	for (Mesh & mesh : file->meshes)
	{
		if (mesh.done && mesh.changed)
			s_bytes -= std::min(s_bytes, mesh.data.size());
		Bytes().swap(mesh.data);
		mesh.done = false;
	}
}

} // namespace

void add(const char * name, const void * file, size_t size, bool first)
{
	const FilePtr f = std::make_shared<File>();
	f->name = baseName(name);
	f->at = static_cast<const uint8_t *>(file);
	f->size = size;
	f->first = first;
	std::lock_guard<std::mutex> lock(s_mutex);
	if (!s_byName.insert(std::make_pair(f->name, f)).second)
		return;
	s_byAddress[file] = f;
	if (first)
		s_queue.push_front(f);
	else
		s_queue.push_back(f);
	// Some processors stay free for the match itself, the picture and the driver of the graphics card.
	const size_t most = std::clamp<size_t>(std::thread::hardware_concurrency() / 4, 1, 4);
	if (s_threads.size() < most)
		s_threads.emplace_back(work);
	s_wake.notify_one();
}

void touch(const void * data, size_t size)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	s_touch.push_back(std::make_pair(static_cast<const uint8_t *>(data), size));
	s_wake.notify_one();
}

std::vector<Need> takeNeeds(const char * name)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	std::vector<Need> needs;
	const auto f = s_byName.find(baseName(name));
	if (f != s_byName.end())
		needs.swap(f->second->needs);
	return needs;
}

void addedAll()
{
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		s_addedAll = true;
	}
	s_wake.notify_all();
}

void stop()
{
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		s_stop = true;
		s_queue.clear();
		s_touch.clear();
	}
	s_wake.notify_all();
	for (std::thread & thread : s_threads)
		thread.join();
	s_threads.clear();
	s_byName.clear();
	s_byAddress.clear();
	s_foreign.clear();
	s_open.reset();
	s_bytes = 0;
	s_stop = s_addedAll = false;
}

void finished(const char * name)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	const auto f = s_byName.find(baseName(name));
	if (f != s_byName.end())
		forget(f->second);
}

State stateOf(const char * name)
{
	const std::unique_lock<std::mutex> lock(s_mutex, std::try_to_lock);
	if (!lock)
		return WAITING; // the match never waits for the other threads, it asks again for the next picture
	const auto f = s_byName.find(baseName(name));
	return f == s_byName.end() ? UNKNOWN : f->second->ready || f->second->taken ? READY : WAITING;
}

bool isAlone(const char * name)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	const auto f = s_byName.find(baseName(name));
	return f != s_byName.end() && f->second->ready && f->second->foreign.empty();
}

bool startsForeign(const char * name)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	return s_foreign.find(baseName(name)) != s_foreign.end();
}

size_t waitingBytes()
{
	std::lock_guard<std::mutex> lock(s_mutex);
	return s_bytes;
}

void beginFile(const void * file)
{
	if (!file || s_byAddress.empty())
		return;
	const auto f = s_byAddress.find(file);
	if (f == s_byAddress.end())
		return;
	s_open = f->second;
	s_nextMesh = 0;
}

void endFile()
{
	if (!s_open)
		return;
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		forget(s_open);
	}
	s_open.reset();
	s_wake.notify_all();
}

bool round(const uint8_t * data, size_t size, Bytes & result)
{
	if (s_open)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		const size_t i = s_nextMesh++;
		if (i < s_open->meshes.size() && s_open->meshes[i].done && s_open->meshes[i].size == size)
		{
			Mesh & mesh = s_open->meshes[i];
			if (mesh.changed)
			{
				s_bytes -= std::min(s_bytes, mesh.data.size());
				result.swap(mesh.data);
				Bytes().swap(mesh.data);
			}
			mesh.done = false;
			return mesh.changed;
		}
	}
	if (!isRounded(data, size))
		return false;
	STALL_CAUSE(ModelRound);
	result.assign(data, data + size);
	return modelsmooth::process(result);
}

} // namespace modelahead
