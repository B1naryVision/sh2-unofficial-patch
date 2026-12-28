#include "replayViewer.h"

#include "../core/d3dHook.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/hotkey.h"
#include "../core/observerContext.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/readableMemory.h"
#include "../patches/endgameStats/gameOffsets.h"
#include "../patches/endgameStats/killTracker.h"
#include "../patches/endgameStats/session.h"
#include "../patches/endgameStats/unitTracker.h"
#include "../recovery/recoveryReplay.h"
#include "prngGuard.h"
#include "replayCommon.h"
#include "replayPlayer.h"
#include "replaySeeker.h"
#include "replaySession.h"
#include "spectatorGuard.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Threading. The frame tick (game thread) polls the player table, builds the
// row model, measures it and sizes the panel; the EndScene callback paints and
// draws it; the spectator guard's window procedure records the toggle and
// slider requests, which the frame tick applies. All three share one lock so
// the painter never walks a half-built row list, whichever threads they turn
// out to run on.
//
// Floats. Gold and popularity are read as raw bits and converted with integer
// arithmetic. The one float operation, the panel quad in
// overlayPanelSetBounds, runs inside ObserverFpScope (fxsave / fninit /
// fxrstor), because the frame-tick site is mid-function with live x87 state.

static const uintptr_t TICK_RATE_RVA = 0xe46518; // Game Speed setting (u32)
static const int SPEED_MIN = 10;
static const int SPEED_MAX = 500;
static const int SPEED_STEP = 5;
static const DWORD POLL_MS = 250;
// Show / hide key, [hotkeys] ReplayPanel; rebindable from the settings panel.
static Hotkey s_toggle = {VK_OEM_6, 0}; // ']'
static Hotkey s_pauseKey = {'P', 0}; // [hotkeys] ReplayPause
// Skip ahead ([hotkeys] ReplaySkip, '.' by default) and jump back ([hotkeys]
// ReplaySkipBack, ','): a minute of match time per press, added to a running
// seek's target, so three presses go three minutes. The panel has a row of
// buttons for each way. The pause key during a seek stops it and pauses.
static Hotkey s_skipKey = {VK_OEM_PERIOD, 0};
static Hotkey s_skipBackKey = {VK_OEM_COMMA, 0};
static const int SKIP_KEY_SECONDS = 60;

enum SkipAction { SKIP_BY, SKIP_STOP, SKIP_TO_START };

struct SkipButton {
    int row; // 0 = Skip ahead, 1 = Jump back
    SkipAction action;
    int seconds;
    const wchar_t *label;
};

static const SkipButton SKIP_BUTTONS[] = {
    {0, SKIP_BY, 30, L"+30 s"},
    {0, SKIP_BY, 60, L"+1 min"},
    {0, SKIP_BY, 300, L"+5 min"},
    {0, SKIP_STOP, 0, L"Stop"},
    {1, SKIP_BY, -30,
     L"\x2212"
     L"30 s"},
    {1, SKIP_BY, -60,
     L"\x2212"
     L"1 min"},
    {1, SKIP_BY, -300,
     L"\x2212"
     L"5 min"},
    {1, SKIP_TO_START, 0, L"Start"},
};
static const int SKIP_BUTTON_COUNT = (int)(sizeof(SKIP_BUTTONS) / sizeof(SKIP_BUTTONS[0]));
static const int SKIP_PER_ROW = 4;
// Pause. The stock pause flag (+0xe46305) cannot be used:
// it freezes the world while FUN_00767950 keeps advancing the job counter
// (NetGameMgr+6), so scheduled commands land on the wrong world state
// (a siege test: world diverged from rel 118 after a flag pause).
// The viewer instead skips the whole update loop of the main-loop body
// FUN_00421e00: at RVA 0x21ea2 `cmp [esi+0xce30c],edi; jbe 0x421ed0` (edi = 0)
// is detoured to jump straight to 0x421ed0 while paused, so neither the job
// counter nor the world advances -- a zero-speed frame. The pacer has already
// consumed its time debt for the frame, so resuming does not burst. The stock
// flag is held at 0 during playback (stock `p` or an SP ESC menu would set it).
static const uintptr_t PAUSE_FLAG_RVA = 0xe46305;
static const uintptr_t LOOP_SITE_RVA = 0x21ea2;
static const uint8_t LOOP_SITE_STOCK[6] = {0x39, 0xbe, 0x0c, 0xe3, 0x0c, 0x00};
static const uintptr_t LOOP_SKIP_RVA = 0x21ed0;
static const size_t PLAYER_SPAN = OFF_HON_BASE + 8 * 4;

static const wchar_t *TITLE_NAMES[] = {
    L"Freeman",       L"Yeoman",         L"Squire", L"Knight", L"Knight Bachelor",
    L"Knight Errant", L"Royal Champion", L"Baron",  L"Earl",   L"Duke"
};
static const wchar_t *COLOR_NAMES[] = {L"?",    L"Red",    L"Orange", L"Green",    L"Cyan", L"Blue",
                                       L"Pink", L"Yellow", L"Violet", L"Dark Red", L"Gray"};

// ── Theme (the roles this panel uses, from overlayTheme.h) ──────────────────
static const COLORREF CLR_TEXT = THEME_TEXT;
static const COLORREF CLR_LABEL = THEME_TEXT;
static const COLORREF CLR_KEY = THEME_HIGHLIGHT;
static const COLORREF CLR_GOLD_HEAD = THEME_GOLD_HEAD;
static const COLORREF CLR_GOLD_ROW = THEME_GOLD_ROW;
static const COLORREF CLR_HONOUR_HEAD = THEME_HONOUR_HEAD;
static const COLORREF CLR_HONOUR_ROW = THEME_HONOUR_ROW;
static const COLORREF CLR_UNITS_HEAD = THEME_UNITS_HEAD;
static const COLORREF CLR_UNITS_ROW = THEME_UNITS_ROW;
static const COLORREF CLR_KILLS_HEAD = THEME_KILLS_HEAD;
static const COLORREF CLR_KILLS_ROW = THEME_KILLS_ROW;
static const COLORREF CLR_NOTE = THEME_DIM;
// Slightly see-through: the panel is drawn over the battlefield.
static const BYTE PANEL_ALPHA = 232;
static const int FONT_POINTS = 10;

// Design pixels (1080p), scaled through S().
static const int D_CELL_PAD = 12;
static const int D_MIN_COL = 70;
static const int D_LABEL_PAD = 16;
static const int D_SLIDER_W = 260;
static const int D_BUTTON_GAP = 6;
static const int D_MARKER_W = 3;
static const int D_SCREEN_GAP = 12;
static const int NAME_CHARS = 16;
// The stock HUD is drawn at fixed pixel size: a ~30 px resource bar along the
// top and the ~165 px command panel / book along the bottom (1024x768 capture).
// The panel stays between them.
static const int HUD_TOP_PX = 32;
static const int HUD_BOTTOM_PX = 170;

// ── Player model ────────────────────────────────────────────────────────────
// Internal linkage for every type here. The endgameStats overlay
// defines its own global `struct Row` / `RowKind`; two global definitions of
// one name break the one-definition rule, the linker keeps ONE copy of each
// inline std::vector<Row> member, and the viewer then built rows with the
// overlay's layout (GetTextExtentPoint32W
// handed a string pointer of 1 -> access violation in gdi32full).
namespace {

struct ViewerPlayer {
    int slot;
    bool live; // object currently in the table and passing the filter
    RawPlayerStat stat;
    uint32_t units[kUnitCount];
    uint32_t kills[kKillRowCount];
    wchar_t name[kMaxNameChars];
};

static ViewerPlayer s_players[kMaxPlayers];
static int s_playerCount = 0;

// ── Row model ───────────────────────────────────────────────────────────────
enum class RowKind {
    Title,
    Slider,
    Timeline,
    Buttons,
    RecoverySlider,
    RecoveryButtons,
    Header,
    Section,
    Values,
    Note,
    Gap
};

struct Row {
    RowKind kind = RowKind::Gap;
    std::wstring label;
    COLORREF labelColor = CLR_LABEL;
    std::array<std::wstring, kMaxPlayers> cells;
    COLORREF cellColor = CLR_TEXT;
    int height = 0;
    int group = 0; // Buttons: which row of SKIP_BUTTONS
};

} // namespace

static CRITICAL_SECTION s_lock;
static std::vector<Row> s_rows;
static OverlayPanel s_panel;
static int s_scale = 100;
static int s_labelColW = 0;
static int s_valueColW = 0;
static int s_columns = 0;
static bool s_layoutReady = false;
static int s_sliderL = 0, s_sliderR = 0, s_sliderT = 0, s_sliderB = 0; // panel-local
static int s_timeL = 0, s_timeR = 0, s_timeT = 0, s_timeB = 0; // panel-local
static RECT s_buttons[SKIP_BUTTON_COUNT] = {}; // panel-local
static RECT s_recoverySlider = {}; // panel-local
static RECT s_recoveryButtons[2] = {}; // panel-local: near the end, here

static volatile LONG s_visible = 0;
static volatile LONG s_toggleRequest = 0;
static volatile LONG s_speedRequest = -1;
static volatile LONG s_speed = 0;
static bool s_dragging = false;
static bool s_draggingRecovery = false;
static volatile LONG s_refresh = 0; // a control moved: repaint without waiting for the poll
static DWORD s_lastPoll = 0;
// The Game Speed setting as it was when the playback started, put back when it
// ends: the slider writes the game's own setting, which the next match (and the
// options file) would otherwise inherit.
static bool s_haveSavedSpeed = false;
static uint32_t s_savedSpeed = 0;
static uint32_t s_lastGeneration = 0;
static uint32_t s_jobNow = 0;
static volatile LONG s_pauseToggle = 0;
// Skip requests from the window procedure, applied by the frame tick.
static volatile LONG s_skipSeconds = 0;
static volatile LONG s_seekToJob = -1;
static volatile LONG s_stopRequest = 0;
// The timeline: the recording's last job, the match time a job stands for, and
// the running skip (frame tick; read by the painter).
static uint32_t s_endJob = 0;
static uint32_t s_msPerJob = 0;
static bool s_seeking = false;
static uint32_t s_seekTarget = 0;
static volatile LONG s_menuOpen = 0;
static bool s_userPaused = false;
static bool s_loopHooked = false;
static bool s_paused = false;
// Set by the replay session when playback reaches the end of the recording:
// the simulation is held paused (past this point it would run on without the
// recorded input, which is no longer the match) and the panel is shown.
static volatile LONG s_ended = 0;
static bool s_endedShown = false;
static wchar_t s_replayName[64] = L"";

static int S(int designPx) { return overlayScaleBy(designPx, s_scale); }

// Content stays inside the gilt frame.
static int margin() { return overlaySkinFrameInset(SKIN_FRAME_HUD, s_scale); }

static inline uint32_t load32(uintptr_t address) {
    return *reinterpret_cast<const volatile uint32_t *>(address);
}

// IEEE-754 single -> int, truncating, integer-only (frame-tick safe).
static int floatBitsToInt(uint32_t bits) {
    const int exponent = (int)((bits >> 23) & 0xff) - 127;

    if (exponent < 0) {
        return 0;
    }

    if (exponent > 30) {
        return (bits >> 31) ? INT32_MIN : INT32_MAX;
    }

    const uint32_t mantissa = (bits & 0x7fffffu) | 0x800000u;
    const uint32_t magnitude =
        exponent >= 23 ? mantissa << (exponent - 23) : mantissa >> (23 - exponent);
    return (bits >> 31) ? -(int)magnitude : (int)magnitude;
}

// "m:ss", or "h:mm:ss" past the hour, of match time.
static void formatTime(uint32_t job, wchar_t *out, int cap) {
    const uint32_t seconds = (uint32_t)((uint64_t)job * s_msPerJob / 1000);
    const uint32_t hours = seconds / 3600;

    if (hours) {
        _snwprintf(out, cap, L"%u:%02u:%02u", hours, seconds / 60 % 60, seconds % 60);
    } else {
        _snwprintf(out, cap, L"%u:%02u", seconds / 60, seconds % 60);
    }

    out[cap - 1] = 0;
}

static int clampSpeed(int speed) {
    speed = (speed + SPEED_STEP / 2) / SPEED_STEP * SPEED_STEP;
    return speed < SPEED_MIN ? SPEED_MIN : speed > SPEED_MAX ? SPEED_MAX : speed;
}

// ── Polling (game thread) ───────────────────────────────────────────────────

// A slot is a player when its object is readable, has a valid colour, has a
// castle (2 local, 1 other) and is not an all-zero template — the same
// selection the endgame stats collector uses for live players.
static bool readLivePlayer(uintptr_t base, int slot, RawPlayerStat &out) {
    const uintptr_t ptr = playerTable(base)[slot];

    if (!ptr || !observerReadable((const void *)ptr, PLAYER_SPAN)) {
        return false;
    }

    PlayerView pv = {ptr};
    const int castle = pv.castle();

    if (!isValidColor(pv.color()) || (castle != 1 && castle != 2) ||
        (pv.goldBits() == 0 && pv.honor() == 0)) {
        return false;
    }

    out = readRawPlayerStat(slot, ptr);
    return true;
}

static void pollPlayers(uintptr_t base) {
    for (int i = 0; i < s_playerCount; ++i) {
        s_players[i].live = false;
    }

    for (int slot = 0; slot < PLAYER_TABLE_SLOTS; ++slot) {
        RawPlayerStat stat;

        if (!readLivePlayer(base, slot, stat)) {
            continue;
        }

        ViewerPlayer *player = nullptr;

        for (int i = 0; i < s_playerCount; ++i) {
            if (s_players[i].slot == slot) {
                player = &s_players[i];
            }
        }

        if (!player) {
            if (s_playerCount >= kMaxPlayers) {
                continue;
            }

            player = &s_players[s_playerCount++];
            memset(player, 0, sizeof(*player));
            player->slot = slot;
            // Colour is frozen at first sighting: an eliminated player's colour
            // field is rewritten to its conqueror's.
            sessionLoadName(stat.colorIdx, player->name);
        } else {
            stat.colorIdx = player->stat.colorIdx;
        }

        player->stat = stat;
        player->live = true;
    }

    // Tallies are kept for every seen slot, live or not.
    for (int i = 0; i < s_playerCount; ++i) {
        memcpy(
            s_players[i].units, unitCountsForSlot(s_players[i].slot), sizeof(s_players[i].units)
        );
        memcpy(
            s_players[i].kills, killCountsForSlot(s_players[i].slot), sizeof(s_players[i].kills)
        );
    }
}

// ── Row construction ────────────────────────────────────────────────────────

static std::wstring formatInt(int value) {
    wchar_t buf[16];
    _snwprintf(buf, 16, L"%d", value);
    buf[15] = 0;
    return buf;
}

static std::wstring widen(const char *s) {
    std::wstring out;

    while (*s) {
        out.push_back((wchar_t)(unsigned char)*s++);
    }

    return out;
}

static Row makeRow(RowKind kind, std::wstring label, COLORREF color) {
    Row row;
    row.kind = kind;
    row.label = std::move(label);
    row.labelColor = color;
    return row;
}

template <typename Getter>
static Row valueRow(std::wstring label, COLORREF labelColor, COLORREF cellColor, Getter get) {
    Row row = makeRow(RowKind::Values, std::move(label), labelColor);
    row.cellColor = cellColor;

    for (int p = 0; p < s_playerCount; ++p) {
        row.cells[p] = formatInt(get(s_players[p]));
    }

    return row;
}

// Columns are identified by colour. The session name array is not reliable
// in an offline replay (every slot read "Lord Grey" in a siege
// test), so names get their own row only when they tell players apart.
static std::wstring headerName(const ViewerPlayer &player) {
    const int color = isValidColor(player.stat.colorIdx) ? player.stat.colorIdx : 0;
    std::wstring name = COLOR_NAMES[color];
    return player.live ? name : name + L" (out)";
}

static bool namesDistinct() {
    for (int a = 0; a < s_playerCount; ++a) {
        if (!s_players[a].name[0]) {
            return false;
        }

        for (int b = a + 1; b < s_playerCount; ++b) {
            if (!wcscmp(s_players[a].name, s_players[b].name)) {
                return false;
            }
        }
    }

    return s_playerCount > 1;
}

// `rowCount` rows of `counts`, labelled by `rowName`; all-zero rows are hidden.
template <typename Counts, typename RowName>
static void unitSection(
    std::vector<Row> &rows, const wchar_t *title, COLORREF head, COLORREF body, int rowCount,
    RowName rowName, Counts counts
) {
    rows.push_back(makeRow(RowKind::Section, title, head));
    bool any = false;

    for (int u = 0; u < rowCount; ++u) {
        bool used = false;

        for (int p = 0; p < s_playerCount && !used; ++p) {
            used = counts(s_players[p])[u] != 0;
        }

        if (!used) {
            continue;
        }

        any = true;
        rows.push_back(
            valueRow(L"  " + widen(rowName(u)), body, CLR_TEXT, [&](const ViewerPlayer &p) {
                return (int)counts(p)[u];
            })
        );
    }

    if (!any) {
        rows.push_back(makeRow(RowKind::Note, L"  (none yet)", CLR_NOTE));
    }
}

static std::vector<Row> buildRows() {
    std::vector<Row> rows;
    char keyName[HOTKEY_NAME_MAX] = "";

    if (hotkeyIsBound(s_toggle)) {
        hotkeyDisplayName(s_toggle, keyName, sizeof(keyName));
    }

    const wchar_t *state = L"";

    if (s_ended) {
        state = L"  ENDED";
    } else if (s_seeking && s_seekTarget < s_jobNow) {
        state = L"  REWINDING";
    } else if (s_seeking) {
        state = L"  SKIPPING";
    } else if (s_paused) {
        state = L"  PAUSED";
    }

    wchar_t job[32] = L"";
#ifdef DEBUG
    _snwprintf(job, 32, L" \x2014 job %u", s_jobNow);
    job[31] = 0;
#endif
    wchar_t title[192];
    _snwprintf(
        title, 192, L"%ls%ls%ls   ( %hs%hsP pause )",
        s_replayName[0] ? s_replayName : L"Replay viewer", job, state, keyName,
        keyName[0] ? " close, " : ""
    );
    title[191] = 0;
    rows.push_back(makeRow(RowKind::Title, title, CLR_TEXT));

    if (s_ended) {
        rows.push_back(makeRow(
            RowKind::Note,
            L"End of the recording. Jump back, or Esc \x2192 Quit \x2192 Exit to leave.", CLR_KEY
        ));
    }

    if (s_endJob && s_msPerJob) {
        wchar_t now[16], end[16], label[64];
        formatTime(s_jobNow, now, 16);
        formatTime(s_endJob, end, 16);

        if (s_seeking) {
            wchar_t target[16];
            formatTime(s_seekTarget, target, 16);
            _snwprintf(label, 64, L"%ls \x2192 %ls", now, target);
        } else {
            _snwprintf(label, 64, L"%ls / %ls", now, end);
        }

        label[63] = 0;
        rows.push_back(makeRow(RowKind::Timeline, label, CLR_KEY));
        rows.push_back(makeRow(RowKind::Buttons, L"Skip ahead", CLR_LABEL));
        Row back = makeRow(RowKind::Buttons, L"Jump back", CLR_LABEL);
        back.group = 1;
        rows.push_back(back);

        _snwprintf(label, 64, L"Recover: %d s before end", recoveryReplaySeconds());
        label[63] = 0;
        rows.push_back(makeRow(RowKind::RecoverySlider, label, CLR_LABEL));
        rows.push_back(makeRow(RowKind::RecoveryButtons, L"Save as a map", CLR_LABEL));

        for (int line = 0; line < RECOVERY_STATUS_LINES; ++line) {
            const bool warning = recoveryReplayWarning() && line != 1; // 1 is the map's name

            if (recoveryReplayStatus(line)[0]) {
                rows.push_back(makeRow(
                    RowKind::Note, recoveryReplayStatus(line), warning ? THEME_BAD : CLR_KEY
                ));
            }
        }
    }

    wchar_t speed[48];
    _snwprintf(speed, 48, L"Game speed  %ld", (long)s_speed);
    speed[47] = 0;
    rows.push_back(makeRow(RowKind::Slider, speed, CLR_KEY));
#ifdef DEBUG
    // Corrections are later updates that would have drawn from a cursor moved
    // by frames the recording did not render; they rise with the speed gap.
    uint32_t restored = 0, corrected = 0;
    prngGuardRestoreStats(&restored, &corrected);
    wchar_t prng[64];
    _snwprintf(prng, 64, L"RNG updates restored %u, corrected %u", restored, corrected);
    prng[63] = 0;
    rows.push_back(makeRow(RowKind::Note, prng, CLR_NOTE));
#endif
    rows.push_back(makeRow(RowKind::Gap, L"", CLR_LABEL));

    if (!s_playerCount) {
        rows.push_back(makeRow(RowKind::Note, L"(no players found yet)", CLR_NOTE));
        return rows;
    }

    Row names = makeRow(RowKind::Header, L"", CLR_LABEL);

    for (int p = 0; p < s_playerCount; ++p) {
        names.cells[p] = headerName(s_players[p]);
    }

    rows.push_back(names);

    if (namesDistinct()) {
        Row players = makeRow(RowKind::Values, L"Player", CLR_LABEL);

        for (int p = 0; p < s_playerCount; ++p) {
            std::wstring name = s_players[p].name;

            if ((int)name.size() > NAME_CHARS) {
                name.resize(NAME_CHARS);
            }

            players.cells[p] = name;
        }

        rows.push_back(players);
    }

    Row titles = makeRow(RowKind::Values, L"Title", CLR_LABEL);

    for (int p = 0; p < s_playerCount; ++p) {
        const int idx = s_players[p].stat.titleIdx;
        titles.cells[p] = idx >= 0 && idx < (int)(sizeof(TITLE_NAMES) / sizeof(TITLE_NAMES[0]))
                              ? TITLE_NAMES[idx]
                              : L"?";
    }

    rows.push_back(titles);

    // Gold, honour and troops lead: they are what a viewer checks first.
    rows.push_back(valueRow(L"Gold", CLR_KEY, CLR_KEY, [](const ViewerPlayer &p) {
        return floatBitsToInt(p.stat.goldBits);
    }));
    rows.push_back(valueRow(L"Honour", CLR_KEY, CLR_KEY, [](const ViewerPlayer &p) {
        return p.stat.honor;
    }));
    rows.push_back(valueRow(L"Troops", CLR_KEY, CLR_KEY, [](const ViewerPlayer &p) {
        return p.stat.troops;
    }));
    rows.push_back(valueRow(L"Siege", CLR_LABEL, CLR_TEXT, [](const ViewerPlayer &p) {
        return p.stat.siege;
    }));
    rows.push_back(valueRow(L"Popularity", CLR_LABEL, CLR_TEXT, [](const ViewerPlayer &p) {
        return floatBitsToInt(p.stat.popBits);
    }));
    rows.push_back(makeRow(RowKind::Gap, L"", CLR_LABEL));

    static const wchar_t *INCOME[] = {L"  Trade Income", L"  Tax: Castle", L"  Tax: Estates"};
    rows.push_back(makeRow(RowKind::Section, L"Gold by source", CLR_GOLD_HEAD));

    for (int src = 0; src < 3; ++src) {
        rows.push_back(valueRow(INCOME[src], CLR_GOLD_ROW, CLR_TEXT, [src](const ViewerPlayer &p) {
            return p.stat.income[src];
        }));
    }

    rows.push_back(valueRow(L"  Total", CLR_GOLD_HEAD, CLR_KEY, [](const ViewerPlayer &p) {
        return sumSources(p.stat.income);
    }));

    rows.push_back(makeRow(RowKind::Gap, L"", CLR_LABEL));

    static const wchar_t *HONOUR[] = {L"  Feasting", L"  Dancing", L"  Monastery", L"  Jousting",
                                      L"  Church",   L"  Granary", L"  Statues",   L"  Crime"};
    rows.push_back(makeRow(RowKind::Section, L"Honour by source", CLR_HONOUR_HEAD));

    for (int src = 0; src < 8; ++src) {
        rows.push_back(
            valueRow(HONOUR[src], CLR_HONOUR_ROW, CLR_TEXT, [src](const ViewerPlayer &p) {
                return p.stat.honSrc[src];
            })
        );
    }

    rows.push_back(valueRow(L"  Total", CLR_HONOUR_HEAD, CLR_KEY, [](const ViewerPlayer &p) {
        return sumSources(p.stat.honSrc);
    }));

    rows.push_back(makeRow(RowKind::Gap, L"", CLR_LABEL));

    unitSection(
        rows, L"Units recruited", CLR_UNITS_HEAD, CLR_UNITS_ROW, kUnitCount,
        [](int u) { return kUnits[u].name; }, [](const ViewerPlayer &p) { return p.units; }
    );
    rows.push_back(makeRow(RowKind::Gap, L"", CLR_LABEL));
    unitSection(
        rows, L"Units killed", CLR_KILLS_HEAD, CLR_KILLS_ROW, kKillRowCount, killRowName,
        [](const ViewerPlayer &p) { return p.kills; }
    );
    return rows;
}

// ── Layout (game thread, integer only) ──────────────────────────────────────

static int textWidth(HDC dc, const std::wstring &s) {
    SIZE size = {0, 0};
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &size);
    return size.cx;
}

// Measures the rows at `scale`; returns the content height and leaves the
// column widths set.
static int measure(std::vector<Row> &rows, int scale) {
    s_scale = scale;
    HDC dc = GetDC(NULL);
    HFONT old = (HFONT)SelectObject(dc, overlayPanelFont(FONT_POINTS, false, scale));
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    const int line = tm.tmHeight + tm.tmExternalLeading;
    int labelW = 0;
    int valueW = S(D_MIN_COL);
    int titleW = 0;
    int total = 0;

    for (Row &row : rows) {
        switch (row.kind) {
        case RowKind::Title:
            row.height = line + S(14); // on the header plate
            break;
        case RowKind::Slider:
        case RowKind::Timeline:
        case RowKind::Buttons:
        case RowKind::RecoverySlider:
        case RowKind::RecoveryButtons:
            row.height = line + S(8);
            break;
        case RowKind::Header:
            row.height = line + S(8); // a heading strip
            break;
        case RowKind::Section:
            row.height = line + S(6);
            break;
        case RowKind::Values:
        case RowKind::Note:
            row.height = line + S(2);
            break;
        case RowKind::Gap:
            row.height = S(6);
            break;
        }

        total += row.height;

        if (row.kind == RowKind::Title || row.kind == RowKind::Note ||
            row.kind == RowKind::Section) {
            const int w = textWidth(dc, row.label);
            titleW = w > titleW ? w : titleW;
        } else if (
            row.kind == RowKind::Slider || row.kind == RowKind::Timeline ||
            row.kind == RowKind::Buttons
        ) {
            // The widest label any of the three can show, so the panel does not
            // change width as the time ticks over.
            const int w = textWidth(dc, L"0:00:00 \x2192 0:00:00") + S(D_LABEL_PAD) + S(D_SLIDER_W);
            titleW = w > titleW ? w : titleW;
        } else if (row.kind == RowKind::RecoverySlider || row.kind == RowKind::RecoveryButtons) {
            const int w =
                textWidth(dc, L"Recover: 000 s before end") + S(D_LABEL_PAD) + S(D_SLIDER_W);
            titleW = w > titleW ? w : titleW;
        } else if (!row.label.empty()) {
            const int w = textWidth(dc, row.label);
            labelW = w > labelW ? w : labelW;
        }

        for (int p = 0; p < s_columns; ++p) {
            if (!row.cells[p].empty()) {
                const int w = textWidth(dc, row.cells[p]) + S(D_CELL_PAD);
                valueW = w > valueW ? w : valueW;
            }
        }
    }

    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    s_labelColW = labelW + S(D_LABEL_PAD);
    s_valueColW = valueW;
    // Widen the value columns if a title or the slider needs more room.
    const int body = s_labelColW + s_columns * s_valueColW;

    if (titleW > body && s_columns > 0) {
        s_valueColW += (titleW - body + s_columns - 1) / s_columns;
    } else if (titleW > body) {
        s_labelColW = titleW;
    }

    return total;
}

// Rebuilds the rows and, when the size changed, the panel quad. Called with the
// lock held.
static void relayout() {
    std::vector<Row> rows = buildRows();
    s_columns = s_playerCount;
    int renderW = 1024, renderH = 768;
    d3dBackbufferSize(renderW, renderH);
    int scale = overlayScalePercent();
    int panelW = 0, panelH = 0;

    for (int pass = 0; pass < 3; ++pass) {
        const int contentH = measure(rows, scale);
        panelW = 2 * margin() + s_labelColW + s_columns * s_valueColW;
        panelH = 2 * margin() + contentH;
        const int availW = renderW - 2 * S(D_SCREEN_GAP);
        const int availH = renderH - HUD_TOP_PX - HUD_BOTTOM_PX - 2 * S(D_SCREEN_GAP);

        if (panelW <= availW && panelH <= availH) {
            break;
        }

        const int byH = scale * availH / (panelH > 0 ? panelH : 1);
        const int byW = scale * availW / (panelW > 0 ? panelW : 1);
        int fit = byH < byW ? byH : byW;
        fit = fit < 40 ? 40 : fit;

        if (fit >= scale) {
            break;
        }

        scale = fit;
    }

    s_rows.swap(rows);
    // Top-right under the resource bar, so the battlefield in the middle and
    // the stock HUD both stay visible.
    const int x = renderW - panelW - S(D_SCREEN_GAP);
    const int y = HUD_TOP_PX + S(D_SCREEN_GAP);

    if (!s_layoutReady || x != s_panel.x || y != s_panel.y || panelW != s_panel.w ||
        panelH != s_panel.h) {
        ObserverFpScope fp; // the quad is float; see the file comment
        overlayPanelSetBounds(s_panel, x < 0 ? 0 : x, y, panelW, panelH);
    }

    s_layoutReady = true;
    overlayPanelMarkDirty(s_panel);
}

// ── Frame tick (game thread) ────────────────────────────────────────────────

static void resetTallies() {
    resetUnitCounts();
    resetKillCounts();
    s_playerCount = 0;
}

// Read by the loop-site detour on every frame. Not static: GAS names it.
// A nonzero override replaces the pacer's update count for the frame
// (World+0xce30c); pause wins over it.
extern "C" {
volatile uint32_t g_viewerSimPaused = 0;
volatile uint32_t g_viewerUpdateOverride = 0;
uintptr_t g_viewerLoopResume = 0;
uintptr_t g_viewerLoopSkip = 0;
}

__declspec(naked) static void loopSiteHook() {
    __asm__ volatile("cmpl $0, _g_viewerSimPaused\n\t"
                     "jne 1f\n\t"
                     "cmpl $0, _g_viewerUpdateOverride\n\t"
                     "je 2f\n\t"
                     "pushl %eax\n\t"
                     "movl _g_viewerUpdateOverride, %eax\n\t"
                     "movl %eax, 0xce30c(%esi)\n\t"
                     "popl %eax\n\t"
                     "2:\n\t"
                     "cmpl %edi, 0xce30c(%esi)\n\t" // stock; jbe at resume
                     "jmp *_g_viewerLoopResume\n\t"
                     "1:\n\t"
                     "jmp *_g_viewerLoopSkip\n\t");
}

// Pauses by skipping whole simulation updates; see LOOP_SITE_RVA. Also holds
// the stock pause flag clear while playback is armed.
static void applyPause(uintptr_t base, bool want) {
    volatile uint8_t *flag = reinterpret_cast<volatile uint8_t *>(base + PAUSE_FLAG_RVA);

    if (*flag == 1) {
        *flag = 0;
    }

    want = want && s_loopHooked;
    g_viewerSimPaused = want ? 1 : 0;
    s_paused = want;
}

static void releasePause() {
    g_viewerSimPaused = 0;
    g_viewerUpdateOverride = 0;
    s_paused = false;
}

// Everything the viewer changed, put back once when the playback ends.
static void leavePlayback(uintptr_t base) {
    InterlockedExchange(&s_visible, 0);
    InterlockedExchange(&s_toggleRequest, 0);
    InterlockedExchange(&s_pauseToggle, 0);
    InterlockedExchange(&s_speedRequest, -1);
    InterlockedExchange(&s_menuOpen, 0);
    s_dragging = false;
    s_draggingRecovery = false;
    s_userPaused = false;
    InterlockedExchange(&s_ended, 0);
    s_endedShown = false;
    releasePause();

    if (s_haveSavedSpeed) {
        *reinterpret_cast<volatile uint32_t *>(base + TICK_RATE_RVA) = s_savedSpeed;
        s_haveSavedSpeed = false;
    }
}

static void viewerTick() {
    const uintptr_t base = exeBase();

    if (!spectatorGuardActive()) {
        if (s_haveSavedSpeed || s_visible || s_paused) {
            leavePlayback(base);
        }

        return;
    }

    if (!s_haveSavedSpeed) {
        s_savedSpeed = load32(base + TICK_RATE_RVA);
        s_haveSavedSpeed = true;
    }

    // Leaving the match from the in-game menu: drop any viewer pause. The
    // replay session ends the playback itself, which releases the guard.
    if (!replayInGame()) {
        releasePause();
        return;
    }

    // The ESC menu is a Dragonfly popup. While it is up the replay pauses and
    // the guard lets mouse clicks through so its buttons work.
    const bool menuOpen = replayScreenPopupOn();
    InterlockedExchange(&s_menuOpen, menuOpen ? 1 : 0);
    bool pauseChanged = false;
    uint32_t seekTarget = 0;
    const bool seeking = replaySeekerActive(&seekTarget);

    // P during a skip stops it where it is and pauses there.
    if (InterlockedExchange(&s_pauseToggle, 0)) {
        if (seeking) {
            replaySeekerCancel();
            s_userPaused = true;
        } else {
            s_userPaused = !s_userPaused;
        }

        pauseChanged = true;
    }

    if (InterlockedExchange(&s_stopRequest, 0) && seeking) {
        replaySeekerCancel();
    }

    // A seek runs through the viewer's own pause, and leaves it as it was. The
    // end hold gives way only to a rewind, the one seek that can start there.
    const bool wasPaused = s_paused;
    applyPause(base, (s_userPaused && !seeking) || menuOpen || (s_ended && !seeking));
    pauseChanged = pauseChanged || wasPaused != s_paused;

    const uint32_t epoch = replayPlayerPlaybackEpoch();

    if (epoch) {
        // A new playback in this process starts its tallies from zero; spawns
        // replayed by the checkpoint load are not recruits. A playback resumed
        // from a keyframe is not new: the keyframe put its tallies back.
        const uint32_t generation = replayPlayerGeneration();

        if (generation != s_lastGeneration) {
            s_lastGeneration = generation;
            EnterCriticalSection(&s_lock);
            resetTallies();
            LeaveCriticalSection(&s_lock);
        }

        replayPlayerPlaybackJob(&s_jobNow);
    }

    if (!replaySessionTimeline(&s_endJob, &s_msPerJob)) {
        s_endJob = 0;
        s_msPerJob = 0;
    }

    const LONG skipSeconds = InterlockedExchange(&s_skipSeconds, 0);
    const LONG seekToJob = InterlockedExchange(&s_seekToJob, -1);

    // A skip adds to a running seek's target rather than to where the playback
    // is now, so pressing the key three times goes three minutes, either way.
    if (skipSeconds != 0 && s_msPerJob) {
        const uint32_t from = seeking ? seekTarget : s_jobNow;
        int64_t target = (int64_t)from + (int64_t)skipSeconds * 1000 / (int64_t)s_msPerJob;

        if (target < 0) {
            target = 0;
        }

        replaySeekerRequest((uint32_t)target);
    }

    if (seekToJob >= 0) {
        replaySeekerRequest((uint32_t)seekToJob);
    }

    bool force = pauseChanged || seeking != s_seeking;
    s_seeking = seeking;
    s_seekTarget = seekTarget;

    if (s_ended && !s_endedShown) {
        s_endedShown = true;
        InterlockedExchange(&s_visible, 1);
        force = true;
    }

    if (InterlockedExchange(&s_refresh, 0)) {
        force = true;
    }

    if (InterlockedExchange(&s_toggleRequest, 0)) {
        InterlockedExchange(&s_visible, s_visible ? 0 : 1);
        force = true;
    }

    const LONG request = InterlockedExchange(&s_speedRequest, -1);

    if (request > 0) {
        *reinterpret_cast<volatile uint32_t *>(base + TICK_RATE_RVA) = (uint32_t)request;
        force = true;
    }

    InterlockedExchange(&s_speed, (LONG)load32(base + TICK_RATE_RVA));

    if (!s_visible) {
        return;
    }

    const DWORD now = GetTickCount();

    if (!force && now - s_lastPoll < POLL_MS) {
        return;
    }

    s_lastPoll = now;
    EnterCriticalSection(&s_lock);
    pollPlayers(base);
    relayout();
    LeaveCriticalSection(&s_lock);
}

// ── Painting (render thread) ────────────────────────────────────────────────

// Position of `job` on a track from `left` to `right`.
static int trackX(uint32_t job, int left, int right) {
    if (!s_endJob) {
        return left;
    }

    if (job > s_endJob) {
        job = s_endJob;
    }

    return left + (int)((int64_t)(right - left) * job / s_endJob);
}

// Played part filled; a running skip's target marked. Clicking ahead of the
// current position skips there.
static void paintTimeline(HDC dc, int y, int height) {
    const int left = s_panel.w - margin() - S(D_SLIDER_W);
    const int right = s_panel.w - margin();
    overlaySkinSliderProgress(dc, left, y, right, y + height, trackX(s_jobNow, left, right));

    if (s_seeking) {
        const int x = trackX(s_seekTarget, left, right);
        overlayPanelFill(
            dc, x - S(D_MARKER_W) / 2, y + S(2), x + S(D_MARKER_W) - S(D_MARKER_W) / 2,
            y + height - S(2), CLR_KEY
        );
    }

    s_timeL = left;
    s_timeR = right;
    s_timeT = y;
    s_timeB = y + height;
}

// One row of seek buttons in the slider's column. Stop only while seeking; the
// skip-ahead ones not once the recording has ended; the jump-back ones once
// there is something to go back to.
static bool skipButtonEnabled(const SkipButton &b) {
    if (b.action == SKIP_STOP) {
        return s_seeking;
    }

    if (b.action == SKIP_BY && b.seconds > 0) {
        return !s_ended;
    }

    return s_jobNow > 0 || s_seeking;
}

static void paintButtons(HDC dc, int y, int height, int group) {
    const int left = s_panel.w - margin() - S(D_SLIDER_W);
    const int gap = S(D_BUTTON_GAP);
    const int width = (S(D_SLIDER_W) - gap * (SKIP_PER_ROW - 1)) / SKIP_PER_ROW;
    int column = 0;

    for (int b = 0; b < SKIP_BUTTON_COUNT; ++b) {
        if (SKIP_BUTTONS[b].row != group) {
            continue;
        }

        RECT r;
        r.left = left + column * (width + gap);
        r.right = r.left + width;
        r.top = y + S(2);
        r.bottom = y + height - S(2);
        ++column;

        OverlaySkinButton state = SKIN_BUTTON_DISABLED;
        COLORREF ink = THEME_MUTED;

        if (skipButtonEnabled(SKIP_BUTTONS[b])) {
            state = SKIN_BUTTON_NORMAL;
            ink = THEME_TEXT;
        }

        overlaySkinButton(dc, r.left, r.top, r.right, r.bottom, state);
        overlayPanelDrawTextW(
            dc, SKIP_BUTTONS[b].label, -1, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
            ink
        );
        s_buttons[b] = r;
    }
}

// The speed slider: the settings screen's groove and gold handle.
static void paintSpeed(HDC dc, int y, int height) {
    const int left = s_panel.w - margin() - S(D_SLIDER_W);
    const int right = s_panel.w - margin();
    int speed = s_speed;

    if (speed < SPEED_MIN) {
        speed = SPEED_MIN;
    }

    if (speed > SPEED_MAX) {
        speed = SPEED_MAX;
    }

    const int thumb = left + (right - left) * (speed - SPEED_MIN) / (SPEED_MAX - SPEED_MIN);
    const int half = height * 3 / 5;

    overlaySkinSliderTrack(dc, left, y, right, y + height);
    overlaySkinSliderThumb(dc, thumb - half, y, thumb + half, y + height);
    s_sliderL = left;
    s_sliderR = right;
    s_sliderT = y;
    s_sliderB = y + height;
}

static void paintRecoverySlider(HDC dc, int y, int height) {
    const int left = s_panel.w - margin() - S(D_SLIDER_W);
    const int right = s_panel.w - margin();
    const int thumb = left + (right - left) * recoveryReplaySeconds() / RECOVERY_SECONDS_MAX;
    const int half = height * 3 / 5;

    overlaySkinSliderTrack(dc, left, y, right, y + height);
    overlaySkinSliderThumb(dc, thumb - half, y, thumb + half, y + height);
    s_recoverySlider = {left, y, right, y + height};
}

static void paintRecoveryButtons(HDC dc, int y, int height) {
    static const wchar_t *LABELS[] = {L"Skip to end, save", L"Save here"};
    const int left = s_panel.w - margin() - S(D_SLIDER_W);
    const int gap = S(D_BUTTON_GAP);
    const int width = (S(D_SLIDER_W) - gap) / 2;
    const bool ready = !recoveryReplayRunning();

    for (int b = 0; b < 2; ++b) {
        RECT r = {left + b * (width + gap), y + S(2), 0, y + height - S(2)};
        r.right = r.left + width;
        overlaySkinButton(
            dc, r.left, r.top, r.right, r.bottom, ready ? SKIN_BUTTON_NORMAL : SKIN_BUTTON_DISABLED
        );
        overlayPanelDrawTextW(
            dc, LABELS[b], -1, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
            ready ? THEME_TEXT : THEME_MUTED
        );
        s_recoveryButtons[b] = r;
    }
}

// Heading rows sit on the load/save list's column strip and the title on the
// menu header plate, as in the endgame statistics.
static void paintRowBackground(HDC dc, const Row &row, int y) {
    const int m = margin();

    if (row.kind == RowKind::Title) {
        overlaySkinTitlePlate(dc, m, y, s_panel.w - m, y + row.height - S(4), s_scale);
        return;
    }

    if (row.kind == RowKind::Header || row.kind == RowKind::Section) {
        overlaySkinHeaderBar(dc, m, y, s_panel.w - m, y + row.height - S(2));
    }
}

static void paint(HDC dc) {
    overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_HUD, s_scale);
    SelectObject(dc, overlayPanelFont(FONT_POINTS, false, s_scale));
    SetBkMode(dc, TRANSPARENT);
    const int m = margin();
    int y = m;

    for (const Row &row : s_rows) {
        paintRowBackground(dc, row, y);

        // Text on a strip or plate is pushed down to sit in its middle.
        int textY = y;

        if (row.kind == RowKind::Header || row.kind == RowKind::Section) {
            textY = y + S(3);
        }

        if (row.kind == RowKind::Title) {
            RECT rc = {m, y, s_panel.w - m, y + row.height - S(4)};
            overlayPanelDrawTextW(
                dc, row.label.c_str(), (int)row.label.size(), rc,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, THEME_TITLE
            );
        } else if (!row.label.empty()) {
            int labelX = m;

            if (row.kind == RowKind::Section) {
                labelX = m + S(6);
            }

            overlayPanelTextW(
                dc, labelX, textY, row.label.c_str(), (int)row.label.size(), row.labelColor
            );
        }

        if (row.kind == RowKind::Slider) {
            paintSpeed(dc, y, row.height);
        }

        if (row.kind == RowKind::Timeline) {
            paintTimeline(dc, y, row.height);
        }

        if (row.kind == RowKind::Buttons) {
            paintButtons(dc, y, row.height, row.group);
        }

        if (row.kind == RowKind::RecoverySlider) {
            paintRecoverySlider(dc, y, row.height);
        }

        if (row.kind == RowKind::RecoveryButtons) {
            paintRecoveryButtons(dc, y, row.height);
        }

        COLORREF cellColor = row.cellColor;

        if (row.kind == RowKind::Header) {
            cellColor = THEME_HEAD;
        }

        for (int p = 0; p < s_columns; ++p) {
            if (row.cells[p].empty()) {
                continue;
            }

            RECT cell;
            cell.left = m + s_labelColW + p * s_valueColW;
            cell.right = cell.left + s_valueColW - S(D_CELL_PAD) / 2;
            cell.top = textY;
            cell.bottom = y + row.height;
            overlayPanelDrawTextW(
                dc, row.cells[p].c_str(), (int)row.cells[p].size(), cell,
                DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX, cellColor
            );
        }

        y += row.height;
    }
}

static void viewerRender(IDirect3DDevice9 *device) {
    if (!s_visible || !spectatorGuardActive()) {
        return;
    }

    EnterCriticalSection(&s_lock);

    if (s_layoutReady) {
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

    LeaveCriticalSection(&s_lock);
}

// ── Input (window procedure, via the spectator guard) ───────────────────────

static void speedFromPanelX(int lx) {
    const int span = s_sliderR - s_sliderL;

    if (span <= 0) {
        return;
    }

    const int offset = lx < s_sliderL ? 0 : lx > s_sliderR ? span : lx - s_sliderL;
    replayViewerRequestSpeed((uint32_t)(SPEED_MIN + offset * (SPEED_MAX - SPEED_MIN) / span));
}

// A click on the timeline skips to that point (ahead of the current one only;
// the seeker ignores the rest); a click on a button adds its time or stops.
static void skipFromPanelPoint(int lx, int ly) {
    if (ly >= s_timeT && ly < s_timeB && lx >= s_timeL && lx <= s_timeR && s_timeR > s_timeL &&
        s_endJob) {
        const int64_t job = (int64_t)s_endJob * (lx - s_timeL) / (s_timeR - s_timeL);
        InterlockedExchange(&s_seekToJob, (LONG)job);
        return;
    }

    POINT pt = {lx, ly};

    for (int b = 0; b < SKIP_BUTTON_COUNT; ++b) {
        if (!PtInRect(&s_buttons[b], pt)) {
            continue;
        }

        switch (SKIP_BUTTONS[b].action) {
        case SKIP_STOP:
            InterlockedExchange(&s_stopRequest, 1);
            break;
        case SKIP_TO_START:
            InterlockedExchange(&s_seekToJob, 0);
            break;
        case SKIP_BY:
            InterlockedExchangeAdd(&s_skipSeconds, SKIP_BUTTONS[b].seconds);
            break;
        }

        return;
    }
}

// The slack is the handle's half-width (paintSpeed), so all of a handle drawn
// past either end of the groove still takes the click.
static bool onSlider(int lx, int ly) {
    const int slack = (s_sliderB - s_sliderT) * 3 / 5;
    return ly >= s_sliderT && ly < s_sliderB && lx >= s_sliderL - slack && lx <= s_sliderR + slack;
}

static void recoverySecondsFromPanelX(int lx) {
    const int span = s_recoverySlider.right - s_recoverySlider.left;

    if (span > 0) {
        recoveryReplaySetSeconds((lx - (int)s_recoverySlider.left) * RECOVERY_SECONDS_MAX / span);
        InterlockedExchange(&s_refresh, 1);
    }
}

static void recoveryFromPanelPoint(int lx, int ly) {
    const POINT pt = {lx, ly};
    RECT slider = s_recoverySlider;
    InflateRect(&slider, (slider.bottom - slider.top) * 3 / 5, 0); // the handle's half-width

    if (PtInRect(&slider, pt)) {
        s_draggingRecovery = true;
        recoverySecondsFromPanelX(lx);
    } else if (PtInRect(&s_recoveryButtons[0], pt)) {
        recoveryReplayRequest(RECOVERY_SAVE_NEAR_END);
    } else if (PtInRect(&s_recoveryButtons[1], pt)) {
        recoveryReplayRequest(RECOVERY_SAVE_HERE);
    }
}

bool replayViewerHandleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (hotkeyMatchesKeyDown(s_toggle, (int)wparam)) {
            if (!(lparam & (1 << 30))) { // ignore auto-repeat
                replayViewerRequestToggle();
            }

            return true;
        }

        if (hotkeyMatchesKeyDown(s_pauseKey, (int)wparam)) {
            if (!(lparam & (1 << 30))) {
                InterlockedExchange(&s_pauseToggle, 1);
            }

            return true;
        }

        if (hotkeyMatchesKeyDown(s_skipKey, (int)wparam)) {
            if (!(lparam & (1 << 30))) {
                InterlockedExchangeAdd(&s_skipSeconds, SKIP_KEY_SECONDS);
            }

            return true;
        }

        if (hotkeyMatchesKeyDown(s_skipBackKey, (int)wparam)) {
            if (!(lparam & (1 << 30))) {
                InterlockedExchangeAdd(&s_skipSeconds, -SKIP_KEY_SECONDS);
            }

            return true;
        }

        return false;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        return (hotkeyIsBound(s_toggle) && wparam == (WPARAM)s_toggle.vk) ||
               (hotkeyIsBound(s_skipKey) && wparam == (WPARAM)s_skipKey.vk) ||
               (hotkeyIsBound(s_skipBackKey) && wparam == (WPARAM)s_skipBackKey.vk) ||
               (hotkeyIsBound(s_pauseKey) && wparam == (WPARAM)s_pauseKey.vk);
    default:
        break;
    }

    if (!s_visible || !s_layoutReady) {
        return false;
    }

    int lx = 0, ly = 0;

    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const bool inside = overlayPanelMapPoint(
            s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), lx, ly
        );

        if (inside && onSlider(lx, ly)) {
            s_dragging = true;
            speedFromPanelX(lx);
        }

        if (inside) {
            skipFromPanelPoint(lx, ly);
            recoveryFromPanelPoint(lx, ly);
        }

        return inside;
    }
    case WM_MOUSEMOVE:
        if (s_dragging || s_draggingRecovery) {
            if (!(wparam & MK_LBUTTON)) {
                s_dragging = s_draggingRecovery = false;
                return false;
            }

            overlayPanelMapPoint(
                s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), lx, ly
            );

            if (s_dragging) {
                speedFromPanelX(lx);
            } else {
                recoverySecondsFromPanelX(lx);
            }

            return true;
        }

        return false;
    case WM_LBUTTONUP:
        if (s_dragging || s_draggingRecovery) {
            s_dragging = s_draggingRecovery = false;
            return true;
        }

        return overlayPanelMapPoint(
            s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), lx, ly
        );
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        return overlayPanelMapPoint(
            s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), lx, ly
        );
    case WM_MOUSEWHEEL: {
        POINT pt = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
        ScreenToClient(hwnd, &pt);

        if (!overlayPanelMapPoint(s_panel, hwnd, pt.x, pt.y, lx, ly)) {
            return false;
        }

        const int notches = GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA;
        replayViewerRequestSpeed((uint32_t)(s_speed + notches * SPEED_STEP));
        return true;
    }
    default:
        return false;
    }
}

bool replayViewerMenuOpen() { return s_menuOpen != 0; }

void replayViewerSetEnded(bool ended) { InterlockedExchange(&s_ended, ended ? 1 : 0); }

bool replayViewerEnded() { return s_ended != 0; }

void replayViewerSetReplayName(const wchar_t *name) {
    size_t i = 0;

    for (; name && name[i] && i + 1 < sizeof(s_replayName) / sizeof(s_replayName[0]); ++i) {
        s_replayName[i] = name[i];
    }

    s_replayName[i] = 0;
}

void replayViewerRequestToggle() { InterlockedExchange(&s_toggleRequest, 1); }

bool replayViewerSetUpdateOverride(uint32_t updates) {
    if (!s_loopHooked || (updates && !spectatorGuardActive())) {
        g_viewerUpdateOverride = 0;
        return false;
    }

    g_viewerUpdateOverride = updates;
    return true;
}

bool replayViewerLiveHold(bool on) {
    if (!s_loopHooked || (on && spectatorGuardActive())) {
        return false;
    }

    g_viewerSimPaused = on ? 1 : 0;
    return true;
}

void replayViewerRequestSpeed(uint32_t speed) {
    InterlockedExchange(&s_speedRequest, (LONG)clampSpeed((int)speed));
}

static void installLoopSiteHook() {
    const uintptr_t base = exeBase();
    uint8_t *site = (uint8_t *)(base + LOOP_SITE_RVA);

    if (memcmp(site, LOOP_SITE_STOCK, sizeof(LOOP_SITE_STOCK)) != 0) {
        return; // unknown build: P and the menu then do not pause
    }

    DWORD old = 0;

    if (!VirtualProtect(site, sizeof(LOOP_SITE_STOCK), PAGE_EXECUTE_READWRITE, &old)) {
        return;
    }

    g_viewerLoopResume = (uintptr_t)site + sizeof(LOOP_SITE_STOCK);
    g_viewerLoopSkip = base + LOOP_SKIP_RVA;
    const int32_t rel = (int32_t)((uintptr_t)&loopSiteHook - (uintptr_t)site - 5);
    site[0] = 0xe9;
    memcpy(site + 1, &rel, 4);
    site[5] = 0x90;
    VirtualProtect(site, sizeof(LOOP_SITE_STOCK), old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, sizeof(LOOP_SITE_STOCK));
    s_loopHooked = true;
}

Hotkey replayViewerBinding() { return s_toggle; }

Hotkey replayViewerPauseBinding() { return s_pauseKey; }

void replayViewerSetPauseBinding(const Hotkey &hk) { s_pauseKey = hk; }

Hotkey replayViewerSkipBinding() { return s_skipKey; }

void replayViewerSetSkipBinding(const Hotkey &hk) { s_skipKey = hk; }

Hotkey replayViewerSkipBackBinding() { return s_skipBackKey; }

void replayViewerSetSkipBackBinding(const Hotkey &hk) { s_skipBackKey = hk; }

void replayViewerSetBinding(const Hotkey &hk) { s_toggle = hk; }

bool replayViewerInstalled() { return true; }

void installReplayViewer() {
    s_toggle = hotkeyLoad("hotkeys", "ReplayPanel", s_toggle);
    s_pauseKey = hotkeyLoad("hotkeys", "ReplayPause", s_pauseKey);
    s_skipKey = hotkeyLoad("hotkeys", "ReplaySkip", s_skipKey);
    s_skipBackKey = hotkeyLoad("hotkeys", "ReplaySkipBack", s_skipBackKey);
    installLoopSiteHook();
    InitializeCriticalSection(&s_lock);
    overlayPanelInit(s_panel, 0, 0, 1, 1); // real bounds are set on first show
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);
    registerFrameTick(viewerTick);
    registerD3DRender(viewerRender);
}
