/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// Records every picture that takes too long together with its causes. Used by Tests/Lan/smooth.ps1 and, with
// DEFINITIVE_STALLS=<file>, in every normal match. Costs one comparison per place when it is off.

#pragma once

#include <cstdint>

namespace Definitive
{
namespace Diagnostics
{
namespace Stalls
{

// The time of a picture is divided among these causes. Inner places are not counted for the outer ones.
enum class Cause : uint8_t
{
	Other, Test, Sound, Network, Messages, Radar,
	Logic, Path, AI, Modules, Partition, Checksum, Script, Repair,
	Client, Drawables, TerrainUpdate, ViewUpdate, Particles, Physics, Window, InterfaceUpdate,
	Draw, Scene, Terrain, Trees, Shadows, Water, PostProcess, Interface, Sorting, Skins, Rigid,
	LoadAhead, ModelFile, ModelRound, ModelCreate, MeshBuffers, TextureBegin, TextureApply, TextureNow, Recolor, SoundFile,
	Shader, Pipeline, Buffer, Upload, Submit, WaitUpload, WaitCard, WaitScreen, WaitIdle, Present, Pause,
	Count
};

extern bool g_on; // only read by the places

struct Summary
{
	uint32_t pictures = 0;
	double average = 0, median = 0, slow1 = 0, worst = 0; // milliseconds, slow1 = average of the slowest percent
	uint32_t over25 = 0, over50 = 0;
	// The same without the time that other programs took away from this thread: the time in which it really worked, plus
	// waiting for files, for the graphics card and for the screen.
	double ownAverage = 0, ownSlow1 = 0, ownWorst = 0;
	uint32_t ownOver25 = 0, ownOver50 = 0;
	double busyAverage = 0, busySlow1 = 0, busyWorst = 0; ///< only the time in which the thread had a processor, the same with other programs beside it
	uint32_t busyOver25 = 0, busyOver50 = 0;
};

void enable(const char *file, double limitMs); // the calling thread is the one that is measured
void enter(Cause cause);
void leave();
void note(const char *what, const char *name); // what was loaded or created in this picture
void endPicture(uint32_t logicFrame);
double blockStart();
void blockEnd(double started, const char *what, const char *name); // the longest piece of a picture that nothing interrupts
void begin(const char *phase); // starts a new list
void text(const char *format, ...); // a line of its own in the file
Summary end();                 // writes the summary of the phase into the file

class Scope
{
public:
	explicit Scope(Cause cause) : m_on(g_on) { if (m_on) enter(cause); }
	~Scope() { if (m_on) leave(); }
	Scope(const Scope &) = delete;
	Scope &operator=(const Scope &) = delete;

private:
	const bool m_on;
};

// For the pieces of a long list, for example the modules of all objects. The names are only asked for when the piece was long.
template <typename What, typename Name> class Block
{
public:
	Block(What what, Name name) : m_what(what), m_name(name), m_started(g_on ? blockStart() : 0.0) {}
	~Block()
	{
		if (m_started > 0.0 && blockStart() - m_started > 1.0)
			blockEnd(m_started, m_what(), m_name());
	}
	Block(const Block &) = delete;
	Block &operator=(const Block &) = delete;

private:
	What m_what;
	Name m_name;
	const double m_started;
};

} // namespace Stalls
} // namespace Diagnostics
} // namespace Definitive

#define STALL_CAUSE_2(cause, line) Definitive::Diagnostics::Stalls::Scope stallScope##line(Definitive::Diagnostics::Stalls::Cause::cause)
#define STALL_CAUSE_1(cause, line) STALL_CAUSE_2(cause, line)
#define STALL_CAUSE(cause) STALL_CAUSE_1(cause, __LINE__)
