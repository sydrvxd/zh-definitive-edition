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

////////////////////////////////////////////////////////////////////////////////
//
//  PlatformOS.cpp
//  SDL3 / native implementation of OS utility facade (SDL3 linked PRIVATE)
//  GeneralsX @refactor Mr. Meeseeks 21/12/2026 Isolate SDL3 OS utilities from GameEngine
//
////////////////////////////////////////////////////////////////////////////////

#include "Platform/PlatformOS.h"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>

#if defined(SAGE_USE_SDL3)
#include <SDL3/SDL.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace Definitive
{
namespace Platform
{

bool openBrowserURL(const char *url)
{
	if (!url || url[0] == '\0')
	{
		return false;
	}
#if defined(SAGE_USE_SDL3)
	return SDL_OpenURL(url);
#elif defined(_WIN32)
	HINSTANCE hInst = ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
	return (reinterpret_cast<intptr_t>(hInst) > 32);
#else
	return false;
#endif
}

bool canOpenBrowser()
{
#if defined(SAGE_USE_SDL3) || defined(_WIN32)
	return true;
#else
	return false;
#endif
}

int getLogicalCPUCores()
{
#if defined(SAGE_USE_SDL3)
	return SDL_GetNumLogicalCPUCores();
#else
	return static_cast<int>(std::thread::hardware_concurrency());
#endif
}

int getSystemRAMMB()
{
#if defined(SAGE_USE_SDL3)
	return SDL_GetSystemRAM();
#elif defined(_WIN32)
	MEMORYSTATUSEX memStatus;
	memStatus.dwLength = sizeof(memStatus);
	if (GlobalMemoryStatusEx(&memStatus))
	{
		return static_cast<int>(memStatus.ullTotalPhys / (1024ULL * 1024ULL));
	}
	return 0;
#else
	return 0;
#endif
}

#ifdef _WIN32
namespace
{
/// One request to a website, without cookies and sign-in. With https the certificate of the server must be valid.
struct Request
{
	HINTERNET session = nullptr, connection = nullptr, handle = nullptr;

	Request(const wchar_t *verb, const char *url, DWORD without)
	{
		const std::wstring address(url, url + strlen(url)); // plain letters only
		wchar_t host[256], path[1024];
		URL_COMPONENTS parts = {sizeof(parts)};
		parts.lpszHostName = host;
		parts.dwHostNameLength = 256;
		parts.lpszUrlPath = path;
		parts.dwUrlPathLength = 1024;
		if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts))
			return;
		session = WinHttpOpen(L"ZHDefinitive", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		connection = session ? WinHttpConnect(session, host, parts.nPort, 0) : nullptr;
		handle = connection ? WinHttpOpenRequest(connection, verb, path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
		if (!handle)
			return;
		without |= WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
		WinHttpSetOption(handle, WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without));
		DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
		WinHttpSetOption(handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
	}
	~Request()
	{
		for (const HINTERNET each : {handle, connection, session})
			if (each)
				WinHttpCloseHandle(each);
	}
	Request(const Request &) = delete;
	Request &operator=(const Request &) = delete;

	/// Returns the status, or 0 without a connection.
	int send(const std::wstring &headers, const void *data = nullptr, DWORD size = 0)
	{
		DWORD answer = 0, length = sizeof(answer);
		return handle && WinHttpSendRequest(handle, headers.c_str(), static_cast<DWORD>(-1), const_cast<void *>(data), size, size, 0) && WinHttpReceiveResponse(handle, nullptr) &&
			WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &answer, &length, WINHTTP_NO_HEADER_INDEX) ? static_cast<int>(answer) : 0;
	}
};
} // namespace
#endif

int postData(const char *url, const void *data, size_t size, const char *code)
{
#ifdef _WIN32
	Request request(L"POST", url, WINHTTP_DISABLE_REDIRECTS);
	if (!request.handle || size > 0x7fffffff)
		return 0;
	WinHttpSetTimeouts(request.handle, 5000, 5000, 10000, 5000);
	std::wstring headers = L"Content-Type: application/octet-stream\r\n";
	if (*code)
		headers += L"X-Code: " + std::wstring(code, code + strlen(code)) + L"\r\n";
	return request.send(headers, data, static_cast<DWORD>(size));
#else
	return 0;
#endif
}

int getData(const char *url, unsigned long long from, const std::function<bool(int status, const void *data, size_t size)> &take)
{
#ifdef _WIN32
	Request request(L"GET", url, 0);
	if (!request.handle)
		return 0;
	WinHttpSetTimeouts(request.handle, 5000, 5000, 10000, 15000);
	const int status = request.send(from ? L"Range: bytes=" + std::to_wstring(from) + L"-\r\n" : L"Accept: */*\r\n");
	if (status != 200 && status != 206)
		return status;
	std::string piece(1 << 16, '\0');
	for (DWORD size = 0; WinHttpReadData(request.handle, piece.data(), static_cast<DWORD>(piece.size()), &size);)
	{
		if (size == 0)
			return status;
		if (!take(status, piece.data(), size))
			return 0;
	}
#endif
	return 0;
}

} // namespace Platform
} // namespace Definitive
