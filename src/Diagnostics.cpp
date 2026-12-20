///----------------------------------------------------------------------------------------------------
/// Name         :  Diagnostics.cpp
/// Description  :  See Diagnostics.h. Each rule is a small, separate check with a stated threshold.
///                 Rules are heuristics: the Detail text says what was observed, and the Action text
///                 says what to try. The thresholds are the first things to tune with real data.
///----------------------------------------------------------------------------------------------------

#include "Diagnostics.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <sstream>
#include <utility>

namespace
{
	std::string Fmt(const char* format, ...)
	{
		char buf[512];
		va_list args;
		va_start(args, format);
		std::vsnprintf(buf, sizeof(buf), format, args);
		va_end(args);
		return buf;
	}

	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		return s;
	}

	bool IsSet(const std::string& envValue)
	{
		return !envValue.empty() && envValue != "0";
	}

	// Frame rates that games and monitors commonly cap to.
	bool NearCommonCap(double fps)
	{
		static const double caps[] = { 30, 48, 58, 60, 63, 72, 75, 90, 100, 120, 144, 160, 165, 170, 200, 240 };
		for (double c : caps)
			if (std::fabs(fps - c) <= 2.5) return true;
		return false;
	}

	// Setting values that usually mean a heavy option is on.
	bool IsHighValue(const std::string& value)
	{
		static const char* words[] = { "ultra", "very high", "max", "maximum", "high", "highest", "16x", "8x" };
		const std::string v = Lower(value);
		for (const char* w : words)
			if (v == w) return true;
		return false;
	}

	bool KeyMatchesAny(const std::string& key, const std::vector<const char*>& hints)
	{
		const std::string k = Lower(key);
		for (const char* h : hints)
			if (k.find(h) != std::string::npos) return true;
		return false;
	}

	void Add(std::vector<Finding>& out, EFindingCategory c, ESeverity s, int priority,
		const char* shortLabel, std::string title, std::string detail, std::string action)
	{
		Finding f;
		f.Category = c;
		f.Severity = s;
		f.Priority = priority;
		f.Short = shortLabel;
		f.Title = std::move(title);
		f.Detail = std::move(detail);
		f.Action = std::move(action);
		out.push_back(std::move(f));
	}
}

const char* CategoryName(EFindingCategory c)
{
	switch (c)
	{
	case EFindingCategory::SystemConfig: return "System config";
	case EFindingCategory::Resources:    return "Resources";
	case EFindingCategory::Hardware:     return "Hardware";
	case EFindingCategory::GameSettings: return "Game settings";
	default:                             return "Other";
	}
}

const char* SeverityName(ESeverity s)
{
	switch (s)
	{
	case ESeverity::Critical: return "Critical";
	case ESeverity::Warn:     return "Warning";
	default:                  return "Info";
	}
}

const char* BottleneckName(EBottleneck b)
{
	switch (b)
	{
	case EBottleneck::CPU:   return "CPU bound";
	case EBottleneck::GPU:   return "GPU bound";
	case EBottleneck::Limit: return "Limited (cap, V-Sync or refresh)";
	default:                 return "Unknown (not enough data)";
	}
}

DiagResult Diagnose(const SystemSnapshot& s, const LiveStats& live)
{
	DiagResult r;
	r.Bottleneck = live.Bottleneck;
	std::vector<Finding>& F = r.Findings;

	const bool gpuKnown = live.GpuUtil >= 0.0;
	const bool gpuHot = gpuKnown && live.GpuUtil >= 80.0;
	const bool cpuHot = live.MaxThreadUtil >= 80.0;
	const bool cpuBusy = live.MaxThreadUtil >= 60.0;
	const bool stutter = live.HaveFrames && live.StutterRatio >= 2.0 && live.Fps > 20.0;

	// --- Data availability -------------------------------------------------------------------
	if (live.Sampling && live.ThreadSource == "none")
		Add(F, EFindingCategory::Other, ESeverity::Warn, 65, "Thread data missing",
			"CPU thread load could not be read",
			"Neither /proc (Linux) nor GetThreadTimes returned thread times, so the CPU / GPU badge can't classify the bottleneck.",
			"Run wine build/wine_probe.exe in your GW2 prefix and send its output, plus diagnosis.txt.");
	else if (!live.Sampling)
		Add(F, EFindingCategory::Other, ESeverity::Info, 3, "Live data off",
			"Live CPU and GPU load is not being measured",
			"The overlay samples load only while \"Show overlay\" is on.",
			"Turn on \"Show overlay\" and play for a minute, then refresh this diagnosis.");
	else if (!live.HaveFrames)
		Add(F, EFindingCategory::Other, ESeverity::Info, 2, "Collecting data",
			"Collecting frame data", "Frame statistics need a few seconds of gameplay.", "");

	// --- Primary bottleneck ------------------------------------------------------------------
	switch (live.Bottleneck)
	{
	case EBottleneck::CPU:
		Add(F, EFindingCategory::Hardware, ESeverity::Warn, 90, "CPU-bound",
			Fmt("CPU-bound: busiest game thread at %.0f%%", live.MaxThreadUtil),
			"GW2 does most of its work on one main thread, so single-core speed matters more than core count.",
			"Lower the character model limit, reflections and shadows (these are CPU-side). Resolution and "
			"render scale won't help much. A faster single-core CPU is the hardware fix.");
		break;
	case EBottleneck::GPU:
		Add(F, EFindingCategory::Hardware, ESeverity::Warn, 95, "GPU-bound",
			Fmt("GPU-bound: graphics card at %.0f%%", live.GpuUtil),
			"The GPU is the limit, so CPU upgrades won't raise FPS much.",
			"Lower resolution or render scale, shadows, anti-aliasing and post-processing first. Upgrade the GPU "
			"only if you still miss your target at the settings you want.");
		break;
	default:
		break;
	}

	// --- Frame cap -----------------------------------------------------------------------------
	if (live.HaveFrames && NearCommonCap(live.Fps) && !gpuHot && !cpuHot)
		Add(F, EFindingCategory::GameSettings, ESeverity::Info, 60, "Frame cap",
			Fmt("Frame rate looks capped at about %.0f FPS", live.Fps),
			"Neither the GPU nor the busiest CPU thread is saturated, so the cap is the limit, not the hardware.",
			"Check the in-game FPS limit, V-Sync and your monitor refresh rate. Raising the cap is free here.");
	else if (live.Bottleneck == EBottleneck::Limit && live.HaveFrames)
		Add(F, EFindingCategory::Other, ESeverity::Info, 55, "Limit: check V-Sync",
			Fmt("Neither CPU nor GPU is saturated at %.0f FPS", live.Fps),
			"The frame rate isn't a common cap value, so something is waiting: V-Sync, a game or driver limiter, or a stall.",
			"Check V-Sync, the FPS limiter and driver frame pacing (for example VRR or Anti-Lag settings).");

	// --- Frame-time spikes ---------------------------------------------------------------------
	if (stutter && !gpuHot && !cpuHot)
		Add(F, EFindingCategory::Other, ESeverity::Warn, 70, "Stutter",
			Fmt("Frame spikes: worst 1%% of frames take %.1fx the average", live.StutterRatio),
			"Hardware isn't saturated, so the spikes come from waiting: shader compilation on first use, disk reads "
			"while streaming assets, or memory pressure.",
			"Walk through new areas once so shaders compile in advance. Keep GW2 on an SSD or NVMe drive. Fix the "
			"RAM and swap findings below first if they are present.");

	// --- CPU clocks and temperature -------------------------------------------------------------
	if (s.CpuFreqRatio >= 0.0 && s.CpuFreqRatio < 0.75 && cpuBusy)
	{
		std::string action;
		if (s.Governor == "powersave" && s.Epp != "performance")
		{
			action = "Set the frequency policy to performance. On Arch and CachyOS: sudo pacman -S cpupower, then "
			         "sudo cpupower frequency-set -g performance. On amd_pstate_epp systems also run: "
			         "echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/energy_performance_preference";
		}
		else
		{
			action = "The fastest core is still below its max clock while busy. Check for thermal throttling "
			         "(see the temperature finding) and for power limits set in the BIOS or by a tool.";
		}
		Add(F, EFindingCategory::SystemConfig, ESeverity::Warn, 85, "CPU clock low",
			Fmt("CPU clock is only %.0f%% of max while busy", s.CpuFreqRatio * 100.0),
			Fmt("Governor: %s. Low clocks under load cut frame rate directly.",
				s.Governor.empty() ? "unknown" : s.Governor.c_str()),
			action);
	}

	if (s.CpuTempC >= 92.0)
		Add(F, EFindingCategory::Hardware, ESeverity::Critical, 89, "CPU overheating",
			Fmt("CPU at %.0f deg C: likely thermal throttling", s.CpuTempC),
			"At this temperature the CPU lowers its clocks, which lowers frame rate and adds stutter.",
			"Check cooler contact, dust in the heatsink and fans, and the fan curve.");

	// --- Memory ------------------------------------------------------------------------------
	if (s.RamAvailGB >= 0.0 && s.RamAvailGB < 2.0)
		Add(F, EFindingCategory::Resources, ESeverity::Critical, 88, "RAM nearly out",
			Fmt("Only %.1f GB of RAM available", s.RamAvailGB),
			"With little free memory the system has to reclaim cache and swap, which causes stutter.",
			"Close background apps and browser tabs. If total RAM is 16 GB or less, more RAM is the upgrade that helps most.");

	if (s.SwapUsedGB >= 0.5)
		Add(F, EFindingCategory::Resources, ESeverity::Warn, 75, "Swapping",
			Fmt("Swap in use: %.1f GB", s.SwapUsedGB),
			"Memory pages are being moved out of RAM. Compressed swap (zram) is much faster than disk swap, but it still means memory pressure.",
			"Free RAM or close memory-heavy apps. More RAM removes the cause.");

	if (s.RamTotalGB > 0.0 && s.RamTotalGB <= 16.5 &&
		((s.RamAvailGB >= 0.0 && s.RamAvailGB < 4.0) || s.SwapUsedGB >= 0.5))
		Add(F, EFindingCategory::Hardware, ESeverity::Warn, 50, "RAM upgrade",
			Fmt("%.0f GB of RAM is tight for modern games", s.RamTotalGB),
			"Memory is at its limit during play, so the system is paging.",
			"32 GB is the comfortable target for GW2 with a browser and other apps running.");

	// --- VRAM --------------------------------------------------------------------------------
	if (s.Gpu.VramTotalMB > 0.0 && s.Gpu.VramUsedMB >= 0.0 && s.Gpu.VramUsedMB / s.Gpu.VramTotalMB >= 0.92)
	{
		const bool wholeGpuNote = s.Gpu.Source == "sysfs";
		Add(F, EFindingCategory::Hardware, ESeverity::Critical, 92, "VRAM nearly full",
			Fmt("VRAM nearly full: %.1f of %.1f GB", s.Gpu.VramUsedMB / 1024.0, s.Gpu.VramTotalMB / 1024.0),
			std::string("When VRAM runs out, textures spill into system memory and the game stutters.") +
				(wholeGpuNote ? " The figure covers the whole GPU, not just GW2." : ""),
			"Lower texture quality and texture filtering first. With 8 GB of VRAM or less, a GPU with more VRAM helps most.");
	}

	// --- Wine / Proton configuration -----------------------------------------------------------
	if (s.IsWine)
	{
		const bool ntsyncOn = IsSet(s.EnvUseNtsync);
		const bool fsyncOn = IsSet(s.EnvWineFsync);
		const bool esyncOff = IsSet(s.EnvNoEsync) || IsSet(s.EnvNoFsync);

		if (s.NtsyncDevice && !ntsyncOn)
			Add(F, EFindingCategory::SystemConfig, cpuBusy ? ESeverity::Warn : ESeverity::Info, cpuBusy ? 78 : 45,
				"NTSync off",
				"NTSync is available but not enabled",
				"NTSync lowers the CPU cost of Wine's thread synchronization, which can help CPU-bound frame rates.",
				"Add PROTON_USE_NTSYNC=1 %command% to the game's Steam launch options. Needs a Proton build with "
				"NTSync support (Proton 10 or a recent Proton-GE).");

		if (!s.NtsyncDevice && !ntsyncOn && cpuBusy)
			Add(F, EFindingCategory::SystemConfig, ESeverity::Info, 35, "No ntsync device",
				"The kernel doesn't expose /dev/ntsync",
				"Without it Proton falls back to fsync or esync, which still work.",
				"Check with: ls -l /dev/ntsync. If it's missing, the running kernel has no ntsync support.");

		if (esyncOff && !ntsyncOn && !fsyncOn && cpuBusy)
			Add(F, EFindingCategory::SystemConfig, ESeverity::Warn, 60, "Sync disabled",
				"Esync or fsync is disabled by launch options",
				"PROTON_NO_ESYNC or PROTON_NO_FSYNC is set, so the game uses slower thread synchronization.",
				"Remove PROTON_NO_ESYNC and PROTON_NO_FSYNC unless you set them on purpose to avoid a crash.");

		if (!ntsyncOn && !esyncOff && s.NofileSoft >= 0 && s.NofileSoft < 524288)
			Add(F, EFindingCategory::SystemConfig, cpuBusy ? ESeverity::Warn : ESeverity::Info, cpuBusy ? 55 : 30,
				"Open-file limit low",
				Fmt("Open-file limit is %lld (esync wants at least 524288)", (long long)s.NofileSoft),
				"Esync needs a high limit on open files, and a low one can make it fall back to a slower path.",
				"Raise the limit for the user session: add DefaultLimitNOFILE=524288 to /etc/systemd/user.conf and log in "
				"again, or start Steam from a shell with ulimit -n 524288.");

		if (live.Sampling && live.HaveFrames && !gpuKnown && s.Gpu.Vendor != "AMD" && s.Gpu.Vendor != "Intel")
			Add(F, EFindingCategory::Other, ESeverity::Info, 50, "GPU load unknown",
				"GPU load can't be read on this system",
				"The overlay reads AMD and Intel load from sysfs. NVIDIA load needs the helper that ships with this fork.",
				"Run gw2fto-gpu-helper (see the README), then restart GW2 or refresh this diagnosis.");
	}

	// --- Kernel and CachyOS specifics --------------------------------------------------------
	if (s.MaxMapCount > 0 && s.MaxMapCount < 1048576)
		Add(F, EFindingCategory::SystemConfig, ESeverity::Info, 30, "Low map count",
			Fmt("vm.max_map_count is low (%lld)", (long long)s.MaxMapCount),
			"Proton and many modern games need more memory mappings, and heavy scenes can crash with a low value.",
			"Set it with sudo sysctl -w vm.max_map_count=2147483642. Distros such as CachyOS ship a high value, so a "
			"low one usually means an override is in place.");

	if (s.IsCachyOS && s.SchedExt == "disabled" && (cpuBusy || stutter))
		Add(F, EFindingCategory::SystemConfig, ESeverity::Info, 40, "No sched_ext",
			"No sched_ext scheduler is running",
			"CachyOS ships sched_ext (scx) schedulers. Their effect on game frame pacing depends on the CPU and workload.",
			"Try one from the scx packages (for example scx_lavd or scx_bpfland), then compare the 1% low before and after. Keep it only if it helps.");

	// --- Game settings suggestions ------------------------------------------------------------
	if (s.IsWine || !s.Settings.empty())
	{
		if (s.SettingsPath.empty())
		{
			Add(F, EFindingCategory::GameSettings, ESeverity::Info, 20, "No settings file",
				"GFX settings file not found",
				"Settings-based suggestions need Guild Wars 2\\GFXSettings.Gw2-64.exe.xml in Documents or AppData.",
				"Start GW2 once with the overlay enabled so the file is written, then refresh this diagnosis.");
		}
		else if (live.Bottleneck == EBottleneck::GPU || live.Bottleneck == EBottleneck::CPU)
		{
			const bool gpu = live.Bottleneck == EBottleneck::GPU;
			static const std::vector<const char*> gpuHints = { "shadow", "anisotropic", "antialias", "anti-alias",
				"anti_alias", "postprocess", "post_process", "bloom", "ssao", "occlusion", "volumetric", "render", "sampling", "resolution" };
			static const std::vector<const char*> cpuHints = { "reflection", "character", "model", "npc", "limit", "crowd", "shadow" };

			std::vector<std::string> hits;
			for (const SettingEntry& e : s.Settings)
			{
				if (hits.size() >= 5) break;
				if (KeyMatchesAny(e.Key, gpu ? gpuHints : cpuHints) && IsHighValue(e.Value))
					hits.push_back(e.Key + " = " + e.Value);
			}

			if (!hits.empty())
			{
				std::string list;
				for (size_t i = 0; i < hits.size(); i++) list += (i ? ", " : "") + hits[i];
				Add(F, EFindingCategory::GameSettings, gpu ? ESeverity::Warn : ESeverity::Info, 80,
					"Lower these settings",
					"Settings to lower first: " + list,
					"Setting names were matched by keyword and the values by their label, so confirm they are what you expect "
					"in the in-game options. The full settings dump is in the saved report.",
					gpu ? "Lower the settings listed above, starting with the one that costs the most (shadows and render scale usually do)."
					    : "Lower these CPU-side options: reflections, character and model limits, and crowd density.");
			}
		}
	}

	// --- Nothing found -----------------------------------------------------------------------
	std::stable_sort(F.begin(), F.end(), [](const Finding& a, const Finding& b)
	{
		if (a.Severity != b.Severity) return (int)a.Severity > (int)b.Severity;
		return a.Priority > b.Priority;
	});

	if (F.empty() || (F.size() == 1 && F.front().Priority <= 2))
	{
		if (live.HaveFrames && !cpuBusy && (!gpuKnown || live.GpuUtil < 60.0))
			Add(F, EFindingCategory::Other, ESeverity::Info, 1, "Looks healthy",
				"No clear bottleneck",
				Fmt("Frame rate %.0f FPS with CPU and GPU both below their limits.", live.Fps),
				"Nothing is holding the system back at the moment.");
	}

	return r;
}

std::string FormatReport(const SystemSnapshot& s, const LiveStats& live, const DiagResult& diag)
{
	std::ostringstream o;
	o << "GW2 Frametime Overlay (CachyOS fork): diagnosis report\n";
	o << "======================================================\n\n";

	o << "Bottleneck: " << BottleneckName(diag.Bottleneck) << "\n\n";

	o << "Live stats\n";
	o << "  sampling:        " << (live.Sampling ? "yes" : "no") << "\n";
	o << "  FPS:             " << Fmt("%.1f", live.Fps) << "\n";
	o << "  frame time:      " << Fmt("%.2f ms", live.FrameMs) << "\n";
	o << "  1% low FPS:      " << Fmt("%.1f", live.Low1Fps) << "\n";
	o << "  stutter ratio:   " << Fmt("%.2f", live.StutterRatio) << "\n";
	o << "  GPU load:        " << (live.GpuUtil >= 0 ? Fmt("%.0f%%", live.GpuUtil) : std::string("n/a")) << "\n";
	o << "  busiest thread:  " << Fmt("%.0f%%", live.MaxThreadUtil) << "\n";
	o << "  thread reader:   " << live.ThreadSource << "\n\n";

	o << "System\n";
	o << "  platform:        " << (s.IsWine ? "Proton/Wine " + s.WineVersion : std::string("Windows")) << "\n";
	o << "  host distro:     " << (s.DistroName.empty() ? std::string("unknown") : s.DistroName) << "\n";
	o << "  kernel:          " << (s.Kernel.empty() ? std::string("unknown") : s.Kernel) << "\n";
	o << "  CPU:             " << (s.CpuModel.empty() ? std::string("unknown") : s.CpuModel) << " (" << s.CpuThreads << " threads)\n";
	o << "  governor / EPP:  " << (s.Governor.empty() ? std::string("n/a") : s.Governor) << " / "
	  << (s.Epp.empty() ? std::string("n/a") : s.Epp) << "\n";
	o << "  CPU clock:       " << (s.CpuFreqRatio >= 0 ? Fmt("%.0f%% of max", s.CpuFreqRatio * 100) : std::string("n/a")) << "\n";
	o << "  CPU temp:        " << (s.CpuTempC >= 0 ? Fmt("%.0f C", s.CpuTempC) : std::string("n/a")) << "\n";
	o << "  RAM:             " << Fmt("%.1f GB available of %.1f GB", s.RamAvailGB, s.RamTotalGB) << "\n";
	o << "  swap:            " << Fmt("%.1f GB used of %.1f GB", s.SwapUsedGB, s.SwapTotalGB) << "\n";
	o << "  THP / swappiness: " << (s.Thp.empty() ? std::string("n/a") : s.Thp) << " / " << s.Swappiness << "\n";
	o << "  max_map_count:   " << s.MaxMapCount << "\n";
	o << "  open files soft: " << s.NofileSoft << "\n";
	o << "  ntsync device:   " << (s.NtsyncDevice ? "yes" : "no") << "\n";
	o << "  sched_ext:       " << (s.SchedExt.empty() ? std::string("n/a") : s.SchedExt) << "\n";
	o << "  GPU:             " << s.Gpu.Vendor << " " << s.Gpu.Name << " (source: " << (s.Gpu.Source.empty() ? "none" : s.Gpu.Source) << ")\n";
	o << "  VRAM:            " << Fmt("%.0f of %.0f MB", s.Gpu.VramUsedMB, s.Gpu.VramTotalMB) << "\n";
	o << "  env WINEFSYNC=" << s.EnvWineFsync << " PROTON_NO_ESYNC=" << s.EnvNoEsync
	  << " PROTON_NO_FSYNC=" << s.EnvNoFsync << " PROTON_USE_NTSYNC=" << s.EnvUseNtsync << "\n\n";

	o << "Findings\n";
	if (diag.Findings.empty()) o << "  none\n";
	for (const Finding& f : diag.Findings)
	{
		o << "  [" << SeverityName(f.Severity) << "] (" << CategoryName(f.Category) << ") " << f.Title << "\n";
		o << "      " << f.Detail << "\n";
		if (!f.Action.empty()) o << "      Fix: " << f.Action << "\n";
	}

	o << "\nGame settings (" << (s.SettingsPath.empty() ? std::string("file not found") : s.SettingsPath) << ")\n";
	for (const SettingEntry& e : s.Settings) o << "  " << e.Key << " = " << e.Value << "\n";
	return o.str();
}
