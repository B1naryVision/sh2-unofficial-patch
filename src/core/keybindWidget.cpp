#include "keybindWidget.h"
#include "overlayPanel.h"
#include "overlaySkin.h"
#include "overlayTheme.h"
#include <cstring>

// Drawn as one of the game's maroon menu buttons, lit while it listens, so it
// matches optionWidget. No float arithmetic anywhere, since the host draws from
// inside the EndScene detour (see docs/features/ui-skin.md).

static const int CAPTION_GAP = 8;

static const char *PROMPT = "Press any key...";

// Only one widget may listen at a time; this also backs keybindCaptureActive(),
// which the polling hotkeys consult.
static KeybindWidget *s_capturing = nullptr;

// ── helpers ─────────────────────────────────────────────────────────────────────
static int toWide(const char *s, wchar_t *out, int outLen) {
    int k = 0;

    for (const char *p = s; *p && k < outLen - 1; ++p) {
        out[k++] = (wchar_t)(unsigned char)*p;
    }

    out[k] = 0;
    return k;
}

// ── state ───────────────────────────────────────────────────────────────────────
void keybindWidgetInit(
    KeybindWidget &w, const Hotkey &binding, int left, int top, int right, int bottom
) {
    w.binding = binding;
    w.bounds.left = left;
    w.bounds.top = top;
    w.bounds.right = right;
    w.bounds.bottom = bottom;
    w.capturing = false;
    w.changed = false;
}

bool keybindWidgetHit(const KeybindWidget &w, int x, int y) {
    return x >= w.bounds.left && x < w.bounds.right && y >= w.bounds.top && y < w.bounds.bottom;
}

void keybindWidgetSetBinding(KeybindWidget &w, const Hotkey &hk) {
    keybindWidgetCancelCapture(w);

    if (!hotkeySame(w.binding, hk)) {
        w.binding = hk;
        w.changed = true;
    }
}

void keybindWidgetBeginCapture(KeybindWidget &w) {
    if (s_capturing && s_capturing != &w) {
        s_capturing->capturing = false;
    }

    s_capturing = &w;
    w.capturing = true;
}

void keybindWidgetCancelCapture(KeybindWidget &w) {
    w.capturing = false;

    if (s_capturing == &w) {
        s_capturing = nullptr;
    }
}

bool keybindWidgetTakeChanged(KeybindWidget &w) {
    bool changed = w.changed;
    w.changed = false;
    return changed;
}

bool keybindCaptureActive() { return s_capturing != nullptr; }

// Commits a captured key with whatever modifiers are held right now. Codes
// outside the writable virtual-key range (the driver reports 0xFF for keys it
// cannot identify) are ignored, so a capture can never produce a binding that
// hotkeyToString would write and hotkeyParse would then reject.
static void acceptBinding(KeybindWidget &w, int vk) {
    if (vk <= 0 || vk >= 255) {
        return;
    }

    Hotkey hk = {vk, 0};

    if (GetKeyState(VK_CONTROL) & 0x8000) {
        hk.mods |= HK_CTRL;
    }

    if (GetKeyState(VK_SHIFT) & 0x8000) {
        hk.mods |= HK_SHIFT;
    }

    if (GetKeyState(VK_MENU) & 0x8000) {
        hk.mods |= HK_ALT;
    }

    keybindWidgetCancelCapture(w);

    if (!hotkeySame(w.binding, hk)) {
        w.binding = hk;
        w.changed = true;
    }
}

// ── input ───────────────────────────────────────────────────────────────────────
bool keybindWidgetOnMessage(KeybindWidget &w, UINT msg, WPARAM wparam, LPARAM lparam) {
    (void)lparam;

    if (!w.capturing) {
        return false;
    }

    // Losing focus mid-capture (alt-tab) would strand the prompt and keep the
    // polling hotkeys muted, so drop back to idle — but let the game see the
    // message, it has its own focus handling.
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wparam) == WA_INACTIVE)) {
        keybindWidgetCancelCapture(w);
        return false;
    }

    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        int vk = (int)wparam;

        if (vk == VK_ESCAPE) {
            keybindWidgetCancelCapture(w); // cancel, binding unchanged
        } else if (!hotkeyIsModifierVk(vk)) {
            acceptBinding(w, vk);
        }

        // A bare Ctrl/Shift/Alt press is swallowed but keeps listening: it is
        // part of a combination, not a binding of its own.
        return true;
    }

    if (msg == WM_MBUTTONDOWN) {
        acceptBinding(w, VK_MBUTTON);
        return true;
    }

    if (msg == WM_XBUTTONDOWN) {
        int vk = VK_XBUTTON2;

        if (HIWORD(wparam) == XBUTTON1) {
            vk = VK_XBUTTON1;
        }

        acceptBinding(w, vk);
        return true;
    }

    // Clicking away with the normal buttons cancels; those two stay usable for
    // the rest of the panel, so they are never bindable here.
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
        keybindWidgetCancelCapture(w);
        return true;
    }

    // Everything else the keyboard and mouse produce is swallowed while
    // listening, so the game sees no input at all behind the prompt: key-ups
    // and character echoes (including WM_SYSCHAR, which would otherwise beep on
    // an Alt combination), button-ups, double-clicks, wheel and motion.
    switch (msg) {
    case WM_KEYUP:
    case WM_SYSKEYUP:
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_DEADCHAR:
    case WM_SYSDEADCHAR:
    case WM_UNICHAR:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEMOVE:
    case WM_MOUSEWHEEL:
        return true;
    }

    return false;
}

// ── drawing ─────────────────────────────────────────────────────────────────────
void keybindWidgetDraw(const KeybindWidget &w, HDC dc, const char *caption) {
    wchar_t text[HOTKEY_NAME_MAX];
    char name[HOTKEY_NAME_MAX];
    OverlaySkinButton state = SKIN_BUTTON_NORMAL;
    COLORREF ink = THEME_TEXT;

    if (w.capturing) {
        state = SKIN_BUTTON_LIT;
        ink = THEME_HIGHLIGHT;
        strcpy(name, PROMPT);
    } else {
        hotkeyDisplayName(w.binding, name, sizeof(name));

        if (!hotkeyIsBound(w.binding)) {
            ink = THEME_MUTED;
        }
    }

    overlaySkinButton(dc, w.bounds.left, w.bounds.top, w.bounds.right, w.bounds.bottom, state);

    int len = toWide(name, text, HOTKEY_NAME_MAX);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(dc, text, len, &sz);

    // Centred in the box; a long layout-supplied name simply starts at the left
    // edge rather than overflowing symmetrically.
    int x = w.bounds.left + (w.bounds.right - w.bounds.left - sz.cx) / 2;
    int y = w.bounds.top + (w.bounds.bottom - w.bounds.top - sz.cy) / 2;

    if (x < w.bounds.left + 4) {
        x = w.bounds.left + 4;
    }

    overlayPanelTextW(dc, x, y, text, len, ink);

    if (caption) {
        wchar_t cap[HOTKEY_NAME_MAX];
        int capLen = toWide(caption, cap, HOTKEY_NAME_MAX);
        SIZE capSz = {0, 0};
        GetTextExtentPoint32W(dc, cap, capLen, &capSz);

        overlayPanelTextW(
            dc, w.bounds.left - CAPTION_GAP - capSz.cx,
            w.bounds.top + (w.bounds.bottom - w.bounds.top - capSz.cy) / 2, cap, capLen, THEME_DIM
        );
    }
}
