///----------------------------------------------------------------------------------------------------
/// Name         :  Parse.h
/// Description  :  Parsers for the text formats the probe reads (/proc, /sys, os-release, the GPU
///                 helper file and the GFX settings XML). Pure functions, no platform calls.
///----------------------------------------------------------------------------------------------------

#pragma once

#include "Snapshot.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Parse
{
	std::string Trim(const std::string& s);

	/// Parses a plain number. Returns false if the text is not a number.
	bool ParseDouble(const std::string& s, double& out);

	/// "MemTotal:  16384000 kB" lines -> { "MemTotal": 16384000 } (values in kB).
	std::unordered_map<std::string, uint64_t> Meminfo(const std::string& text);

	/// KEY=value lines from os-release. Quotes are removed from values.
	std::unordered_map<std::string, std::string> OsRelease(const std::string& text);

	/// First "model name" entry of /proc/cpuinfo.
	std::string CpuModel(const std::string& text);

	/// utime + stime in clock ticks (USER_HZ, 100 on Linux) from /proc/<pid>/task/<tid>/stat.
	/// The command name may contain spaces and parentheses, so parsing starts after the last ')'.
	bool StatCpuTicks(const std::string& text, uint64_t& outTicks);

	/// Soft limit of "Max open files" in /proc/<pid>/limits. -1 if not found.
	int64_t MaxOpenFilesSoft(const std::string& text);

	/// The bracketed choice of "always [madvise] never" -> "madvise".
	std::string BracketedChoice(const std::string& text);

	/// "key=value" lines (the GPU helper file format).
	std::unordered_map<std::string, std::string> KeyValueLines(const std::string& text);

	/// Extracts settings from an XML-style file. Handles <Tag name="k" value="v"/>, <Tag>text</Tag>
	/// and <Tag a="1" b="2"/>. The format is not documented, so every value is kept.
	std::vector<SettingEntry> SettingsXml(const std::string& text);

	/// CPU percent of one core for a clock-tick delta (USER_HZ = 100) over a wall-clock interval.
	double CpuPercent(uint64_t deltaTicks, double wallSeconds);
}
