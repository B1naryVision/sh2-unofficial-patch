#include "waitNotice.h"
#include "../core/config.h"
#include "../core/d3dHook.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/lockstepQueues.h"
#include "../core/maintChannel.h"
#include "../core/observerContext.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/screens.h"
#include "../replay/spectatorGuard.h"
#include "waitNoticeText.h"
#include <cstring>
#include <cwchar>
#include <windows.h>

// See docs/features/wait-notice.md.
static const uintptr_t NETWORK_RVA = 0x26cd7d8; // GameSpy::Network
static const uintptr_t NET_DROP_ENABLED_OFF = 0x14; // byte: silent players are disconnected
static const uintptr_t NET_STATE_OFF = 0x18;
static const uint32_t NET_STATE_IN_SESSION = 2; // the stock wait message tests the same

// cmp ebx, 25000 at VA 0x7dd989, in GameSpy::Network::UpdateKeepAlive.
static const uint32_t DROP_MS = 25000;

static const uint32_t SHOW_AFTER_MS = 1000; // as the stock "Waiting for players..."
static const uint32_t MIN_SHOWN_MS = 1000; // so a wait just past the limit is readable

// Design pixels at 1080p; scaled through overlayScaleBy. See docs/features/ui-scale.md.
static const int TEXT_POINTS = 12;
static const int HUD_TOP_PX = 32; // as the peace-time panel, which this one sits under
static const int D_SCREEN_GAP = 12;
static const int D_PANEL_GAP = 6;
static const int D_TEXT_PAD = 10;
static const BYTE PANEL_ALPHA = 235;

static const int TEXT_MAX = 96;

static bool s_enabled = false;

// The wait in progress: the job it is stuck on and since when.
static bool s_waiting = false;
static uint16_t s_waitJob = 0;
static uint32_t s_waitSinceMs = 0;

// The panel. The frame tick writes the text with s_visible lowered, the render
// callback paints it.
static OverlayPanel s_panel;
static bool s_visible = false;
static uint32_t s_shownSinceMs = 0;
static wchar_t s_text[TEXT_MAX];
static int s_textLen = 0;
static bool s_silent = false;
static int s_layoutScale = 0;
static int s_layoutRenderW = 0;
static int s_layoutRenderH = 0;
static int s_layoutTextW = 0;

static uintptr_t network() { return exeBase() + NETWORK_RVA; }

static bool inSession() {
    return *(const uint32_t *)(network() + NET_STATE_OFF) == NET_STATE_IN_SESSION;
}

// Top centre, one row under the peace-time countdown, whose place stays free. The
// width only grows while the panel is up, so it does not twitch as digits change.
static void layout(int textW, int scale, int renderW, int renderH) {
    const int inset = overlaySkinFrameInset(SKIN_FRAME_HUD, scale);
    const int pad = overlayScaleBy(D_TEXT_PAD, scale);
    const int w = textW + 2 * (inset + pad);
    const int h =
        overlayPanelLineHeight(overlayPanelFont(TEXT_POINTS, true, scale)) + 2 * inset + pad;
    const int y =
        HUD_TOP_PX + overlayScaleBy(D_SCREEN_GAP, scale) + h + overlayScaleBy(D_PANEL_GAP, scale);
    int x = (renderW - w) / 2;

    if (x < 0) {
        x = 0;
    }

    overlayPanelSetBounds(s_panel, x, y, w, h);
    s_layoutScale = scale;
    s_layoutRenderW = renderW;
    s_layoutRenderH = renderH;
    s_layoutTextW = textW;
}

static void show(const wchar_t *text, int len, bool silent, uint32_t now) {
    if (s_visible && len == s_textLen && wmemcmp(text, s_text, len) == 0) {
        return;
    }

    const bool wasVisible = s_visible;
    const int scale = overlayScalePercent();
    int renderW = 1920;
    int renderH = 1080;

    d3dBackbufferSize(renderW, renderH);
    int textW = overlayPanelTextWidthW(overlayPanelFont(TEXT_POINTS, true, scale), text, len);

    s_visible = false;

    if (wasVisible && scale == s_layoutScale && textW < s_layoutTextW) {
        textW = s_layoutTextW;
    }

    if (textW != s_layoutTextW || scale != s_layoutScale || renderW != s_layoutRenderW ||
        renderH != s_layoutRenderH) {
        layout(textW, scale, renderW, renderH);
    }

    if (!wasVisible) {
        s_shownSinceMs = now;
    }

    wmemcpy(s_text, text, len);
    s_text[len] = 0;
    s_textLen = len;
    s_silent = silent;
    overlayPanelMarkDirty(s_panel);
    s_visible = true;
}

// Out of line so the fxsave scope is only paid for while a wait is on screen: the
// frame tick is mid-function, and the clock, the text measuring and the quad are
// not float-free. Returns false when nobody is missing any more.
static bool __attribute__((noinline)) updateNotice(uint32_t now) {
    ObserverFpScope fp;
    uint32_t missing[MAINT_MAX_PEERS];
    MaintPeer peers[MAINT_MAX_PEERS];
    WaitPeer views[MAINT_MAX_PEERS];
    const int missingCount = lockstepMissingPeers(missing, MAINT_MAX_PEERS);

    if (!missingCount) {
        return false;
    }

    const int peerCount = maintPeers(peers, MAINT_MAX_PEERS);
    const uint32_t clock = maintNowMs();

    for (int i = 0; i < peerCount; ++i) {
        const uint32_t silentMs = clock - peers[i].lastKeepalive;

        views[i].name = peers[i].name;
        views[i].silentMs = 0;
        views[i].missing = false;

        // Packets are read on the game thread, but the stamp and this clock are
        // two reads: never let a newer stamp wrap into a silence of weeks.
        if (peers[i].lastKeepalive && silentMs < 0x80000000u) {
            views[i].silentMs = silentMs;
        }

        for (int m = 0; m < missingCount; ++m) {
            if (missing[m] == peers[i].peerId) {
                views[i].missing = true;
            }
        }
    }

    WaitView view = {views, peerCount, now - s_waitSinceMs, 0};

    if (*(const uint8_t *)(network() + NET_DROP_ENABLED_OFF)) {
        view.dropMs = DROP_MS;
    }

    wchar_t text[TEXT_MAX];
    bool silent = false;
    const int len = waitNoticeFormat(view, text, TEXT_MAX, &silent);

    if (!len) {
        return false;
    }

    show(text, len, silent, now);
    return true;
}

static void waitNoticeTick() {
    const uint32_t now = GetTickCount();

    if (!s_enabled || !gameScreenUp() || !inSession() || spectatorGuardActive()) {
        s_waiting = false;
        s_visible = false;
        return;
    }

    bool waiting = lockstepWaiting();
    const uint16_t job = lockstepJobTick();

    // A job that ran between two frames ends the wait even if the next one is
    // already stuck.
    if (waiting && (!s_waiting || job != s_waitJob)) {
        s_waitJob = job;
        s_waitSinceMs = now;
    }

    s_waiting = waiting;

    if (waiting && now - s_waitSinceMs >= SHOW_AFTER_MS && updateNotice(now)) {
        return;
    }

    if (s_visible && now - s_shownSinceMs >= MIN_SHOWN_MS) {
        s_visible = false;
    }
}

static void waitNoticeRender(IDirect3DDevice9 *device) {
    if (!s_visible || !gameScreenUp()) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            const RECT rc = {0, 0, s_panel.w, s_panel.h};
            COLORREF color = THEME_TEXT;

            if (s_silent) {
                color = THEME_HIGHLIGHT;
            }

            overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_HUD, s_layoutScale);
            SelectObject(dc, overlayPanelFont(TEXT_POINTS, true, s_layoutScale));
            overlayPanelDrawTextW(
                dc, s_text, s_textLen, rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                color
            );
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

bool waitNoticeEnabled() { return s_enabled; }

void waitNoticeSetEnabled(bool enabled) { s_enabled = enabled; }

void installWaitNotice() {
    s_enabled = configInt("multiplayer", "WaitingNotice", 1) != 0;
    overlayPanelInit(s_panel, 0, 0, 1, 1); // real bounds are set when it first shows
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);
    registerFrameTick(waitNoticeTick);
    registerD3DRender(waitNoticeRender);
}
