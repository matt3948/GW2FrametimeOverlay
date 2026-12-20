///----------------------------------------------------------------------------------------------------
/// Name         :  Platform.cpp
/// Description  :  See Platform.h.
///----------------------------------------------------------------------------------------------------

#include "Platform.h"

#include <Windows.h>
#include <shlobj.h>

#include <cstring>

namespace Platform
{
	namespace
	{
		bool DetectWine()
		{
			const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
			return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
		}
	}

	bool IsWine()
	{
		static const bool wine = DetectWine();
		return wine;
	}

	std::string WineVersion()
	{
		if (!IsWine()) return {};
		using Fn = const char* (*)(void);
		const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
		const auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "wine_get_version")));
		return fn ? std::string(fn()) : std::string();
	}

	std::string LinuxToWin(const std::string& linuxPath)
	{
		std::string out = "Z:" + linuxPath;
		for (char& c : out)
			if (c == '/') c = '\\';
		return out;
	}

	std::string ReadWinFile(const std::string& winPath, size_t maxBytes)
	{
		const HANDLE h = CreateFileA(winPath.c_str(), GENERIC_READ,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h == INVALID_HANDLE_VALUE) return {};

		std::string out;
		char buf[4096];
		DWORD got = 0;
		while (out.size() < maxBytes && ReadFile(h, buf, sizeof(buf), &got, nullptr) && got > 0)
			out.append(buf, got);
		CloseHandle(h);
		return out;
	}

	std::string ReadLinuxFile(const std::string& linuxPath, size_t maxBytes)
	{
		if (!IsWine()) return {};
		return ReadWinFile(LinuxToWin(linuxPath), maxBytes);
	}

	bool LinuxFileExists(const std::string& linuxPath)
	{
		if (!IsWine()) return false;
		return GetFileAttributesA(LinuxToWin(linuxPath).c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	std::vector<std::string> ListLinuxDir(const std::string& linuxPath)
	{
		std::vector<std::string> names;
		if (!IsWine()) return names;

		WIN32_FIND_DATAA fd{};
		const std::string pattern = LinuxToWin(linuxPath) + "\\*";
		const HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
		if (h == INVALID_HANDLE_VALUE) return names;
		do
		{
			if (std::strcmp(fd.cFileName, ".") != 0 && std::strcmp(fd.cFileName, "..") != 0)
				names.emplace_back(fd.cFileName);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
		return names;
	}

	std::string GetEnv(const char* name)
	{
		char buf[1024];
		const DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
		if (n == 0 || n >= sizeof(buf)) return {};
		return std::string(buf, n);
	}

	std::string KnownFolder(int csidl)
	{
		char buf[MAX_PATH];
		if (SHGetFolderPathA(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf) != S_OK) return {};
		return buf;
	}

	uint64_t UnixTimeSeconds()
	{
		FILETIME ft;
		GetSystemTimeAsFileTime(&ft);
		ULARGE_INTEGER u;
		u.LowPart = ft.dwLowDateTime;
		u.HighPart = ft.dwHighDateTime;
		return (u.QuadPart - 116444736000000000ULL) / 10000000ULL;
	}

	unsigned LogicalCpuCount()
	{
		SYSTEM_INFO si;
		GetSystemInfo(&si);
		return si.dwNumberOfProcessors;
	}

	bool MemoryStatus(double& totalGB, double& availGB)
	{
		MEMORYSTATUSEX ms{};
		ms.dwLength = sizeof(ms);
		if (!GlobalMemoryStatusEx(&ms)) return false;
		totalGB = (double)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
		availGB = (double)ms.ullAvailPhys / (1024.0 * 1024.0 * 1024.0);
		return true;
	}
}
