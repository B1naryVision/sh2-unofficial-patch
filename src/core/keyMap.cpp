#include "keyMap.h"

// Virtual-key codes, spelled out because this file must build without windows.h.
static const int VK_CODE_TAB = 0x09;
static const int VK_CODE_ENTER = 0x0d;
static const int VK_CODE_ESCAPE = 0x1b;
static const int VK_CODE_SPACE = 0x20;
static const int VK_CODE_NUM_PLUS = 0x6b;
static const int VK_CODE_NUM_MINUS = 0x6d;
static const int VK_CODE_NUM_DOT = 0x6e;
static const int VK_CODE_F1 = 0x70;
static const int VK_CODE_F4 = 0x73;

static const uint8_t MATCH = KEYCTX_MATCH;
static const uint8_t CAMERA = KEYCTX_MATCH | KEYCTX_REPLAY; // these work while watching too

static const GameKeyDef DEFS[] = {
    {"PanUp", {'W', 0}, 'W', CAMERA},
    {"PanLeft", {'A', 0}, 'A', CAMERA},
    {"PanDown", {'S', 0}, 'S', CAMERA},
    {"PanRight", {'D', 0}, 'D', CAMERA},
    {"RotateQ", {'Q', 0}, 'Q', CAMERA},
    {"RotateE", {'E', 0}, 'E', CAMERA},
    {"ZoomIn", {'R', 0}, 'R', KEYCTX_FREE},
    {"ZoomOut", {'F', 0}, 'F', MATCH},
    {"TopDownView", {VK_CODE_SPACE, 0}, 0x10c, CAMERA},
    {"GoToKeep", {'K', 0}, 'K', MATCH},
    {"GoToLord", {'L', 0}, 'L', MATCH},
    {"NextLord", {'L', HK_SHIFT}, 'L', MATCH},
    {"NextEstate", {VK_CODE_NUM_DOT, 0}, 0x128, MATCH},
    {"Granary", {'G', 0}, 'G', MATCH},
    {"Barracks", {'B', 0}, 'B', MATCH},
    {"MercenaryPost", {'N', 0}, 'N', MATCH},
    {"Monastery", {'O', 0}, 'O', MATCH},
    {"Market", {'M', 0}, 'M', MATCH},
    {"Treasury", {'T', 0}, 'T', MATCH},
    {"SiegeCamp", {'J', 0}, 'J', MATCH},
    {"RotateBuilding", {'R', 0}, 'R', KEYCTX_PLACING},
    {"WallSingle", {'Z', 0}, 'Z', MATCH},
    {"WallDouble", {'X', 0}, 'X', MATCH},
    {"WallTriple", {'C', 0}, 'C', MATCH},
    {"WallWooden", {'V', 0}, 'V', MATCH},
    {"Pause", {'P', 0}, 'P', MATCH},
    {"GameSpeedUp", {VK_CODE_NUM_PLUS, 0}, 0x125, MATCH},
    {"GameSpeedDown", {VK_CODE_NUM_MINUS, 0}, 0x127, MATCH},
    {"HideInterface", {VK_CODE_TAB, 0}, 0x104, CAMERA},
    {"MinimapZoom", {'R', HK_SHIFT}, 'R', MATCH},
    {"Taunt1", {VK_CODE_F1 + 0, 0}, 0x12a, MATCH},
    {"Taunt2", {VK_CODE_F1 + 1, 0}, 0x12b, MATCH},
    {"Taunt3", {VK_CODE_F1 + 2, 0}, 0x12c, MATCH},
    {"Taunt4", {VK_CODE_F1 + 3, 0}, 0x12d, MATCH},
    {"Taunt5", {VK_CODE_F1 + 4, 0}, 0x12e, MATCH},
    {"Taunt6", {VK_CODE_F1 + 5, 0}, 0x12f, MATCH},
    {"Taunt7", {VK_CODE_F1 + 6, 0}, 0x130, MATCH},
    {"Taunt8", {VK_CODE_F1 + 7, 0}, 0x131, MATCH},
    {"Taunt9", {VK_CODE_F1 + 8, 0}, 0x132, MATCH},
    {"Taunt10", {VK_CODE_F1 + 9, 0}, 0x133, MATCH},
};

static_assert(sizeof(DEFS) / sizeof(DEFS[0]) == GK_COUNT, "one row per GameKeyAction, in order");

const GameKeyDef &gameKeyDef(int action) { return DEFS[action]; }

static bool sameKey(const Hotkey &a, const Hotkey &b) {
    return a.vk != 0 && a.vk == b.vk && a.mods == b.mods;
}

static bool isStock(const KeyMap &map, int action) {
    return sameKey(map.bound[action], DEFS[action].stock);
}

void keyMapReset(KeyMap &map) {
    for (int i = 0; i < GK_COUNT; ++i) {
        map.bound[i] = DEFS[i].stock;
    }

    map.patchCount = 0;
}

void keyMapSetPatchKeys(KeyMap &map, const PatchKey *keys, int count) {
    map.patchCount = 0;

    for (int i = 0; i < count && map.patchCount < KEYMAP_MAX_PATCH_KEYS; ++i) {
        if (keys[i].key.vk != 0) {
            map.patch[map.patchCount++] = keys[i];
        }
    }
}

static bool patchHolds(const KeyMap &map, const Hotkey &key, int contexts) {
    for (int i = 0; i < map.patchCount; ++i) {
        if ((map.patch[i].contexts & contexts) != 0 && sameKey(map.patch[i].key, key)) {
            return true;
        }
    }

    return false;
}

Hotkey keyMapEffective(const KeyMap &map, int action) {
    const Hotkey unbound = {0, 0};
    const Hotkey key = map.bound[action];
    const int contexts = DEFS[action].contexts;

    if (key.vk == 0 || patchHolds(map, key, contexts)) {
        return unbound;
    }

    // A key the player chose beats a stock one; between two of a kind, which only
    // a hand-edited ini can produce, the first in the table wins.
    const bool stock = isStock(map, action);

    for (int i = 0; i < GK_COUNT; ++i) {
        if (i == action || (DEFS[i].contexts & contexts) == 0 || !sameKey(map.bound[i], key)) {
            continue;
        }

        const bool otherStock = isStock(map, i);

        if ((stock && !otherStock) || (stock == otherStock && i < action)) {
            return unbound;
        }
    }

    return key;
}

bool keyMapIsFixed(const Hotkey &key) {
    if (key.vk == VK_CODE_ESCAPE || key.vk == VK_CODE_ENTER) {
        return true;
    }

    if (key.vk >= '0' && key.vk <= '9') {
        return key.mods == 0 || key.mods == HK_CTRL || (key.mods & HK_ALT) != 0;
    }

    if (key.vk == VK_CODE_TAB) {
        return key.mods != 0; // Shift+Tab is fullscreen, Alt+Tab is Windows'
    }

    return (key.vk == 'Q' || key.vk == VK_CODE_F4) && key.mods == HK_ALT;
}

// The action `pressed` triggers: the exact combination, or else the plain key,
// since the game ignores Shift and Ctrl on most shortcuts and panning with Shift
// held has to work. Alt is different: the game treats Alt+key as another key.
static int findAction(const KeyMap *map, const Hotkey &pressed, int context) {
    int plain = -1;

    for (int i = 0; i < GK_COUNT; ++i) {
        if ((DEFS[i].contexts & context) == 0) {
            continue;
        }

        const Hotkey key = map ? keyMapEffective(*map, i) : DEFS[i].stock;

        if (sameKey(key, pressed)) {
            return i;
        }

        if (plain < 0 && key.vk != 0 && key.vk == pressed.vk && key.mods == 0 &&
            (pressed.mods & HK_ALT) == 0) {
            plain = i;
        }
    }

    return plain;
}

KeyVerdict keyMapResolve(const KeyMap &map, const Hotkey &pressed, bool placing, KeySend &send) {
    const int context = placing ? KEYCTX_PLACING : KEYCTX_FREE;

    if (keyMapIsFixed(pressed)) {
        return KEY_PASS;
    }

    const int stock = findAction(nullptr, pressed, context);

    if (patchHolds(map, pressed, context)) {
        return stock >= 0 ? KEY_SWALLOW : KEY_PASS;
    }

    const int action = findAction(&map, pressed, context);

    if (action == stock) {
        return KEY_PASS; // the game does the right thing by itself
    }

    if (action < 0) {
        return KEY_SWALLOW; // its stock action has moved to another key
    }

    send.action = action;
    send.code = DEFS[action].code;
    send.mods = (uint8_t)DEFS[action].stock.mods;
    return KEY_SEND;
}

static int findHeld(const HeldKeys &held, int vk) {
    for (int i = 0; i < held.count; ++i) {
        if (held.keys[i].vk == vk) {
            return i;
        }
    }

    return -1;
}

KeyVerdict heldKeysDown(
    HeldKeys &held, const KeyMap &map, const Hotkey &pressed, bool placing, KeySend &send
) {
    const int index = findHeld(held, pressed.vk);

    if (index >= 0) { // auto-repeat: the same answer as the first press
        send = held.keys[index].send;
        return held.keys[index].sent ? KEY_SEND : KEY_SWALLOW;
    }

    const KeyVerdict verdict = keyMapResolve(map, pressed, placing, send);

    if (verdict == KEY_PASS) {
        return KEY_PASS;
    }

    // With no room to remember it, a sent key could never be released.
    if (held.count >= KEYMAP_MAX_HELD) {
        return KEY_SWALLOW;
    }

    held.keys[held.count].vk = pressed.vk;
    held.keys[held.count].sent = verdict == KEY_SEND;
    held.keys[held.count].send = send;
    ++held.count;
    return verdict;
}

static bool codeStillHeld(const HeldKeys &held, uint16_t code) {
    for (int i = 0; i < held.count; ++i) {
        if (held.keys[i].sent && held.keys[i].send.code == code) {
            return true;
        }
    }

    return false;
}

KeyVerdict heldKeysUp(HeldKeys &held, int vk, KeySend &send) {
    const int index = findHeld(held, vk);

    if (index < 0) {
        return KEY_PASS;
    }

    const bool sent = held.keys[index].sent;
    send = held.keys[index].send;
    held.keys[index] = held.keys[--held.count];

    return sent && !codeStillHeld(held, send.code) ? KEY_SEND : KEY_SWALLOW;
}

int heldKeysReleaseAll(HeldKeys &held, KeySend *out) {
    int count = 0;

    while (held.count > 0) {
        const int last = --held.count;

        if (held.keys[last].sent && !codeStillHeld(held, held.keys[last].send.code)) {
            out[count++] = held.keys[last].send;
        }
    }

    return count;
}
