#include "settingsRows.h"
#include "../core/config.h"
#include "../core/keyMap.h"
#include "../core/overlayPanel.h"
#include "../recovery/recoveryReplay.h"
#include "../replay/replaySession.h"
#include "../replay/replayViewer.h"
#include "../replay/replayVision.h"
#include "attackHotkey.h"
#include "attackVoices.h"
#include "autoMarket/overlay.h"
#include "formationHotkeys.h"
#include "gameKeys.h"
#include "kothPanel.h"
#include "lobbyInProgressFilter.h"
#include "lobbyPanel.h"
#include "panSpeed.h"
#include "settingsOverlay.h"
#include "shiftRecruit.h"
#include "siegeCampHotkey.h"
#include "stopTroopsHotkey.h"
#include "towerRiders.h"
#include "waitNotice.h"
#include "zoomLimit.h"
#include "zoomSpeed.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

static const char *const PAGE_NAMES[] = {
    "Camera", "Troops", "Castle", "Interface", "Multiplayer", "Replays",
};

static_assert(sizeof(PAGE_NAMES) / sizeof(PAGE_NAMES[0]) == PAGE_COUNT, "one name per page");

const char *settingsPageName(int page) { return PAGE_NAMES[page]; }

// ── shortcut rows ───────────────────────────────────────────────────────────────
template <int FORMATION> static Hotkey formationGet() { return formationHotkeyBinding(FORMATION); }

template <int FORMATION> static void formationSet(const Hotkey &hk) {
    formationHotkeySetBinding(FORMATION, hk);
}

// The menu is running, so its own key never needs a restart.
static bool alwaysInstalled() { return true; }

static constexpr KeyRow patchKey(
    SettingsPage page, const char *label, const char *iniKey, Hotkey (*get)(),
    void (*set)(const Hotkey &), bool (*installed)(), Hotkey def, int contexts
) {
    return {page, KEY_PATCH, label, iniKey, get, set, installed, def, contexts, -1, nullptr, {}};
}

static constexpr KeyRow gameKey(SettingsPage page, const char *label, int action) {
    return {page,    KEY_GAME, label, nullptr, nullptr, nullptr,
            nullptr, {0, 0},   0,     action,  nullptr, {}};
}

static constexpr KeyRow fixedKey(SettingsPage page, const char *label, const char *text) {
    return {page, KEY_FIXED, label, nullptr, nullptr, nullptr, nullptr, {0, 0}, 0, -1, text, {}};
}

static KeyRow s_keyRows[] = {
    gameKey(PAGE_CAMERA, "Pan up", GK_PAN_UP),
    gameKey(PAGE_CAMERA, "Pan left", GK_PAN_LEFT),
    gameKey(PAGE_CAMERA, "Pan down", GK_PAN_DOWN),
    gameKey(PAGE_CAMERA, "Pan right", GK_PAN_RIGHT),
    gameKey(PAGE_CAMERA, "Rotate one way", GK_ROTATE_Q),
    gameKey(PAGE_CAMERA, "Rotate the other way", GK_ROTATE_E),
    gameKey(PAGE_CAMERA, "Zoom in", GK_ZOOM_IN),
    gameKey(PAGE_CAMERA, "Zoom out", GK_ZOOM_OUT),
    gameKey(PAGE_CAMERA, "View from above", GK_TOP_DOWN),
    gameKey(PAGE_CAMERA, "Go to my keep", GK_GO_KEEP),
    gameKey(PAGE_CAMERA, "Go to my lord", GK_GO_LORD),
    gameKey(PAGE_CAMERA, "Go to the next lord", GK_NEXT_LORD),
    gameKey(PAGE_CAMERA, "Go to the next estate", GK_NEXT_ESTATE),
    patchKey(
        PAGE_CAMERA, "Show the hill", "ShowHill", kothHillBinding, kothSetHillBinding,
        kothPanelInstalled, {'I', 0}, KEYCTX_MATCH
    ),
    fixedKey(PAGE_CAMERA, "Last event (single player)", "Enter"),
    fixedKey(PAGE_CAMERA, "Go to a bookmark", "Alt + 0-9"),
    fixedKey(PAGE_CAMERA, "Save a bookmark", "Ctrl + Alt + 0-9"),

    patchKey(
        PAGE_TROOPS, "Stop", "StopTroops", stopTroopsBinding, stopTroopsSetBinding,
        stopTroopsInstalled, {'H', 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Attack-move", "AttackToggle", attackToggleBinding, attackToggleSetBinding,
        attackToggleInstalled, {VK_XBUTTON1, 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Line formation", "FormationLine", formationGet<FORMATION_LINE>,
        formationSet<FORMATION_LINE>, formationHotkeysInstalled, {VK_NUMPAD1, 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Column formation", "FormationColumn", formationGet<FORMATION_COLUMN>,
        formationSet<FORMATION_COLUMN>, formationHotkeysInstalled, {VK_NUMPAD2, 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Defensive knot formation", "FormationKnot", formationGet<FORMATION_KNOT>,
        formationSet<FORMATION_KNOT>, formationHotkeysInstalled, {VK_NUMPAD3, 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Open order formation", "FormationOpen", formationGet<FORMATION_OPEN>,
        formationSet<FORMATION_OPEN>, formationHotkeysInstalled, {VK_NUMPAD4, 0}, KEYCTX_MATCH
    ),
    patchKey(
        PAGE_TROOPS, "Dismount siege tower", "DismountTower", towerRidersDismountBinding,
        towerRidersSetDismountBinding, towerRidersDismountInstalled, {'U', 0}, KEYCTX_MATCH
    ),
    fixedKey(PAGE_TROOPS, "Select a group", "0-9"),
    fixedKey(PAGE_TROOPS, "Save a group", "Ctrl + 0-9"),

    gameKey(PAGE_CASTLE, "Granary", GK_GRANARY),
    gameKey(PAGE_CASTLE, "Barracks", GK_BARRACKS),
    gameKey(PAGE_CASTLE, "Mercenary post", GK_MERCENARY),
    gameKey(PAGE_CASTLE, "Monastery", GK_MONASTERY),
    gameKey(PAGE_CASTLE, "Market", GK_MARKET),
    gameKey(PAGE_CASTLE, "Treasury", GK_TREASURY),
    gameKey(PAGE_CASTLE, "Siege camp", GK_SIEGE_CAMP),
    gameKey(PAGE_CASTLE, "Rotate the building in hand", GK_ROTATE_BUILDING),
    gameKey(PAGE_CASTLE, "Single wall", GK_WALL_SINGLE),
    gameKey(PAGE_CASTLE, "Double wall", GK_WALL_DOUBLE),
    gameKey(PAGE_CASTLE, "Triple wall", GK_WALL_TRIPLE),
    gameKey(PAGE_CASTLE, "Wooden wall", GK_WALL_WOODEN),
    patchKey(
        PAGE_CASTLE, "Auto-market panel", "AutoMarketPanel", autoMarketOverlayBinding,
        autoMarketOverlaySetBinding, autoMarketOverlayInstalled, {VK_OEM_3, 0}, KEYCTX_MATCH
    ),

    gameKey(PAGE_INTERFACE, "Pause (single player)", GK_PAUSE),
    gameKey(PAGE_INTERFACE, "Faster (single player)", GK_SPEED_UP),
    gameKey(PAGE_INTERFACE, "Slower (single player)", GK_SPEED_DOWN),
    gameKey(PAGE_INTERFACE, "Hide the interface", GK_HIDE_UI),
    gameKey(PAGE_INTERFACE, "Minimap zoom", GK_MINIMAP_ZOOM),
    patchKey(
        PAGE_INTERFACE, "This menu", "SettingsPanel", settingsHotkey, settingsSetHotkey,
        alwaysInstalled, {'O', HK_CTRL | HK_SHIFT}, KEYCTX_ALL
    ),
    fixedKey(PAGE_INTERFACE, "Fullscreen", "Alt + Enter"),
    fixedKey(PAGE_INTERFACE, "Screenshot", "Alt + Q"),
    fixedKey(PAGE_INTERFACE, "Game menu", "Escape"),

    gameKey(PAGE_MULTIPLAYER, "Taunt 1", GK_TAUNT_1 + 0),
    gameKey(PAGE_MULTIPLAYER, "Taunt 2", GK_TAUNT_1 + 1),
    gameKey(PAGE_MULTIPLAYER, "Taunt 3", GK_TAUNT_1 + 2),
    gameKey(PAGE_MULTIPLAYER, "Taunt 4", GK_TAUNT_1 + 3),
    gameKey(PAGE_MULTIPLAYER, "Taunt 5", GK_TAUNT_1 + 4),
    gameKey(PAGE_MULTIPLAYER, "Taunt 6", GK_TAUNT_1 + 5),
    gameKey(PAGE_MULTIPLAYER, "Taunt 7", GK_TAUNT_1 + 6),
    gameKey(PAGE_MULTIPLAYER, "Taunt 8", GK_TAUNT_1 + 7),
    gameKey(PAGE_MULTIPLAYER, "Taunt 9", GK_TAUNT_1 + 8),
    gameKey(PAGE_MULTIPLAYER, "Taunt 10", GK_TAUNT_1 + 9),
    patchKey(
        PAGE_MULTIPLAYER, "Lobby patch panel", "LobbyPanel", lobbyPanelBinding,
        lobbyPanelSetBinding, lobbyPanelInstalled, {'L', HK_CTRL | HK_SHIFT}, KEYCTX_LOBBY
    ),
    fixedKey(PAGE_MULTIPLAYER, "Chat", "Enter"),

    patchKey(
        PAGE_REPLAYS, "Replay panel", "ReplayPanel", replayViewerBinding, replayViewerSetBinding,
        replayViewerInstalled, {VK_OEM_6, 0}, KEYCTX_REPLAY
    ),
    patchKey(
        PAGE_REPLAYS, "Pause the replay", "ReplayPause", replayViewerPauseBinding,
        replayViewerSetPauseBinding, replayViewerInstalled, {'P', 0}, KEYCTX_REPLAY
    ),
    patchKey(
        PAGE_REPLAYS, "Skip ahead a minute", "ReplaySkip", replayViewerSkipBinding,
        replayViewerSetSkipBinding, replayViewerInstalled, {VK_OEM_PERIOD, 0}, KEYCTX_REPLAY
    ),
    patchKey(
        PAGE_REPLAYS, "Jump back a minute", "ReplaySkipBack", replayViewerSkipBackBinding,
        replayViewerSetSkipBackBinding, replayViewerInstalled, {VK_OEM_COMMA, 0}, KEYCTX_REPLAY
    ),
    patchKey(
        PAGE_REPLAYS, "Free view", "ReplayFreeView", replayFreeViewBinding,
        replayFreeViewSetBinding, replayFreeViewInstalled, {'F', 0}, KEYCTX_REPLAY
    ),
};

static const int KEY_ROW_COUNT = (int)(sizeof(s_keyRows) / sizeof(s_keyRows[0]));

int settingsKeyRowCount() { return KEY_ROW_COUNT; }

KeyRow &settingsKeyRow(int index) { return s_keyRows[index]; }

static int rowContexts(const KeyRow &row) {
    return row.kind == KEY_GAME ? gameKeyDef(row.action).contexts : row.contexts;
}

Hotkey settingsRowKey(const KeyRow &row) {
    switch (row.kind) {
    case KEY_PATCH:
        return row.get();
    case KEY_GAME:
        return gameKeyEffective(row.action);
    default:
        return {0, 0};
    }
}

bool settingsRowClearable(const KeyRow &row) {
    return row.kind == KEY_GAME || (row.kind == KEY_PATCH && row.get != settingsHotkey);
}

bool settingsRowNeedsRestart(const KeyRow &row) {
    return row.kind == KEY_PATCH && !row.installed();
}

bool settingsRowFailed(const KeyRow &row) { return row.kind == KEY_GAME && gameKeysFailed(); }

bool settingsRowConflicts(int index) {
    const KeyRow &row = s_keyRows[index];

    if (row.kind != KEY_PATCH || !hotkeyIsBound(row.get())) {
        return false;
    }

    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        const KeyRow &other = s_keyRows[i];

        if (i != index && other.kind == KEY_PATCH && (other.contexts & row.contexts) != 0 &&
            hotkeySame(other.get(), row.get())) {
            return true;
        }
    }

    return false;
}

// ── option rows ─────────────────────────────────────────────────────────────────
// A multiplier carried in tenths, as "1.5" for the ini and "1.5x" on screen.
static void displayTenths(int tenths, char *buf, int bufLen) {
    snprintf(buf, bufLen, "%d.%dx", tenths / 10, tenths % 10);
}

static void iniTenths(int tenths, char *buf, int bufLen) {
    snprintf(buf, bufLen, "%d.%d", tenths / 10, tenths % 10);
}

// The menu-size slider carries Auto as its lowest position, below the 50%
// minimum, so one control covers "pick it for me" and a hand-set percentage.
static const int SCALE_AUTO = 45;

static void displayScale(int value, char *buf, int bufLen) {
    if (value < 50) {
        snprintf(buf, bufLen, "Auto");
        return;
    }

    snprintf(buf, bufLen, "%d%%", value);
}

static void iniScale(int value, char *buf, int bufLen) {
    if (value < 50) {
        snprintf(buf, bufLen, "Auto");
        return;
    }

    snprintf(buf, bufLen, "%d", value);
}

static void displayRecruit(int value, char *buf, int bufLen) {
    if (value <= 1) {
        snprintf(buf, bufLen, "Off");
        return;
    }

    snprintf(buf, bufLen, "%d", value);
}

static void iniPlain(int value, char *buf, int bufLen) { snprintf(buf, bufLen, "%d", value); }

// A feature's on/off accessors as the 0/1 a switch carries.
template <bool (*GET)()> static int switchGet() { return GET() ? 1 : 0; }

template <void (*SET)(bool)> static void switchSet(int value) { SET(value != 0); }

// overlayScalePercent() is called first so a value that has never been read out
// of the ini is resolved before it is reported.
static int scaleGet() {
    overlayScalePercent();

    int fixed = overlayScaleFixed();

    if (fixed < 50) {
        return SCALE_AUTO;
    }

    return fixed;
}

static void scaleSet(int value) { overlayScaleSetFixed(value < 50 ? 0 : value); }

static bool neverFails() { return false; }

static const char *const CHOICE_LIMIT[] = {"Vanilla", "Auto"};
static const char *const CHOICE_SIEGE[] = {"Jump at once", "Open first"};
static const char *const CHOICE_LOBBY[] = {"Show all", "Hide started"};
static const char *const CHOICE_SWITCH[] = {"Off", "On"};
static const char *const INI_BOOL[] = {"0", "1"};

static constexpr OptionRow slider(
    SettingsPage page, const char *label, const char *section, const char *iniKey, int (*get)(),
    void (*set)(int), bool (*failed)(), int def, int min, int max, int step,
    void (*display)(int, char *, int), void (*toIni)(int, char *, int), bool relayout = false
) {
    return {page, OPTION_SLIDER, label,   section, iniKey,  get,     set, failed,   def, min,
            max,  step,          display, toIni,   nullptr, nullptr, 0,   relayout, {}};
}

static constexpr OptionRow choice(
    SettingsPage page, const char *label, const char *section, const char *iniKey, int (*get)(),
    void (*set)(int), bool (*failed)(), int def, const char *const *choices,
    const char *const *iniValues
) {
    return {page, OPTION_CHOICE, label,   section, iniKey,    get, set,   failed, def, 0, 1,
            1,    nullptr,       nullptr, choices, iniValues, 2,   false, {}};
}

static OptionRow s_optRows[] = {
    slider(
        PAGE_CAMERA, "Zoom speed", "camera", "ZoomSpeedMultiplier", zoomSpeedTenths,
        zoomSpeedSetTenths, zoomSpeedFailed, 10, 1, 100, 1, displayTenths, iniTenths
    ),
    slider(
        PAGE_CAMERA, "Pan speed", "camera", "PanSpeedMultiplier", panSpeedTenths, panSpeedSetTenths,
        panSpeedFailed, 10, 1, 100, 1, displayTenths, iniTenths
    ),
    choice(
        PAGE_CAMERA, "Zoom out limit", "camera", "ZoomOutLimit", switchGet<zoomLimitEnabled>,
        switchSet<zoomLimitSetEnabled>, zoomLimitFailed, 0, CHOICE_LIMIT, CHOICE_LIMIT
    ),
    choice(
        PAGE_TROOPS, "Attack voices", "sound", "AttackVoices", switchGet<attackVoicesEnabled>,
        switchSet<attackVoicesSetEnabled>, attackVoicesFailed, 1, CHOICE_SWITCH, INI_BOOL
    ),
    choice(
        PAGE_CASTLE, "Siege camp shortcut", "interface", "SiegeCampJumpOnSecondPress",
        switchGet<siegeCampTwoStep>, switchSet<siegeCampSetTwoStep>, siegeCampFailed, 1,
        CHOICE_SIEGE, INI_BOOL
    ),
    slider(
        PAGE_CASTLE, "Shift-click recruits", "recruitment", "RecruitmentShiftMultiplier",
        shiftRecruitMultiplier, shiftRecruitSetMultiplier, shiftRecruitFailed, 20, 1, 100, 1,
        displayRecruit, iniPlain
    ),
    slider(
        PAGE_INTERFACE, "Panel size", "ui", "Scale", scaleGet, scaleSet, neverFails, SCALE_AUTO,
        SCALE_AUTO, 300, 5, displayScale, iniScale, true
    ),
    choice(
        PAGE_MULTIPLAYER, "Started games in the list", "multiplayer", "HideInProgressLobbies",
        switchGet<lobbyFilterEnabled>, switchSet<lobbyFilterSetEnabled>, lobbyFilterFailed, 1,
        CHOICE_LOBBY, INI_BOOL
    ),
    choice(
        PAGE_MULTIPLAYER, "Who the match waits for", "multiplayer", "WaitingNotice",
        switchGet<waitNoticeEnabled>, switchSet<waitNoticeSetEnabled>, neverFails, 1, CHOICE_SWITCH,
        INI_BOOL
    ),
    choice(
        PAGE_REPLAYS, "Record multiplayer", "replay", "RecordMultiplayer",
        switchGet<replaySessionRecordMultiplayer>, switchSet<replaySessionSetRecordMultiplayer>,
        neverFails, 0, CHOICE_SWITCH, INI_BOOL
    ),
    choice(
        PAGE_REPLAYS, "Record single player", "replay", "RecordSinglePlayer",
        switchGet<replaySessionRecordSinglePlayer>, switchSet<replaySessionSetRecordSinglePlayer>,
        neverFails, 0, CHOICE_SWITCH, INI_BOOL
    ),
    choice(
        PAGE_REPLAYS, "See as every player's ally", "replay", "AllyVision",
        switchGet<replayAllyVision>, switchSet<replaySetAllyVision>, replayAllyVisionFailed, 1,
        CHOICE_SWITCH, INI_BOOL
    ),
    slider(
        PAGE_REPLAYS, "Replays to keep", "replay", "MaxReplays", replaySessionMaxReplays,
        replaySessionSetMaxReplays, neverFails, REPLAY_KEEP_DEFAULT, REPLAY_KEEP_MIN,
        REPLAY_KEEP_MAX, 1, iniPlain, iniPlain
    ),
    slider(
        PAGE_REPLAYS, "Recovery saves to keep", "replay", "MaxRecoverySaves",
        recoveryReplayMaxSaves, recoveryReplaySetMaxSaves, neverFails, RECOVERY_KEEP_DEFAULT,
        RECOVERY_KEEP_MIN, RECOVERY_KEEP_MAX, 1, iniPlain, iniPlain
    ),
};

static const int OPT_ROW_COUNT = (int)(sizeof(s_optRows) / sizeof(s_optRows[0]));

int settingsOptionRowCount() { return OPT_ROW_COUNT; }

OptionRow &settingsOptionRow(int index) { return s_optRows[index]; }

void settingsOptionText(const OptionRow &row, int value, char *buf, int bufLen) {
    buf[0] = 0;

    if (row.kind == OPTION_SLIDER) {
        row.display(value, buf, bufLen);
    }
}

bool settingsSaveOption(const OptionRow &row, int value) {
    if (row.kind == OPTION_CHOICE) {
        if (value < 0 || value >= row.choiceCount) {
            return false;
        }

        return configSetString(row.section, row.iniKey, row.iniValues[value]);
    }

    char text[32];
    row.toIni(value, text, sizeof(text));
    return configSetString(row.section, row.iniKey, text);
}

// ── changing keys ───────────────────────────────────────────────────────────────
static const Hotkey UNBOUND = {0, 0};
static const int MAX_TAKEN = 4; // more than two shortcuts never share a key in practice

struct TakenList {
    Hotkey key;
    const char *labels[MAX_TAKEN];
    int count;
};

static bool storeKey(const KeyRow &row, const Hotkey &hk) {
    if (row.kind == KEY_GAME) {
        return gameKeySetBinding(row.action, hk);
    }

    row.set(hk);
    return hotkeySave("hotkeys", row.iniKey, hk);
}

// True when the player chose this game key, rather than it being the stock one.
static bool isChosenGameKey(const KeyRow &row) {
    return row.kind == KEY_GAME &&
           !hotkeySame(gameKeyBinding(row.action), gameKeyDef(row.action).stock);
}

static bool competes(const KeyRow &row, const KeyRow &other) {
    return &row != &other && other.kind != KEY_FIXED &&
           (rowContexts(row) & rowContexts(other)) != 0;
}

// Takes `hk` from whoever has it. A stock key needs no storing: the key map sees
// it is outranked, and gives it back when it is free again.
static bool takeKey(const KeyRow &row, const Hotkey &hk, TakenList &taken) {
    bool saved = true;

    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        const KeyRow &other = s_keyRows[i];

        if (!competes(row, other)) {
            continue;
        }

        const bool holds = hotkeySame(settingsRowKey(other), hk);

        if (holds && taken.count < MAX_TAKEN) {
            taken.labels[taken.count++] = other.label;
        }

        const bool chosen = isChosenGameKey(other) && hotkeySame(gameKeyBinding(other.action), hk);

        if ((holds && other.kind == KEY_PATCH) || chosen) {
            saved = storeKey(other, UNBOUND) && saved;
        }
    }

    return saved;
}

static void describeTaken(const TakenList &taken, char *message) {
    message[0] = 0;

    if (taken.count == 0) {
        return;
    }

    char key[HOTKEY_NAME_MAX];
    hotkeyDisplayName(taken.key, key, sizeof(key));

    int len = snprintf(message, SETTINGS_MESSAGE_MAX, "%s was ", key);

    for (int i = 0; i < taken.count && len < SETTINGS_MESSAGE_MAX; ++i) {
        const char *joint = "";

        if (i > 0) {
            joint = i == taken.count - 1 ? " and " : ", ";
        }

        len +=
            snprintf(message + len, SETTINGS_MESSAGE_MAX - len, "%s\"%s\"", joint, taken.labels[i]);
    }

    if (len < SETTINGS_MESSAGE_MAX) {
        const char *verb = taken.count == 1 ? "has" : "have";
        snprintf(message + len, SETTINGS_MESSAGE_MAX - len, ", which now %s no key", verb);
    }
}

static bool refuse(const KeyRow &row, const Hotkey &hk, char *message) {
    char key[HOTKEY_NAME_MAX];
    hotkeyDisplayName(hk, key, sizeof(key));

    if (keyMapIsFixed(hk)) {
        snprintf(message, SETTINGS_MESSAGE_MAX, "%s is a key the game keeps for itself", key);
        return true;
    }

    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        const KeyRow &other = s_keyRows[i];

        if (competes(row, other) && !settingsRowClearable(other) &&
            hotkeySame(settingsRowKey(other), hk)) {
            snprintf(message, SETTINGS_MESSAGE_MAX, "%s opens this menu, so it stays there", key);
            return true;
        }
    }

    return false;
}

SettingsResult settingsAssignKey(KeyRow &row, const Hotkey &hk, char *message) {
    message[0] = 0;

    TakenList taken = {hk, {}, 0};
    bool saved = true;

    if (hotkeyIsBound(hk)) {
        if (refuse(row, hk, message)) {
            return SETTINGS_REFUSED;
        }

        saved = takeKey(row, hk, taken);
    } else if (!settingsRowClearable(row)) {
        return SETTINGS_REFUSED;
    }

    saved = storeKey(row, hk) && saved;
    settingsFeedPatchKeys();
    describeTaken(taken, message);
    return saved ? SETTINGS_SAVED : SETTINGS_SAVE_FAILED;
}

SettingsResult settingsResetPage(int page, char *message) {
    char first[SETTINGS_MESSAGE_MAX] = {0};
    bool saved = true;
    bool refused = false;
    int notices = 0;

    // Let go of the page's keys first, so only shortcuts on other pages are
    // reported as having lost one.
    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        const KeyRow &row = s_keyRows[i];

        if (row.page == page && settingsRowClearable(row)) {
            saved = storeKey(row, UNBOUND) && saved;
        }
    }

    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        KeyRow &row = s_keyRows[i];

        if (row.page != page || row.kind == KEY_FIXED) {
            continue;
        }

        const Hotkey def = row.kind == KEY_GAME ? gameKeyDef(row.action).stock : row.def;
        const SettingsResult result = settingsAssignKey(row, def, message);
        saved = saved && result != SETTINGS_SAVE_FAILED;
        refused = refused || result == SETTINGS_REFUSED;

        if (message[0] && notices++ == 0) {
            memcpy(first, message, sizeof(first));
        }
    }

    for (int i = 0; i < OPT_ROW_COUNT; ++i) {
        const OptionRow &row = s_optRows[i];

        if (row.page == page) {
            row.set(row.def);
            saved = settingsSaveOption(row, row.def) && saved;
        }
    }

    memcpy(message, first, sizeof(first));

    if (notices > 1) {
        const size_t len = strlen(message);
        snprintf(message + len, SETTINGS_MESSAGE_MAX - len, " (and %d more)", notices - 1);
    }

    if (!saved) {
        return SETTINGS_SAVE_FAILED;
    }

    return refused ? SETTINGS_REFUSED : SETTINGS_SAVED;
}

void settingsFeedPatchKeys() {
    PatchKey keys[KEY_ROW_COUNT];
    int count = 0;

    for (int i = 0; i < KEY_ROW_COUNT; ++i) {
        const KeyRow &row = s_keyRows[i];

        if (row.kind == KEY_PATCH) {
            keys[count++] = {row.get(), row.contexts};
        }
    }

    gameKeysSetPatchKeys(keys, count);
}
