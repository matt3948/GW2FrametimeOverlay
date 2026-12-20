///----------------------------------------------------------------------------------------------------
/// Name         :  Diagnostics.h
/// Description  :  Turns the system snapshot and live CPU / GPU / frame stats into ranked findings:
///                 what is holding performance back, which category it belongs to, and what to do.
///                 Pure logic, no platform calls, so it builds and tests on Linux.
///----------------------------------------------------------------------------------------------------

#pragma once

#include "Sampler.h"
#include "Snapshot.h"

#include <string>
#include <vector>

/// Live measurements that come from the overlay itself.
struct LiveStats
{
	bool        Sampling = false;     // the sampler was running (overlay visible)
	bool        HaveFrames = false;   // frame history has data
	double      Fps = 0.0;
	double      FrameMs = 0.0;
	double      Low1Fps = 0.0;
	double      StutterRatio = 0.0;   // 1% worst frame time / average frame time
	double      GpuUtil = -1.0;       // -1 unknown
	double      MaxThreadUtil = 0.0;  // busiest game thread, percent of one core
	EBottleneck Bottleneck = EBottleneck::Unknown;
	std::string ThreadSource = "none"; // "proc", "win32" or "none": which reader produced MaxThreadUtil
};

enum class EFindingCategory : int
{
	SystemConfig = 0,  // OS / driver / launch options / kernel settings
	Resources,         // RAM, swap, open files
	Hardware,          // CPU, GPU, VRAM, cooling: what limits the hardware
	GameSettings,      // in-game options
	Other              // frame pacing, shader compilation, unknown
};

enum class ESeverity : int
{
	Info = 0,
	Warn,
	Critical
};

struct Finding
{
	EFindingCategory Category = EFindingCategory::Other;
	ESeverity        Severity = ESeverity::Info;
	int              Priority = 0;    // higher = more relevant, used to order equal severities
	std::string      Short;           // a few words, shown in the overlay
	std::string      Title;
	std::string      Detail;
	std::string      Action;          // what to do about it
};

struct DiagResult
{
	EBottleneck         Bottleneck = EBottleneck::Unknown;
	std::vector<Finding> Findings;   // sorted: most severe and most relevant first
};

DiagResult Diagnose(const SystemSnapshot& sys, const LiveStats& live);

/// Full plain-text report (system, live stats, findings, settings dump) for sharing or tuning the rules.
std::string FormatReport(const SystemSnapshot& sys, const LiveStats& live, const DiagResult& diag);

const char* CategoryName(EFindingCategory c);
const char* SeverityName(ESeverity s);
const char* BottleneckName(EBottleneck b);
