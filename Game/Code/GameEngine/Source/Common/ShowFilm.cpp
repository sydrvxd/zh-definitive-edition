// Definitive Edition: A film of a scene of ShowDemo.cpp, see ShowFilm.h.

#include "PreRTS.h"

#include "Common/FramePacer.h"
#include "Common/LanSelfTest.h"
#include "Common/ShowFilm.h"
#include "GameClient/Display.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr Int PICTURES_PER_SECOND = 60, SAMPLES_PER_SECOND = 48000;
constexpr size_t MOST_WAITING = 6;

bool s_isOn = false, s_isRunning = false, s_takesPixels = false;
Real s_speed = 1.0f, s_ground = 0.0f;
Int s_sinceLogic = 0, s_numPictures = 0;
double s_soundRest = 0.0;
FILE* s_sound = nullptr;

HANDLE s_pipe = nullptr, s_process = nullptr;
std::thread s_writer;
std::mutex s_mutex;
std::condition_variable s_changed;
std::deque<std::vector<unsigned char>> s_waiting;
bool s_isLast = false, s_hasFailed = false;

void write()
{
	for (;;)
	{
		std::vector<unsigned char> picture;
		{
			std::unique_lock<std::mutex> lock(s_mutex);
			s_changed.wait(lock, [] { return !s_waiting.empty() || s_isLast; });
			if (s_waiting.empty())
				return;
			picture = std::move(s_waiting.front());
			s_waiting.pop_front();
		}
		s_changed.notify_all();
		for (size_t at = 0; at < picture.size() && !s_hasFailed;)
		{
			DWORD written = 0;
			if (!WriteFile(s_pipe, picture.data() + at, (DWORD)std::min<size_t>(picture.size() - at, 1 << 22), &written, nullptr))
				s_hasFailed = true;
			at += written;
		}
	}
}

void replace(std::string& text, const char* what, Int number)
{
	const size_t at = text.find(what);
	if (at != std::string::npos)
		text.replace(at, strlen(what), std::to_string(number));
}

bool open(Int width, Int height)
{
	std::string command = getenv("DEFINITIVE_FILM");
	replace(command, "%w", width);
	replace(command, "%h", height);
	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), nullptr, TRUE };
	HANDLE read = nullptr;
	if (!CreatePipe(&read, &s_pipe, &inherit, 1 << 24))
		return false;
	SetHandleInformation(s_pipe, HANDLE_FLAG_INHERIT, 0);
	STARTUPINFOA info = { sizeof(info) };
	info.dwFlags = STARTF_USESTDHANDLES;
	info.hStdInput = read;
	info.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
	info.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	PROCESS_INFORMATION process = {};
	const bool isStarted = CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &info, &process) != 0;
	CloseHandle(read);
	if (!isStarted)
		return false;
	CloseHandle(process.hThread);
	s_process = process.hProcess;
	s_writer = std::thread(write);
	return true;
}
}

bool ShowFilm_isWanted()
{
	static const bool isWanted = getenv("DEFINITIVE_FILM") != nullptr;
	return isWanted;
}

bool ShowFilm_isOn() { return s_isOn; }
float ShowFilm_getStep() { return s_speed / PICTURES_PER_SECOND; }
void ShowFilm_onPicture() { ++s_sinceLogic; }

bool ShowFilm_takeLogicFrame()
{
	const Int due = std::max(1, (Int)lroundf(PICTURES_PER_SECOND / (s_speed * LOGICFRAMES_PER_SECOND)));
	if (s_sinceLogic < due)
		return false;
	if (s_sinceLogic > due && s_isRunning)
		LanSelfTest_log("FILM late logic frame");
	s_sinceLogic = 0;
	return true;
}

bool ShowFilm_getGround(float& height)
{
	if (s_isOn)
		height = s_ground;
	return s_isOn;
}

bool ShowFilm_takesPixels() { return s_takesPixels; }

void ShowFilm_addPixels(const void* pixels, int pitch, int width, int height)
{
	if (!s_process && !s_hasFailed && !open(width, height))
	{
		s_hasFailed = true;
		LanSelfTest_log("FILM the other program does not start");
	}
	if (s_hasFailed)
		return;
	std::vector<unsigned char> picture((size_t)width * height * 4);
	for (Int y = 0; y < height; ++y)
		memcpy(picture.data() + (size_t)y * width * 4, (const unsigned char*)pixels + (size_t)y * pitch, (size_t)width * 4);
	{
		std::unique_lock<std::mutex> lock(s_mutex);
		s_changed.wait(lock, [] { return s_waiting.size() < MOST_WAITING; });
		s_waiting.push_back(std::move(picture));
	}
	s_changed.notify_all();
	++s_numPictures;
}

int ShowFilm_getSoundFrames()
{
	const double seconds = s_isOn ? 1.0 / PICTURES_PER_SECOND : std::clamp((double)TheFramePacer->getUpdateTime(), 0.0, 0.1);
	s_soundRest += seconds * SAMPLES_PER_SECOND;
	const Int count = (Int)s_soundRest;
	s_soundRest -= count;
	return count;
}

void ShowFilm_addSound(const float* samples, int numFrames)
{
	if (s_sound && s_isRunning)
		fwrite(samples, sizeof(float) * 2, numFrames, s_sound);
}

void ShowFilm_start()
{
	s_isOn = true;
	s_sinceLogic = 0;
	if (const char* name = getenv("DEFINITIVE_FILM_SOUND"))
		s_sound = fopen(name, "wb");
}

void ShowFilm_setSpeed(float speed) { s_speed = std::clamp(speed, 0.05f, 1.0f); }
void ShowFilm_setGround(float height) { s_ground = height; }
void ShowFilm_run(bool isRunning) { s_isRunning = isRunning; }

void ShowFilm_takePicture()
{
	s_takesPixels = true;
	TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
	s_takesPixels = false;
}

int ShowFilm_end()
{
	s_isRunning = false;
	if (s_writer.joinable())
	{
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			s_isLast = true;
		}
		s_changed.notify_all();
		s_writer.join();
		CloseHandle(s_pipe);
		WaitForSingleObject(s_process, 120000);
		CloseHandle(s_process);
	}
	if (s_sound)
		fclose(s_sound);
	s_sound = nullptr;
	if (s_hasFailed)
		LanSelfTest_log("FILM the other program did not take all pictures");
	return s_numPictures;
}
