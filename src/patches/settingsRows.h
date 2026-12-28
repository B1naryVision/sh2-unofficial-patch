#pragma once
#include "../core/hotkey.h"
#include "../core/keybindWidget.h"
#include "../core/optionWidget.h"

// What the settings menu lists: every shortcut, the game's and the patch's, and
// every option, each on one of six pages. A row moves a value between a feature,
// its control and the ini; drawing is settingsMenu.h and input is
// settingsOverlay.cpp. See docs/features/settings-overlay.md.

enum SettingsPage {
    PAGE_CAMERA,
    PAGE_TROOPS,
    PAGE_CASTLE,
    PAGE_INTERFACE,
    PAGE_MULTIPLAYER,
    PAGE_REPLAYS,
    PAGE_COUNT,
};

const char *settingsPageName(int page);

// ── shortcuts ───────────────────────────────────────────────────────────────────
enum KeyRowKind {
    KEY_PATCH, // one of ours, in [hotkeys]
    KEY_GAME, // the game's, rebindable, in [gamekeys]
    KEY_FIXED, // the game's, listed so the player knows it is taken
};

struct KeyRow {
    SettingsPage page;
    KeyRowKind kind;
    const char *label;
    const char *iniKey; // KEY_PATCH from here to `contexts`
    Hotkey (*get)();
    void (*set)(const Hotkey &);
    bool (*installed)();
    Hotkey def;
    int contexts; // OR of KeyContext
    int action; // KEY_GAME: a GameKeyAction
    const char *fixedText; // KEY_FIXED: the key, as text
    KeybindWidget widget;
};

int settingsKeyRowCount();
KeyRow &settingsKeyRow(int index);

// The key the row answers to now; unbound while another shortcut holds it.
Hotkey settingsRowKey(const KeyRow &row);

// False for the menu's own key: clearing it would lock the player out.
bool settingsRowClearable(const KeyRow &row);

// Saved, but needs a restart before it does anything.
bool settingsRowNeedsRestart(const KeyRow &row);
bool settingsRowFailed(const KeyRow &row);

// Two of the patch's shortcuts on one key, which only a hand-edited ini can do.
bool settingsRowConflicts(int index);

// ── options ─────────────────────────────────────────────────────────────────────
// Values are integers end to end (a multiplier is carried in tenths), so nothing
// here does float arithmetic.
struct OptionRow {
    SettingsPage page;
    OptionKind kind;
    const char *label;
    const char *section;
    const char *iniKey;
    int (*get)();
    void (*set)(int);
    bool (*failed)();
    int def;
    int min, max, step; // slider range
    void (*display)(int value, char *buf, int bufLen); // slider: the text beside it
    void (*toIni)(int value, char *buf, int bufLen); // slider: the value in the file
    const char *const *choices; // choice: button captions
    const char *const *iniValues; // choice: what each option writes to the ini
    int choiceCount;
    bool relayout; // changes the menu's own size
    OptionWidget widget;
};

int settingsOptionRowCount();
OptionRow &settingsOptionRow(int index);

// The value as drawn beside the control; empty for a choice, which draws its own.
void settingsOptionText(const OptionRow &row, int value, char *buf, int bufLen);
bool settingsSaveOption(const OptionRow &row, int value);

// ── changing keys ───────────────────────────────────────────────────────────────
enum SettingsResult {
    SETTINGS_SAVED,
    SETTINGS_SAVE_FAILED, // applied, but the ini could not be written
    SETTINGS_REFUSED, // nothing changed; the message says why
};

const int SETTINGS_MESSAGE_MAX = 256;

// Gives `hk` to the row, taking it from every other shortcut that listens at the
// same time. `message` names those, or is empty. Window thread.
SettingsResult settingsAssignKey(KeyRow &row, const Hotkey &hk, char *message);

// Puts every shortcut and option of a page back to how it ships.
SettingsResult settingsResetPage(int page, char *message);

// Tells the key map which keys the patch's shortcuts hold.
void settingsFeedPatchKeys();
