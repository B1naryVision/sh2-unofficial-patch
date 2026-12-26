#include "lobbyPanel.h"
#include "../core/d3dHook.h"
#include "../core/frameTick.h"
#include "../core/keybindWidget.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/screens.h"
#include "../core/steamLobby.h"
#include "handshake.h"
#include "matchRules.h"
#include "pingCommand.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/lobby-panel.md.
//
// Layout is rebuilt from ScenarioLobbyScreen::draw, reached through a vtable
// slot swap: it runs every frame the lobby is on screen and only then, and it is
// a function boundary, so the x87 stack is empty and the panel quad's float work
// is legal there. Painting and the texture stay on the render callback.
static const uintptr_t LOBBY_DRAW_SLOT_RVA = 0x5e2c64; // Pane vtable 0x9e2c54, slot 4 (draw)
static const uintptr_t LOBBY_DRAW_RVA = 0x29f650; // ScenarioLobbyScreen::draw

// Nearly opaque: the panel wears the settings screen's ornate frame, and the
// lobby behind it is menu art, not the battlefield.
static const BYTE PANEL_ALPHA = 245;
static const int TITLE_POINTS = 11;
static const int BODY_POINTS = 10;

// Design pixels at 1080p; scaled through overlayScaleBy. See docs/features/ui-scale.md.
static const int D_EDGE = 16; // gap to the right and top of the screen
static const int D_COL_GAP = 16;
static const int D_ROW_PAD = 6; // leaves a gap between stacked rule buttons
static const int D_MIN_W = 220;
static const int D_BUTTON_PAD = 6; // around a rule's state, where the host clicks

static const char *TITLE = "Unofficial Patch";
static const char *STATUS_WAIT = "Waiting for the Steam lobby...";
static const char *STATUS_ALL = "Everyone has the patch";
static const char *STATUS_SOME = "Vanilla rules only - not everyone has it";
static const char *STATUS_SINGLE = "Single player - every fix is on";
static const char *HOST_TAG = "host";
static const char *PING_NONE = "n/a";
static const char *PING_WIDEST = "999 ms"; // reserved, so a changing ping never resizes the panel
static const char *RULES_HEAD = "Match rules";
static const char *RULE_ON = "on";
static const char *RULE_FIX_ON = "on (fix)";
static const char *RULE_OFF = "off";
static const char *RULE_UNAVAILABLE = "unavailable";
static const char *RULE_MP_ONLY = "multiplayer only";
static const char *HOST_HINT = "Click a rule to change it; right-click steps back";
static const char *RULES_HEAD_LOCKED = "Match rules (from the recovered match)";

static const int MAX_RULES = 24;

enum Status { STATUS_WAITING, STATUS_EVERYONE, STATUS_NOT_EVERYONE, STATUS_SINGLE_PLAYER };

// What the panel shows. Rebuilt only when this differs from the last build.
struct Content {
    int count;
    LobbyPlayer players[LOBBY_MAX_MEMBERS];
    int pings[LOBBY_MAX_MEMBERS]; // ms, or -1 when there is no measurement
    Status status;
    int ruleCount;
    MatchRuleView rules[MAX_RULES];
    bool localIsHost;
    int scale;
    int renderW;
    int renderH;
};

struct Layout {
    int lineH;
    int rowH;
    int titleY;
    int rowsTop;
    int statusY;
    int dividerY;
    int rulesHeadY;
    int rulesTop;
    int hintY;
    int ruleStateX;
    int ruleStateW;
    int buttonPad;
    int nameX;
    int versionX;
    int pingX;
    int hostX;
};

static Content s_content = {};
static Layout s_layout = {};
static OverlayPanel s_panel;
static bool s_visible = false; // lowered while the content is rebuilt
static bool s_hidden = false; // the player pressed the toggle
static bool s_built = false;

static WNDPROC s_origWndProc = nullptr;

static Hotkey s_hotkey = {'L', HK_CTRL | HK_SHIFT};
static bool s_installed = false;

typedef void(__attribute__((thiscall)) * DrawFn)(void *self, uint32_t arg);
static DrawFn s_stockDraw = nullptr;

static uintptr_t gameBase() { return (uintptr_t)GetModuleHandleA(NULL); }

static bool playerCompatible(const LobbyPlayer &p) {
    return p.state == PATCH_FOUND && p.protocol == HANDSHAKE_PROTOCOL;
}

static void versionText(const LobbyPlayer &p, char *buf, int cap) {
    if (p.state == PATCH_FOUND && p.protocol == HANDSHAKE_PROTOCOL) {
        snprintf(buf, cap, "%s", p.version);
    } else if (p.state == PATCH_FOUND) {
        snprintf(buf, cap, "%s (incompatible)", p.version);
    } else if (p.state == PATCH_UNREADABLE) {
        snprintf(buf, cap, "unknown");
    } else if (p.state == PATCH_NOT_IN_LOBBY) {
        snprintf(buf, cap, "not in the Steam lobby");
    } else {
        snprintf(buf, cap, "0.7 or older");
    }
}

static void pingText(const LobbyPlayer &p, int ping, char *buf, int cap) {
    if (p.isLocal) {
        buf[0] = 0;
    } else if (ping < 0) {
        snprintf(buf, cap, "%s", PING_NONE);
    } else {
        snprintf(buf, cap, "%d ms", ping);
    }
}

static const char *statusText(Status status) {
    if (status == STATUS_EVERYONE) {
        return STATUS_ALL;
    }

    if (status == STATUS_NOT_EVERYONE) {
        return STATUS_SOME;
    }

    if (status == STATUS_SINGLE_PLAYER) {
        return STATUS_SINGLE;
    }

    return STATUS_WAIT;
}

static const char *ruleStateText(const MatchRuleView &rule) {
    if (rule.multiplayerOnly && !rule.locked) {
        return RULE_MP_ONLY;
    }

    if (!rule.everyoneSupports) {
        return RULE_UNAVAILABLE;
    }

    if (rule.fix && !rule.locked) {
        return RULE_FIX_ON;
    }

    if (rule.proposed) {
        if (rule.value) {
            return rule.value;
        }

        return RULE_ON;
    }

    return RULE_OFF;
}

static void readContent(Content &c) {
    memset(&c, 0, sizeof(c));
    c.count = handshakePlayers(c.players, LOBBY_MAX_MEMBERS);
    c.status = STATUS_WAITING;

    if (c.count == 0 && matchRulesSinglePlayer()) {
        c.status = STATUS_SINGLE_PLAYER;
    }

    if (c.count > 0) {
        c.status = STATUS_EVERYONE;

        for (int i = 0; i < c.count; ++i) {
            if (!playerCompatible(c.players[i])) {
                c.status = STATUS_NOT_EVERYONE;
                break;
            }
        }
    }

    for (int i = 0; i < c.count; ++i) {
        uint32_t ms = 0;

        c.pings[i] = -1;

        if (pingLobbyMs(c.players[i].steamId, &ms)) {
            c.pings[i] = (int)ms;
        }

        if (c.players[i].isLocal && c.players[i].isOwner) {
            c.localIsHost = true;
        }
    }

    c.ruleCount = matchRulesView(c.rules, MAX_RULES);
    c.scale = overlayScalePercent();
    c.renderW = 1920;
    c.renderH = 1080;
    d3dBackbufferSize(c.renderW, c.renderH);
}

static int wideWidth(HDC dc, const wchar_t *text) {
    SIZE size = {0, 0};
    int n = (int)wcslen(text);

    GetTextExtentPoint32W(dc, text, n, &size);

    return size.cx;
}

static int asciiWidth(HDC dc, const char *text) {
    SIZE size = {0, 0};

    GetTextExtentPoint32A(dc, text, (int)strlen(text), &size);

    return size.cx;
}

static int maxInt(int a, int b) { return a > b ? a : b; }

// Measures against a screen DC: the panel's own bitmap belongs to the render
// thread and may not exist yet, and the metrics are identical (same font).
// **Does float work** (overlayPanelSetBounds), so it is only called from the
// draw hook.
static void buildLayout() {
    int scale = s_content.scale;
    HFONT title = overlayPanelFont(TITLE_POINTS, true, scale);
    HFONT body = overlayPanelFont(BODY_POINTS, false, scale);
    HDC dc = GetDC(NULL);
    HFONT prev = (HFONT)SelectObject(dc, body);
    int margin = overlaySkinFrameInset(SKIN_FRAME_ORNATE, scale);
    int gap = overlayScaleBy(D_COL_GAP, scale);
    int nameW = 0;
    int versionW = 0;
    int pingW = asciiWidth(dc, PING_WIDEST);
    int hostW = asciiWidth(dc, HOST_TAG);
    int textW = asciiWidth(dc, statusText(s_content.status));
    int titleW = 0;
    int ruleLabelW = asciiWidth(dc, RULES_HEAD);
    int ruleStateW = 0;
    int hintW = asciiWidth(dc, HOST_HINT);
    int panelW = 0;
    int panelH = 0;
    char version[40];
    char ping[16];

    for (int i = 0; i < s_content.count; ++i) {
        const LobbyPlayer &p = s_content.players[i];

        if (p.name[0]) {
            nameW = maxInt(nameW, wideWidth(dc, p.name));
        } else {
            nameW = maxInt(nameW, asciiWidth(dc, "?"));
        }

        versionText(p, version, sizeof(version));
        versionW = maxInt(versionW, asciiWidth(dc, version));
        pingText(p, s_content.pings[i], ping, sizeof(ping));
        pingW = maxInt(pingW, asciiWidth(dc, ping));
    }

    for (int i = 0; i < s_content.ruleCount; ++i) {
        ruleLabelW = maxInt(ruleLabelW, asciiWidth(dc, s_content.rules[i].label));
        ruleStateW = maxInt(ruleStateW, asciiWidth(dc, ruleStateText(s_content.rules[i])));

        // Reserved, so stepping through a rule's values never resizes the panel.
        if (s_content.rules[i].widestValue) {
            ruleStateW = maxInt(ruleStateW, asciiWidth(dc, s_content.rules[i].widestValue));
        }
    }

    s_layout.lineH = overlayPanelLineHeight(body);
    SelectObject(dc, title);
    titleW = asciiWidth(dc, TITLE);
    SelectObject(dc, prev);
    ReleaseDC(NULL, dc);

    s_layout.rowH = s_layout.lineH + overlayScaleBy(D_ROW_PAD, scale);
    s_layout.titleY = margin;
    s_layout.rowsTop = s_layout.titleY + overlayPanelLineHeight(title) + overlayScaleBy(6, scale);
    s_layout.statusY =
        s_layout.rowsTop + s_content.count * s_layout.rowH + overlayScaleBy(6, scale);
    s_layout.nameX = margin;
    s_layout.versionX = s_layout.nameX + nameW + gap;
    s_layout.pingX = s_layout.versionX + versionW + gap;
    s_layout.hostX = s_layout.pingX + pingW + gap;
    s_layout.dividerY = s_layout.statusY + s_layout.lineH + overlayScaleBy(4, scale);
    s_layout.rulesHeadY =
        s_layout.dividerY + overlaySkinDividerHeight(scale) + overlayScaleBy(2, scale);
    s_layout.rulesTop = s_layout.rulesHeadY + s_layout.rowH;
    s_layout.buttonPad = overlayScaleBy(D_BUTTON_PAD, scale);
    s_layout.ruleStateX = s_layout.nameX + ruleLabelW + gap + s_layout.buttonPad;
    s_layout.ruleStateW = ruleStateW;
    s_layout.hintY = s_layout.rulesTop + s_content.ruleCount * s_layout.rowH;

    panelW = s_layout.hostX + hostW + margin;
    panelW = maxInt(panelW, s_layout.ruleStateX + ruleStateW + s_layout.buttonPad + margin);
    panelW = maxInt(panelW, margin + textW + margin);
    panelW = maxInt(panelW, margin + titleW + margin);
    panelW = maxInt(panelW, overlayScaleBy(D_MIN_W, scale));
    panelH = s_layout.statusY + s_layout.lineH + margin;

    if (s_content.ruleCount > 0) {
        panelH = s_layout.hintY + margin;
    }

    if (s_content.ruleCount > 0 && s_content.localIsHost && !s_content.rules[0].locked) {
        panelW = maxInt(panelW, margin + hintW + margin);
        panelH = s_layout.hintY + s_layout.lineH + margin;
    }

    if (panelW > s_content.renderW) {
        panelW = s_content.renderW;
    }

    if (panelH > s_content.renderH) {
        panelH = s_content.renderH;
    }

    int edge = overlayScaleBy(D_EDGE, scale);
    overlayPanelSetBounds(s_panel, s_content.renderW - panelW - edge, edge, panelW, panelH);
}

static void paintPanel(HDC dc) {
    char version[40];
    char ping[16];
    int margin = s_layout.nameX;

    overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_ORNATE, s_content.scale);

    SelectObject(dc, overlayPanelFont(TITLE_POINTS, true, s_content.scale));
    overlayPanelText(dc, s_layout.nameX, s_layout.titleY, TITLE, THEME_TITLE);

    SelectObject(dc, overlayPanelFont(BODY_POINTS, false, s_content.scale));

    for (int i = 0; i < s_content.count; ++i) {
        const LobbyPlayer &p = s_content.players[i];
        int y = s_layout.rowsTop + i * s_layout.rowH;
        COLORREF versionColor = THEME_BAD;

        if (p.name[0]) {
            overlayPanelTextW(dc, s_layout.nameX, y, p.name, (int)wcslen(p.name), THEME_TEXT);
        } else {
            overlayPanelTextW(dc, s_layout.nameX, y, L"?", 1, THEME_TEXT);
        }

        if (playerCompatible(p)) {
            versionColor = THEME_GOOD;
        }

        versionText(p, version, sizeof(version));
        overlayPanelText(dc, s_layout.versionX, y, version, versionColor);
        pingText(p, s_content.pings[i], ping, sizeof(ping));
        overlayPanelText(dc, s_layout.pingX, y, ping, THEME_DIM);

        if (p.isOwner) {
            overlayPanelText(dc, s_layout.hostX, y, HOST_TAG, THEME_DIM);
        }
    }

    COLORREF statusColor = THEME_DIM;

    if (s_content.status == STATUS_EVERYONE || s_content.status == STATUS_SINGLE_PLAYER) {
        statusColor = THEME_GOOD;
    } else if (s_content.status == STATUS_NOT_EVERYONE) {
        statusColor = THEME_BAD;
    }

    overlayPanelText(
        dc, s_layout.nameX, s_layout.statusY, statusText(s_content.status), statusColor
    );

    if (s_content.ruleCount == 0) {
        return;
    }

    overlaySkinDivider(dc, margin, s_panel.w - margin, s_layout.dividerY, s_content.scale);
    overlayPanelText(
        dc, s_layout.nameX, s_layout.rulesHeadY,
        s_content.rules[0].locked ? RULES_HEAD_LOCKED : RULES_HEAD, THEME_HEAD
    );

    for (int i = 0; i < s_content.ruleCount; ++i) {
        const MatchRuleView &rule = s_content.rules[i];
        int y = s_layout.rulesTop + i * s_layout.rowH;
        COLORREF stateColor = THEME_DIM;

        if (rule.multiplayerOnly) {
            stateColor = THEME_DIM;
        } else if (!rule.everyoneSupports) {
            stateColor = THEME_BAD;
        } else if (rule.proposed) {
            stateColor = THEME_GOOD;
        }

        // Only the host can switch a rule, and only one everyone can run, so
        // only those are drawn as buttons. In single player, the options marked
        // for it are the player's own to switch.
        bool switchable = s_content.localIsHost && rule.everyoneSupports && !rule.fix;

        if (s_content.status == STATUS_SINGLE_PLAYER && !rule.fix && !rule.multiplayerOnly) {
            switchable = true;
        }

        if (switchable && !rule.locked) {
            OverlaySkinButton state = SKIN_BUTTON_NORMAL;

            if (rule.proposed) {
                state = SKIN_BUTTON_LIT;
            }

            int inset = (s_layout.rowH - s_layout.lineH) / 3;

            overlaySkinButton(
                dc, s_layout.ruleStateX - s_layout.buttonPad, y - inset,
                s_layout.ruleStateX + s_layout.ruleStateW + s_layout.buttonPad,
                y + s_layout.lineH + inset, state
            );
        }

        overlayPanelText(dc, s_layout.nameX, y, rule.label, THEME_TEXT);
        overlayPanelText(dc, s_layout.ruleStateX, y, ruleStateText(rule), stateColor);
    }

    if (s_content.localIsHost && !s_content.rules[0].locked) {
        overlayPanelText(dc, s_layout.nameX, s_layout.hintY, HOST_HINT, THEME_DIM);
    }
}

// Runs in place of ScenarioLobbyScreen::draw (thiscall, one stack argument).
static void __attribute__((thiscall)) lobbyDrawHook(void *self, uint32_t arg) {
    Content now;

    s_stockDraw(self, arg);

    readContent(now);

    if (!s_built || memcmp(&now, &s_content, sizeof(now)) != 0) {
        // Lower visibility before rebuilding, so the render callback never paints
        // a half-built panel.
        s_visible = false;
        s_content = now;
        buildLayout();
        s_built = true;
        overlayPanelMarkDirty(s_panel);
    }

    s_visible = true;
}

static bool panelOnScreen() { return s_visible && !s_hidden && lobbyScreenUp(); }

// The rule whose row contains panel point (x, y), or -1.
static int ruleAt(int x, int y) {
    int right = s_layout.ruleStateX + s_layout.ruleStateW + s_layout.buttonPad;

    if (x < s_layout.nameX || x >= right) {
        return -1;
    }

    for (int i = 0; i < s_content.ruleCount; ++i) {
        int top = s_layout.rulesTop + i * s_layout.rowH;

        if (y >= top && y < top + s_layout.rowH) {
            return i;
        }
    }

    return -1;
}

// Clicks on the panel never reach the lobby beneath it. A host's click on a rule
// switches it, or steps a rule with a setting forward (right-click: back);
// matchRuleToggle refuses everyone else, and rules someone cannot run.
static LRESULT CALLBACK lobbyPanelWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    bool click = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK ||
                 msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP;

    if (click && panelOnScreen()) {
        int lx = 0;
        int ly = 0;

        if (overlayPanelMapPoint(
                s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), lx, ly
            )) {
            if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
                int rule = ruleAt(lx, ly);

                if (rule >= 0) {
                    matchRuleToggle(rule, msg == WM_RBUTTONDOWN);
                }
            }

            return 0;
        }
    }

    return CallWindowProcW(s_origWndProc, hwnd, msg, wparam, lparam);
}

// From the first render callback, as every panel does: the device window exists
// by then, and registration order then decides subclass order. The settings
// panel is installed later, so it sits outside this one and sees input first.
static void ensureSubclass() {
    if (s_origWndProc) {
        return;
    }

    HWND hwnd = (HWND)d3dDeviceWindow();

    if (!hwnd) {
        return;
    }

    s_origWndProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)lobbyPanelWndProc);
}

static void lobbyPanelTick() {
    static bool prevDown = false;
    bool down = hotkeyHeld(s_hotkey);

    if (down && !prevDown && !keybindCaptureActive() && gameWindowFocused() && lobbyScreenUp()) {
        s_hidden = !s_hidden;
    }

    prevDown = down;
}

static void lobbyPanelRender(IDirect3DDevice9 *device) {
    ensureSubclass();

    if (!s_visible || s_hidden || !lobbyScreenUp()) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            paintPanel(dc);
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

// The slot holds a relocated absolute address, so compare against the rebuilt
// one rather than the bytes on disk.
static bool swapDrawSlot() {
    uintptr_t base = gameBase();
    uintptr_t *slot = (uintptr_t *)(base + LOBBY_DRAW_SLOT_RVA);
    uintptr_t hook = (uintptr_t)&lobbyDrawHook;
    DWORD oldProtect = 0;

    if (*slot != base + LOBBY_DRAW_RVA) {
        return false;
    }

    s_stockDraw = (DrawFn)(base + LOBBY_DRAW_RVA);

    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    *slot = hook;
    VirtualProtect(slot, sizeof(*slot), oldProtect, &oldProtect);

    return true;
}

void installLobbyPanel() {
    s_hotkey = hotkeyLoad("hotkeys", "LobbyPanel", s_hotkey);

    // Real bounds are set by the draw hook, once there is a backbuffer to size
    // against.
    overlayPanelInit(s_panel, 0, 0, 1, 1);
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);

    if (!swapDrawSlot()) {
        return;
    }

    s_installed = true;
    registerD3DRender(lobbyPanelRender);
    registerFrameTick(lobbyPanelTick);
}

Hotkey lobbyPanelBinding() { return s_hotkey; }

void lobbyPanelSetBinding(const Hotkey &hk) { s_hotkey = hk; }

bool lobbyPanelInstalled() { return s_installed; }
