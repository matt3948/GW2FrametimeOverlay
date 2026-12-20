# GW2 Frametime Overlay - CachyOS fork build
#
#   make            build the Windows DLL (for Proton/Wine), the NVIDIA helper and the tests
#   make test       run the native tests (parsers and diagnosis rules)
#   make probe      build the Wine probe (a console check of what the DLL can read)
#   make package    zip the install layout into dist/
#
# Needs: x86_64-w64-mingw32-g++ (Arch/CachyOS: mingw-w64-gcc), g++, zip. Submodules: src/imgui, src/nexus.

CXX_WIN    ?= x86_64-w64-mingw32-g++
CXX_NATIVE ?= g++
BUILD      := build
DIST       := dist
DLL_NAME   := GW2FrametimeOverlay-CachyOS.dll

IMGUI_DIR  := src/imgui
NEXUS_DIR  := src/nexus

CORE_SRC   := src/Parse.cpp src/Diagnostics.cpp
WIN_SRC    := src/entry.cpp src/Sampler.cpp src/Platform.cpp src/SystemProbe.cpp $(CORE_SRC)
IMGUI_SRC  := $(IMGUI_DIR)/imgui.cpp $(IMGUI_DIR)/imgui_draw.cpp $(IMGUI_DIR)/imgui_tables.cpp $(IMGUI_DIR)/imgui_widgets.cpp

WIN_FLAGS  := -std=c++20 -O2 -DNDEBUG -DNOMINMAX -D_WINDOWS -D_USRDLL -w \
              -Isrc/compat -I$(IMGUI_DIR) -I$(NEXUS_DIR) -Isrc
WIN_LIBS   := -static -static-libgcc -static-libstdc++ -lpdh -lshell32

.PHONY: all dll helper test probe package clean

all: dll helper test

dll: $(BUILD)/$(DLL_NAME)

$(BUILD)/$(DLL_NAME): $(WIN_SRC) $(IMGUI_SRC) $(wildcard src/*.h) | $(BUILD)
	$(CXX_WIN) $(WIN_FLAGS) -shared -o $@ $(WIN_SRC) $(IMGUI_SRC) $(WIN_LIBS)

helper: $(BUILD)/gw2fto-gpu-helper

$(BUILD)/gw2fto-gpu-helper: tools/gpu-helper/gw2fto_gpu_helper.cpp | $(BUILD)
	$(CXX_NATIVE) -std=c++17 -O2 -Wall -Wextra $< -ldl -o $@

test: $(BUILD)/test_core
	./$(BUILD)/test_core

$(BUILD)/test_core: tests/test_core.cpp $(CORE_SRC) src/Snapshot.h src/Parse.h src/Diagnostics.h src/Sampler.h | $(BUILD)
	$(CXX_NATIVE) -std=c++20 -Wall -Wextra -O1 -Isrc tests/test_core.cpp $(CORE_SRC) -o $@

probe: $(BUILD)/wine_probe.exe

$(BUILD)/wine_probe.exe: tests/wine_probe.cpp src/Platform.cpp src/SystemProbe.cpp $(CORE_SRC) | $(BUILD)
	$(CXX_WIN) $(WIN_FLAGS) -o $@ tests/wine_probe.cpp src/Platform.cpp src/SystemProbe.cpp $(CORE_SRC) $(WIN_LIBS)

package: all
	rm -rf $(DIST)/GW2FrametimeOverlay-CachyOS && mkdir -p $(DIST)/GW2FrametimeOverlay-CachyOS/addons $(DIST)/GW2FrametimeOverlay-CachyOS/linux-helper
	cp $(BUILD)/$(DLL_NAME) $(DIST)/GW2FrametimeOverlay-CachyOS/addons/
	cp $(BUILD)/gw2fto-gpu-helper $(DIST)/GW2FrametimeOverlay-CachyOS/linux-helper/
	cp packaging/gw2fto-gpu-helper.service $(DIST)/GW2FrametimeOverlay-CachyOS/linux-helper/
	cp README.md LICENSE $(DIST)/GW2FrametimeOverlay-CachyOS/
	cd $(DIST) && rm -f GW2FrametimeOverlay-CachyOS.zip && zip -qr GW2FrametimeOverlay-CachyOS.zip GW2FrametimeOverlay-CachyOS
	@echo "Package: $(DIST)/GW2FrametimeOverlay-CachyOS.zip"

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD) $(DIST)
