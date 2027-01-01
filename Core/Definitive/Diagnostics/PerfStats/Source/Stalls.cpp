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

#include "Definitive/Diagnostics/Stalls.h"

#include <algorithm>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace Definitive
{
namespace Diagnostics
{
namespace Stalls
{

bool g_on = false;

namespace
{
const char *const s_names[] =
{
	"other", "test", "sound", "network", "messages", "radar",
	"logic", "path", "ai", "modules", "partition", "checksum", "script", "repair",
	"client", "drawables", "terrain_update", "view_update", "particles", "physics", "window", "interface_update",
	"draw", "scene", "terrain", "trees", "shadows", "water", "postprocess", "interface", "sorting", "skins", "rigid",
	"load_ahead", "model_file", "model_round", "model_create", "mesh_buffers", "texture_begin", "texture_apply", "texture_now", "recolor", "sound_file",
	"shader", "pipeline", "buffer", "upload", "submit", "wait_upload", "wait_card", "wait_screen", "wait_idle", "present", "pause"
};
static_assert(sizeof(s_names) / sizeof(s_names[0]) == static_cast<size_t>(Cause::Count));

constexpr size_t kCauses = static_cast<size_t>(Cause::Count);
constexpr int kDepth = 64;

using Clock = std::chrono::steady_clock;

FILE *s_file = nullptr;
double s_limit = 25.0;
std::thread::id s_thread;
Clock::time_point s_last, s_pictureBegin, s_phaseBegin;
Cause s_stack[kDepth];
int s_depth = 0;
double s_time[kCauses], s_busy[kCauses], s_total[kCauses], s_slowTotal[kCauses];
std::vector<float> s_pictures, s_own, s_busyMs;
std::vector<double> s_causes; // kCauses values per picture, for the slowest percent
std::string s_notes, s_phase;
int s_numNotes = 0;
uint64_t s_cycles = 0;
double s_cyclesPerMs = 0, s_longest = 0;
std::string s_longestName;

uint64_t threadCycles()
{
#ifdef _WIN32
	ULONG64 cycles = 0;
	QueryThreadCycleTime(GetCurrentThread(), &cycles);
	return cycles;
#else
	return 0;
#endif
}

double toMs(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

void account()
{
	const Clock::time_point now = Clock::now();
	const Cause cause = s_depth == 0 ? Cause::Other : s_stack[std::min(s_depth, kDepth) - 1];
	const uint64_t cycles = threadCycles();
	s_time[static_cast<size_t>(cause)] += toMs(now - s_last);
	s_busy[static_cast<size_t>(cause)] += s_cyclesPerMs > 0 ? (cycles - s_cycles) / s_cyclesPerMs : 0;
	s_last = now;
	s_cycles = cycles;
}

// In these places the thread may wait for the disk, for the graphics card or for the screen, which belongs to the game.
bool mayWait(size_t cause)
{
	switch (static_cast<Cause>(cause))
	{
		case Cause::ModelFile: case Cause::TextureBegin: case Cause::TextureApply: case Cause::TextureNow: case Cause::SoundFile: case Cause::WaitUpload:
		case Cause::WaitCard: case Cause::WaitScreen: case Cause::WaitIdle: case Cause::Present: case Cause::Pause: case Cause::Repair:
			return true;
		default:
			return false;
	}
}

bool isMeasured() { return std::this_thread::get_id() == s_thread; }

std::string describe(const double *times, double least)
{
	std::vector<size_t> order;
	for (size_t i = 0; i < kCauses; ++i)
		if (times[i] >= least)
			order.push_back(i);
	std::sort(order.begin(), order.end(), [times](size_t a, size_t b) { return times[a] > times[b]; });
	std::string text;
	char part[60];
	for (size_t i : order)
	{
		snprintf(part, sizeof(part), " %s=%.1f", s_names[i], times[i]);
		text += part;
	}
	return text;
}
} // namespace

void enable(const char *file, double limitMs)
{
	if (s_file || !file || !*file)
		return;
	s_file = fopen(file, "w");
	if (!s_file)
		return;
	setvbuf(s_file, nullptr, _IOFBF, 1 << 16);
	s_limit = limitMs > 0 ? limitMs : 25.0;
	s_thread = std::this_thread::get_id();
#ifdef _WIN32
	// Busy loops show how many cycles of the thread belong to a millisecond. The highest value is one that no other program interrupted.
	for (int i = 0; i < 20; ++i)
	{
		const Clock::time_point start = Clock::now();
		const uint64_t first = threadCycles();
		while (toMs(Clock::now() - start) < 0.5) {}
		s_cyclesPerMs = std::max(s_cyclesPerMs, (threadCycles() - first) / toMs(Clock::now() - start));
	}
#endif
	g_on = true;
	begin("all");
}

void enter(Cause cause)
{
	if (!isMeasured())
		return;
	account();
	if (s_depth < kDepth)
		s_stack[s_depth] = cause;
	++s_depth;
}

void leave()
{
	if (!isMeasured() || s_depth == 0)
		return;
	account();
	--s_depth;
}

void note(const char *what, const char *name)
{
	if (!g_on || !isMeasured() || ++s_numNotes > 12)
		return;
	s_notes += ' ';
	s_notes += what;
	s_notes += ':';
	s_notes += name ? name : "?";
}

void endPicture(uint32_t logicFrame)
{
	if (!g_on || !isMeasured())
		return;
	account();
	const double ms = toMs(s_last - s_pictureBegin), work = ms - s_time[static_cast<size_t>(Cause::Pause)];
	double busy = 0, own = 0;
	for (size_t i = 0; i < kCauses; ++i)
	{
		busy += s_busy[i];
		own += mayWait(i) ? s_time[i] : std::min(s_time[i], s_busy[i]);
	}
	s_pictures.push_back(static_cast<float>(ms));
	s_own.push_back(static_cast<float>(own));
	s_busyMs.push_back(static_cast<float>(busy));
	s_causes.insert(s_causes.end(), s_time, s_time + kCauses);
	for (size_t i = 0; i < kCauses; ++i)
		s_total[i] += s_time[i];
	if (work >= s_limit)
	{
		// own = without the time that other programs took away, busy = time in which the thread really had a processor
		fprintf(s_file, "SLOW %s t=%.1f frame=%u own=%.1f ms=%.1f busy=%.1f%s", s_phase.c_str(), toMs(s_last - s_phaseBegin) / 1000.0, logicFrame, own, ms, busy, describe(s_time, 0.5).c_str());
		if (own >= s_limit)
			fprintf(s_file, " # busy:%s", describe(s_busy, 0.5).c_str());
		if (s_longest > 0)
			fprintf(s_file, " longest=%s:%.1f", s_longestName.c_str(), std::min(s_longest, busy));
		if (s_numNotes > 0)
			fprintf(s_file, " |%s%s", s_notes.c_str(), s_numNotes > 12 ? (" and " + std::to_string(s_numNotes - 12) + " more").c_str() : "");
		fputc('\n', s_file);
	}
	memset(s_time, 0, sizeof(s_time));
	memset(s_busy, 0, sizeof(s_busy));
	s_longest = 0;
	s_notes.clear();
	s_numNotes = 0;
	s_last = s_pictureBegin = Clock::now(); // the time for writing is not counted
	s_cycles = threadCycles();
	if (s_phase == "all" && s_pictures.size() >= 5000)
		begin("all"); // a normal match: keeps the file up to date and the lists short
}

// Only the clock: a match with 1000 objects asks some thousand times per picture, and the cycles of a thread cost a call into Windows.
double blockStart() { return isMeasured() ? toMs(Clock::now().time_since_epoch()) : 0.0; }

void blockEnd(double started, const char *what, const char *name)
{
	const double ms = blockStart() - started;
	if (ms <= s_longest)
		return;
	s_longest = ms;
	s_longestName = std::string(what ? what : "?") + "/" + (name ? name : "?");
}

void text(const char *format, ...)
{
	if (!s_file)
		return;
	va_list values;
	va_start(values, format);
	vfprintf(s_file, format, values);
	va_end(values);
	fputc('\n', s_file);
}

void begin(const char *phase)
{
	if (!g_on)
		return;
	if (!s_pictures.empty())
		end();
	s_phase = phase;
	s_pictures.clear();
	s_own.clear();
	s_busyMs.clear();
	s_causes.clear();
	memset(s_time, 0, sizeof(s_time));
	memset(s_total, 0, sizeof(s_total));
	s_notes.clear();
	s_numNotes = 0;
	s_cycles = threadCycles();
	s_last = s_pictureBegin = s_phaseBegin = Clock::now();
}

Summary end()
{
	Summary sum;
	const size_t count = s_pictures.size();
	if (!g_on || count == 0)
		return sum;
	std::vector<size_t> order(count);
	for (size_t i = 0; i < count; ++i)
	{
		order[i] = i;
		sum.average += s_pictures[i] / count;
		sum.over25 += s_pictures[i] > 25.0f;
		sum.over50 += s_pictures[i] > 50.0f;
	}
	std::sort(order.begin(), order.end(), [](size_t a, size_t b) { return s_pictures[a] < s_pictures[b]; });
	sum.pictures = static_cast<uint32_t>(count);
	sum.median = s_pictures[order[count / 2]];
	sum.worst = s_pictures[order[count - 1]];
	const size_t slow = std::max<size_t>(1, count / 100);
	memset(s_slowTotal, 0, sizeof(s_slowTotal));
	for (size_t i = count - slow; i < count; ++i)
	{
		sum.slow1 += s_pictures[order[i]] / slow;
		for (size_t c = 0; c < kCauses; ++c)
			s_slowTotal[c] += s_causes[order[i] * kCauses + c] / slow;
	}
	for (size_t c = 0; c < kCauses; ++c)
		s_total[c] /= count;
	const auto evaluate = [&](std::vector<float> values, double &average, double &slow1, double &worst, uint32_t &over25, uint32_t &over50)
	{
		std::sort(values.begin(), values.end());
		for (size_t i = 0; i < count; ++i)
		{
			average += values[i] / count;
			slow1 += i >= count - slow ? values[i] / slow : 0;
			over25 += values[i] > 25.0f;
			over50 += values[i] > 50.0f;
		}
		worst = values.back();
	};
	evaluate(s_own, sum.ownAverage, sum.ownSlow1, sum.ownWorst, sum.ownOver25, sum.ownOver50);
	evaluate(s_busyMs, sum.busyAverage, sum.busySlow1, sum.busyWorst, sum.busyOver25, sum.busyOver50);
	fprintf(s_file, "PHASE %s pictures=%u fps=%.1f average=%.2f median=%.2f slow1=%.2f worst=%.2f over25=%u over50=%u own=%.2f ownslow1=%.2f ownworst=%.2f own25=%u own50=%u busy=%.2f busyslow1=%.2f busyworst=%.2f busy25=%u busy50=%u\n", s_phase.c_str(), sum.pictures, 1000.0 / sum.average, sum.average, sum.median, sum.slow1, sum.worst, sum.over25, sum.over50,
		sum.ownAverage, sum.ownSlow1, sum.ownWorst, sum.ownOver25, sum.ownOver50, sum.busyAverage, sum.busySlow1, sum.busyWorst, sum.busyOver25, sum.busyOver50);
	fprintf(s_file, "AVERAGE %s%s\n", s_phase.c_str(), describe(s_total, 0.02).c_str());
	fprintf(s_file, "SLOWEST %s%s\n", s_phase.c_str(), describe(s_slowTotal, 0.1).c_str());
	fflush(s_file);
	s_pictures.clear();
	s_own.clear();
	s_busyMs.clear();
	s_causes.clear();
	return sum;
}

} // namespace Stalls
} // namespace Diagnostics
} // namespace Definitive
