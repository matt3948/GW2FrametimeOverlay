#!/usr/bin/env bash
# Builds the CachyOS fork on CachyOS / Arch: installs the toolchain if needed, fetches the Nexus and ImGui
# submodules, runs the tests and builds the DLL, the NVIDIA helper and the Wine probe.
set -euo pipefail

cd "$(dirname "$0")"

need_pkgs=()
command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1 || need_pkgs+=(mingw-w64-gcc)
command -v g++ >/dev/null 2>&1 || need_pkgs+=(gcc)
command -v zip >/dev/null 2>&1 || need_pkgs+=(zip)
command -v git >/dev/null 2>&1 || need_pkgs+=(git)
if [ ${#need_pkgs[@]} -gt 0 ]; then
  echo "Installing: ${need_pkgs[*]}"
  sudo pacman -S --needed --noconfirm "${need_pkgs[@]}"
fi

if [ ! -f src/nexus/Nexus.h ] || [ ! -f src/imgui/imgui.cpp ]; then
  echo "Fetching submodules (Nexus-API and imgui)..."
  git submodule update --init --recursive || {
    echo "Submodules are missing and could not be fetched. Clone with --recursive or copy src/nexus and src/imgui."; exit 1; }
fi

make test
make all
make probe
make package

echo
echo "Done."
echo "  DLL:          build/GW2FrametimeOverlay-CachyOS.dll"
echo "  NVIDIA helper: build/gw2fto-gpu-helper  (only needed on NVIDIA)"
echo "  Probe:        wine build/wine_probe.exe   (checks what the DLL can read)"
echo "  Package:      dist/GW2FrametimeOverlay-CachyOS.zip"
