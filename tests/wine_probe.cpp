///----------------------------------------------------------------------------------------------------
/// Name         :  wine_probe.cpp
/// Description  :  Console program (Windows build, run under Wine/Proton) that exercises the same probe
///                 and rules code as the DLL and prints the snapshot and findings. Use it to check what
///                 the DLL can read on a given system without starting the game. Build: make probe
///----------------------------------------------------------------------------------------------------

#include "Diagnostics.h"
#include "Parse.h"
#include "Platform.h"
#include "SystemProbe.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

static void ThreadReaderCheck()
{
	std::printf("\n--- thread reader check ---\n");
	const auto tids = Platform::ListLinuxDir("/proc/self/task");
	std::printf("/proc/self/task entries: %zu\n", tids.size());

	size_t readable = 0;
	uint64_t totalTicks = 0;
	for (const auto& tid : tids)
	{
		const std::string text = Platform::ReadLinuxFile("/proc/self/task/" + tid + "/stat", 1024);
		uint64_t ticks = 0;
		if (Parse::StatCpuTicks(text, ticks)) { readable++; totalTicks += ticks; }
	}
	std::printf("thread stat files parsed: %zu (total CPU ticks %llu)\n", readable, (unsigned long long)totalTicks);

	const std::string self = Platform::ReadLinuxFile("/proc/self/stat", 1024);
	std::printf("/proc/self/stat bytes read: %zu  first 40 chars: %.40s\n", self.size(), self.c_str());

	FILETIME c, e, k, u;
	const bool ok = GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u) != 0;
	std::printf("Win32 GetThreadTimes on the probe thread: %s\n", ok ? "ok" : "FAILED");
	std::printf("\nIf 'parsed' is 0 and GetThreadTimes works, the overlay will fall back to the Win32 reader.\n");
}

int main()
{
	std::printf("IsWine: %s  WineVersion: %s\n", Platform::IsWine() ? "yes" : "no", Platform::WineVersion().c_str());

	SystemSnapshot s;
	SystemProbe::Refresh(s);

	std::printf("Distro: %s (id=%s, cachyos=%s)\n", s.DistroName.c_str(), s.DistroId.c_str(), s.IsCachyOS ? "yes" : "no");
	std::printf("Kernel: %s\nCPU: %s (%d threads)\n", s.Kernel.c_str(), s.CpuModel.c_str(), s.CpuThreads);
	std::printf("Governor: %s  EPP: %s  CPU clock ratio: %.2f  CPU temp: %.1f\n",
		s.Governor.c_str(), s.Epp.c_str(), s.CpuFreqRatio, s.CpuTempC);
	std::printf("RAM: %.1f GB total, %.1f GB available, swap used %.2f GB\n", s.RamTotalGB, s.RamAvailGB, s.SwapUsedGB);
	std::printf("THP: %s  swappiness: %d  max_map_count: %lld  nofile soft: %lld\n",
		s.Thp.c_str(), s.Swappiness, (long long)s.MaxMapCount, (long long)s.NofileSoft);
	std::printf("ntsync: %s  sched_ext: %s\n", s.NtsyncDevice ? "yes" : "no", s.SchedExt.c_str());
	std::printf("GPU: vendor=%s util=%.0f vram=%.0f/%.0f MB source=%s\n",
		s.Gpu.Vendor.c_str(), s.Gpu.Util, s.Gpu.VramUsedMB, s.Gpu.VramTotalMB, s.Gpu.Source.c_str());
	std::printf("Env: WINEFSYNC='%s' PROTON_NO_ESYNC='%s' PROTON_USE_NTSYNC='%s'\n",
		s.EnvWineFsync.c_str(), s.EnvNoEsync.c_str(), s.EnvUseNtsync.c_str());
	std::printf("Settings file: %s (%zu entries)\n", s.SettingsPath.empty() ? "(none)" : s.SettingsPath.c_str(), s.Settings.size());

	// Idle snapshot: no frames or live load, so this shows what the rules say from system data alone.
	LiveStats live;
	live.Sampling = true;
	DiagResult r = Diagnose(s, live);
	std::printf("\nFindings (no live data):\n");
	for (const Finding& f : r.Findings)
		std::printf("  [%s] (%s) %s\n", SeverityName(f.Severity), CategoryName(f.Category), f.Title.c_str());
	ThreadReaderCheck();
	return 0;
}
