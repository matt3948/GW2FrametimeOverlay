# GW2 Frametime Overlay: CachyOS fork (Nexus addon)

A fork of [GW2 Frametime Overlay](https://github.com/PatrickSantoZZ/GW2FrametimeOverlay) that keeps all of the original
features, adds Linux support for Proton on CachyOS (Arch-based), and adds a diagnosis that works out what is holding
performance back.

![Nexus](https://img.shields.io/badge/Nexus-API%20v6-blue) ![C++](https://img.shields.io/badge/C%2B%2B-20-orange) ![License](https://img.shields.io/badge/License-MIT-green)

## Disclaimer
* Modifying Guild Wars 2 through any third party software is not supported by ArenaNet nor by any of its partners.
* You are using this addon at your own risk.
* This addon only **reads** values. It does not patch, hook or change anything in the game.

## Why it's still a Windows DLL on Linux
Guild Wars 2 has no native Linux client. On CachyOS it runs through Proton (Wine), and Nexus loads addons
into the game process. So the addon is still a Windows DLL, and it runs inside Proton. The Linux-specific code
reads the Linux system through Wine's `Z:` drive: `/proc`, `/sys`, `/etc/os-release` and the NVIDIA helper file.
The Windows code path (PDH GPU counters, `GetThreadTimes`) is unchanged, and the DLL picks the path at runtime.

## Features

### Original features (unchanged)
* **FPS, frame time and 1% low** (99th percentile frame time over the last 5 seconds), updated twice per second.
* **Frame time graph** of the last 240 frames.
* **Bottleneck badge:** CPU (busiest game thread maxed), GPU (3D engine maxed), LIM (at a cap, V-Sync or refresh).
* Adjustable thresholds, movable or locked (click-through), background opacity, optional "only in gameplay".
* Toggle keybind **ALT+SHIFT+F** (rebindable in Nexus).

### Added: Linux and CachyOS
* Runs under Proton/Wine. Detects Wine via `wine_get_version` and reports the Proton version.
* CPU thread load is read from `/proc/self/task/*/stat` (the Linux threads that Wine creates).
* AMD GPU load and VRAM come from `/sys/class/drm` (`gpu_busy_percent`, `mem_info_vram_*`).
* NVIDIA GPU load and VRAM come from a small native helper (`gw2fto-gpu-helper`), because a Windows DLL cannot
  load NVML under Wine.
* CachyOS detection from the host's `/run/host/etc/os-release` (inside a Steam runtime container, `/etc/os-release` is
  the runtime's, not the host's).
* Checks CachyOS and Proton settings: NTSync (`/dev/ntsync`, `PROTON_USE_NTSYNC`), esync/fsync variables,
  open-file limit, `vm.max_map_count`, and sched_ext state.
* Build for CachyOS from source with the MinGW cross-compiler (`build-cachyos.sh`). A case-compatibility shim
  in `src/compat/` lets the original `<Windows.h>` / `<Pdh.h>` includes compile on case-sensitive filesystems.

### Added: diagnosis ("what is holding the system back?")
The Diagnosis section in the options window (and a one-line top issue in the overlay) ranks findings. Each finding has a
category, a severity, what was observed and what to try:

| Category | Examples |
|---|---|
| **System config** | CPU governor / EPP set to powersave while busy, NTSync off, esync disabled, open-file limit low, `vm.max_map_count` low, sched_ext off on CachyOS |
| **Resources** | RAM almost out, swap in use |
| **Hardware** | CPU-bound (single-thread speed matters most), GPU-bound, VRAM nearly full, CPU overheating / throttling, RAM at its limit |
| **Game settings** | Frame cap detected, settings to lower first (matched from the GFX settings file, see below) |
| **Other** | Frame spikes with no CPU or GPU saturation (shader compile, disk, memory), limited at an unusual FPS, GPU load unavailable |

Findings are sorted by severity, then by relevance to the current bottleneck. **Save report** writes `diagnosis.txt` to the
addon folder. It contains the full system snapshot, live stats, findings and a dump of every game setting, so you can
send it for tuning.

The thresholds are heuristics. They are in one place (`src/Diagnostics.cpp`) and each finding states what it observed.

## Installation

### Proton / CachyOS
1. Build (see below) or download `GW2FrametimeOverlay-CachyOS.zip`.
2. Copy `GW2FrametimeOverlay-CachyOS.dll` into the `addons` folder of your Guild Wars 2 install (create it if needed).
3. Start GW2 and enable the addon in Nexus. Nexus itself must run under your Proton build.
4. NVIDIA only: install the helper (below). AMD and Intel need nothing extra.

### NVIDIA helper
```bash
install -Dm755 build/gw2fto-gpu-helper ~/.local/bin/gw2fto-gpu-helper
cp packaging/gw2fto-gpu-helper.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now gw2fto-gpu-helper.service
```
The helper writes `$XDG_RUNTIME_DIR/gw2fto/gpu.txt` every 500 ms. The DLL ignores the file if it is older than 3 seconds.
NVML reports GPU-wide load, the same figure as `nvidia-smi`, not per-process load.

### Steam launch options (optional, from the findings)
```
PROTON_USE_NTSYNC=1 %command%
```
Needs a Proton build with NTSync support. Remove `PROTON_NO_ESYNC` / `PROTON_NO_FSYNC` unless you set them deliberately.

## Building on CachyOS
```bash
./build-cachyos.sh          # installs mingw-w64-gcc with pacman if needed, runs tests, builds, packages
```
Or manually: `make` (DLL, helper, tests), `make test`, `make probe`, `make package`.

Outputs: `build/GW2FrametimeOverlay-CachyOS.dll`, `build/gw2fto-gpu-helper`, `build/wine_probe.exe`,
`dist/GW2FrametimeOverlay-CachyOS.zip`.

### Checking what the DLL can read
`wine build/wine_probe.exe` runs the same probe as the DLL, without the game. It prints the detected distro, CPU clocks,
RAM, GPU source, environment flags and the settings file it found, then the findings from system data alone. Run it under
the same Wine or Proton prefix you use for GW2 if you want to see what that environment exposes.

## Visual Studio (Windows build)
`src/GW2FrametimeOverlay.vcxproj` builds the same sources on Windows. Output is `GW2FrametimeOverlay-CachyOS.dll`.

## Changes from the original
* Nexus signature `-48220`, keybind `KB_FRAMETIME_OVERLAY_CACHYOS_TOGGLE`, and settings folder `FrametimeOverlayCachyOS`,
  so this fork can run next to the original without conflicts.
* DLL name `GW2FrametimeOverlay-CachyOS.dll`.
* New settings key `showTopIssue` (default on).
* `FrameStats` adds the 99th percentile, window average and stutter ratio. Existing FPS, 1% low and graph output is unchanged.
* `Sampler` keeps the original Windows path. Under Wine it reads thread CPU from `/proc` and GPU load from the helper or sysfs.

## Known limitations
* **Not run inside a live GW2 session.** The DLL compiles for Windows, the native rules are unit-tested, and the helper was
  tested with a stub NVML library. The Wine code path is compiled but has not been executed under Proton here. See
  "Testing" below.
* AMD and Intel GPU load is whole-GPU, not per-process. The overlay shows whole-GPU load while you game, which is the
  relevant number, but other GPU work also counts.
* The GFX settings file format was not available to test against. Settings are read as generic key/value pairs and matched by
  keyword. Keyword matches are labelled as such, and the full dump is in the saved report. Send a `diagnosis.txt` if the
  matches are wrong and the rules can be adjusted.
* CPU temperature needs a hwmon sensor (`k10temp`, `zenpower`, `coretemp` or `cpu_thermal`). Without one, the temperature
  finding is skipped.
* Inside Flatpak or sandboxed Proton setups, some `/sys` or `/proc` paths may be hidden. The rules then have less data and
  say so in the report.
* On Windows the diagnosis has less to work with (RAM and thread count only). The PDH GPU path and the original bottleneck badge are unchanged.

## Testing
* `make test`: 42 native tests of the parsers and the diagnosis rules (run on Linux, no Wine needed).
* `make` / `make probe`: the Windows DLL, the helper and the Wine probe compile with MinGW-w64 on Linux.
* The helper was run with a stub `libnvidia-ml.so.1`: one-shot output, file written every 500 ms, file removed on clean exit.
* Not run: the DLL inside Guild Wars 2 under Proton, the Wine probe, and real NVIDIA or AMD hardware. Please report what the
  probe and the report show on your system.

## Credits
Original addon by Nekonekoo. Fork changes for Linux, CachyOS and diagnosis. Licence: MIT (see LICENSE).
