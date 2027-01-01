// Definitive Edition: One logic frame can be spread over several pictures, see SpreadFrame.h

#include "PreRTS.h"

#include "Common/SpreadFrame.h"
#include "Common/FramePacer.h"
#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/NameKeyGenerator.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Object.h"
#include "GameNetwork/NetworkInterface.h"

#include <exception>
#include <utility>

namespace SpreadFrame
{
bool g_isMeasuring = false;
bool g_isResting = false, g_canRest = false;
Int64 g_restedTime = 0;
UnsignedInt64 g_restedCycles = 0;
UnsignedInt g_numRests = 0;

namespace
{
const double SHOWN_AFTER = 0.5;  // share of the time of a logic frame, after which its result is shown
const double LATEST = 0.85;      // after that the rest is calculated at once, so that the match never gets slower
const double WORTH = 2.0;        // milliseconds: shorter logic frames stay in one piece ...
const double NOT_WORTH = 1.2;    // ... but only change back below this, a change is visible as a small jump
const double LEAST_PART = 0.5;   // milliseconds
const double SURPRISE = 6.0;     // milliseconds: a frame that should have been short is spread from here on
const int TINY_PARTS = 2;        // DEFINITIVE_SPREAD=2: for tests, also without pictures and as fast as possible

double s_perMs = 0;
int s_isOn = -1;
bool s_isSpreading = false;
Int64 s_begin = 0, s_lastPicture = 0;
Int64 s_restAfter = 0;           // 0: goes on to the end
Int64 s_until = 0;               // for the fiber
bool s_isDone = false;
bool s_isInFiber = false;
std::exception_ptr s_error;
void* s_mainFiber = nullptr;
void* s_logicFiber = nullptr;
double s_logicMs = 0;            // average of the last logic frames, follows quickly upwards
double s_spent = 0;              // of the open frame
double s_pictureMs = 0;          // average time of one round of the main loop
FILE* s_file = nullptr;
FILE* s_pictures = nullptr;
FILE* s_steps = nullptr;
int s_depth = 0;

double s_parts[NUM_PARTS];
double s_busy = 0, s_longest = 0; // milliseconds with a processor
double s_cyclesPerMs = 1;
Part s_longestPart = BEGIN;
AsciiString s_longestName, s_longestObject;
Int s_numPieces = 0;

void start()
{
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	s_perMs = frequency.QuadPart / 1000.0;
	const char* on = getenv("DEFINITIVE_SPREAD");
	s_isOn = on ? atoi(on) : 1;
	const char* file = getenv("DEFINITIVE_LOGIC_CSV");
	if (file && *file && (s_file = fopen(file, "w")) != nullptr)
	{
		setvbuf(s_file, nullptr, _IOFBF, 1 << 16);
		fprintf(s_file, "frame,pieces,total,begin,modules,paths,players,partition,end,busy,longest,part,module,object\n");
		if ((s_pictures = fopen((std::string(file) + ".pictures").c_str(), "w")) != nullptr)
			fprintf(s_pictures, "frame,open,wall,busy\n");
		if ((s_steps = fopen((std::string(file) + ".steps").c_str(), "w")) != nullptr)
			fprintf(s_steps, "frame,depth,busy,what,name\n"); // inner steps come before the outer one
		// Other programs may take the processor meanwhile, that makes the number smaller but never bigger.
		for (int i = 0; i < 20; ++i)
		{
			const Int64 begin = now();
			const UnsignedInt64 first = cycles();
			while (now() - begin < s_perMs) {}
			s_cyclesPerMs = std::max(s_cyclesPerMs, (cycles() - first) / ((now() - begin) / s_perMs));
		}
		fprintf(stderr, "INFO: SpreadFrame: %.0f cycles per millisecond\n", s_cyclesPerMs);
		g_isMeasuring = true;
	}
}

double period()
{
	const Int fps = TheNetwork ? (Int)TheNetwork->getFrameRate() : TheFramePacer->getActualLogicTimeScaleFps();
	return 1000.0 / std::max(1, fps > 0 ? fps : LOGICFRAMES_PER_SECOND);
}

#ifdef _WIN32
void __stdcall logicFiber(void*)
{
	for (;;)
	{
		try
		{
			s_isDone = TheGameLogic->calculateFrame(s_until);
		}
		catch (...)
		{
			s_error = std::current_exception(); // the main loop has to get it, a fiber has nobody above it
		}
		SwitchToFiber(s_mainFiber);
	}
}

bool hasFiber()
{
	static bool s_hasTried = false;
	if (!s_hasTried)
	{
		s_hasTried = true;
		s_mainFiber = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
		if (s_mainFiber != nullptr)
			s_logicFiber = CreateFiberEx(1 << 16, 8 << 20, FIBER_FLAG_FLOAT_SWITCH, logicFiber, nullptr);
		if (s_logicFiber == nullptr)
			fprintf(stderr, "INFO: SpreadFrame: no fiber, long calls cannot rest\n");
	}
	return s_logicFiber != nullptr;
}

void switchTo(void* fiber)
{
	SwitchToFiber(fiber);
}
#else
bool hasFiber() { return false; }
void switchTo(void*) {}
#endif

/// Until the call rests again or calculateFrame is left
void enterFiber(Int64 restAfter)
{
	s_restAfter = restAfter;
	g_isResting = false;
	s_isInFiber = true;
	switchTo(s_logicFiber);
	s_isInFiber = false;
	if (s_error)
		std::rethrow_exception(std::exchange(s_error, nullptr));
}

void finish(double ms)
{
	s_logicMs = ms > s_logicMs ? ms : s_logicMs + (ms - s_logicMs) * 0.05;
	if (!g_isMeasuring)
		return;
	static const char* const names[] = { "begin", "modules", "paths", "players", "partition", "end" };
	fprintf(s_file, "%u,%d,%.3f", TheGameLogic->getFrame(), s_numPieces, ms);
	for (int i = 0; i < NUM_PARTS; ++i)
		fprintf(s_file, ",%.3f", s_parts[i]);
	fprintf(s_file, ",%.3f,%.3f,%s,%s,%s\n", s_busy, s_longest, names[s_longestPart], s_longestName.str(), s_longestObject.str());
	if (TheGameLogic->getFrame() % 100 == 0)
		fflush(s_file);
	memset(s_parts, 0, sizeof(s_parts));
	s_longest = s_busy = 0;
	s_longestPart = BEGIN;
	s_longestName.clear();
	s_longestObject.clear();
}

void runPart(double budget)
{
	const Int64 begin = now();
	if (s_isOn == TINY_PARTS)
	{
		++s_numPieces;
		if (TheGameLogic->continueFrame(begin + (Int64)(0.1 * s_perMs)))
		{
			TheGameLogic->closeFrame();
			finish((now() - s_begin) / s_perMs);
		}
		return;
	}
	const double since = (begin - s_begin) / s_perMs;
	const bool isLate = since > period() * LATEST;
	++s_numPieces;
	const bool isReady = TheGameLogic->continueFrame(isLate ? 0 : begin + (Int64)(std::max(budget, LEAST_PART) * s_perMs));
	const Int64 end = now();
	s_spent += (end - begin) / s_perMs;
	// The result is shown at a fixed time after the beginning, otherwise the movement between two logic frames would not be even.
	if (isReady && (end - s_begin) / s_perMs + s_pictureMs * 0.5 >= period() * SHOWN_AFTER)
	{
		TheGameLogic->closeFrame();
		finish(s_spent + (now() - end) / s_perMs);
	}
}

double budgetPerPicture()
{
	const double left = std::max(1.0, (period() * SHOWN_AFTER - (now() - s_begin) / s_perMs) / std::max(0.5, s_pictureMs));
	return std::max(0.0, s_logicMs * 1.2 - s_spent) / left;
}
}

Int64 now()
{
	LARGE_INTEGER time;
	QueryPerformanceCounter(&time);
	return time.QuadPart;
}

UnsignedInt64 cycles()
{
	ULONG64 count = 0;
	QueryThreadCycleTime(GetCurrentThread(), &count);
	return count;
}

bool isOn()
{
	if (s_isOn < 0)
		start();
	return s_isOn != 0;
}

bool isTimeToRest()
{
	static UnsignedInt s_numAsked = 0; // the clock is not for free
	return (++s_numAsked & 7) == 0 && s_restAfter != 0 && now() >= s_restAfter;
}

RestAllowed::RestAllowed()
{
	g_canRest = s_isInFiber;
}

void rest()
{
	const Int64 begin = now();
	const UnsignedInt64 firstCycle = g_isMeasuring ? cycles() : 0;
	++g_numRests;
	g_canRest = false;
	g_isResting = true;
	TheGameLogic->setResting(TRUE);
	switchTo(s_mainFiber);
	TheGameLogic->setResting(FALSE);
	g_canRest = true;
	g_restedTime += now() - begin;
	if (g_isMeasuring)
		g_restedCycles += cycles() - firstCycle;
}

void finishRestNow()
{
	enterFiber(0);
}

bool run(Int64 until)
{
	if (g_isResting)
	{
		enterFiber(until);
		if (g_isResting)
			return false;
		// What has rested keeps to its old time and stops behind the call, so the rest of the time is still free.
		if (s_isDone || isOver(until))
			return s_isDone;
	}
	if (until == 0 || !hasFiber())
		return TheGameLogic->calculateFrame(until);
	s_until = until;
	enterFiber(until);
	return !g_isResting && s_isDone;
}

bool shouldSpread()
{
	if (!isOn() || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || TheGameLogic->isLoadingMap() || TheGameLogic->isLoadingSave())
		return false;
	if (s_isOn == TINY_PARTS)
		return true;
	if (TheGlobalData->m_headless || LanSelfTest_isFast())
		return false;
	s_isSpreading = s_logicMs > (s_isSpreading ? NOT_WORTH : WORTH);
	return s_pictureMs < period() * 0.6;
}

void open()
{
	s_begin = now();
	s_spent = 0;
	s_numPieces = 0;
	TheGameLogic->openFrame(TRUE);
	s_spent = (now() - s_begin) / s_perMs;
	if (TheGameLogic->isFrameOpen() && !s_isSpreading && s_isOn != TINY_PARTS)
	{
		// Expected to be short: then it is shown at once like without spreading
		const Int64 begin = now();
		const bool isReady = TheGameLogic->continueFrame(std::max(begin + (Int64)(LEAST_PART * s_perMs), s_begin + (Int64)(SURPRISE * s_perMs)));
		s_spent += (now() - begin) / s_perMs;
		s_isSpreading = !isReady;
		++s_numPieces;
		if (isReady)
		{
			TheGameLogic->closeFrame();
			finish((now() - s_begin) / s_perMs);
		}
		return;
	}
	if (TheGameLogic->isFrameOpen() && s_spent < budgetPerPicture())
		runPart(budgetPerPicture() - s_spent);
}

void proceed()
{
	runPart(budgetPerPicture());
}

void onPicture()
{
	if (s_isOn < 0)
		start();
	const Int64 time = now();
	if (s_lastPicture != 0)
	{
		const double ms = std::min(100.0, (time - s_lastPicture) / s_perMs);
		s_pictureMs = s_pictureMs == 0 ? ms : s_pictureMs + (ms - s_pictureMs) * 0.05;
	}
	if (s_pictures != nullptr && !TheGlobalData->m_headless)
	{
		// The time since the last call, with the state at its end. "busy" does not count waiting for the graphics card or other programs.
		static UnsignedInt64 s_lastCycles = 0;
		const UnsignedInt64 count = cycles();
		if (s_lastPicture != 0 && TheGameLogic->isInGame())
			fprintf(s_pictures, "%u,%d,%.3f,%.3f\n", TheGameLogic->getFrame(), TheGameLogic->isFrameOpen() ? 1 : 0, (time - s_lastPicture) / s_perMs, (count - s_lastCycles) / s_cyclesPerMs);
		s_lastCycles = count;
	}
	s_lastPicture = time;
}

void add(Part part, Int64 begin, UnsignedInt64 firstCycle, UpdateModule* module)
{
	const double ms = (cycles() - g_restedCycles - firstCycle) / s_cyclesPerMs;
	s_parts[part] += (now() - g_restedTime - begin) / s_perMs;
	s_busy += ms;
	if (ms > s_longest)
	{
		s_longest = ms;
		s_longestPart = part;
		s_longestName = module ? TheNameKeyGenerator->keyToName(module->getModuleNameKey()) : AsciiString::TheEmptyString;
		s_longestObject = module && module->friend_getObject() ? module->friend_getObject()->getTemplate()->getName() : AsciiString::TheEmptyString;
	}
}

void enterStep()
{
	++s_depth;
}

void leaveStep(UnsignedInt64 firstCycle, const char* what, const char* name)
{
	--s_depth;
	const double ms = (cycles() - g_restedCycles - firstCycle) / s_cyclesPerMs;
	if (ms > 1.0 && s_steps != nullptr)
		fprintf(s_steps, "%u,%d,%.3f,%s,%s\n", TheGameLogic->getFrame(), s_depth, ms, what, name);
}

void onWhole(Int64 begin)
{
	s_numPieces = 1;
	finish((now() - begin) / s_perMs);
}
}
