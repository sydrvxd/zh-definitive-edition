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

int postData(const char *url, const void *data, size_t size, const char *code)
{
	int status = 0;
#ifdef _WIN32
	const std::wstring address(url, url + strlen(url)); // plain letters only
	wchar_t host[256], path[256];
	URL_COMPONENTS parts = {sizeof(parts)};
	parts.lpszHostName = host;
	parts.dwHostNameLength = 256;
	parts.lpszUrlPath = path;
	parts.dwUrlPathLength = 256;
	if (size > 0x7fffffff || !WinHttpCrackUrl(address.c_str(), 0, 0, &parts))
		return 0;
	const bool isSecure = parts.nScheme == INTERNET_SCHEME_HTTPS;
	const HINTERNET session = WinHttpOpen(L"ZHDefinitive", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	const HINTERNET connection = session ? WinHttpConnect(session, host, parts.nPort, 0) : nullptr;
	const HINTERNET request = connection ? WinHttpOpenRequest(connection, L"POST", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, isSecure ? WINHTTP_FLAG_SECURE : 0) : nullptr;
	if (request)
	{
		DWORD without = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
		WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without));
		WinHttpSetTimeouts(request, 5000, 5000, 10000, 5000);
		std::wstring headers = L"Content-Type: application/octet-stream\r\n";
		if (*code)
			headers += L"X-Code: " + std::wstring(code, code + strlen(code)) + L"\r\n";
		DWORD answer = 0, length = sizeof(answer);
		if (WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1), const_cast<void *>(data), static_cast<DWORD>(size), static_cast<DWORD>(size), 0) &&
			WinHttpReceiveResponse(request, nullptr) &&
			WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &answer, &length, WINHTTP_NO_HEADER_INDEX))
			status = static_cast<int>(answer);
	}
	for (const HINTERNET handle : {request, connection, session})
		if (handle)
			WinHttpCloseHandle(handle);
#endif
	return status;
}

} // namespace Platform
} // namespace Definitive
