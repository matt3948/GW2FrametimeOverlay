///----------------------------------------------------------------------------------------------------
/// Name         :  Snapshot.h
/// Description  :  Plain data collected about the system and the game. Contains no platform calls, so
///                 the parsers and the rules in Diagnostics.cpp build and test on Linux as well.
///----------------------------------------------------------------------------------------------------

#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct SettingEntry
{
	std::string Key;
	std::string Value;
};

struct GpuInfo
{
	std::string Vendor = "unknown";  // AMD, NVIDIA, Intel or unknown
	std::string Name;
	std::string Source;              // "helper", "sysfs" or "" (nothing read)
	double      Util = -1.0;         // whole-GPU busy percent, -1 if unavailable
	double      VramUsedMB = -1.0;   // whole-GPU VRAM, -1 if unavailable
	double      VramTotalMB = -1.0;
	double      TempC = -1.0;
};

struct SystemSnapshot
{
	bool        IsWine = false;
	std::string WineVersion;         // Proton/Wine version string, "" on native Windows
	std::string DistroName;          // PRETTY_NAME of the host (not the Steam runtime container)
	std::string DistroId;            // ID of the host, e.g. "cachyos"
	bool        IsCachyOS = false;
	std::string Kernel;

	std::string CpuModel;
	int         CpuThreads = 0;
	std::string Governor;            // scaling_governor of cpu0
	std::string Epp;                 // energy_performance_preference of cpu0 (amd_pstate_epp / intel)
	double      CpuFreqRatio = -1.0; // clock of the fastest core / its max, -1 unknown
	double      CpuTempC = -1.0;

	double      RamTotalGB = -1.0;
	double      RamAvailGB = -1.0;
	double      SwapTotalGB = 0.0;
	double      SwapUsedGB = 0.0;
	std::string Thp;                 // transparent hugepages mode: always, madvise or never
	int         Swappiness = -1;
	int64_t     MaxMapCount = -1;    // vm.max_map_count
	int64_t     NofileSoft = -1;     // open-file soft limit of this process

	bool        NtsyncDevice = false;   // /dev/ntsync exists
	std::string SchedExt;               // sched_ext state: "enabled", "disabled" or "" if unknown

	GpuInfo     Gpu;

	std::string SettingsPath;           // GFX settings file that was read, "" if none was found
	std::vector<SettingEntry> Settings;

	// Environment of this process. Steam launch options end up here.
	std::string EnvWineFsync;
	std::string EnvNoEsync;
	std::string EnvNoFsync;
	std::string EnvUseNtsync;
};
