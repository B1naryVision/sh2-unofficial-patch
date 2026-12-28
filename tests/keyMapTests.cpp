// Host-side tests for the key map (src/core/keyMap.cpp): who gets a key two
// actions want, what the game is sent, and that every key sent down comes up.

#include "core/keyMap.h"

#include <cstdio>
#include <cstring>

static int s_failures = 0;
static int s_checks = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++s_checks;                                                                                \
                                                                                                   \
        if (!(cond)) {                                                                             \
            ++s_failures;                                                                          \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                   \
        }                                                                                          \
    } while (0)

static const Hotkey NONE = {0, 0};

static bool is(const Hotkey &a, int vk, int mods) { return a.vk == vk && a.mods == mods; }

static KeyVerdict press(const KeyMap &map, int vk, int mods, bool placing, KeySend &send) {
    send = {-1, 0, 0};
    return keyMapResolve(map, {vk, mods}, placing, send);
}

static void testStockPassesEverything() {
    KeyMap map;
    KeySend send;
    keyMapReset(map);
    const PatchKey patch[] = {
        {{'H', 0}, KEYCTX_MATCH}, {{'F', 0}, KEYCTX_REPLAY}, {NONE, KEYCTX_ALL}
    };
    keyMapSetPatchKeys(map, patch, 3);
    CHECK(map.patchCount == 2);

    for (int vk = 1; vk < 255; ++vk) {
        for (int mods = 0; mods < 8; ++mods) {
            CHECK(press(map, vk, mods, false, send) == KEY_PASS);
            CHECK(press(map, vk, mods, true, send) == KEY_PASS);
        }
    }

    for (int i = 0; i < GK_COUNT; ++i) {
        CHECK(hotkeySame(keyMapEffective(map, i), gameKeyDef(i).stock));

        for (int j = 0; j < i; ++j) {
            CHECK(std::strcmp(gameKeyDef(i).iniKey, gameKeyDef(j).iniKey) != 0);
        }
    }
}

// The reported case: formations on R and F must not zoom as well.
static void testPatchKeyTakesStockKey() {
    KeyMap map;
    KeySend send;
    keyMapReset(map);
    const PatchKey patch[] = {{{'R', 0}, KEYCTX_MATCH}, {{'F', 0}, KEYCTX_MATCH}};
    keyMapSetPatchKeys(map, patch, 2);

    CHECK(press(map, 'R', 0, false, send) == KEY_SWALLOW);
    CHECK(press(map, 'R', 0, true, send) == KEY_SWALLOW);
    CHECK(press(map, 'F', 0, false, send) == KEY_SWALLOW);
    CHECK(is(keyMapEffective(map, GK_ZOOM_IN), 0, 0));
    CHECK(is(keyMapEffective(map, GK_ROTATE_BUILDING), 0, 0));
    CHECK(is(keyMapEffective(map, GK_MINIMAP_ZOOM), 'R', HK_SHIFT));
    CHECK(press(map, 'R', HK_SHIFT, false, send) == KEY_PASS);

    keyMapSetPatchKeys(map, nullptr, 0); // cleared: the stock key comes back
    CHECK(is(keyMapEffective(map, GK_ZOOM_IN), 'R', 0));
    CHECK(press(map, 'R', 0, false, send) == KEY_PASS);
}

static void testMovedKey() {
    KeyMap map;
    KeySend send;
    keyMapReset(map);
    map.bound[GK_BARRACKS] = {'Y', 0};

    CHECK(press(map, 'Y', 0, false, send) == KEY_SEND);
    CHECK(send.action == GK_BARRACKS && send.code == 'B' && send.mods == 0);
    CHECK(press(map, 'B', 0, false, send) == KEY_SWALLOW);
    CHECK(press(map, 'Y', HK_ALT, false, send) == KEY_PASS);

    map.bound[GK_BARRACKS] = {'G', 0}; // takes the granary's key
    CHECK(press(map, 'G', 0, false, send) == KEY_SEND && send.code == 'B');
    CHECK(is(keyMapEffective(map, GK_GRANARY), 0, 0));

    map.bound[GK_BARRACKS] = NONE;
    CHECK(press(map, 'B', 0, false, send) == KEY_SWALLOW);
    CHECK(press(map, 'G', 0, false, send) == KEY_PASS);

    map.bound[GK_GRANARY] = {'M', 0}; // two hand-edited bindings on one key
    map.bound[GK_BARRACKS] = {'M', 0};
    CHECK(is(keyMapEffective(map, GK_GRANARY), 'M', 0));
    CHECK(is(keyMapEffective(map, GK_BARRACKS), 0, 0));
    CHECK(is(keyMapEffective(map, GK_MARKET), 0, 0));
}

// R zooms, or rotates the building in hand; either can move without the other.
static void testSharedR() {
    KeyMap map;
    KeySend send;
    keyMapReset(map);
    map.bound[GK_ZOOM_IN] = {'Y', 0};
    CHECK(press(map, 'Y', 0, false, send) == KEY_SEND && send.code == 'R');
    CHECK(press(map, 'Y', 0, true, send) == KEY_PASS); // would rotate the building
    CHECK(press(map, 'R', 0, false, send) == KEY_SWALLOW);
    CHECK(press(map, 'R', 0, true, send) == KEY_PASS);

    keyMapReset(map);
    map.bound[GK_ROTATE_BUILDING] = {'Y', 0};
    CHECK(press(map, 'Y', 0, true, send) == KEY_SEND && send.code == 'R');
    CHECK(press(map, 'Y', 0, false, send) == KEY_PASS);
    CHECK(press(map, 'R', 0, true, send) == KEY_SWALLOW);
    CHECK(press(map, 'R', 0, false, send) == KEY_PASS);
}

static void testModifiers() {
    KeyMap map;
    KeySend send;
    keyMapReset(map);
    map.bound[GK_PAN_UP] = {'I', 0};
    CHECK(press(map, 'I', HK_SHIFT, false, send) == KEY_SEND && send.code == 'W');
    CHECK(press(map, 'W', HK_SHIFT, false, send) == KEY_SWALLOW);

    // Shift+L moved: a plain key must still reach the game as Shift+L.
    keyMapReset(map);
    map.bound[GK_NEXT_LORD] = {'Y', 0};
    CHECK(press(map, 'Y', 0, false, send) == KEY_SEND);
    CHECK(send.code == 'L' && send.mods == HK_SHIFT);
    CHECK(press(map, 'L', 0, false, send) == KEY_PASS);
    CHECK(press(map, 'L', HK_SHIFT, false, send) == KEY_SEND); // plain L, not next lord
    CHECK(send.action == GK_GO_LORD && send.mods == 0);

    keyMapReset(map);
    map.bound[GK_MARKET] = {'B', HK_CTRL};
    CHECK(press(map, 'B', HK_CTRL, false, send) == KEY_SEND && send.code == 'M');
    CHECK(press(map, 'B', 0, false, send) == KEY_PASS);
}

static void testFixedKeys() {
    CHECK(keyMapIsFixed({0x1b, 0}) && keyMapIsFixed({0x0d, 0}) && keyMapIsFixed({0x0d, HK_ALT}));
    CHECK(keyMapIsFixed({'1', 0}) && keyMapIsFixed({'0', HK_CTRL}) && keyMapIsFixed({'9', HK_ALT}));
    CHECK(keyMapIsFixed({'5', HK_CTRL | HK_ALT}) && !keyMapIsFixed({'5', HK_SHIFT}));
    CHECK(keyMapIsFixed({0x09, HK_SHIFT}) && !keyMapIsFixed({0x09, 0}));
    CHECK(keyMapIsFixed({'Q', HK_ALT}) && !keyMapIsFixed({'Q', 0}));
    CHECK(keyMapIsFixed({0x73, HK_ALT}) && !keyMapIsFixed({0x73, 0}));

    for (int i = 0; i < GK_COUNT; ++i) {
        CHECK(!keyMapIsFixed(gameKeyDef(i).stock));
    }
}

static void testHeldKeys() {
    KeyMap map;
    KeySend send;
    HeldKeys held = {};
    KeySend out[KEYMAP_MAX_HELD];
    keyMapReset(map);
    map.bound[GK_PAN_UP] = {'I', 0};

    CHECK(heldKeysDown(held, map, {'I', 0}, false, send) == KEY_SEND);
    map.bound[GK_PAN_UP] = {'Y', 0}; // rebound with the key down
    CHECK(heldKeysDown(held, map, {'I', HK_SHIFT}, false, send) == KEY_SEND && send.code == 'W');
    CHECK(heldKeysUp(held, 'I', send) == KEY_SEND && send.code == 'W');
    CHECK(held.count == 0);
    CHECK(heldKeysUp(held, 'I', send) == KEY_PASS);

    // The old key's release must not stop a pan the new key is holding.
    CHECK(heldKeysDown(held, map, {'Y', 0}, false, send) == KEY_SEND);
    CHECK(heldKeysDown(held, map, {'W', 0}, false, send) == KEY_SWALLOW);
    CHECK(heldKeysUp(held, 'W', send) == KEY_SWALLOW);
    CHECK(held.count == 1);

    CHECK(heldKeysReleaseAll(held, out) == 1 && out[0].code == 'W');
    CHECK(held.count == 0 && heldKeysReleaseAll(held, out) == 0);
    CHECK(heldKeysUp(held, 'Y', send) == KEY_PASS);

    // A passed key is not tracked, and a full table never sends an unreleasable key.
    CHECK(heldKeysDown(held, map, {'B', 0}, false, send) == KEY_PASS && held.count == 0);

    for (int i = 0; i < GK_COUNT; ++i) {
        map.bound[i] = {0x90 + i, 0};
    }

    for (int i = 0; i < GK_COUNT; ++i) {
        const KeyVerdict v = heldKeysDown(held, map, {0x90 + i, 0}, true, send);
        CHECK(v != KEY_SEND || held.count <= KEYMAP_MAX_HELD);
        CHECK(i < KEYMAP_MAX_HELD + 1 || v != KEY_SEND);
    }

    CHECK(held.count == KEYMAP_MAX_HELD);
    CHECK(heldKeysReleaseAll(held, out) <= KEYMAP_MAX_HELD);
}

static void testPatchKeyLimit() {
    KeyMap map;
    PatchKey many[KEYMAP_MAX_PATCH_KEYS + 5];
    keyMapReset(map);

    for (int i = 0; i < KEYMAP_MAX_PATCH_KEYS + 5; ++i) {
        many[i] = {{'H', 0}, KEYCTX_MATCH};
    }

    keyMapSetPatchKeys(map, many, KEYMAP_MAX_PATCH_KEYS + 5);
    CHECK(map.patchCount == KEYMAP_MAX_PATCH_KEYS);
}

// hotkey.cpp needs Windows; this is all of it the tests use.
bool hotkeySame(const Hotkey &a, const Hotkey &b) { return a.vk == b.vk && a.mods == b.mods; }

int main() {
    testStockPassesEverything();
    testPatchKeyTakesStockKey();
    testMovedKey();
    testSharedR();
    testModifiers();
    testFixedKeys();
    testHeldKeys();
    testPatchKeyLimit();
    std::printf("keyMap: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
