// Definitive Edition: Looks for a new version, see Update.h

#include "Platform/Update.h"

#include "Platform/PlatformOS.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace Definitive
{
namespace Platform
{
namespace
{
constexpr const char *ADDRESS = "https://zh-definitive.de/update.txt";
constexpr unsigned char KEY[64] = {
	0x90, 0xb4, 0x69, 0xc3, 0x41, 0x3e, 0x96, 0x52, 0xbb, 0xea, 0x7a, 0x22, 0xc3, 0x39, 0x27, 0x75,
	0x2e, 0x2a, 0x15, 0x29, 0xc3, 0x1b, 0x78, 0xae, 0x41, 0xf5, 0x78, 0x36, 0x0b, 0x3e, 0xdf, 0xcc,
	0xcd, 0xec, 0xfb, 0xf0, 0x7a, 0x03, 0x98, 0xa1, 0x6e, 0x62, 0xa0, 0x2b, 0xa1, 0x12, 0xc5, 0x93,
	0xa3, 0x79, 0x9d, 0xd0, 0x51, 0xed, 0x3c, 0x0d, 0x62, 0x7d, 0xad, 0xff, 0xc0, 0xdb, 0x84, 0xb2 };
constexpr const char *FIRST_LINE = "ZH Definitive Edition update 1";
constexpr size_t SIGNATURE = 128, LARGEST_TEXT = 4096;
constexpr unsigned long long LARGEST_SETUP = 1ull << 30;
constexpr const char *TEST = "http://127.0.0.1:";

bool readHex(const std::string &text, unsigned char *bytes, size_t count)
{
	if (text.size() != 2 * count)
		return false;
	for (size_t i = 0; i < text.size(); ++i)
	{
		const char c = text[i];
		const int value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
		if (value < 0)
			return false;
		bytes[i / 2] = static_cast<unsigned char>(i % 2 ? bytes[i / 2] * 16 + value : value);
	}
	return true;
}

/// A version like 0.3.2-123456. The number behind it only tells which files it has, it does not grow.
bool readVersion(const std::string &text, int (&version)[3])
{
	int number = 0, length = 0;
	return text.size() <= 24 && sscanf(text.c_str(), "%3d.%3d.%3d-%6d%n", &version[0], &version[1], &version[2], &number, &length) == 4 && length == static_cast<int>(text.size()) &&
		text.find_first_not_of("0123456789.-") == std::string::npos;
}
} // namespace

#ifdef _WIN32
namespace
{
bool isSigned(const std::string &text, const unsigned char (&signature)[SIGNATURE / 2], const unsigned char (&key)[64])
{
	struct { BCRYPT_ECCKEY_BLOB head; unsigned char point[64]; } blob = {{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32}};
	memcpy(blob.point, key, sizeof(key));
	unsigned char hash[32];
	BCRYPT_KEY_HANDLE handle = nullptr;
	if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(text.data())), static_cast<ULONG>(text.size()), hash, sizeof(hash)) < 0 ||
		BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0) < 0)
		return false;
	const bool isGood = BCryptVerifySignature(handle, nullptr, hash, sizeof(hash), const_cast<PUCHAR>(signature), sizeof(signature), 0) == 0;
	BCryptDestroyKey(handle);
	return isGood;
}

std::string hashFile(HANDLE file)
{
	BCRYPT_HASH_HANDLE handle = nullptr;
	if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &handle, nullptr, 0, nullptr, 0, 0) < 0)
		return "";
	std::string piece(1 << 20, '\0'), text;
	DWORD size = 0;
	bool isGood = true;
	while ((isGood = ReadFile(file, piece.data(), static_cast<DWORD>(piece.size()), &size, nullptr) != 0) && size > 0)
		BCryptHashData(handle, reinterpret_cast<PUCHAR>(piece.data()), size, 0);
	unsigned char hash[32];
	isGood = BCryptFinishHash(handle, hash, sizeof(hash), 0) >= 0 && isGood;
	BCryptDestroyHash(handle);
	char digits[3];
	for (const unsigned char byte : hash)
	{
		snprintf(digits, sizeof(digits), "%02x", byte);
		text += digits;
	}
	return isGood ? text : "";
}

/// Everything about the update. Lives as long as the program, because the threads that use it are not waited for.
struct Updater
{
	std::atomic<UpdateState> state{UpdateState::None};
	std::atomic<int> percent{0};
	std::atomic<bool> isStopped{false};
	std::mutex lock;
	UpdateNews news; // does not change any more as soon as the state is not None

	std::string present, address = ADDRESS;
	unsigned char key[64];
	std::wstring more; // for the setup, in tests
	std::filesystem::path game, folder;
	HANDLE setup = INVALID_HANDLE_VALUE; // open, so that nobody can exchange the file between the check and the start

	std::filesystem::path getSetup() const { return folder / ("ZH-Definitive-Edition-Setup-" + news.version + ".exe"); }
	std::filesystem::path getPart() const { return folder / (news.version + "-" + news.hash.substr(0, 16) + ".part"); }

	void look();
	void load();
	UpdateState loadAll();
	void clean(bool isFound);
};
Updater &getUpdater()
{
	static Updater &updater = *new Updater;
	return updater;
}

/// Deletes the setup of the last update, which may still be open for a moment, and with a new version also what was loaded of other ones.
void Updater::clean(bool isFound)
{
	std::error_code error;
	const std::filesystem::path part = isFound ? getPart() : "";
	for (int i = 0; i < 20 && std::filesystem::exists(folder, error); ++i)
	{
		bool isClean = true;
		std::error_code atEnd; // the loop itself must not throw either
		for (std::filesystem::directory_iterator file(folder, atEnd), end; !atEnd && file != end; file.increment(atEnd))
			if ((file->path().extension() == ".exe" || (isFound && file->path() != part)) && !std::filesystem::remove(file->path(), error))
				isClean = false;
		if (isClean)
			break;
		std::this_thread::sleep_for(std::chrono::seconds(1));
	}
	std::filesystem::remove(folder, error); // only when it is empty
}

void Updater::look()
{
	std::string text;
	const int status = getData(address.c_str(), 0, [&text](int, const void *data, size_t size) {
		text.append(static_cast<const char *>(data), size);
		return text.size() <= LARGEST_TEXT;
	});
	UpdateNews found;
	if (status == 200 && readUpdate(text, key, present, found) && found.address.compare(0, 8, address == ADDRESS ? "https://" : "http://1") == 0)
	{
		{
			const std::lock_guard<std::mutex> guard(lock);
			news = found;
		}
		clean(true);
		state = UpdateState::Available;
	}
	else
		clean(false);
}

UpdateState Updater::loadAll()
{
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	const std::filesystem::path part = getPart();
	unsigned long long there = std::filesystem::exists(part, error) ? std::filesystem::file_size(part, error) : 0;
	if (there > news.size)
		there = 0;
	if (std::filesystem::space(folder, error).available < news.size - there + (16 << 20))
		return UpdateState::NoSpace;

	const HANDLE file = CreateFileW(part.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) // another game is loading it
		return UpdateState::NoConnection;
	bool isWrong = false, isFull = false;
	const auto moveTo = [file, &there](unsigned long long place) {
		LARGE_INTEGER position;
		position.QuadPart = there = place;
		SetFilePointerEx(file, position, nullptr, FILE_BEGIN);
		SetEndOfFile(file);
	};
	moveTo(there);
	for (int trials = 0; there < news.size && trials < 5 && !isWrong && !isFull && !isStopped;)
	{
		const unsigned long long from = there;
		bool isFirst = true;
		getData(news.address.c_str(), from, [&](int status, const void *data, size_t size) {
			if (isFirst && status == 200 && from > 0) // the server sends all of it again
				moveTo(0);
			isFirst = false;
			DWORD written = 0;
			if (there + size > news.size)
				isWrong = true;
			else if (!WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) || written != size)
				isFull = true;
			else
				there += size;
			percent = static_cast<int>(there * 100 / news.size);
			return !isWrong && !isFull && !isStopped;
		});
		trials = there > from ? 0 : trials + 1;
		for (int i = 0; i < 10 * trials && !isStopped; ++i) // longer every time
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	CloseHandle(file);
	if (isFull)
		return UpdateState::NoSpace;
	if (there < news.size && !isWrong)
		return isStopped ? UpdateState::Available : UpdateState::NoConnection;

	const std::filesystem::path path = getSetup();
	if (!isWrong && MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		setup = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (setup != INVALID_HANDLE_VALUE && hashFile(setup) == news.hash)
		return UpdateState::Ready;
	if (setup != INVALID_HANDLE_VALUE)
		CloseHandle(setup);
	setup = INVALID_HANDLE_VALUE;
	std::filesystem::remove(path, error);
	std::filesystem::remove(part, error);
	return UpdateState::Damaged;
}

void Updater::load()
{
	state = loadAll();
}
} // namespace

bool readUpdate(const std::string &text, const unsigned char (&key)[64], const std::string &present, UpdateNews &news)
{
	unsigned char signature[SIGNATURE / 2];
	if (text.size() > LARGEST_TEXT || text.size() <= SIGNATURE || text[SIGNATURE] != '\n' || !readHex(text.substr(0, SIGNATURE), signature, sizeof(signature)))
		return false;
	const std::string content = text.substr(SIGNATURE + 1);
	if (!isSigned(content, signature, key))
		return false;

	// Only our own text gets here. Later versions may add lines at the end.
	std::istringstream lines(content);
	std::string first, line, values[4];
	static constexpr const char *const NAMES[] = {"version ", "setup ", "size ", "sha256 "};
	std::getline(lines, first);
	for (size_t i = 0; i < 4; ++i)
	{
		if (!std::getline(lines, line) || line.compare(0, strlen(NAMES[i]), NAMES[i]) != 0)
			return false;
		values[i] = line.substr(strlen(NAMES[i]));
	}
	int offered[3], installed[3];
	unsigned char hash[32];
	const std::string &address = values[1];
	const unsigned long long size = strtoull(values[2].c_str(), nullptr, 10);
	if (first != FIRST_LINE || !readVersion(values[0], offered) || !readVersion(present + "-0", installed) || !readHex(values[3], hash, sizeof(hash)) || size == 0 || size > LARGEST_SETUP)
		return false;
	if ((address.compare(0, 8, "https://") != 0 && address.compare(0, strlen(TEST), TEST) != 0) || address.size() > 500 ||
		std::any_of(address.begin(), address.end(), [](char c) { return c <= ' ' || c > '~' || c == '"'; }))
		return false;
	if (!std::lexicographical_compare(installed, installed + 3, offered, offered + 3))
		return false;
	news.version = values[0];
	news.address = address;
	news.size = size;
	news.hash = values[3];
	return true;
}

void lookForUpdate(const std::string &present)
{
	static bool isDone = false;
	if (isDone)
		return;
	isDone = true;
	wchar_t path[1024];
	const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
	if (length == 0 || length >= std::size(path))
		return;
	Updater &updater = getUpdater();
	std::error_code error;
	updater.game = std::filesystem::path(path).parent_path();
	if (!std::filesystem::exists(updater.game / "Setup" / "Files.txt", error))
		return;
	updater.present = present;
	memcpy(updater.key, KEY, sizeof(KEY));
	if (const char *test = getenv("DEFINITIVE_UPDATE_TEST")) // address, public key and options for the setup, only with a server on this computer
	{
		std::istringstream words(test);
		std::string key, more;
		if (!(words >> updater.address >> key) || updater.address.compare(0, strlen(TEST), TEST) != 0 || !readHex(key, updater.key, sizeof(updater.key)))
			return;
		std::getline(words, more);
		updater.more.assign(more.begin(), more.end());
	}
	else if (getenv("DEFINITIVE_OFFSCREEN"))
		return;
	updater.folder = std::filesystem::temp_directory_path(error) / "ZHDefinitive-Update";
	if (!error)
		std::thread([&updater]() { updater.look(); }).detach();
}

UpdateState getUpdate(UpdateNews &news, int &percent)
{
	Updater &updater = getUpdater();
	const UpdateState state = updater.state;
	percent = updater.percent;
	if (state != UpdateState::None)
	{
		const std::lock_guard<std::mutex> guard(updater.lock);
		news = updater.news;
	}
	return state;
}

void loadUpdate()
{
	Updater &updater = getUpdater();
	const UpdateState state = updater.state;
	if (state == UpdateState::None || state == UpdateState::Loading || state == UpdateState::Ready)
		return;
	updater.isStopped = false;
	updater.state = UpdateState::Loading;
	std::thread([&updater]() { updater.load(); }).detach();
}

void stopUpdate()
{
	getUpdater().isStopped = true;
}

bool startUpdate()
{
	Updater &updater = getUpdater();
	if (updater.state != UpdateState::Ready)
		return false;
	const std::wstring setup = updater.getSetup().wstring();
	std::wstring line = L"\"" + setup + L"\" /UPDATE \"/D=" + updater.game.wstring() + L"\"" + updater.more;
	STARTUPINFOW start = {sizeof(start)};
	PROCESS_INFORMATION process = {};
	if (!CreateProcessW(setup.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, updater.folder.c_str(), &start, &process))
		return false;
	AllowSetForegroundWindow(process.dwProcessId);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return true;
}

#else // only the setup for Windows can update the game

bool readUpdate(const std::string &, const unsigned char (&)[64], const std::string &, UpdateNews &) { return false; }
void lookForUpdate(const std::string &) {}
UpdateState getUpdate(UpdateNews &, int &) { return UpdateState::None; }
void loadUpdate() {}
void stopUpdate() {}
bool startUpdate() { return false; }

#endif

} // namespace Platform
} // namespace Definitive
