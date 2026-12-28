// Stand-ins for the features the settings menu reads, so the preview can link
// the shipped menu (settingsRows.cpp, settingsMenu.cpp) without the game. Each
// one just remembers what it was given. Not shipped.

#include "core/keyMap.h"
#include "patches/attackHotkey.h"
#include "patches/attackVoices.h"
#include "patches/autoMarket/overlay.h"
#include "patches/formationHotkeys.h"
#include "patches/gameKeys.h"
#include "patches/kothPanel.h"
#include "patches/lobbyInProgressFilter.h"
#include "patches/lobbyPanel.h"
#include "patches/panSpeed.h"
#include "patches/settingsOverlay.h"
#include "patches/shiftRecruit.h"
#include "patches/siegeCampHotkey.h"
#include "patches/stopTroopsHotkey.h"
#include "patches/towerRiders.h"
#include "patches/waitNotice.h"
#include "patches/zoomLimit.h"
#include "patches/zoomSpeed.h"
#include "recovery/recoveryReplay.h"
#include "replay/replaySession.h"
#include "replay/replayViewer.h"
#include "replay/replayVision.h"
#include <windows.h>

#define STUB_KEY(getter, setter, ...)                                                              \
    static Hotkey s_##getter = __VA_ARGS__;                                                        \
    Hotkey getter() { return s_##getter; }                                                         \
    void setter(const Hotkey &hk) { s_##getter = hk; }

#define STUB_SWITCH(getter, setter, initial)                                                       \
    static bool s_##getter = initial;                                                              \
    bool getter() { return s_##getter; }                                                           \
    void setter(bool on) { s_##getter = on; }

#define STUB_NUMBER(getter, setter, initial)                                                       \
    static int s_##getter = initial;                                                               \
    int getter() { return s_##getter; }                                                            \
    void setter(int value) { s_##getter = value; }

#define STUB_ANSWER(name, answer)                                                                  \
    bool name() { return answer; }

STUB_KEY(stopTroopsBinding, stopTroopsSetBinding, {'H', 0})
STUB_KEY(attackToggleBinding, attackToggleSetBinding, {VK_XBUTTON1, 0})
STUB_KEY(towerRidersDismountBinding, towerRidersSetDismountBinding, {'U', 0})
STUB_KEY(kothHillBinding, kothSetHillBinding, {'I', 0})
STUB_KEY(autoMarketOverlayBinding, autoMarketOverlaySetBinding, {VK_OEM_3, 0})
STUB_KEY(lobbyPanelBinding, lobbyPanelSetBinding, {'L', HK_CTRL | HK_SHIFT})
STUB_KEY(replayViewerBinding, replayViewerSetBinding, {VK_OEM_6, 0})
STUB_KEY(replayViewerPauseBinding, replayViewerSetPauseBinding, {'P', 0})
STUB_KEY(replayViewerSkipBinding, replayViewerSetSkipBinding, {VK_OEM_PERIOD, 0})
STUB_KEY(replayViewerSkipBackBinding, replayViewerSetSkipBackBinding, {VK_OEM_COMMA, 0})
STUB_KEY(replayFreeViewBinding, replayFreeViewSetBinding, {'F', 0})
STUB_KEY(settingsHotkey, settingsSetHotkey, {'O', HK_CTRL | HK_SHIFT})

static Hotkey s_formations[FORMATION_COUNT] = {
    {VK_NUMPAD1, 0}, {VK_NUMPAD2, 0}, {VK_NUMPAD3, 0}, {VK_NUMPAD4, 0}
};

Hotkey formationHotkeyBinding(int formation) { return s_formations[formation]; }

void formationHotkeySetBinding(int formation, const Hotkey &hk) { s_formations[formation] = hk; }

STUB_ANSWER(stopTroopsInstalled, true)
STUB_ANSWER(attackToggleInstalled, true)
STUB_ANSWER(formationHotkeysInstalled, true)
STUB_ANSWER(towerRidersDismountInstalled, true)
STUB_ANSWER(kothPanelInstalled, true)
STUB_ANSWER(autoMarketOverlayInstalled, true)
STUB_ANSWER(lobbyPanelInstalled, true)
STUB_ANSWER(replayViewerInstalled, true)
STUB_ANSWER(replayFreeViewInstalled, false) // shows the restart mark

STUB_NUMBER(zoomSpeedTenths, zoomSpeedSetTenths, 15)
STUB_NUMBER(panSpeedTenths, panSpeedSetTenths, 12)
STUB_NUMBER(shiftRecruitMultiplier, shiftRecruitSetMultiplier, 20)
STUB_NUMBER(replaySessionMaxReplays, replaySessionSetMaxReplays, 10)
STUB_NUMBER(recoveryReplayMaxSaves, recoveryReplaySetMaxSaves, 5)
STUB_SWITCH(zoomLimitEnabled, zoomLimitSetEnabled, true)
STUB_SWITCH(siegeCampTwoStep, siegeCampSetTwoStep, true)
STUB_SWITCH(attackVoicesEnabled, attackVoicesSetEnabled, true)
STUB_SWITCH(lobbyFilterEnabled, lobbyFilterSetEnabled, true)
STUB_SWITCH(waitNoticeEnabled, waitNoticeSetEnabled, true)
STUB_SWITCH(replaySessionRecordMultiplayer, replaySessionSetRecordMultiplayer, true)
STUB_SWITCH(replaySessionRecordSinglePlayer, replaySessionSetRecordSinglePlayer, false)
STUB_SWITCH(replayAllyVision, replaySetAllyVision, true)

STUB_ANSWER(zoomSpeedFailed, false)
STUB_ANSWER(panSpeedFailed, false)
STUB_ANSWER(zoomLimitFailed, false)
STUB_ANSWER(siegeCampFailed, false)
STUB_ANSWER(attackVoicesFailed, true) // shows the failure mark
STUB_ANSWER(shiftRecruitFailed, false)
STUB_ANSWER(lobbyFilterFailed, false)
STUB_ANSWER(replayAllyVisionFailed, false)

// ── game keys: the real key map, no window ──────────────────────────────────────
static KeyMap &gameMap() {
    static KeyMap map;
    static bool ready = false;

    if (!ready) {
        keyMapReset(map);
        ready = true;
    }

    return map;
}

bool gameKeysFailed() { return false; }

Hotkey gameKeyBinding(int action) { return gameMap().bound[action]; }

Hotkey gameKeyEffective(int action) { return keyMapEffective(gameMap(), action); }

bool gameKeySetBinding(int action, const Hotkey &hk) {
    gameMap().bound[action] = hk;
    return true;
}

void gameKeysSetPatchKeys(const PatchKey *keys, int count) {
    keyMapSetPatchKeys(gameMap(), keys, count);
}
