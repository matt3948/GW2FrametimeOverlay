///----------------------------------------------------------------------------------------------------
/// Name         :  Platform.h
/// Description  :  Access to the host platform. Under Proton/Wine the Linux root is mapped to the Z:
///                 drive, so /proc, /sys and /etc can be read with ordinary Win32 file calls.
///                 Native Windows returns empty results for Linux paths.
///----------------------------------------------------------------------------------------------------

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Platform
{
	/// True when this DLL runs inside Wine (Proton). Detected through ntdll's wine_get_version export.
	bool IsWine();

	/// Proton / Wine version string such as "wine-10.0", or "" on native Windows.
	std::string WineVersion();

	/// "/proc/self/stat" -> "Z:\proc\self\stat"
	std::string LinuxToWin(const std::string& linuxPath);

	/// Reads a Linux file (through Z:). Empty when missing or not running under Wine.
	std::string ReadLinuxFile(const std::string& linuxPath, size_t maxBytes = 256 * 1024);

	/// Reads a Windows path. Empty when missing.
	std::string ReadWinFile(const std::string& winPath, size_t maxBytes = 256 * 1024);

	bool LinuxFileExists(const std::string& linuxPath);

	/// Entry names of a Linux directory (without "." and ".."). Empty when not under Wine.
	std::vector<std::string> ListLinuxDir(const std::string& linuxPath);

	/// Environment variable of this process, "" if not set.
	std::string GetEnv(const char* name);

	/// Windows known folder (a CSIDL_* value) as a Windows path, "" on failure.
	std::string KnownFolder(int csidl);

	/// Seconds since the Unix epoch.
	uint64_t UnixTimeSeconds();

	unsigned LogicalCpuCount();

	/// Total and available physical memory in GB. Returns false on failure.
	bool MemoryStatus(double& totalGB, double& availGB);
}
