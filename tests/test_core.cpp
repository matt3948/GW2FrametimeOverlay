///----------------------------------------------------------------------------------------------------
/// Name         :  test_core.cpp
/// Description  :  Native (Linux) tests for the parsers and the diagnosis rules. Run with: make test
///----------------------------------------------------------------------------------------------------

#include "Diagnostics.h"
#include "Parse.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_Failed = 0;
static int g_Passed = 0;

#define CHECK(cond)                                                              \
	do {                                                                         \
		if (cond) { g_Passed++; }                                                \
		else { g_Failed++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
	} while (0)

static bool HasFinding(const DiagResult& r, const char* shortLabel)
{
	for (const Finding& f : r.Findings)
		if (f.Short == shortLabel) return true;
	return false;
}

static const Finding* Top(const DiagResult& r)
{
	return r.Findings.empty() ? nullptr : &r.Findings.front();
}

static LiveStats Live(EBottleneck b, double gpu, double thread, double fps, bool frames = true)
{
	LiveStats l;
	l.Sampling = true;
	l.HaveFrames = frames;
	l.Fps = fps;
	l.FrameMs = fps > 0 ? 1000.0 / fps : 0;
	l.GpuUtil = gpu;
	l.MaxThreadUtil = thread;
	l.Bottleneck = b;
	l.ThreadSource = "proc";
	return l;
}

static void TestParsers()
{
	const std::string meminfo =
		"MemTotal:       16384000 kB\n"
		"MemAvailable:    8192000 kB\n"
		"SwapTotal:       2097148 kB\n"
		"SwapFree:        1048576 kB\n";
	auto mi = Parse::Meminfo(meminfo);
	CHECK(mi["MemTotal"] == 16384000);
	CHECK(mi["MemAvailable"] == 8192000);
	CHECK(mi["SwapFree"] == 1048576);

	const std::string osr =
		"NAME=\"CachyOS Linux\"\n"
		"PRETTY_NAME=\"CachyOS Linux\"\n"
		"ID=cachyos\n"
		"ID_LIKE=arch\n";
	auto os = Parse::OsRelease(osr);
	CHECK(os["ID"] == "cachyos");
	CHECK(os["PRETTY_NAME"] == "CachyOS Linux");

	const std::string cpuinfo =
		"processor\t: 0\n"
		"model name\t: AMD Ryzen 7 7800X3D 8-Core Processor\n";
	CHECK(Parse::CpuModel(cpuinfo) == "AMD Ryzen 7 7800X3D 8-Core Processor");

	// comm contains spaces and parentheses; utime=1200, stime=300 are fields 14 and 15.
	const std::string stat = "4242 (GW2 (main) thr) S 1 4242 4242 0 -1 4194560 100 0 0 0 1000 200 0 0 20 0 45 0 1 0 1 0 0";
	uint64_t ticks = 0;
	CHECK(Parse::StatCpuTicks(stat, ticks));
	CHECK(ticks == 1000 + 200);

	CHECK(Parse::MaxOpenFilesSoft("Max open files            1024                 524288               files\n") == 1024);
	CHECK(Parse::MaxOpenFilesSoft("Max open files            unlimited            unlimited            files\n") > 524288);
	CHECK(Parse::BracketedChoice("always [madvise] never") == "madvise");
	CHECK(Parse::BracketedChoice("[never] madvise always") == "never");

	const std::string gfx =
		"<?xml version=\"1.0\"?>\n"
		"<Settings>\n"
		"  <Setting name=\"ShadowQuality\" value=\"Ultra\"/>\n"
		"  <Setting name=\"ReflectionQuality\" value=\"High\"/>\n"
		"  <Resolution width=\"2560\" height=\"1440\"/>\n"
		"  <RenderScale>100</RenderScale>\n"
		"</Settings>\n";
	auto settings = Parse::SettingsXml(gfx);
	bool sawShadow = false, sawRes = false, sawScale = false;
	for (const auto& e : settings)
	{
		if (e.Key == "ShadowQuality" && e.Value == "Ultra") sawShadow = true;
		if (e.Key == "Resolution.width" && e.Value == "2560") sawRes = true;
		if (e.Key == "RenderScale" && e.Value == "100") sawScale = true;
	}
	CHECK(sawShadow);
	CHECK(sawRes);
	CHECK(sawScale);

	// Capitalized attributes, as GW2 writes them, and ENUM choice lists that must be skipped.
	const std::string gw2 =
		"<OPTION Name=\"shadowsPreset\" Registered=\"True\" Type=\"Enum\" Value=\"high\">\n"
		"  <ENUM EnumValue=\"low\"/>\n"
		"  <ENUM EnumValue=\"high\"/>\n"
		"</OPTION>\n";
	auto gw2Settings = Parse::SettingsXml(gw2);
	CHECK(gw2Settings.size() == 1);
	CHECK(gw2Settings.size() == 1 && gw2Settings[0].Key == "shadowsPreset");
	CHECK(gw2Settings.size() == 1 && gw2Settings[0].Value == "high");

	CHECK(std::fabs(Parse::CpuPercent(50, 1.0) - 50.0) < 1e-9);
	CHECK(std::fabs(Parse::CpuPercent(25, 0.5) - 50.0) < 1e-9);

	auto kv = Parse::KeyValueLines("vendor=NVIDIA\nutil=37\nupdated=1734700000\n");
	CHECK(kv["util"] == "37");
	CHECK(kv["vendor"] == "NVIDIA");
}

static void TestRules()
{
	// 1. CPU bound: one thread saturated, GPU has headroom.
	{
		SystemSnapshot s;
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 45, 96, 52));
		CHECK(r.Bottleneck == EBottleneck::CPU);
		CHECK(HasFinding(r, "CPU-bound"));
	}
	// 2. GPU bound and VRAM full: VRAM is Critical, so it must rank above the GPU Warning.
	{
		SystemSnapshot s;
		s.Gpu.Source = "helper";
		s.Gpu.VramTotalMB = 8192;
		s.Gpu.VramUsedMB = 8000;
		DiagResult r = Diagnose(s, Live(EBottleneck::GPU, 98, 40, 60));
		CHECK(HasFinding(r, "GPU-bound"));
		CHECK(HasFinding(r, "VRAM nearly full"));
		CHECK(Top(r) && Top(r)->Short == "VRAM nearly full");
		CHECK(Top(r) && Top(r)->Severity == ESeverity::Critical);
	}
	// 3. Frame cap: 59.8 FPS, both GPU and CPU idle-ish.
	{
		SystemSnapshot s;
		DiagResult r = Diagnose(s, Live(EBottleneck::Limit, 35, 30, 59.8));
		CHECK(HasFinding(r, "Frame cap"));
		CHECK(!HasFinding(r, "Limit: check V-Sync"));
	}
	// 4. Limited at an unusual FPS: should point at V-Sync / limiter.
	{
		SystemSnapshot s;
		DiagResult r = Diagnose(s, Live(EBottleneck::Limit, 40, 35, 87.3));
		CHECK(HasFinding(r, "Limit: check V-Sync"));
	}
	// 5. Stutter with no saturation: frame spikes.
	{
		SystemSnapshot s;
		LiveStats l = Live(EBottleneck::Unknown, 30, 40, 45);
		l.StutterRatio = 3.1;
		DiagResult r = Diagnose(s, l);
		CHECK(HasFinding(r, "Stutter"));
	}
	// 6. Low RAM: Critical.
	{
		SystemSnapshot s;
		s.RamTotalGB = 16;
		s.RamAvailGB = 1.2;
		s.SwapUsedGB = 2.0;
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 40, 92, 50));
		CHECK(HasFinding(r, "RAM nearly out"));
		CHECK(HasFinding(r, "Swapping"));
		CHECK(HasFinding(r, "RAM upgrade"));
	}
	// 7. Powersave governor with a busy CPU: the fix is the cpupower command.
	{
		SystemSnapshot s;
		s.Governor = "powersave";
		s.Epp = "balance_performance";
		s.CpuFreqRatio = 0.5;
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 40, 95, 50));
		bool found = false;
		for (const Finding& f : r.Findings)
			if (f.Short == "CPU clock low" && f.Action.find("cpupower frequency-set") != std::string::npos) found = true;
		CHECK(found);
	}
	// 8. NTSync device present but not enabled, CPU bound: a Warning with the launch option.
	{
		SystemSnapshot s;
		s.IsWine = true;
		s.NtsyncDevice = true;
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 40, 95, 50));
		bool found = false;
		for (const Finding& f : r.Findings)
			if (f.Short == "NTSync off" && f.Action.find("PROTON_USE_NTSYNC=1") != std::string::npos) found = true;
		CHECK(found);
	}
	// 9. NTSync enabled: no NTSync finding.
	{
		SystemSnapshot s;
		s.IsWine = true;
		s.NtsyncDevice = true;
		s.EnvUseNtsync = "1";
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 40, 95, 50));
		CHECK(!HasFinding(r, "NTSync off"));
	}
	// 10. Settings: high-quality shadows surface when GPU bound.
	{
		SystemSnapshot s;
		s.IsWine = true;
		s.SettingsPath = "C:\\Documents\\Guild Wars 2\\GFXSettings.Gw2-64.exe.xml";
		s.Settings = { { "ShadowQuality", "Ultra" }, { "TextureQuality", "Ultra" }, { "ReflectionQuality", "Low" } };
		DiagResult r = Diagnose(s, Live(EBottleneck::GPU, 97, 40, 55));
		bool found = false;
		for (const Finding& f : r.Findings)
			if (f.Short == "Lower these settings" && f.Title.find("ShadowQuality = Ultra") != std::string::npos) found = true;
		CHECK(found);
	}
	// 11. Healthy: no finding should claim a bottleneck.
	{
		SystemSnapshot s;
		s.RamTotalGB = 32;
		s.RamAvailGB = 18;
		DiagResult r = Diagnose(s, Live(EBottleneck::Unknown, 30, 30, 0, false));
		CHECK(HasFinding(r, "Collecting data") || HasFinding(r, "Live data off") || r.Findings.empty() || HasFinding(r, "Looks healthy"));
	}
	// 12. Empty input does not crash and returns something sensible.
	{
		SystemSnapshot s;
		LiveStats l;
		DiagResult r = Diagnose(s, l);
		CHECK(!r.Findings.empty());
	}
	// 13. Report contains the sections the user needs to share.
	{
		SystemSnapshot s;
		s.Settings = { { "ShadowQuality", "Ultra" } };
		LiveStats l = Live(EBottleneck::GPU, 96, 40, 60);
		DiagResult r = Diagnose(s, l);
		std::string report = FormatReport(s, l, r);
		CHECK(report.find("Bottleneck: GPU bound") != std::string::npos);
		CHECK(report.find("Findings") != std::string::npos);
		CHECK(report.find("ShadowQuality = Ultra") != std::string::npos);
	}
	// 14. Sorting: every Critical comes before every Warning, which comes before every Info.
	{
		SystemSnapshot s;
		s.RamTotalGB = 16;
		s.RamAvailGB = 1.0;
		s.SwapUsedGB = 3;
		s.CpuTempC = 95;
		s.Gpu.VramTotalMB = 8192;
		s.Gpu.VramUsedMB = 8100;
		s.Gpu.Source = "sysfs";
		DiagResult r = Diagnose(s, Live(EBottleneck::GPU, 99, 50, 60));
		bool ordered = true;
		for (size_t i = 1; i < r.Findings.size(); i++)
			if ((int)r.Findings[i - 1].Severity < (int)r.Findings[i].Severity) ordered = false;
		CHECK(ordered);
	}
}

static void TestThreadSource()
{
	// No thread reader produced data: the overlay must say so instead of showing 0% silently.
	SystemSnapshot s;
	LiveStats l = Live(EBottleneck::Unknown, 30, 0, 60);
	l.ThreadSource = "none";
	CHECK(HasFinding(Diagnose(s, l), "Thread data missing"));

	// A working reader: no such finding.
	l.ThreadSource = "win32";
	CHECK(!HasFinding(Diagnose(s, l), "Thread data missing"));
}

int main()
{
	TestThreadSource();

	{
		// ntsync is in use (launch option set) but the device check failed: no "missing device" finding.
		SystemSnapshot s;
		s.IsWine = true;
		s.NtsyncDevice = false;
		s.EnvUseNtsync = "1";
		LiveStats l = Live(EBottleneck::CPU, 40, 95, 50);
		CHECK(!HasFinding(Diagnose(s, l), "No ntsync device"));
	}
	{
		// "highest" counts as a high value for CPU-side settings.
		SystemSnapshot s;
		s.IsWine = true;
		s.SettingsPath = "x";
		s.Settings = { { "charModelQuality", "highest" } };
		DiagResult r = Diagnose(s, Live(EBottleneck::CPU, 40, 95, 50));
		bool found = false;
		for (const Finding& f : r.Findings)
			if (f.Short == "Lower these settings" && f.Title.find("charModelQuality = highest") != std::string::npos) found = true;
		CHECK(found);
	}
	TestParsers();
	TestRules();
	std::printf("%d passed, %d failed\n", g_Passed, g_Failed);
	return g_Failed == 0 ? 0 : 1;
}
