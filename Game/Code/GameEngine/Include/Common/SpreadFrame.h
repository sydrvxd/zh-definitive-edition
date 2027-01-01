// Definitive Edition: One logic frame can be spread over several pictures. The logic stays on the main thread and calculates
// everything in the same order as in one go. It only makes a pause between two modules or two players, in which a picture is
// drawn. The number of pauses depends on the computer, so nothing that is drawn in between may change the game:
// GameLogic::isPictureInOpenFrame() says when that is the case. On by default, environment DEFINITIVE_SPREAD=0 calculates every
// frame in one go, 2 cuts it into tiny pieces for tests.
//
// Some single calls take longer than a whole picture: the search for a way over the map, the search of a computer player for a
// building site. They can rest in the middle, because the logic of a spread frame runs in a fiber: the same thread with a stack of its
// own. Whoever wants something from the path finder meanwhile has to call finishRest() first, the search then goes on to its end.

#pragma once

#include "Lib/BaseType.h"

class UpdateModule;

namespace SpreadFrame
{
enum Part { BEGIN, MODULES, PATHS, PLAYERS, PARTITION, END, NUM_PARTS };

extern bool g_isMeasuring; // DEFINITIVE_LOGIC_CSV=<file>: one line per logic frame, and in <file>.pictures one per picture

Int64 now();
UnsignedInt64 cycles(); // that this thread really had a processor
inline bool isOver(Int64 until) { return until != 0 && now() >= until; }

bool isOn();
bool shouldSpread();        // for the next logic frame
void open();                // begins a frame that is spread and calculates the first part
void proceed();             // the next part, closes the frame when its time has come
void onPicture();           // once per round of the main loop
void onWhole(Int64 begin);  // a logic frame was calculated in one piece

bool run(Int64 until);      // GameLogic::calculateFrame in the fiber, false if it is not at its end

extern bool g_isResting;    // a call rests, and something else is running
extern bool g_canRest;      // the running call may rest
extern Int64 g_restedTime;  // all pauses together, so that they do not count as time of the logic
extern UnsignedInt64 g_restedCycles;
extern UnsignedInt g_numRests;
bool isTimeToRest();
void rest();
void finishRestNow();

/// Inside of long loops of the logic, where nothing of the match is half changed
inline void mayRest() { if (g_canRest && isTimeToRest()) rest(); }
inline void finishRest() { if (g_isResting) finishRestNow(); }

/// Only the parts of the frame in which nothing else is under way may rest.
class RestAllowed
{
public:
	RestAllowed();
	~RestAllowed() { g_canRest = false; }
	RestAllowed(const RestAllowed&) = delete;
	RestAllowed& operator=(const RestAllowed&) = delete;
};

void add(Part part, Int64 begin, UnsignedInt64 cycles, UpdateModule* module);

class Measure
{
public:
	explicit Measure(Part part, UpdateModule* module = nullptr) : m_begin(g_isMeasuring ? now() - g_restedTime : 0), m_cycles(g_isMeasuring ? cycles() - g_restedCycles : 0), m_module(module), m_part(part) {}
	~Measure() { if (m_begin != 0) add(m_part, m_begin, m_cycles, m_module); }
	Measure(const Measure&) = delete;
	Measure& operator=(const Measure&) = delete;

private:
	const Int64 m_begin;
	const UnsignedInt64 m_cycles;
	UpdateModule* const m_module;
	const Part m_part;
};

void enterStep();
void leaveStep(UnsignedInt64 cycles, const char* what, const char* name);

// Where the time of a long call goes: <file>.steps gets a line for every step with more than a millisecond of processor time.
class Step
{
public:
	explicit Step(const char* what, const char* name = "") : m_cycles(g_isMeasuring ? cycles() - g_restedCycles : 0), m_what(what), m_name(name) { if (m_cycles != 0) enterStep(); }
	~Step() { if (m_cycles != 0) leaveStep(m_cycles, m_what, m_name); }
	Step(const Step&) = delete;
	Step& operator=(const Step&) = delete;

private:
	const UnsignedInt64 m_cycles;
	const char* const m_what;
	const char* const m_name;
};
}
