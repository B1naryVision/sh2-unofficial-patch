CXX      = i686-w64-mingw32-g++
WINDRES  = i686-w64-mingw32-windres
CXXFLAGS = -m32 -O2 -std=c++17 -Wall -Wextra -Isrc
# -s strips the ~270 KB of DWARF debug sections a release build has no use for
# (the debug target puts it back). --dynamicbase and --nxcompat set the ASLR and
# DEP bits: a DLL shipping with DllCharacteristics of 0 reads as a legacy or
# hand-built binary to reputation and antivirus heuristics, and this one already
# has enough working against it. --no-insert-timestamp zeroes the PE header
# timestamp so identical source and toolchain produce a bit-identical DLL
# (reproducible builds).
STRIP    = -s
LDFLAGS  = -shared -Wl,--enable-stdcall-fixup -Wl,--no-insert-timestamp \
           -Wl,--dynamicbase -Wl,--nxcompat $(STRIP) \
           -static-libgcc -static-libstdc++ -lkernel32 -luser32 -lgdi32 -lwinmm \
           -ladvapi32 -lshell32
TARGET   = d3d9.dll
DEF      = d3d9.def
RC       = src/d3d9.rc
RES      = src/d3d9.res.o

SRCS = src/dllmain.cpp \
       src/core/config.cpp \
       src/core/hotkey.cpp \
       src/core/keyMap.cpp \
       src/core/keybindWidget.cpp \
       src/core/optionWidget.cpp \
       src/core/overlayPanel.cpp \
       src/core/overlaySkin.cpp \
       src/core/skinRaster.cpp \
       src/core/hook.cpp \
       src/core/log.cpp \
       src/core/frameTick.cpp \
       src/core/lockstepQueues.cpp \
       src/core/maintChannel.cpp \
       src/core/chatCommand.cpp \
       src/core/steamLobby.cpp \
       src/core/zeroedHeap.cpp \
       src/core/screens.cpp \
       src/core/d3dHook.cpp \
       src/proxy/d3d9Proxy.cpp \
       src/patches/registry.cpp \
       src/patches/knightCatapultCrash.cpp \
       src/patches/mpAiEnable.cpp \
       src/patches/introSkip.cpp \
       src/patches/mpConnectCompleteCrash.cpp \
       src/patches/startupQuitCrash.cpp \
       src/patches/steamWarningCrash.cpp \
       src/patches/lobbyInProgressFilter.cpp \
       src/patches/lobbySearchRange.cpp \
       src/patches/pingCommand.cpp \
       src/patches/handshake.cpp \
       src/patches/lobbyPanel.cpp \
       src/patches/matchRules.cpp \
       src/patches/peaceTime.cpp \
       src/patches/turnBuffer.cpp \
       src/patches/turnBufferPlan.cpp \
       src/patches/waitNotice.cpp \
       src/patches/waitNoticeText.cpp \
       src/patches/ballistaAutoFire.cpp \
       src/patches/disbandRefundGuard.cpp \
       src/patches/noMarket.cpp \
       src/patches/unitCapRaise.cpp \
       src/patches/deadShieldPassThrough.cpp \
       src/patches/decomRecom.cpp \
       src/patches/towerRiders.cpp \
       src/patches/rankCap.cpp \
       src/patches/koth.cpp \
       src/patches/kothPanel.cpp \
       src/patches/kothPlan.cpp \
       src/patches/kothRing.cpp \
       src/patches/rulesTag.cpp \
       src/patches/crimeExclusion.cpp \
       src/patches/rangedWalkGuard.cpp \
       src/patches/attackVoices.cpp \
       src/patches/moatTileGuard.cpp \
       src/patches/diseaseWanderGuard.cpp \
       src/patches/thrownFlightGuard.cpp \
       src/patches/endgameStats.cpp \
       src/patches/endgameStats/unitTracker.cpp \
       src/patches/endgameStats/killTracker.cpp \
       src/patches/endgameStats/session.cpp \
       src/patches/endgameStats/collect.cpp \
       src/patches/endgameStats/overlay.cpp \
       src/patches/endgameStats/debugDump.cpp \
       src/patches/barracksCrash.cpp \
       src/patches/mapEdgeCrash.cpp \
       src/patches/stopTroopsHotkey.cpp \
       src/patches/attackHotkey.cpp \
       src/patches/formationHotkeys.cpp \
       src/patches/gameKeys.cpp \
       src/patches/zoomSpeed.cpp \
       src/patches/panSpeed.cpp \
       src/patches/zoomLimit.cpp \
       src/patches/shiftRecruit.cpp \
       src/patches/siegeCampHotkey.cpp \
       src/patches/autoMarket/autoMarket.cpp \
       src/patches/autoMarket/overlay.cpp \
       src/patches/settingsMenu.cpp \
       src/patches/settingsOverlay.cpp \
       src/patches/settingsRows.cpp \
       src/recovery/recoveryFile.cpp \
       src/recovery/recoveryLobby.cpp \
       src/recovery/recoveryReplay.cpp \
       src/recovery/recoverySave.cpp \
       src/recovery/recoverySettings.cpp \
       src/recovery/recoverySettingsText.cpp \
       src/recovery/recoveryStart.cpp \
       src/replay/choreCodec.cpp \
       src/replay/keyframeSerial.cpp \
       src/replay/lagProbe.cpp \
       src/replay/prngGuard.cpp \
       src/replay/replayCommon.cpp \
       src/replay/replayFormat.cpp \
       src/replay/replayGovernors.cpp \
       src/replay/replayKeyframes.cpp \
       src/replay/replayOrderSounds.cpp \
       src/replay/replayPlayer.cpp \
       src/replay/replayRecorder.cpp \
       src/replay/replayRetime.cpp \
       src/replay/replaySeeker.cpp \
       src/replay/replaySession.cpp \
       src/replay/replayTitle.cpp \
       src/replay/replayTrace.cpp \
       src/replay/replayViewer.cpp \
       src/replay/replayVision.cpp \
       src/replay/resyncProbe.cpp \
       src/replay/seekProbe.cpp \
       src/replay/spectatorGuard.cpp

HDRS = $(wildcard src/*.h src/core/*.h src/third_party/*.h src/proxy/*.h src/patches/*.h src/patches/endgameStats/*.h src/patches/autoMarket/*.h src/recovery/*.h src/replay/*.h)

DEPLOY_PATH = /mnt/c/Games/Steam/steamapps/common/Stronghold\ 2/

# Standalone map-unlocker tool for end users: a dependency-free Win32 exe,
# built separately from the DLL (`make tool`).
TOOL       = tools/win/sh2-map-unlocker.exe
TOOL_SRC   = tools/win/s2mEditable.cpp
TOOL_RC    = tools/win/s2mEditable.rc
TOOL_RES   = tools/win/s2mEditable.res.o
TOOL_TEST  = tools/win/test-s2m.exe
TOOLFLAGS  = -m32 -Os -std=c++17 -Wall -Wextra -municode -fno-exceptions -fno-rtti \
             -s -Wl,--no-insert-timestamp -static-libgcc -static-libstdc++
TOOLLIBS   = -lcomdlg32 -lshell32 -lole32 -luser32

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS) $(DEF) $(RES)
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(DEF) $(RES) $(LDFLAGS)

# The version resource is what a scanner and the file properties dialog read to
# find out whose software this is. See the comment in src/d3d9.rc.
$(RES): $(RC)
	$(WINDRES) -i $< -o $@ -O coff

debug: CXXFLAGS += -DDEBUG -g
debug: STRIP =
debug: $(TARGET)

deploy: $(TARGET)
	cp $(TARGET) $(DEPLOY_PATH)

tool: $(TOOL)

# The version resource, manifest and icon are not cosmetic: an exe with no
# metadata at all is what SmartScreen and AV heuristics like least.
$(TOOL_RES): $(TOOL_RC) tools/win/s2mEditable.manifest tools/win/s2mEditable.ico
	$(WINDRES) -i $< -o $@ -O coff

$(TOOL): $(TOOL_SRC) $(TOOL_RES)
	$(CXX) $(TOOLFLAGS) -mwindows -o $@ $(TOOL_SRC) $(TOOL_RES) $(TOOLLIBS)

# Console harness over the same parse/rebuild code, so the file handling can be
# regression-tested headlessly. Not shipped.
$(TOOL_TEST): tools/win/test_s2mEditable.cpp $(TOOL_SRC)
	$(CXX) $(TOOLFLAGS) -Wno-unused-function -mconsole -o $@ $< $(TOOLLIBS)

tool-test: $(TOOL_TEST)

# Host-side tests of the pure replay code (the retimer and every sidecar
# parser), built natively under AddressSanitizer and UBSan so an out-of-bounds
# read fails the run. tests/host/windows.h stands in for the two Win32 calls the
# retimer makes. Not shipped.
TEST_BIN  = tests/replay-tests
TEST_SRCS = tests/replayTests.cpp src/replay/replayFormat.cpp src/replay/replayRetime.cpp \
            src/replay/replayTitle.cpp src/patches/waitNoticeText.cpp \
            src/patches/turnBufferPlan.cpp src/patches/kothPlan.cpp \
            src/patches/rulesTag.cpp src/recovery/recoveryFile.cpp
HOSTCXX   = g++

$(TEST_BIN): $(TEST_SRCS) $(HDRS) tests/host/windows.h
	$(HOSTCXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-sanitize-recover=all -Itests/host -Isrc -o $@ $(TEST_SRCS)

# Host-side tests of the rebindable game keys: who gets a key two shortcuts want,
# and what a press and its release turn into.
KEYMAP_TEST_BIN  = tests/keymap-tests
KEYMAP_TEST_SRCS = tests/keyMapTests.cpp src/core/keyMap.cpp

$(KEYMAP_TEST_BIN): $(KEYMAP_TEST_SRCS) src/core/keyMap.h src/core/hotkey.h
	$(HOSTCXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-sanitize-recover=all -Isrc -o $@ $(KEYMAP_TEST_SRCS)

# Paints sample panels with the shipped skin, text and widget code into image
# files, so the overlays' look can be judged without starting the game. A
# Windows exe (it needs GDI); from WSL run it as
#   tools/skin-preview/skin-preview.exe "C:\Games\...\Stronghold 2" "$(wslpath -w <dir>)"
# Not shipped.
PREVIEW      = tools/skin-preview/skin-preview.exe
PREVIEW_SRCS = tools/skin-preview/skinPreview.cpp src/core/overlayPanel.cpp \
               src/core/overlaySkin.cpp src/core/skinRaster.cpp src/core/optionWidget.cpp \
               src/core/keybindWidget.cpp src/core/hotkey.cpp src/core/keyMap.cpp \
               src/patches/settingsMenu.cpp src/patches/settingsRows.cpp \
               tools/skin-preview/featureStubs.cpp

$(PREVIEW): $(PREVIEW_SRCS) $(HDRS)
	$(CXX) -m32 -O2 -std=c++17 -Wall -Wextra -Isrc -mconsole -static-libgcc -static-libstdc++ \
	    -o $@ $(PREVIEW_SRCS) -lgdi32 -luser32

skin-preview: $(PREVIEW)

# Host-side tests of the overlay skin's pixel code: decoding, scaled
# compositing and clipping, plus a decode of every game file the skin crops
# (skipped when the game is not installed; SH2_DIR overrides the path).
SKIN_TEST_BIN  = tests/skin-tests
SKIN_TEST_SRCS = tests/skinTests.cpp src/core/skinRaster.cpp

$(SKIN_TEST_BIN): $(SKIN_TEST_SRCS) src/core/skinRaster.h src/third_party/stb_image.h
	$(HOSTCXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-sanitize-recover=all -Isrc -o $@ $(SKIN_TEST_SRCS)

# The panels paint from inside the EndScene detour, where the interrupted code
# may hold live x87 state, and the skin decodes the game's images on that path
# the first time a panel opens. So the decoder and compositor must contain no
# floating-point instruction at all: compile them for the DLL and refuse any
# x87 or SSE mnemonic.
SKIN_FPU_OBJ = tests/skinRaster-fpu-check.o

skin-fpu-check: src/core/skinRaster.cpp src/core/skinRaster.h src/third_party/stb_image.h
	$(CXX) $(CXXFLAGS) -c src/core/skinRaster.cpp -o $(SKIN_FPU_OBJ)
	@FPU="$$(i686-w64-mingw32-objdump -d $(SKIN_FPU_OBJ) \
	    | awk -F'\t' 'NF>=3 {split($$3, a, " "); m = a[1]; \
	        if (m ~ /^f/ || m ~ /^cvt/ || m ~ /(ss|sd|ps|pd)$$/) print m}' \
	    | sort -u | tr '\n' ' ')"; \
	if [ -n "$$FPU" ]; then echo "skinRaster.cpp uses floating point: $$FPU"; exit 1; fi; \
	echo "skinRaster.cpp: no floating-point instructions"

# Run with address-space randomization off: GCC 9's AddressSanitizer runtime
# intermittently spins in "AddressSanitizer:DEADLYSIGNAL" when the kernel's
# mmap randomization lands a mapping where it wants its shadow memory.
test: $(TEST_BIN) $(KEYMAP_TEST_BIN) $(SKIN_TEST_BIN) skin-fpu-check
	setarch $$(uname -m) -R ./$(TEST_BIN)
	setarch $$(uname -m) -R ./$(KEYMAP_TEST_BIN)
	setarch $$(uname -m) -R ./$(SKIN_TEST_BIN)

clean:
	rm -f $(TARGET) $(RES) $(TOOL) $(TOOL_RES) $(TOOL_TEST) $(TEST_BIN) $(KEYMAP_TEST_BIN) \
	    $(SKIN_TEST_BIN) $(SKIN_FPU_OBJ) $(PREVIEW)

.PHONY: all debug deploy tool tool-test test skin-fpu-check skin-preview clean
