///----------------------------------------------------------------------------------------------------
/// Name         :  gw2fto_gpu_helper.cpp
/// Description  :  Native Linux helper for NVIDIA GPUs. The overlay DLL runs inside Wine and cannot
///                 load libnvidia-ml, so this helper reads NVML and writes the numbers every 500 ms to
///                 $XDG_RUNTIME_DIR/gw2fto/gpu.txt. The DLL reads that file (AMD and Intel are read
///                 straight from sysfs by the DLL and do not need this helper).
///
///                 Usage:  gw2fto-gpu-helper            run until stopped (service mode)
///                         gw2fto-gpu-helper --once     print one sample and exit (test)
///
///                 Build:  g++ -std=c++17 -O2 gw2fto_gpu_helper.cpp -ldl -o gw2fto-gpu-helper
///
///                 NVML reports GPU-wide utilization and memory, not per process. That is the same
///                 figure nvidia-smi shows.
///----------------------------------------------------------------------------------------------------

#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

namespace
{
	// Minimal NVML ABI. Only the types and calls used here are declared.
	using nvmlDevice_t = void*;
	using nvmlReturn_t = int;
	constexpr nvmlReturn_t NVML_SUCCESS = 0;
	constexpr int NVML_TEMPERATURE_GPU = 0;

	struct nvmlUtilization_t { unsigned int gpu; unsigned int memory; };
	struct nvmlMemory_t { unsigned long long total; unsigned long long free; unsigned long long used; };

	struct Nvml
	{
		void* lib = nullptr;
		nvmlReturn_t (*init)() = nullptr;
		nvmlReturn_t (*shutdown)() = nullptr;
		nvmlReturn_t (*getHandle)(unsigned int, nvmlDevice_t*) = nullptr;
		nvmlReturn_t (*getName)(nvmlDevice_t, char*, unsigned int) = nullptr;
		nvmlReturn_t (*getUtil)(nvmlDevice_t, nvmlUtilization_t*) = nullptr;
		nvmlReturn_t (*getMemory)(nvmlDevice_t, nvmlMemory_t*) = nullptr;
		nvmlReturn_t (*getTemp)(nvmlDevice_t, int, unsigned int*) = nullptr;
		nvmlDevice_t device = nullptr;

		bool Load()
		{
			lib = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
			if (!lib) return false;

			auto sym = [this](const char* name) { return dlsym(lib, name); };
			init = reinterpret_cast<decltype(init)>(sym("nvmlInit_v2"));
			shutdown = reinterpret_cast<decltype(shutdown)>(sym("nvmlShutdown"));
			getHandle = reinterpret_cast<decltype(getHandle)>(sym("nvmlDeviceGetHandleByIndex_v2"));
			getName = reinterpret_cast<decltype(getName)>(sym("nvmlDeviceGetName"));
			getUtil = reinterpret_cast<decltype(getUtil)>(sym("nvmlDeviceGetUtilizationRates"));
			getMemory = reinterpret_cast<decltype(getMemory)>(sym("nvmlDeviceGetMemoryInfo"));
			getTemp = reinterpret_cast<decltype(getTemp)>(sym("nvmlDeviceGetTemperature"));
			if (!init || !shutdown || !getHandle || !getUtil || !getMemory) return false;

			if (init() != NVML_SUCCESS) return false;
			if (getHandle(0, &device) != NVML_SUCCESS) return false;
			return true;
		}

		~Nvml()
		{
			if (shutdown && device) shutdown();
			if (lib) dlclose(lib);
		}
	};

	volatile std::sig_atomic_t g_Stop = 0;
	void OnSignal(int) { g_Stop = 1; }

	unsigned long long UnixNow()
	{
		return (unsigned long long)std::time(nullptr);
	}

	std::string Sample(Nvml& nv)
	{
		char name[96] = {};
		if (nv.getName) nv.getName(nv.device, name, sizeof(name));

		nvmlUtilization_t util{};
		nvmlMemory_t mem{};
		unsigned int temp = 0;
		const bool haveUtil = nv.getUtil(nv.device, &util) == NVML_SUCCESS;
		const bool haveMem = nv.getMemory(nv.device, &mem) == NVML_SUCCESS;
		const bool haveTemp = nv.getTemp && nv.getTemp(nv.device, NVML_TEMPERATURE_GPU, &temp) == NVML_SUCCESS;

		std::string out;
		out += "vendor=NVIDIA\n";
		out += std::string("name=") + name + "\n";
		if (haveUtil) out += "util=" + std::to_string(util.gpu) + "\n";
		if (haveMem)
		{
			out += "vram_used_mb=" + std::to_string(mem.used / (1024ull * 1024ull)) + "\n";
			out += "vram_total_mb=" + std::to_string(mem.total / (1024ull * 1024ull)) + "\n";
		}
		if (haveTemp) out += "temp_c=" + std::to_string(temp) + "\n";
		out += "updated=" + std::to_string(UnixNow()) + "\n";
		return out;
	}

	bool WriteAtomic(const std::string& dir, const std::string& text)
	{
		::mkdir(dir.c_str(), 0700);
		const std::string tmp = dir + "/gpu.tmp";
		const std::string dst = dir + "/gpu.txt";

		std::FILE* f = std::fopen(tmp.c_str(), "w");
		if (!f) return false;
		std::fwrite(text.data(), 1, text.size(), f);
		std::fclose(f);
		return std::rename(tmp.c_str(), dst.c_str()) == 0;
	}
}

int main(int argc, char** argv)
{
	const bool once = argc > 1 && std::strcmp(argv[1], "--once") == 0;

	Nvml nv;
	if (!nv.Load())
	{
		std::fprintf(stderr, "gw2fto-gpu-helper: NVIDIA NVML not available (is the proprietary driver installed?)\n");
		return 1;
	}

	if (once)
	{
		std::fputs(Sample(nv).c_str(), stdout);
		return 0;
	}

	const char* runtime = std::getenv("XDG_RUNTIME_DIR");
	if (!runtime || !*runtime)
	{
		std::fprintf(stderr, "gw2fto-gpu-helper: XDG_RUNTIME_DIR is not set\n");
		return 1;
	}
	const std::string dir = std::string(runtime) + "/gw2fto";

	std::signal(SIGINT, OnSignal);
	std::signal(SIGTERM, OnSignal);

	while (!g_Stop)
	{
		WriteAtomic(dir, Sample(nv));
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}

	std::remove((dir + "/gpu.txt").c_str());
	return 0;
}
