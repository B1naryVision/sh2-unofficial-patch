#include "settingsOverlay.h"
#include "../core/d3dHook.h"
#include "../core/keybindWidget.h"
#include "../core/optionWidget.h"
#include "../core/overlayPanel.h"
#include "../core/overlayTheme.h"
#include "autoMarket/overlay.h"
#include "settingsMenu.h"
#include "settingsRows.h"
#include <cstring>
#include <d3d9.h>
#include <windows.h>

// The settings menu's window side: when it is open, what a click or a key does,
// and what the status line says. What it lists is settingsRows.cpp, how it looks
// is settingsMenu.cpp. See docs/features/settings-overlay.md.

static const int D_PANEL_X = 24;
static const int D_PANEL_Y = 18;
static const int SCALE_FLOOR = 40;

static const char *STATUS_OK = "Saved to sh2-unofficial-patch.ini";
static const char *STATUS_FAIL = "Could not write sh2-unofficial-patch.ini";

// A modifier combination by default: the game's own shortcuts are single keys,
// so this cannot collide with one.
static Hotkey s_hotkey = {'O', HK_CTRL | HK_SHIFT};
static bool s_visible = false;
static OverlayPanel s_panel;
static WNDPROC s_origWndProc = nullptr;
static SettingsLayout s_layout = {};
static SettingsView s_view = {PAGE_CAMERA, false, nullptr, 0};
static char s_message[SETTINGS_MESSAGE_MAX];

Hotkey settingsHotkey() { return s_hotkey; }

void settingsSetHotkey(const Hotkey &hk) { s_hotkey = hk; }

// ── status line ─────────────────────────────────────────────────────────────────
static void clearStatus() {
    s_message[0] = 0;
    s_view.status = s_message;
}

static void showSaved(bool ok) {
    s_view.status = ok ? STATUS_OK : STATUS_FAIL;
    s_view.statusInk = ok ? THEME_GOOD : THEME_BAD;
}

// `s_message` holds what the change did to other shortcuts, or why it was
// refused; it outranks a plain "saved", but not a failure to save.
static void showResult(SettingsResult result) {
    if (result == SETTINGS_SAVE_FAILED || !s_message[0]) {
        showSaved(result != SETTINGS_SAVE_FAILED);
        return;
    }

    s_view.status = s_message;
    s_view.statusInk = result == SETTINGS_REFUSED ? THEME_BAD : THEME_HIGHLIGHT;
}

// ── layout ──────────────────────────────────────────────────────────────────────
// Ends whatever the open page's controls were in the middle of. The widgets keep
// a pointer to the one listening or being dragged, so this must come before they
// are laid out again.
static void settleControls() {
    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        keybindWidgetCancelCapture(settingsKeyRow(i).widget);
    }

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        OptionRow &row = settingsOptionRow(i);

        if (optionWidgetOnMouseUp(row.widget) && optionWidgetTakeChanged(row.widget)) {
            showSaved(settingsSaveOption(row, row.widget.value));
        }
    }
}

// Rebuilds the layout and moves the panel and its controls onto it. **Does float
// work** (the panel quad), so it runs from the WndProc, reached through
// DispatchMessage with an empty x87 stack, and never from the render thread.
static void applyLayout() {
    const int scale = overlayScalePercent();
    int panelX = overlayScaleBy(D_PANEL_X, scale);
    int panelY = overlayScaleBy(D_PANEL_Y, scale);
    settingsMenuBuild(s_layout, scale);

    // Shrink to fit a small render target, the same way the auto-market panel
    // does. One correction pass is enough for a panel this size.
    int renderW = 0;
    int renderH = 0;

    if (d3dBackbufferSize(renderW, renderH)) {
        const int availW = renderW - 2 * panelX;
        const int availH = renderH - 2 * panelY;

        if (s_layout.panelW > availW || s_layout.panelH > availH) {
            const int byW = scale * availW / s_layout.panelW;
            const int byH = scale * availH / s_layout.panelH;
            int fit = byW < byH ? byW : byH;

            if (fit < SCALE_FLOOR) {
                fit = SCALE_FLOOR;
            }

            if (fit < scale) {
                panelX = overlayScaleBy(D_PANEL_X, fit);
                panelY = overlayScaleBy(D_PANEL_Y, fit);
                settingsMenuBuild(s_layout, fit);
            }
        }
    }

    settingsMenuPlaceWidgets(s_layout, s_view.page);
    overlayPanelSetBounds(s_panel, panelX, panelY, s_layout.panelW, s_layout.panelH);
}

static void openPage(int page) {
    clearStatus();
    settleControls();
    s_view.page = page;
    settingsMenuPlaceWidgets(s_layout, page);
}

static void setVisible(bool visible) {
    settleControls();
    clearStatus();
    s_view.resetArmed = false;

    // Lay out on the way up, not at install: the panel is sized against the
    // backbuffer, which does not exist yet when patches install. This also
    // re-reads every live value, so the menu always opens showing the truth.
    if (visible) {
        applyLayout();
    }

    s_visible = visible;
    overlayPanelMarkDirty(s_panel);
}

// ── changes ─────────────────────────────────────────────────────────────────────
static void assignKey(KeyRow &row, const Hotkey &hk) {
    showResult(settingsAssignKey(row, hk, s_message));

    // Every control again, because the key may have come from another row.
    settingsMenuPlaceWidgets(s_layout, s_view.page);
}

static void resetPage() {
    showResult(settingsResetPage(s_view.page, s_message));
    applyLayout(); // the page may hold the panel size
}

// Writes the row to the ini and, for a row that changes the menu's own size,
// rebuilds the layout. That waits until the drag is over because a rebuild
// re-creates the controls, which would drop the drag the player is still holding.
static void persistOption(OptionRow &row) {
    if (!optionWidgetTakeChanged(row.widget)) {
        return;
    }

    showSaved(settingsSaveOption(row, row.widget.value));

    if (row.relayout) {
        applyLayout();
    }
}

// ── input ───────────────────────────────────────────────────────────────────────
static bool inRect(const RECT &rc, int x, int y) {
    return x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom;
}

static void clickKeyRow(KeyRow &row, int x, int y) {
    if (row.kind == KEY_FIXED) {
        return;
    }

    if (keybindWidgetHit(row.widget, x, y)) {
        keybindWidgetBeginCapture(row.widget);
    } else if (
        settingsRowClearable(row) &&
        inRect(settingsMenuClearButton(s_layout, row.widget.bounds), x, y)
    ) {
        assignKey(row, {0, 0});
    }
}

static void clickOptionRow(OptionRow &row, int x, int y) {
    if (!optionWidgetHit(row.widget, x, y)) {
        return;
    }

    // Straight to the feature, so the player sees the change in the running game.
    if (optionWidgetOnMouseDown(row.widget, x, y)) {
        row.set(row.widget.value);
    }

    // A switch is done in one click; a slider is saved when the drag ends.
    if (row.kind == OPTION_CHOICE) {
        persistOption(row);
    }
}

static void click(int x, int y) {
    const bool wasArmed = s_view.resetArmed;
    s_view.resetArmed = false;

    if (inRect(settingsMenuResetButton(s_layout), x, y)) {
        if (wasArmed) {
            resetPage();
        } else {
            clearStatus();
            s_view.resetArmed = true;
        }

        return;
    }

    for (int i = 0; i < PAGE_COUNT; ++i) {
        if (inRect(settingsMenuPageButton(s_layout, i), x, y)) {
            openPage(i);
            return;
        }
    }

    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        if (settingsKeyRow(i).page == s_view.page) {
            clickKeyRow(settingsKeyRow(i), x, y);
        }
    }

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        if (settingsOptionRow(i).page == s_view.page) {
            clickOptionRow(settingsOptionRow(i), x, y);
        }
    }
}

static bool handleDragEnd() {
    if (!optionWidgetDragActive()) {
        return false;
    }

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        OptionRow &row = settingsOptionRow(i);

        if (optionWidgetOnMouseUp(row.widget)) {
            persistOption(row);
        }
    }

    overlayPanelMarkDirty(s_panel);
    return true;
}

// Returns true when a drag consumed the movement, so the game never sees a
// mouse it would act on while a slider is being dragged.
static bool handleDragMove(int clientX, int clientY, HWND hwnd) {
    if (!optionWidgetDragActive()) {
        return false;
    }

    // The button can come up where this window never hears about it (released
    // outside the game, or swallowed by something else), which would otherwise
    // leave the slider stuck to the cursor. The key state is the authority.
    if ((GetKeyState(VK_LBUTTON) & 0x8000) == 0) {
        handleDragEnd();
        return true;
    }

    int x = 0;
    int y = 0;

    // The raw mapping, because a drag that has left the panel still steers the
    // slider it started in.
    if (!overlayPanelMapPointRaw(s_panel, hwnd, clientX, clientY, x, y)) {
        return true;
    }

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        OptionRow &row = settingsOptionRow(i);

        if (optionWidgetOnMouseMove(row.widget, x)) {
            row.set(row.widget.value);
            overlayPanelMarkDirty(s_panel);
        }
    }

    return true;
}

// A control waiting for a key owns every message, including the menu's own key:
// that is what lets that key be bound to itself again.
static bool captureMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        KeyRow &row = settingsKeyRow(i);

        if (!keybindWidgetOnMessage(row.widget, msg, wparam, lparam)) {
            continue;
        }

        if (keybindWidgetTakeChanged(row.widget)) {
            assignKey(row, row.widget.binding);
        }

        overlayPanelMarkDirty(s_panel);
        return true;
    }

    return false;
}

static bool mouseMessage(HWND hwnd, UINT msg, LPARAM lparam) {
    const int clientX = (short)LOWORD(lparam);
    const int clientY = (short)HIWORD(lparam);

    if (msg == WM_MOUSEMOVE) {
        return handleDragMove(clientX, clientY, hwnd);
    }

    if (msg == WM_LBUTTONUP && handleDragEnd()) {
        return true;
    }

    int x = 0;
    int y = 0;

    if (!overlayPanelMapPoint(s_panel, hwnd, clientX, clientY, x, y)) {
        return false; // outside the menu: let the game have the click
    }

    // Act on the left button going down only; the game never sees the other
    // buttons inside the menu either.
    if (msg == WM_LBUTTONDOWN) {
        click(x, y);
        overlayPanelMarkDirty(s_panel);
    }

    return true;
}

static bool handleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (captureMessage(msg, wparam, lparam)) {
        return true;
    }

    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        // This menu and the auto-market editor both swallow input while up, so
        // never open on top of it.
        if (hotkeyMatchesKeyDown(s_hotkey, (int)wparam) &&
            (s_visible || !autoMarketOverlayVisible())) {
            setVisible(!s_visible);
            return true;
        }

        if (s_visible && wparam == VK_ESCAPE) {
            setVisible(false);
            return true;
        }

        return s_visible;
    // A key coming up is let through: the game may still think it is held, and
    // would pan for ever.
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_DEADCHAR:
    case WM_XBUTTONDOWN: // may be bound to one of the game's shortcuts
        return s_visible;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
        return s_visible && mouseMessage(hwnd, msg, lparam);
    default:
        return false;
    }
}

static LRESULT CALLBACK settingsWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (handleMessage(hwnd, msg, wparam, lparam)) {
        return 0;
    }

    return CallWindowProcW(s_origWndProc, hwnd, msg, wparam, lparam);
}

static void ensureSubclass() {
    if (s_origWndProc) {
        return;
    }

    HWND hwnd = (HWND)d3dDeviceWindow();

    if (!hwnd) {
        return;
    }

    s_origWndProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)settingsWndProc);
}

// ── render callback (render thread, inside EndScene) ────────────────────────────
static void settingsRender(IDirect3DDevice9 *device) {
    ensureSubclass();

    if (!s_visible) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            settingsMenuPaint(dc, s_layout, s_view);
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

void installSettingsOverlay() {
    s_hotkey = hotkeyLoad("hotkeys", "SettingsPanel", s_hotkey);

    // Before the early return: the shortcuts work without the menu too.
    settingsFeedPatchKeys();

    if (!hotkeyIsBound(s_hotkey)) {
        return;
    }

    // Real bounds and control rectangles are set by applyLayout on the first
    // show, once there is a backbuffer to size against.
    overlayPanelInit(s_panel, 0, 0, 1, 1);
    clearStatus();
    registerD3DRender(&settingsRender);
}
