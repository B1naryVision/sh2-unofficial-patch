#include "kothPanel.h"
#include "../core/chatCommand.h"
#include "../core/cleanFpu.h"
#include "../core/d3dHook.h"
#include "../core/frameTick.h"
#include "../core/keybindWidget.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/screens.h"
#include "../replay/spectatorGuard.h"
#include "koth.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/king-of-the-hill.md.
static const uint32_t REFRESH_MS = 200;
static const uint32_t NO_HILL_SHOWN_MS = 20000;

// Design pixels at 1080p; scaled through overlayScaleBy. See docs/features/ui-scale.md.
static const int TITLE_POINTS = 12;
static const int BODY_POINTS = 11;
static const int HUD_TOP_PX = 32; // as the peace-time panel, which has the top centre
static const int D_SCREEN_GAP = 12;
static const int D_PAD = 8;
static const int D_LINE_GAP = 3;
static const int D_COL_GAP = 24;
static const BYTE PANEL_ALPHA = 235;

static const char *TITLE = "King of the Hill";
static const char *TEXT_NOBODY = "Nobody holds the hill";
static const char *TEXT_CONTESTED = "The hill is contested";
static const char *TEXT_HELD = "The hill is held";
static const char *TEXT_NO_HILL = "This map has no village to use as the hill";
static const char *WIDEST_POINTS = "10000";

static Hotkey s_hotkey = {'I', 0};
static bool s_installed = false;

// What is drawn. The frame tick changes it with s_visible lowered.
struct Content {
    KothView view;
    char hint[HOTKEY_NAME_MAX + 32];
    int scale;
    int renderW;
    int renderH;
};

static OverlayPanel s_panel;
static bool s_visible = false;
static Content s_content;
static Content s_next; // too big for the main loop's stack
static uint32_t s_lastMs = 0;
static uint32_t s_noHillSinceMs = 0; // 0 while there is a hill
static int s_lineH = 0;
static int s_margin = 0;

static HFONT titleFont() { return overlayPanelFont(TITLE_POINTS, true, s_content.scale); }

static HFONT bodyFont() { return overlayPanelFont(BODY_POINTS, false, s_content.scale); }

static void titleText(char *out, int cap) {
    snprintf(out, cap, "%s: first to %u", TITLE, s_content.view.target);
}

static const char *statusText() {
    const KothView &view = s_content.view;

    if (view.hill == KOTH_HILL_NONE) {
        return TEXT_NO_HILL;
    }

    if (view.contested) {
        return TEXT_CONTESTED;
    }

    for (int i = 0; i < view.teamCount; ++i) {
        if (view.teams[i].holds) {
            return TEXT_HELD;
        }
    }

    return TEXT_NOBODY;
}

static bool hasScores() { return s_content.view.hill == KOTH_HILL_PICKED; }

static int teamRows() { return hasScores() ? s_content.view.teamCount : 0; }

static int widest(int a, int b) { return a > b ? a : b; }

// Top left: peace time and the waiting notice have the centre, the replay panel the
// right. Sized for the longest state, so a change of holder never resizes it.
static void layout() {
    const int scale = s_content.scale;
    char title[64];
    titleText(title, sizeof(title));
    int textW = overlayPanelTextWidth(titleFont(), title);

    if (hasScores()) {
        textW = widest(textW, overlayPanelTextWidth(bodyFont(), TEXT_NOBODY));
        textW = widest(textW, overlayPanelTextWidth(bodyFont(), TEXT_CONTESTED));
        textW = widest(textW, overlayPanelTextWidth(bodyFont(), s_content.hint));
    } else {
        textW = widest(textW, overlayPanelTextWidth(bodyFont(), TEXT_NO_HILL));
    }

    const int pointsW =
        overlayPanelTextWidth(bodyFont(), WIDEST_POINTS) + overlayScaleBy(D_COL_GAP, scale);

    for (int i = 0; i < teamRows(); ++i) {
        const wchar_t *names = s_content.view.teams[i].names;
        const int namesW = overlayPanelTextWidthW(bodyFont(), names, (int)wcslen(names));
        textW = widest(textW, namesW + pointsW);
    }

    int lines = 2 + teamRows();

    if (hasScores() && s_content.hint[0]) {
        ++lines;
    }

    s_lineH = widest(overlayPanelLineHeight(titleFont()), overlayPanelLineHeight(bodyFont())) +
              overlayScaleBy(D_LINE_GAP, scale);
    s_margin = overlaySkinFrameInset(SKIN_FRAME_HUD, scale) + overlayScaleBy(D_PAD, scale);
    overlayPanelSetBounds(
        s_panel, overlayScaleBy(D_SCREEN_GAP, scale),
        HUD_TOP_PX + overlayScaleBy(D_SCREEN_GAP, scale), textW + 2 * s_margin,
        lines * s_lineH + 2 * s_margin
    );
}

// Formatting, GDI and the quad's floats: inside cleanFpu.
static void refresh() {
    char key[HOTKEY_NAME_MAX];

    memset(&s_next, 0, sizeof(s_next));
    kothRead(&s_next.view);

    if (s_next.view.hill != KOTH_HILL_NONE) {
        s_noHillSinceMs = 0;
    } else if (!s_noHillSinceMs) {
        s_noHillSinceMs = s_lastMs;
    }

    const bool noHillRead = s_noHillSinceMs && s_lastMs - s_noHillSinceMs >= NO_HILL_SHOWN_MS;

    if (!s_next.view.target || s_next.view.hill == KOTH_HILL_UNPICKED || noHillRead) {
        s_visible = false;
        return;
    }

    // Shortcuts are off while watching a replay.
    if (hotkeyIsBound(s_hotkey) && !spectatorGuardActive()) {
        hotkeyDisplayName(s_hotkey, key, sizeof(key));
        snprintf(s_next.hint, sizeof(s_next.hint), "%s: show the hill", key);
    }

    s_next.scale = overlayScalePercent();
    s_next.renderW = 1920;
    s_next.renderH = 1080;
    d3dBackbufferSize(s_next.renderW, s_next.renderH);

    if (s_visible && memcmp(&s_next, &s_content, sizeof(s_next)) == 0) {
        return;
    }

    s_visible = false;
    s_content = s_next;
    layout();
    overlayPanelMarkDirty(s_panel);
    s_visible = true;
}

static void kothPanelTick() {
    static bool prevDown = false;
    const uint32_t now = GetTickCount();
    const bool up = gameScreenUp();
    const bool down = hotkeyHeld(s_hotkey);
    const bool pressed = down && !prevDown;
    prevDown = down;

    if (!up) {
        s_visible = false;
        return;
    }

    if (pressed && !keybindCaptureActive() && !chatOpen() && gameWindowFocused()) {
        cleanFpu(kothShowHill);
    }

    if (now - s_lastMs >= REFRESH_MS) {
        s_lastMs = now;
        cleanFpu(refresh);
    }
}

static void paint(HDC dc) {
    const int left = s_margin;
    const int right = s_panel.w - s_margin;
    int y = s_margin;
    char text[64];

    overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_HUD, s_content.scale);
    SelectObject(dc, titleFont());
    titleText(text, sizeof(text));
    overlayPanelText(dc, left, y, text, THEME_TITLE);
    y += s_lineH;
    SelectObject(dc, bodyFont());
    overlayPanelText(dc, left, y, statusText(), THEME_DIM);
    y += s_lineH;

    for (int i = 0; i < teamRows(); ++i) {
        const KothTeamView &team = s_content.view.teams[i];
        COLORREF color = THEME_TEXT;

        if (team.holds) {
            color = THEME_HIGHLIGHT;
        }

        snprintf(text, sizeof(text), "%u", team.points);
        overlayPanelTextW(dc, left, y, team.names, (int)wcslen(team.names), color);
        overlayPanelTextRight(dc, right, y, text, color);
        y += s_lineH;
    }

    if (hasScores() && s_content.hint[0]) {
        overlayPanelText(dc, left, y, s_content.hint, THEME_DIM);
    }
}

static void kothPanelRender(IDirect3DDevice9 *device) {
    if (!s_visible || !gameScreenUp()) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            paint(dc);
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

void installKothPanel() {
    s_hotkey = hotkeyLoad("hotkeys", "ShowHill", s_hotkey);
    overlayPanelInit(s_panel, 0, 0, 1, 1); // real bounds are set when it first shows
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);
    s_installed = registerFrameTick(kothPanelTick) && registerD3DRender(kothPanelRender);
}

Hotkey kothHillBinding() { return s_hotkey; }

void kothSetHillBinding(const Hotkey &hk) { s_hotkey = hk; }

bool kothPanelInstalled() { return s_installed; }
