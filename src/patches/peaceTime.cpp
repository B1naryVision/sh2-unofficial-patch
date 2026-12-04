#include "peaceTime.h"
#include "../core/chatCommand.h"
#include "../core/cleanFpu.h"
#include "../core/config.h"
#include "../core/d3dHook.h"
#include "../core/frameTick.h"
#include "../core/observerContext.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/screens.h"
#include "../core/steamLobby.h"
#include "../replay/replayPlayer.h"
#include "../replay/replaySession.h"
#include "../replay/spectatorGuard.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/peace-time.md.
//
// Three phases, none of which touches the simulation:
//   lobby   - the host's minutes are published as lobby data, for every
//             player's lobby panel. Display only.
//   start   - the host's client posts a chat line ending in `[sh2up-pt:<min>]`.
//   execute - every patched client sees that line on the same lockstep tick and
//             starts its own real-time clock there. Lag cannot stretch it, and
//             the clocks start within network latency of each other.
// When the host's clock runs out, the host's client posts "PT Over".
//
// A replay cannot use the wall clock (it plays faster and seeks), so there the
// countdown runs on jobs, at the match time per job the replay timeline uses.
static const uintptr_t NETWORK_RVA = 0x26cd7d8; // GameSpy::Network
static const uintptr_t NET_HOST_PEER_OFF = 0x50; // the host's peer id, as this client knows it

static const char *INI_SECTION = "matchrules";
static const char *INI_KEY = "PeaceTime";
static const char *LOBBY_KEY = "sh2up_pt"; // decimal minutes, "0" for off

// Deliberately not `[sh2up:`: the match-rules parser in older builds looks for
// that prefix and accepts only its own exact forms, so this line is invisible to
// it, and the rules line is never touched.
static const wchar_t *TAG_PREFIX = L"[sh2up-pt:";
static const wchar_t *END_LINE = L"PT Over";

static const int MINUTES[] = {5, 10, 15, 20, 25, 30, 40, 50, 60};
static const char *LABELS[] = {"5 min",  "10 min", "15 min", "20 min", "25 min",
                               "30 min", "40 min", "50 min", "60 min"};
static const int STEP_COUNT = (int)(sizeof(MINUTES) / sizeof(MINUTES[0]));
static const int WIDEST_STEP = 8;

// Accepted from the lobby and the chat line: a later build may offer more steps.
static const int MAX_MINUTES = 180;

static const uint32_t REFRESH_MS = 1000;
static const uint32_t POST_DELAY_MS = 3000; // after the match screen appears; rules post at 2 s
static const uint32_t DRAFT_WAIT_MS = 10000; // longest "PT Over" waits for a typed line
static const uint32_t OVER_SHOWN_MS = 15000; // "Peace time is over" stays this long
static const uint32_t FALLBACK_MS_PER_JOB = 135; // as replaySession, for a replay with no end

// Design pixels at 1080p; scaled through overlayScaleBy. See docs/features/ui-scale.md.
static const int TEXT_POINTS = 12;
static const int HUD_TOP_PX = 32; // as the replay panel: below the top of the stock HUD
static const int D_SCREEN_GAP = 12;
static const int D_TEXT_PAD = 10;
static const BYTE PANEL_ALPHA = 235;

static const char *TEXT_RUNNING = "Peace time";
static const char *TEXT_OVER = "Peace time is over";
static const char *TEXT_WIDEST_RUNNING = "Peace time 0:00:00";

// The countdown's display key while over: not a number of seconds.
static const uint32_t KEY_OVER = 0xfffffffe;
static const uint32_t KEY_NONE = 0xffffffff;

// Lobby. s_chosen is the host's pick (ini); s_lobbyMinutes what the lobby shows.
static int s_chosen = 0;
static int s_lobbyMinutes = 0;
static int s_publishedMinutes = -1;
static uint64_t s_publishedLobby = 0;
static bool s_inLobby = false; // cached by the refresh, which calls Steam
static bool s_isOwner = false;
static uint32_t s_lastRefreshMs = 0;
static char s_otherLabel[16]; // a value outside the table, from a later build

// The match.
static bool s_wasInGame = false;
static bool s_wasReplay = false;
static uint32_t s_gameSeenMs = 0;
static int s_postMinutes = 0; // the host's pick, latched as the match starts
static bool s_postedStart = false; // this client posted the start line: it is the host
static bool s_postedEnd = false;
static uint32_t s_overSinceMs = 0; // when "PT Over" first became due

// The countdown, started by the chat line.
static bool s_running = false;
static bool s_replayRun = false;
static int s_runMinutes = 0;
static uint32_t s_startMs = 0;
static uint32_t s_startJob = 0;
static uint32_t s_generation = 0;

// The panel. The frame tick writes the text with s_visible lowered, the render
// callback paints it.
static OverlayPanel s_panel;
static bool s_installed = false;
static bool s_visible = false;
static bool s_layoutReady = false;
static int s_layoutScale = 0;
static int s_layoutRenderW = 0;
static int s_layoutRenderH = 0;
static int s_textY = 0;
static uint32_t s_shownKey = KEY_NONE;
static char s_text[40];
static COLORREF s_textColor = THEME_TEXT;

static uint32_t hostPeer() {
    return *(uint32_t *)((uintptr_t)GetModuleHandleA(NULL) + NETWORK_RVA + NET_HOST_PEER_OFF);
}

static bool minutesValid(int minutes) { return minutes >= 1 && minutes <= MAX_MINUTES; }

static int stepOf(int minutes) {
    for (int i = 0; i < STEP_COUNT; ++i) {
        if (MINUTES[i] == minutes) {
            return i;
        }
    }

    return -1;
}

// "20", "None" or "0". Anything else, or a value outside the table, is off.
static int parseIniMinutes(const char *value) {
    int minutes = 0;
    int i = 0;

    for (i = 0; value[i] && i < 4; ++i) {
        if (value[i] < '0' || value[i] > '9') {
            return 0;
        }

        minutes = minutes * 10 + (value[i] - '0');
    }

    if (i == 0 || value[i] || stepOf(minutes) < 0) {
        return 0;
    }

    return minutes;
}

// Lobby data, written by another player: 1-3 digits, 0 or 1..MAX_MINUTES.
static int parseLobbyMinutes(const char *value) {
    int minutes = 0;
    int i = 0;

    for (i = 0; value[i] && i < 3; ++i) {
        if (value[i] < '0' || value[i] > '9') {
            return 0;
        }

        minutes = minutes * 10 + (value[i] - '0');
    }

    if (i == 0 || value[i] || !minutesValid(minutes)) {
        return 0;
    }

    return minutes;
}

// Another player's text: accept exactly `[sh2up-pt:<1-3 digits>]` closing the
// line, and nothing else.
static bool parseTag(const wchar_t *text, int length, int *minutes) {
    int prefixLen = (int)wcslen(TAG_PREFIX);
    int start = -1;
    int i = 0;
    int n = 0;
    int m = 0;

    for (i = length - prefixLen; i >= 0; --i) {
        if (wcsncmp(text + i, TAG_PREFIX, prefixLen) == 0) {
            start = i;
            break;
        }
    }

    if (start < 0) {
        return false;
    }

    i = start + prefixLen;

    for (n = 0; i < length && text[i] >= L'0' && text[i] <= L'9' && n < 3; ++n, ++i) {
        m = m * 10 + (text[i] - L'0');
    }

    if (n == 0 || i != length - 1 || text[i] != L']' || !minutesValid(m)) {
        return false;
    }

    *minutes = m;

    return true;
}

// The lobby view, once a second. Steam calls, so inside cleanFpu.
static void refreshLobby() {
    char value[LOBBY_MAX_VALUE];
    uint64_t lobby = 0;

    s_inLobby = lobbyActive();
    s_isOwner = s_inLobby && lobbyIsLocalOwner();

    if (!s_inLobby) {
        s_lobbyMinutes = 0;
        s_publishedMinutes = -1;
        s_publishedLobby = 0;
        return;
    }

    if (s_isOwner) {
        lobby = lobbyId();

        // A new lobby starts with no key, so publish into each one once, off included.
        if (s_chosen != s_publishedMinutes || lobby != s_publishedLobby) {
            snprintf(value, sizeof(value), "%d", s_chosen);
            lobbySetData(LOBBY_KEY, value);
            s_publishedMinutes = s_chosen;
            s_publishedLobby = lobby;
        }

        s_lobbyMinutes = s_chosen;
        return;
    }

    s_lobbyMinutes = 0;

    if (lobbyData(LOBBY_KEY, value, sizeof(value))) {
        s_lobbyMinutes = parseLobbyMinutes(value);
    }
}

// Simulation thread, at the tick the line executes. Only the first line of a
// match counts, so a later one cannot restart anyone's countdown.
static void onChatExecuted(uint32_t senderPeer, const wchar_t *text, int length) {
    int minutes = 0;

    if (s_running || !parseTag(text, length, &minutes)) {
        return;
    }

    if (spectatorGuardActive()) {
        uint32_t job = 0;

        // A replay is offline, so there is no host to check the sender against.
        // The countdown is display only, so the recorded line is enough.
        if (!replayPlayerPlaybackJob(&job)) {
            return;
        }

        s_replayRun = true;
        s_startJob = job;
        s_generation = replayPlayerGeneration();
    } else {
        if (senderPeer != hostPeer()) {
            return;
        }

        s_replayRun = false;
        s_startMs = GetTickCount();
    }

    s_runMinutes = minutes;
    s_running = true;
}

static void appendAscii(char *buf, int cap, int *len, const char *text) {
    for (int i = 0; text[i] && *len < cap - 1; ++i) {
        buf[(*len)++] = text[i];
    }

    buf[*len] = 0;
}

static void appendUint(char *buf, int cap, int *len, uint32_t value) {
    char digits[10];
    int n = 0;

    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && n < 10);

    while (n > 0 && *len < cap - 1) {
        buf[(*len)++] = digits[--n];
    }

    buf[*len] = 0;
}

// "Peace time: 20 minutes [sh2up-pt:20]". The readable part is for everyone,
// patched or not; the tag starts the countdowns. Built with integer code only,
// as it runs on the frame tick.
static void postStart(int minutes) {
    char text[64];
    wchar_t line[64];
    int len = 0;

    text[0] = 0;
    appendAscii(text, 64, &len, "Peace time: ");
    appendUint(text, 64, &len, (uint32_t)minutes);
    appendAscii(text, 64, &len, " minutes [sh2up-pt:");
    appendUint(text, 64, &len, (uint32_t)minutes);
    appendAscii(text, 64, &len, "]");

    for (int i = 0; i <= len; ++i) {
        line[i] = (wchar_t)(unsigned char)text[i];
    }

    chatPost(line, len);
}

// "Peace time 12:05", or "Peace time 1:00:00" from the hour. Integer-only, so
// the frame tick can call it.
static void formatRunning(char *out, int cap, uint32_t seconds) {
    uint32_t h = seconds / 3600;
    uint32_t m = (seconds / 60) % 60;
    uint32_t s = seconds % 60;
    int len = 0;

    out[0] = 0;
    appendAscii(out, cap, &len, TEXT_RUNNING);
    appendAscii(out, cap, &len, " ");

    if (h > 0) {
        appendUint(out, cap, &len, h);
        appendAscii(out, cap, &len, ":");

        if (m < 10) {
            appendAscii(out, cap, &len, "0");
        }
    }

    appendUint(out, cap, &len, m);
    appendAscii(out, cap, &len, ":");

    if (s < 10) {
        appendAscii(out, cap, &len, "0");
    }

    appendUint(out, cap, &len, s);
}

// Sizes the panel to its widest text, top centre under the HUD. The quad is float
// work and the frame tick is mid-function, hence ObserverFpScope. Kept out of line
// so the scope's unwind bookkeeping is paid only when the layout changes.
static void __attribute__((noinline)) relayout(int scale, int renderW, int renderH) {
    ObserverFpScope fp;
    HFONT font = overlayPanelFont(TEXT_POINTS, true, scale);
    int inset = overlaySkinFrameInset(SKIN_FRAME_HUD, scale);
    int pad = overlayScaleBy(D_TEXT_PAD, scale);
    int textW = overlayPanelTextWidth(font, TEXT_WIDEST_RUNNING);
    int overW = overlayPanelTextWidth(font, TEXT_OVER);
    int lineH = overlayPanelLineHeight(font);

    if (overW > textW) {
        textW = overW;
    }

    int w = textW + 2 * (inset + pad);
    int h = lineH + 2 * inset + pad;
    int x = (renderW - w) / 2;
    int y = HUD_TOP_PX + overlayScaleBy(D_SCREEN_GAP, scale);

    if (x < 0) {
        x = 0;
    }

    s_visible = false;
    s_textY = (h - lineH) / 2;
    overlayPanelSetBounds(s_panel, x, y, w, h);
    s_layoutScale = scale;
    s_layoutRenderW = renderW;
    s_layoutRenderH = renderH;
    s_layoutReady = true;
    overlayPanelMarkDirty(s_panel);
}

// Re-lays out only when the scale or the render size changes.
static void ensureLayout() {
    int renderW = 1920;
    int renderH = 1080;
    int scale = overlayScalePercent();

    d3dBackbufferSize(renderW, renderH);

    if (s_layoutReady && scale == s_layoutScale && renderW == s_layoutRenderW &&
        renderH == s_layoutRenderH) {
        return;
    }

    relayout(scale, renderW, renderH);
}

static void hidePanel() { s_visible = false; }

static void showCountdown(uint32_t key, uint32_t seconds) {
    ensureLayout();

    if (key != s_shownKey) {
        s_visible = false;

        if (key == KEY_OVER) {
            int len = 0;

            s_text[0] = 0;
            appendAscii(s_text, (int)sizeof(s_text), &len, TEXT_OVER);
            s_textColor = THEME_BAD;
        } else {
            formatRunning(s_text, sizeof(s_text), seconds);
            s_textColor = THEME_TEXT;

            if (seconds <= 60) {
                s_textColor = THEME_HIGHLIGHT;
            }
        }

        s_shownKey = key;
        overlayPanelMarkDirty(s_panel);
    }

    s_visible = true;
}

static void resetRun() {
    s_running = false;
    s_replayRun = false;
    s_runMinutes = 0;
    s_shownKey = KEY_NONE;
    hidePanel();
}

static void resetMatch() {
    resetRun();
    s_postMinutes = 0;
    s_postedStart = false;
    s_postedEnd = false;
    s_overSinceMs = 0;
    s_gameSeenMs = 0;
}

// The host's own clock has run out. A line the host is typing would be replaced
// by the post, so wait for it to be sent, but not for long.
static void postEnd(uint32_t now) {
    if (s_replayRun || !s_postedStart || s_postedEnd) {
        return;
    }

    if (s_overSinceMs == 0) {
        s_overSinceMs = now;
    }

    if (chatDraftPending() && now - s_overSinceMs < DRAFT_WAIT_MS) {
        return;
    }

    s_postedEnd = true;
    chatPost(END_LINE, (int)wcslen(END_LINE));
}

// Milliseconds of peace time gone, or false when nothing should show now.
static bool elapsedMs(uint32_t now, bool replay, uint32_t *out) {
    if (!s_replayRun) {
        *out = now - s_startMs;
        return true;
    }

    uint32_t job = 0;
    uint32_t end = 0;
    uint32_t msPerJob = 0;

    // Before the line in a rewound replay: it executes again on its own job.
    if (!replay || !replayPlayerPlaybackJob(&job) || job < s_startJob) {
        return false;
    }

    if (!replaySessionTimeline(&end, &msPerJob) || msPerJob == 0) {
        msPerJob = FALLBACK_MS_PER_JOB;
    }

    uint64_t ms = (uint64_t)(job - s_startJob) * msPerJob;

    *out = 0xffffffff;

    if (ms < 0xffffffffull) {
        *out = (uint32_t)ms;
    }

    return true;
}

static void updateCountdown(uint32_t now, bool replay) {
    uint32_t elapsed = 0;
    uint32_t total = 0;

    if (!s_running) {
        hidePanel();
        return;
    }

    if (!elapsedMs(now, replay, &elapsed)) {
        hidePanel();
        return;
    }

    total = (uint32_t)s_runMinutes * 60000u;

    if (elapsed < total) {
        uint32_t seconds = (total - elapsed + 999) / 1000;

        showCountdown(seconds, seconds);
        return;
    }

    postEnd(now);

    if (elapsed - total < OVER_SHOWN_MS) {
        showCountdown(KEY_OVER, 0);
    } else {
        hidePanel();
    }
}

static void peaceTimeTick() {
    uint32_t now = GetTickCount();
    bool inGame = gameScreenUp();
    bool replay = spectatorGuardActive();

    // A replay is offline: no lobby to read, and nothing to post.
    if (!replay && (now - s_lastRefreshMs >= REFRESH_MS || s_lastRefreshMs == 0)) {
        s_lastRefreshMs = now;
        cleanFpu(refreshLobby);
    }

    // A replay loaded from a live match's menu, a live match after a replay, or
    // a fresh replay: each starts with no countdown of its own.
    if (replay != s_wasReplay ||
        (replay && s_replayRun && replayPlayerGeneration() != s_generation)) {
        resetMatch();
        s_wasReplay = replay;
        s_wasInGame = false;
    }

    if (!inGame) {
        if (s_wasInGame) {
            resetMatch();
        }

        s_wasInGame = false;
        hidePanel();
        return;
    }

    if (!s_wasInGame) {
        s_wasInGame = true;
        s_gameSeenMs = now;
        s_postMinutes = 0;

        if (!replay) {
            cleanFpu(refreshLobby);

            if (s_inLobby && s_isOwner) {
                s_postMinutes = s_chosen;
            }
        }
    }

    if (s_postMinutes && !s_postedStart && now - s_gameSeenMs >= POST_DELAY_MS) {
        s_postedStart = true;
        postStart(s_postMinutes);
    }

    updateCountdown(now, replay);
}

static void peaceTimeRender(IDirect3DDevice9 *device) {
    if (!s_visible || !gameScreenUp()) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_HUD, s_layoutScale);
            SelectObject(dc, overlayPanelFont(TEXT_POINTS, true, s_layoutScale));
            overlayPanelTextCentered(dc, 0, s_panel.w, s_textY, s_text, s_textColor);
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

bool peaceTimeInstalled() { return s_installed; }

const char *peaceTimeLobbyValue() {
    int minutes = s_lobbyMinutes;
    int step = 0;

    if (s_isOwner) {
        minutes = s_chosen;
    }

    if (minutes <= 0) {
        return nullptr;
    }

    step = stepOf(minutes);

    if (step >= 0) {
        return LABELS[step];
    }

    snprintf(s_otherLabel, sizeof(s_otherLabel), "%d min", minutes);

    return s_otherLabel;
}

const char *peaceTimeWidestValue() { return LABELS[WIDEST_STEP]; }

// Off, then each value from the shortest to the longest, then off again; `back`
// walks the other way. Shown at once, published on the next refresh.
void peaceTimeStep(bool back) {
    int step = stepOf(s_chosen);
    char value[8];

    if (back) {
        if (step < 0) {
            step = STEP_COUNT - 1;
        } else {
            --step;
        }
    } else {
        ++step;

        if (step >= STEP_COUNT) {
            step = -1;
        }
    }

    s_chosen = 0;

    if (step >= 0) {
        s_chosen = MINUTES[step];
    }

    if (s_chosen == 0) {
        configSetString(INI_SECTION, INI_KEY, "None");
        return;
    }

    snprintf(value, sizeof(value), "%d", s_chosen);
    configSetString(INI_SECTION, INI_KEY, value);
}

void installPeaceTime() {
    char value[16];

    if (configString(INI_SECTION, INI_KEY, value, sizeof(value))) {
        s_chosen = parseIniMinutes(value);
    }

    overlayPanelInit(s_panel, 0, 0, 1, 1); // real bounds are set when it first shows
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);
    registerChatObserver(onChatExecuted);
    registerFrameTick(peaceTimeTick);
    registerD3DRender(peaceTimeRender);
    s_installed = true;
}
