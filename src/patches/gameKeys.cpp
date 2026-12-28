#include "gameKeys.h"
#include "../core/chatCommand.h"
#include "../core/config.h"
#include "../core/d3dHook.h"
#include "../core/exeBase.h"
#include "../core/screens.h"
#include "../replay/replayCommon.h"
#include <cstring>
#include <windows.h>

static const char *INI_SECTION = "gamekeys";

static const uintptr_t UI_BLOCKED_RVA = 0xe46306; // GameScreen::process ignores keys while set
static const uintptr_t PLACING_OFF = 0x101fe5; // GameScreen: a building is in hand

static const char *POST_EVENT_NAME = "?postEvent@EventMgr@Dragonfly@@SAXABUEvent@2@@Z";

// Dragonfly::Event as dxrenderer's window procedure fills it for a key.
struct KeyEvent {
    uint16_t type;
    int16_t source;
    int32_t unused4;
    int32_t repeat; // 1 when the key was already down
    uint16_t mods;
    uint16_t code;
    int32_t unused10;
    int32_t unused14;
    int32_t windowW;
    int32_t windowH;
};

static_assert(sizeof(KeyEvent) == 0x20, "Dragonfly copies 8 dwords");

static const uint16_t EVENT_KEY_DOWN = 0x14;
static const uint16_t EVENT_KEY_UP = 0x15;

enum EventMod {
    EVENT_SHIFT = 1,
    EVENT_CTRL = 2,
    EVENT_ALT = 4,
};

typedef void(__cdecl *PostEventFn)(const KeyEvent &event);

static PostEventFn s_postEvent = nullptr;
static bool s_failed = false;
static WNDPROC s_origWndProc = nullptr;
static KeyMap s_map;
static HeldKeys s_held = {};

// ── sending ─────────────────────────────────────────────────────────────────────
static void post(HWND hwnd, const KeySend &send, bool down, bool repeat) {
    KeyEvent event;
    RECT window = {0, 0, 0, 0};
    memset(&event, 0, sizeof(event));
    GetWindowRect(hwnd, &window);

    event.type = down ? EVENT_KEY_DOWN : EVENT_KEY_UP;
    event.source = -1;
    event.repeat = repeat ? 1 : 0;
    event.code = send.code;
    event.windowW = window.right - window.left;
    event.windowH = window.bottom - window.top;

    if (send.mods & HK_SHIFT) {
        event.mods |= EVENT_SHIFT;
    }

    if (send.mods & HK_CTRL) {
        event.mods |= EVENT_CTRL;
    }

    if (send.mods & HK_ALT) {
        event.mods |= EVENT_ALT;
    }

    s_postEvent(event);
}

static void releaseAll(HWND hwnd) {
    KeySend owed[KEYMAP_MAX_HELD];
    const int count = heldKeysReleaseAll(s_held, owed);

    for (int i = 0; i < count; ++i) {
        post(hwnd, owed[i], false, false);
    }
}

// ── when ────────────────────────────────────────────────────────────────────────
// Only while the match itself has the keyboard. In a menu, the lobby or a text
// line every key keeps its own meaning.
static bool matchHasKeyboard() {
    if (!gameScreenUp() || chatOpen()) {
        return false;
    }

    return *(const uint8_t *)(exeBase() + UI_BLOCKED_RVA) == 0 && !replayScreenPopupOn();
}

static bool placingBuilding() {
    const uintptr_t screen = gameScreenAddress();
    return screen && *(const uint8_t *)(screen + PLACING_OFF) != 0;
}

static int modsNow() {
    int mods = 0;

    if (GetKeyState(VK_CONTROL) & 0x8000) {
        mods |= HK_CTRL;
    }

    if (GetKeyState(VK_SHIFT) & 0x8000) {
        mods |= HK_SHIFT;
    }

    if (GetKeyState(VK_MENU) & 0x8000) {
        mods |= HK_ALT;
    }

    return mods;
}

// The key or extra mouse button a message is about, or 0 for anything else.
static int messageKey(UINT msg, WPARAM wparam, bool &down) {
    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        down = true;
        return (int)wparam;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        down = false;
        return (int)wparam;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_MBUTTONUP:
        down = msg != WM_MBUTTONUP;
        return VK_MBUTTON;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK:
    case WM_XBUTTONUP:
        down = msg != WM_XBUTTONUP;
        return HIWORD(wparam) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
    default:
        return 0;
    }
}

static KeyVerdict translate(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    bool down = false;
    const int vk = messageKey(msg, wparam, down);

    if (vk == 0 || hotkeyIsModifierVk(vk)) {
        return KEY_PASS;
    }

    KeySend send = {-1, 0, 0};
    KeyVerdict verdict = KEY_PASS;

    if (down) {
        if (!matchHasKeyboard()) {
            releaseAll(hwnd);
            return KEY_PASS;
        }

        const Hotkey pressed = {vk, modsNow()};
        verdict = heldKeysDown(s_held, s_map, pressed, placingBuilding(), send);
    } else {
        verdict = heldKeysUp(s_held, vk, send);
    }

    if (verdict == KEY_SEND) {
        const bool keyboard = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        post(hwnd, send, down, keyboard && (lparam & (1 << 30)) != 0);
    }

    return verdict;
}

static LRESULT CALLBACK gameKeysWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wparam)) {
        releaseAll(hwnd);
    } else if (translate(hwnd, msg, wparam, lparam) != KEY_PASS) {
        // Windows expects TRUE for a handled extra mouse button, 0 for a key.
        return msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK;
    }

    return CallWindowProcW(s_origWndProc, hwnd, msg, wparam, lparam);
}

static void ensureSubclass(IDirect3DDevice9 *) {
    if (s_origWndProc || s_failed) {
        return;
    }

    HWND hwnd = (HWND)d3dDeviceWindow();

    if (!hwnd) {
        return;
    }

    HMODULE dragonfly = GetModuleHandleA("dragonfly.dll");

    if (dragonfly) {
        s_postEvent = (PostEventFn)(void *)GetProcAddress(dragonfly, POST_EVENT_NAME);
    }

    if (!s_postEvent) {
        s_failed = true;
        return;
    }

    s_origWndProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)gameKeysWndProc);
}

// ── bindings ────────────────────────────────────────────────────────────────────
bool gameKeysFailed() { return s_failed; }

Hotkey gameKeyBinding(int action) { return s_map.bound[action]; }

Hotkey gameKeyEffective(int action) { return keyMapEffective(s_map, action); }

bool gameKeySetBinding(int action, const Hotkey &hk) {
    const GameKeyDef &def = gameKeyDef(action);
    s_map.bound[action] = hk;

    if (hotkeySame(hk, def.stock)) {
        return configSetString(INI_SECTION, def.iniKey, nullptr); // removes the entry
    }

    return hotkeySave(INI_SECTION, def.iniKey, hk);
}

void gameKeysSetPatchKeys(const PatchKey *keys, int count) {
    keyMapSetPatchKeys(s_map, keys, count);
}

int gameKeysStockVk(int vk) {
    // A key that is down keeps the meaning it was pressed with, so the guard lets
    // its release by if it let the press by.
    for (int i = 0; i < s_held.count; ++i) {
        if (s_held.keys[i].vk == vk) {
            return s_held.keys[i].sent ? gameKeyDef(s_held.keys[i].send.action).stock.vk : 0;
        }
    }

    if (!s_origWndProc || !matchHasKeyboard()) {
        return vk;
    }

    KeySend send = {-1, 0, 0};
    const Hotkey pressed = {vk, modsNow()};

    switch (keyMapResolve(s_map, pressed, placingBuilding(), send)) {
    case KEY_SEND:
        return gameKeyDef(send.action).stock.vk;
    case KEY_SWALLOW:
        return 0;
    default:
        return vk;
    }
}

void installGameKeys() {
    keyMapReset(s_map);

    for (int i = 0; i < GK_COUNT; ++i) {
        const GameKeyDef &def = gameKeyDef(i);
        const Hotkey hk = hotkeyLoad(INI_SECTION, def.iniKey, def.stock);

        if (!keyMapIsFixed(hk)) {
            s_map.bound[i] = hk;
        }
    }

    registerD3DRender(ensureSubclass);
}
