///----------------------------------------------------------------------------------------------------
/// Name         :  SystemProbe.cpp
/// Description  :  See SystemProbe.h. Everything here is read-only.
///----------------------------------------------------------------------------------------------------

#include "SystemProbe.h"

#include "Parse.h"
#include "Platform.h"

#include <Windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>

namespace SystemProbe
{
	namespace
	{
		constexpr uint64_t GB_BYTES = 1024ULL * 1024ULL * 1024ULL;
		constexpr unsigned MAX_CPUS = 256;
		constexpr uint64_t HELPER_MAX_AGE_SEC = 3;

		// Values that never change while the game runs. Read once.
		struct StaticInfo
		{
			bool        Done = false;
			std::string WineVersion;
			std::string DistroName;
			std::string DistroId;
			std::string Kernel;
			std::string CpuModel;
		};
		StaticInfo g_Static;

		double ReadNumber(const std::string& linuxPath)
		{
			double v = -1.0;
			Parse::ParseDouble(Platform::ReadLinuxFile(linuxPath, 128), v);
			return v;
		}

		std::string ReadTrimmed(const std::string& linuxPath, size_t maxBytes = 512)
		{
			return Parse::Trim(Platform::ReadLinuxFile(linuxPath, maxBytes));
		}

		void FillStatic()
		{
			if (g_Static.Done) return;
			g_Static.Done = true;
			g_Static.WineVersion = Platform::WineVersion();
			g_Static.Kernel = ReadTrimmed("/proc/sys/kernel/osrelease");
			g_Static.CpuModel = Parse::CpuModel(Platform::ReadLinuxFile("/proc/cpuinfo", 512 * 1024));

			// Inside a Steam Linux Runtime container, /etc/os-release is the runtime's. The host is at /run/host.
			std::string osr = Platform::ReadLinuxFile("/run/host/etc/os-release", 8192);
			if (osr.empty()) osr = Platform::ReadLinuxFile("/etc/os-release", 8192);
			const auto kv = Parse::OsRelease(osr);
			if (kv.count("PRETTY_NAME")) g_Static.DistroName = kv.at("PRETTY_NAME");
			if (kv.count("ID")) g_Static.DistroId = kv.at("ID");
		}

		std::string GpuHelperFile()
		{
			const std::string runtime = Platform::GetEnv("XDG_RUNTIME_DIR");
			if (!runtime.empty()) return runtime + "/gw2fto/gpu.txt";

			for (const std::string& user : Platform::ListLinuxDir("/run/user"))
			{
				const std::string path = "/run/user/" + user + "/gw2fto/gpu.txt";
				if (Platform::LinuxFileExists(path)) return path;
			}
			return {};
		}

		std::string VendorName(const std::string& pciVendorId)
		{
			if (pciVendorId == "0x1002") return "AMD";
			if (pciVendorId == "0x10de") return "NVIDIA";
			if (pciVendorId == "0x8086") return "Intel";
			return {};
		}

		// "card0" is a GPU. "card0-DP-1" is a connector and "renderD128" is a render node.
		bool IsCardName(const std::string& name)
		{
			if (name.size() < 5 || name.compare(0, 4, "card") != 0) return false;
			return std::all_of(name.begin() + 4, name.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
		}

		void ReadHelperGpu(const std::string& path, GpuInfo& out)
		{
			const auto kv = Parse::KeyValueLines(Platform::ReadLinuxFile(path, 4096));
			auto num = [&kv](const char* key) {
				double v = -1.0;
				if (kv.count(key)) Parse::ParseDouble(kv.at(key), v);
				return v;
			};

			const uint64_t updated = (uint64_t)std::max(0.0, num("updated"));
			const uint64_t now = Platform::UnixTimeSeconds();
			if (updated == 0 || now < updated || now - updated > HELPER_MAX_AGE_SEC) return;

			out.Vendor = kv.count("vendor") ? kv.at("vendor") : std::string("unknown");
			out.Name = kv.count("name") ? kv.at("name") : std::string();
			out.Util = num("util");
			out.VramUsedMB = num("vram_used_mb");
			out.VramTotalMB = num("vram_total_mb");
			out.TempC = num("temp_c");
			out.Source = "helper";
		}

		void ReadSysfsGpu(GpuInfo& out)
		{
			for (const std::string& name : Platform::ListLinuxDir("/sys/class/drm"))
			{
				if (!IsCardName(name)) continue;

				const std::string base = "/sys/class/drm/" + name + "/device";
				const std::string vendor = VendorName(ReadTrimmed(base + "/vendor", 32));
				if (vendor.empty()) continue;

				GpuInfo cand;
				cand.Vendor = vendor;
				cand.Source = "sysfs";
				cand.Util = ReadNumber(base + "/gpu_busy_percent");
				const double used = ReadNumber(base + "/mem_info_vram_used");
				const double total = ReadNumber(base + "/mem_info_vram_total");
				if (used >= 0.0) cand.VramUsedMB = used / (1024.0 * 1024.0);
				if (total >= 0.0) cand.VramTotalMB = total / (1024.0 * 1024.0);

				// Prefer a card that reports load, otherwise take the first GPU found.
				if (out.Vendor == "unknown" || (cand.Util >= 0.0 && out.Util < 0.0)) out = cand;
			}
		}

		void ReadCpuClocks(SystemSnapshot& s)
		{
			const unsigned n = (unsigned)std::min<int>(s.CpuThreads, (int)MAX_CPUS);
			double best = -1.0;
			for (unsigned i = 0; i < n; i++)
			{
				const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpufreq/";
				const double cur = ReadNumber(base + "scaling_cur_freq");
				const double max = ReadNumber(base + "cpuinfo_max_freq");
				if (cur > 0.0 && max > 0.0) best = std::max(best, cur / max);
			}
			s.CpuFreqRatio = best;
		}

		void ReadCpuTemp(SystemSnapshot& s)
		{
			for (int i = 0; i < 32; i++)
			{
				const std::string base = "/sys/class/hwmon/hwmon" + std::to_string(i) + "/";
				const std::string name = ReadTrimmed(base + "name", 64);
				if (name != "k10temp" && name != "zenpower" && name != "coretemp" && name != "cpu_thermal") continue;
				const double milli = ReadNumber(base + "temp1_input");
				if (milli > 0.0)
				{
					s.CpuTempC = milli / 1000.0;
					return;
				}
			}
		}

		// Wine doesn't always report character device nodes as existing, so check the /dev listing,
		// the kernel module and the misc device class as well.
		bool NtsyncPresent()
		{
			if (Platform::LinuxFileExists("/dev/ntsync") || Platform::LinuxFileExists("/run/host/dev/ntsync")) return true;
			for (const std::string& name : Platform::ListLinuxDir("/dev"))
				if (name == "ntsync") return true;
			return Platform::LinuxFileExists("/sys/module/ntsync") || Platform::LinuxFileExists("/sys/class/misc/ntsync");
		}

		void ReadLinuxRuntime(SystemSnapshot& s)
		{
			FillStatic();
			s.WineVersion = g_Static.WineVersion;
			s.DistroName = g_Static.DistroName;
			s.DistroId = g_Static.DistroId;
			s.IsCachyOS = g_Static.DistroId == "cachyos";
			s.Kernel = g_Static.Kernel;
			s.CpuModel = g_Static.CpuModel;

			s.CpuThreads = (int)Platform::LogicalCpuCount();
			s.Governor = ReadTrimmed("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
			s.Epp = ReadTrimmed("/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference");
			ReadCpuClocks(s);
			ReadCpuTemp(s);

			const auto mem = Parse::Meminfo(Platform::ReadLinuxFile("/proc/meminfo", 16 * 1024));
			auto gb = [&mem](const char* key) {
				const auto it = mem.find(key);
				return it == mem.end() ? -1.0 : (double)it->second * 1024.0 / (double)GB_BYTES;
			};
			s.RamTotalGB = gb("MemTotal");
			s.RamAvailGB = gb("MemAvailable");
			const double swapTotal = gb("SwapTotal");
			const double swapFree = gb("SwapFree");
			s.SwapTotalGB = std::max(0.0, swapTotal);
			s.SwapUsedGB = (swapTotal >= 0.0 && swapFree >= 0.0) ? swapTotal - swapFree : 0.0;

			s.Thp = Parse::BracketedChoice(ReadTrimmed("/sys/kernel/mm/transparent_hugepage/enabled"));
			s.Swappiness = (int)ReadNumber("/proc/sys/vm/swappiness");
			s.MaxMapCount = (int64_t)ReadNumber("/proc/sys/vm/max_map_count");
			s.NofileSoft = Parse::MaxOpenFilesSoft(Platform::ReadLinuxFile("/proc/self/limits", 8192));

			s.NtsyncDevice = NtsyncPresent();
			s.SchedExt = ReadTrimmed("/sys/kernel/sched_ext/state", 64);
		}

		void ReadWindowsRuntime(SystemSnapshot& s)
		{
			s.CpuThreads = (int)Platform::LogicalCpuCount();
			double total = -1.0, avail = -1.0;
			if (Platform::MemoryStatus(total, avail))
			{
				s.RamTotalGB = total;
				s.RamAvailGB = avail;
			}
		}

		void ReadGameSettings(SystemSnapshot& s)
		{
			const int folders[] = { CSIDL_MYDOCUMENTS, CSIDL_APPDATA, CSIDL_LOCAL_APPDATA };
			for (int csidl : folders)
			{
				const std::string base = Platform::KnownFolder(csidl);
				if (base.empty()) continue;

				const std::string path = base + "\\Guild Wars 2\\GFXSettings.Gw2-64.exe.xml";
				const std::string text = Platform::ReadWinFile(path, 512 * 1024);
				if (text.empty()) continue;

				s.SettingsPath = path;
				s.Settings = Parse::SettingsXml(text);
				return;
			}
		}
	}

	void ReadGpu(GpuInfo& out)
	{
		out = GpuInfo{};
		if (!Platform::IsWine()) return;

		const std::string helper = GpuHelperFile();
		if (!helper.empty()) ReadHelperGpu(helper, out);
		if (out.Source.empty()) ReadSysfsGpu(out);
	}

	double GpuUtilLinux()
	{
		GpuInfo g;
		ReadGpu(g);
		return g.Util;
	}

	void Refresh(SystemSnapshot& s)
	{
		s = SystemSnapshot{};
		s.IsWine = Platform::IsWine();

		if (s.IsWine) ReadLinuxRuntime(s);
		else          ReadWindowsRuntime(s);

		ReadGpu(s.Gpu);
		ReadGameSettings(s);

		s.EnvWineFsync = Platform::GetEnv("WINEFSYNC");
		s.EnvNoEsync = Platform::GetEnv("PROTON_NO_ESYNC");
		s.EnvNoFsync = Platform::GetEnv("PROTON_NO_FSYNC");
		s.EnvUseNtsync = Platform::GetEnv("PROTON_USE_NTSYNC");
	}
}
