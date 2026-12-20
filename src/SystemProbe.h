///----------------------------------------------------------------------------------------------------
/// Name         :  SystemProbe.h
/// Description  :  Collects the system snapshot the diagnosis uses: distro, kernel, CPU clocks and
///                 temperature, RAM, swap, memory tunables, GPU load and VRAM, and the game's
///                 GFX settings. Linux data is read through Platform (Z: drive under Proton).
///----------------------------------------------------------------------------------------------------

#pragma once

#include "Snapshot.h"

namespace SystemProbe
{
	/// Refreshes everything. Costs a few dozen small file reads, so call it every second or two.
	void Refresh(SystemSnapshot& out);

	/// GPU load and VRAM. Reads the helper file first (NVIDIA), then AMD and Intel sysfs.
	/// Under Wine only; native Windows keeps using the PDH counters in Sampler.
	void ReadGpu(GpuInfo& out);

	/// Whole-GPU busy percent for the sampler, or -1 if unavailable. Under Wine only.
	double GpuUtilLinux();
}
