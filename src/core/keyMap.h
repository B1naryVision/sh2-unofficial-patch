#pragma once
#include "hotkey.h"
#include <cstdint>

// Which key does what, for the game's own shortcuts: the table of rebindable
// actions, who gets a key two actions want, and what to send the game for a key
// press. Free of game and Windows calls so the host tests can run it
// (tests/keyMapTests.cpp). See docs/features/game-keys.md.

enum GameKeyAction {
    GK_PAN_UP,
    GK_PAN_LEFT,
    GK_PAN_DOWN,
    GK_PAN_RIGHT,
    GK_ROTATE_Q,
    GK_ROTATE_E,
    GK_ZOOM_IN,
    GK_ZOOM_OUT,
    GK_TOP_DOWN,
    GK_GO_KEEP,
    GK_GO_LORD,
    GK_NEXT_LORD,
    GK_NEXT_ESTATE,
    GK_GRANARY,
    GK_BARRACKS,
    GK_MERCENARY,
    GK_MONASTERY,
    GK_MARKET,
    GK_TREASURY,
    GK_SIEGE_CAMP,
    GK_ROTATE_BUILDING,
    GK_WALL_SINGLE,
    GK_WALL_DOUBLE,
    GK_WALL_TRIPLE,
    GK_WALL_WOODEN,
    GK_PAUSE,
    GK_SPEED_UP,
    GK_SPEED_DOWN,
    GK_HIDE_UI,
    GK_MINIMAP_ZOOM,
    GK_TAUNT_1,
    GK_TAUNT_10 = GK_TAUNT_1 + 9,
    GK_COUNT,
};

// When an action listens. Two actions may share a key only if they never listen
// at the same time, as the stock R does (zoom, or rotate the building in hand).
enum KeyContext {
    KEYCTX_FREE = 1, // in a match, no building in hand
    KEYCTX_PLACING = 2, // in a match, placing a building
    KEYCTX_REPLAY = 4,
    KEYCTX_LOBBY = 8,
    KEYCTX_MATCH = KEYCTX_FREE | KEYCTX_PLACING,
    KEYCTX_ALL = KEYCTX_MATCH | KEYCTX_REPLAY | KEYCTX_LOBBY,
};

struct GameKeyDef {
    const char *iniKey; // in [gamekeys]
    Hotkey stock;
    uint16_t code; // the engine's key code (docs/features/formation-hotkeys.md)
    uint8_t contexts;
};

const GameKeyDef &gameKeyDef(int action);

// One of the patch's own shortcuts, which outranks a stock key.
struct PatchKey {
    Hotkey key;
    int contexts;
};

const int KEYMAP_MAX_PATCH_KEYS = 40;

struct KeyMap {
    Hotkey bound[GK_COUNT];
    PatchKey patch[KEYMAP_MAX_PATCH_KEYS];
    int patchCount;
};

// Every action on its stock key, no patch shortcuts.
void keyMapReset(KeyMap &map);

// Replaces the patch shortcuts; extras past the maximum are dropped.
void keyMapSetPatchKeys(KeyMap &map, const PatchKey *keys, int count);

// The key an action really answers to: its binding, or unbound while something
// that outranks it holds that key. A stock key comes back by itself once it is
// free again, because the loss is worked out here and never stored.
Hotkey keyMapEffective(const KeyMap &map, int action);

// True for keys no shortcut may take: Esc, Enter, control groups, bookmarks,
// fullscreen, screenshot, closing the window.
bool keyMapIsFixed(const Hotkey &key);

enum KeyVerdict {
    KEY_PASS, // hand the message to the game untouched
    KEY_SWALLOW, // the game must not see it
    KEY_SEND, // give the game KeySend instead
};

struct KeySend {
    int action;
    uint16_t code;
    uint8_t mods; // OR of HotkeyMod
};

KeyVerdict keyMapResolve(const KeyMap &map, const Hotkey &pressed, bool placing, KeySend &send);

// Remembers what each key that is down was turned into, so its release undoes
// exactly that, even if the binding or the context changed in between.
const int KEYMAP_MAX_HELD = 16;

struct HeldKeys {
    struct {
        int vk;
        bool sent; // false: the press was swallowed
        KeySend send;
    } keys[KEYMAP_MAX_HELD];
    int count;
};

KeyVerdict
heldKeysDown(HeldKeys &held, const KeyMap &map, const Hotkey &pressed, bool placing, KeySend &send);
KeyVerdict heldKeysUp(HeldKeys &held, int vk, KeySend &send);

// Forgets every key and lists the releases the game is still owed. `out` holds
// KEYMAP_MAX_HELD.
int heldKeysReleaseAll(HeldKeys &held, KeySend *out);
