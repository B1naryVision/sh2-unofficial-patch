#include "resyncProbe.h"

#ifndef DEBUG

void installResyncProbe() {}

#else

#include "../core/chatCommand.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/hotkey.h"
#include "../core/maintChannel.h"
#include "../core/observerContext.h"
#include "../core/screens.h"
#include "../patches/endgameStats/gameOffsets.h"
#include "../patches/matchRules.h"
#include "replayCommon.h"
#include "replayPlayer.h"
#include "replayTrace.h"
#include "replayViewer.h"
#include "spectatorGuard.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <windows.h>

static const int KEY_PROBE = VK_F6;

// Jobs run about 135 ms each in multiplayer, so the save comes about a second
// after the line and the load about 16 s after the save: the rewind is visible.
static const uint16_t SAVE_DELAY_JOBS = 8;
static const uint16_t LOAD_DELAY_JOBS = 120;
static const uint16_t PRINT_AFTER_JOBS = 900;
static const uint32_t HOLD_SECONDS = 10;
static const uint32_t HOLD_REPORT_MS = 1000;
static const uint32_t HEARTBEAT_MS = 2000;
static const uint32_t WATCH_AFTER_MS = 180000;
static const uint32_t POST_TIMEOUT_MS = 30000;
static const uint32_t OUT_OF_GAME_ABORT_MS = 5000;

static const uintptr_t GAME_PTR_RVA = 0x6e8bcc;
static const uintptr_t ITER0_CURSOR_OFF = 0x40078;
static const uintptr_t ITER1_CURSOR_OFF = 0x40080;
static const uintptr_t WORLD_TICK_RVA = 0x6e8bd4;
static const uintptr_t UPDATE_COUNT_RVA = 0xe464dc; // World+0xce30c
static const uintptr_t NET_MGR_RVA = 0x17e6a30;
static const uintptr_t NET_JOB_PHASE_OFF = 0x4;
static const uintptr_t NET_TICK_OFF = 0x6;
static const uintptr_t NET_DESYNC_FLAG_OFF = 0x9;

// World::LoadGame's copy of the 21-byte state announcement that SaveGame makes at
// RVA 0x2a37d: `push eax(6); mov ecx,0xa892a8; mov [0xa892b0],eax;
// mov [0xa892ac],eax; call 0x40c2a0`, after `mov eax,6` at 0x2acf1.
static const uintptr_t LOAD_STATE_RVA = 0x2acf6;
static const uintptr_t LOAD_STATE_MOV_RVA = 0x2acf1;
static const uintptr_t STATE_CALLEE_RVA = 0xc2a0;
static const size_t LOAD_STATE_LEN = 21;
static const uint8_t LOAD_STATE_MOV[] = {0xb8, 0x06, 0x00, 0x00, 0x00};

static const wchar_t LINE_PREFIX[] = L"[sh2up-lp:";
static const int LINE_PREFIX_LEN = 10;

enum ProbePhase : uint32_t {
    PHASE_IDLE = 0,
    PHASE_POSTING = 1, // our line waits for the chat input to be free
    PHASE_POSTED = 2, // waiting for the line to execute
    PHASE_ARMED = 3, // waiting for the save job
    PHASE_SAVE_READY = 4, // stopped at the save job; the next frame tick saves
    PHASE_WAIT_LOAD = 5, // waiting for the load job
    PHASE_LOAD_READY = 6, // stopped at the load job; the next frame tick holds
    PHASE_HOLDING = 7, // simulation held until the hold time is over
    PHASE_AFTER = 8, // loaded; watching the session
};

struct JobPrint {
    uint16_t tick;
    uint16_t phase;
    uint32_t hash;
    uint32_t iter0;
    uint32_t worldTick;
    uint32_t jobPhase;
};

static FILE *s_log = nullptr;
static uintptr_t s_base = 0;
static int64_t s_qpcFreq = 0;

static volatile ProbePhase s_phase = PHASE_IDLE;
static uint32_t s_holdSeconds = 0;
static uint32_t s_loadMode = 2; // 2 = announcement NOPed, 0 = stock
static uint16_t s_armTick = 0;
static uint16_t s_saveTick = 0;
static uint16_t s_loadTick = 0;
static uint16_t s_stoppedTick = 0;
static uint16_t s_printUntil = 0;
static bool s_printing = false;
static bool s_armLogPending = false;
static bool s_armedLocally = false;
static bool s_triggeredHere = false; // F6 was pressed on this client
static uint32_t s_armSender = 0;
static uint32_t s_triggerMs = 0;
static uint32_t s_postedMs = 0;
static uint32_t s_holdStartMs = 0;
static uint32_t s_lastHoldReportMs = 0;
static uint32_t s_loadMs = 0;
static uint32_t s_lastHeartbeatMs = 0;
static uint32_t s_outOfGameSinceMs = 0;
static bool s_draftWaitLogged = false;
static wchar_t s_savePath[MAX_PATH] = L"";

static const uint32_t RING_SIZE = 4096;
static JobPrint s_ring[RING_SIZE];
static uint32_t s_ringWrite = 0;
static uint32_t s_ringRead = 0;

// ── Plain reads ─────────────────────────────────────────────────────────────

static int64_t qpcNow() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static int64_t qpcMicros(int64_t delta) { return delta * 1000000 / s_qpcFreq; }

static uintptr_t gameObject() { return *(const volatile uintptr_t *)(s_base + GAME_PTR_RVA); }

static uint32_t readCursor(uintptr_t off) {
    const uintptr_t game = gameObject();

    if (!game) {
        return 0xffffffffu;
    }

    return *(const volatile uint16_t *)(game + off);
}

static void writeCursor(uintptr_t off, uint32_t value) {
    const uintptr_t game = gameObject();

    if (game && value <= 0xffff) {
        *(volatile uint16_t *)(game + off) = (uint16_t)value;
    }
}

static uint16_t netTick() {
    return *(const volatile uint16_t *)(s_base + NET_MGR_RVA + NET_TICK_OFF);
}

static uint32_t netJobPhase() {
    return *(const volatile uint8_t *)(s_base + NET_MGR_RVA + NET_JOB_PHASE_OFF);
}

static uint32_t desyncFlag() {
    return *(const volatile uint8_t *)(s_base + NET_MGR_RVA + NET_DESYNC_FLAG_OFF);
}

static uint32_t worldTick() { return *(const volatile uint32_t *)(s_base + WORLD_TICK_RVA); }

// The protocol's own modulo-0x10000 distance: `tick` is at or past `target`.
static bool reached(uint16_t tick, uint16_t target) { return (uint16_t)(tick - target) < 0x8000; }

static uint32_t fnv(uint32_t h, uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        h = (h ^ ((v >> (i * 8)) & 0xff)) * 16777619u;
    }

    return h;
}

static const uintptr_t PRINT_FIELDS[] = {
    OFF_COLOR, OFF_HONOR,      OFF_TROOPS,    OFF_SIEGE,          OFF_CASTLE,
    OFF_GOLD,  OFF_POPULARITY, OFF_INC_TRADE, OFF_INC_TAX_CASTLE, OFF_INC_TAX_ESTATES,
};

// The seek probe's player-state fingerprint, so the two probes' lines compare.
static uint32_t playerHash() {
    const uintptr_t *table = playerTable(s_base);
    uint32_t h = 2166136261u;

    for (int slot = 0; slot < PLAYER_TABLE_SLOTS; ++slot) {
        const uintptr_t p = table[slot];

        if (!p) {
            continue;
        }

        h = fnv(h, (uint32_t)slot);

        for (uintptr_t off : PRINT_FIELDS) {
            h = fnv(h, *(const volatile uint32_t *)(p + off));
        }

        for (int k = 0; k < 8; ++k) {
            h = fnv(h, *(const volatile uint32_t *)(p + OFF_HON_BASE + 4 * k));
        }
    }

    return h;
}

// ── Log ─────────────────────────────────────────────────────────────────────

static void logLine(const char *fmt, ...) {
    if (!s_log) {
        return;
    }

    va_list ap;
    va_start(ap, fmt);
    vfprintf(s_log, fmt, ap);
    va_end(ap);
    fputc('\n', s_log);
    fflush(s_log);
}

static const char *utf8(const wchar_t *text) {
    static char buf[MAX_PATH * 3];

    if (!text || !WideCharToMultiByte(CP_UTF8, 0, text, -1, buf, (int)sizeof(buf), NULL, NULL)) {
        return "?";
    }

    return buf;
}

static void openLog() {
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);

    if (!n || n >= MAX_PATH) {
        return;
    }

    char *slash = strrchr(path, '\\');

    if (!slash || (slash - path) + sizeof("\\resync_probe.txt") > MAX_PATH) {
        return;
    }

    strcpy(slash + 1, "resync_probe.txt");
    s_log = fopen(path, "a");
    SYSTEMTIME st;
    GetLocalTime(&st);
    logLine(
        "# resync probe session %04u-%02u-%02u %02u:%02u:%02u steam=%llu", st.wYear, st.wMonth,
        st.wDay, st.wHour, st.wMinute, st.wSecond, (unsigned long long)maintLocalSteamId()
    );
}

static uint32_t sinceTrigger() { return GetTickCount() - s_triggerMs; }

static int peerCount() {
    MaintPeer peers[8];
    return maintPeers(peers, 8);
}

static void logPeers() {
    MaintPeer peers[8];
    const int n = maintPeers(peers, 8);
    logLine("PEERS local=%llu count=%d", (unsigned long long)maintLocalSteamId(), n);

    for (int i = 0; i < n; ++i) {
        logLine("  peer %llu %s", (unsigned long long)peers[i].steamId, utf8(peers[i].name));
    }
}

static void logState(const char *tag) {
    MatchRulesState rules;
    matchRulesCapture(&rules);
    logLine(
        "%s t+%ums tick=%u jobPhase=%u worldTick=%u iter0=%u iter1=%u hash=%08x net=%d peers=%d "
        "desync=%u ingame=%d gamescreen=%d popup=%d queued=%u placements=%u rules=0x%x "
        "committed=%d",
        tag, sinceTrigger(), netTick(), netJobPhase(), worldTick(), readCursor(ITER0_CURSOR_OFF),
        readCursor(ITER1_CURSOR_OFF), playerHash(), replayTraceSessionIsNetworked() ? 1 : 0,
        peerCount(), desyncFlag(), replayInGame() ? 1 : 0, gameScreenUp() ? 1 : 0,
        replayScreenPopupOn() ? 1 : 0, replayNetQueuedCommands(), replayPendingPlacements(),
        rules.active, rules.committed ? 1 : 0
    );
}

static void drainPrints() {
    if (s_ringWrite - s_ringRead > RING_SIZE) {
        logLine("J lost %u prints", s_ringWrite - s_ringRead - RING_SIZE);
        s_ringRead = s_ringWrite - RING_SIZE;
    }

    while (s_ringRead != s_ringWrite) {
        const JobPrint &e = s_ring[s_ringRead % RING_SIZE];
        logLine(
            "J %u %08x %u %u %u p%u", e.tick, e.hash, e.iter0, e.worldTick, e.jobPhase, e.phase
        );
        ++s_ringRead;
    }
}

// Things that end or change a session, logged the frame they change.
static uint32_t s_prevDesync = 0;
static int s_prevInGame = -1;
static int s_prevGameScreen = -1;
static int s_prevNet = -1;
static int s_prevPeers = -1;

static void watchTransitions() {
    const uint32_t desync = desyncFlag();
    const int inGame = replayInGame() ? 1 : 0;
    const int gameScreen = gameScreenUp() ? 1 : 0;
    const int net = replayTraceSessionIsNetworked() ? 1 : 0;
    const int peers = peerCount();

    if (s_phase != PHASE_IDLE) {
        if (desync != s_prevDesync) {
            logLine(
                "CHANGE t+%ums desync %u->%u tick=%u", sinceTrigger(), s_prevDesync, desync,
                netTick()
            );
        }

        if (inGame != s_prevInGame) {
            logLine("CHANGE t+%ums ingame %d->%d", sinceTrigger(), s_prevInGame, inGame);
        }

        if (gameScreen != s_prevGameScreen) {
            logLine(
                "CHANGE t+%ums gamescreen %d->%d", sinceTrigger(), s_prevGameScreen, gameScreen
            );
        }

        if (net != s_prevNet) {
            logLine("CHANGE t+%ums networked %d->%d", sinceTrigger(), s_prevNet, net);
        }

        if (peers != s_prevPeers) {
            logLine("CHANGE t+%ums peers %d->%d", sinceTrigger(), s_prevPeers, peers);
        }
    }

    s_prevDesync = desync;
    s_prevInGame = inGame;
    s_prevGameScreen = gameScreen;
    s_prevNet = net;
    s_prevPeers = peers;
}

// ── Save file ───────────────────────────────────────────────────────────────

static bool skip(uint32_t *off, uint32_t size, uint32_t bytes) {
    if (bytes > size || *off > size - bytes) {
        return false;
    }

    *off += bytes;
    return true;
}

static bool readU32(const uint8_t *data, uint32_t size, uint32_t *off, uint32_t *out) {
    if (size < 4 || *off > size - 4) {
        return false;
    }

    memcpy(out, data + *off, 4);
    *off += 4;
    return true;
}

// The end of the plain property block (CLAUDE.md, "File Header"): it holds the
// save time, which differs between machines; the zlib streams after it do not.
static bool propertyBlockEnd(const uint8_t *data, uint32_t size, uint32_t *end) {
    uint32_t off = 0;
    uint32_t count = 0;

    if (!readU32(data, size, &off, &count) || count > 64) {
        return false;
    }

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t keyLen = 0;
        uint32_t chars = 0;

        if (!readU32(data, size, &off, &keyLen) || keyLen > 256 || !skip(&off, size, keyLen) ||
            !readU32(data, size, &off, &chars) || chars > 4096 || !skip(&off, size, chars * 2)) {
            return false;
        }
    }

    if (!readU32(data, size, &off, &count) || count > 64) {
        return false;
    }

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t keyLen = 0;

        if (!readU32(data, size, &off, &keyLen) || keyLen > 256 || !skip(&off, size, keyLen) ||
            !skip(&off, size, 4)) {
            return false;
        }
    }

    *end = off;
    return true;
}

static void logSaveFile(const wchar_t *path) {
    FILE *f = _wfopen(path, L"rb");

    if (!f) {
        logLine("SAVEFILE unreadable");
        return;
    }

    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > (64l << 20)) {
        fclose(f);
        logLine("SAVEFILE size=%ld refused", size);
        return;
    }

    uint8_t *data = (uint8_t *)malloc((size_t)size);

    if (!data) {
        fclose(f);
        logLine("SAVEFILE no memory for %ld bytes", size);
        return;
    }

    const size_t got = fread(data, 1, (size_t)size, f);
    fclose(f);
    uint32_t bodyAt = 0;

    if (got != (size_t)size || !propertyBlockEnd(data, (uint32_t)size, &bodyAt)) {
        free(data);
        logLine("SAVEFILE size=%ld header unreadable", size);
        return;
    }

    uint64_t h = 1469598103934665603ull;

    for (long i = bodyAt; i < size; ++i) {
        h = (h ^ data[i]) * 1099511628211ull;
    }

    free(data);
    logLine("SAVEFILE size=%ld body@%u hash=%016llx", size, bodyAt, (unsigned long long)h);
}

static bool savePath(uint16_t tick, wchar_t *out, size_t cap) {
    wchar_t temp[MAX_PATH];
    const DWORD n = GetTempPathW(MAX_PATH, temp);

    if (!n || n >= MAX_PATH) {
        return false;
    }

    wchar_t dir[MAX_PATH];
    _snwprintf(dir, MAX_PATH, L"%lssh2up-resyncprobe", temp);
    dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(dir, NULL);
    _snwprintf(out, cap, L"%ls\\rp-%u.sh2", dir, (unsigned)tick);
    out[cap - 1] = 0;
    return true;
}

// ── Load with the announcement suppressed ───────────────────────────────────

static uint8_t s_loadStateOrig[LOAD_STATE_LEN];

// Opcodes plus the call's resolved target; the three imm32 are relocated.
static bool loadStateSiteMatches() {
    const uint8_t *p = (const uint8_t *)(s_base + LOAD_STATE_RVA);

    if (memcmp(
            (const void *)(s_base + LOAD_STATE_MOV_RVA), LOAD_STATE_MOV, sizeof(LOAD_STATE_MOV)
        ) != 0 ||
        p[0] != 0x50 || p[1] != 0xb9 || p[6] != 0xa3 || p[11] != 0xa3 || p[16] != 0xe8) {
        return false;
    }

    int32_t rel = 0;
    memcpy(&rel, p + 17, 4);
    return (uintptr_t)(p + LOAD_STATE_LEN) + (intptr_t)rel == s_base + STATE_CALLEE_RVA;
}

static bool setLoadStateSuppressed(bool on) {
    uint8_t *p = (uint8_t *)(s_base + LOAD_STATE_RVA);

    if (on && !loadStateSiteMatches()) {
        return false;
    }

    DWORD old = 0;

    if (!VirtualProtect(p, LOAD_STATE_LEN, PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }

    if (on) {
        memcpy(s_loadStateOrig, p, LOAD_STATE_LEN);
        memset(p, 0x90, LOAD_STATE_LEN);
    } else {
        memcpy(p, s_loadStateOrig, LOAD_STATE_LEN);
    }

    FlushInstructionCache(GetCurrentProcess(), p, LOAD_STATE_LEN);
    VirtualProtect(p, LOAD_STATE_LEN, old, &old);
    return true;
}

// ── Lockstep side (game thread, mid-update: float-free, no OS calls) ────────

static void arm(uint16_t tick, uint32_t hold, uint32_t mode) {
    s_holdSeconds = hold;
    s_loadMode = mode;
    s_armTick = tick;
    s_saveTick = (uint16_t)(tick + SAVE_DELAY_JOBS);
    s_loadTick = (uint16_t)(s_saveTick + LOAD_DELAY_JOBS);
    s_printUntil = (uint16_t)(s_loadTick + PRINT_AFTER_JOBS);
    s_printing = true;
    s_armLogPending = true;
    s_phase = PHASE_ARMED;
}

// `[sh2up-lp:<hold seconds>:<load mode>]`, nothing else.
static bool parseLine(const wchar_t *text, int length, uint32_t *hold, uint32_t *mode) {
    if (!text || length < LINE_PREFIX_LEN + 4 || length > LINE_PREFIX_LEN + 6) {
        return false;
    }

    for (int i = 0; i < LINE_PREFIX_LEN; ++i) {
        if (text[i] != LINE_PREFIX[i]) {
            return false;
        }
    }

    int i = LINE_PREFIX_LEN;
    uint32_t value = 0;
    int digits = 0;

    while (i < length && text[i] >= L'0' && text[i] <= L'9' && digits < 3) {
        value = value * 10 + (uint32_t)(text[i] - L'0');
        ++digits;
        ++i;
    }

    if (!digits || i + 3 != length || text[i] != L':' || text[i + 2] != L']') {
        return false;
    }

    if (text[i + 1] != L'0' && text[i + 1] != L'2') {
        return false;
    }

    *hold = value;
    *mode = (uint32_t)(text[i + 1] - L'0');
    return true;
}

static void onChatLine(uint32_t senderPeer, const wchar_t *text, int length) {
    uint32_t hold = 0;
    uint32_t mode = 0;

    if (spectatorGuardActive() || !parseLine(text, length, &hold, &mode)) {
        return;
    }

    if (s_phase != PHASE_IDLE && s_phase != PHASE_POSTING && s_phase != PHASE_POSTED) {
        return;
    }

    if (s_phase == PHASE_IDLE) {
        s_triggeredHere = false;
    }

    s_armSender = senderPeer;
    s_armedLocally = false;
    arm(netTick(), hold, mode);
}

static void onLiveJob(uint16_t tick) {
    if (s_printing) {
        JobPrint &e = s_ring[s_ringWrite % RING_SIZE];
        e.tick = tick;
        e.phase = (uint16_t)s_phase;
        e.hash = playerHash();
        e.iter0 = readCursor(ITER0_CURSOR_OFF);
        e.worldTick = worldTick();
        e.jobPhase = netJobPhase();
        ++s_ringWrite;

        if (reached(tick, s_printUntil)) {
            s_printing = false;
        }
    }

    // Ends this frame's update loop after this update, on every client at the
    // same job; the next frame tick acts before any further update.
    if (s_phase == PHASE_ARMED && reached(tick, s_saveTick)) {
        *(volatile uint32_t *)(s_base + UPDATE_COUNT_RVA) = 0;
        s_stoppedTick = tick;
        s_phase = PHASE_SAVE_READY;
    } else if (s_phase == PHASE_WAIT_LOAD && reached(tick, s_loadTick)) {
        *(volatile uint32_t *)(s_base + UPDATE_COUNT_RVA) = 0;
        s_stoppedTick = tick;
        s_phase = PHASE_LOAD_READY;
    }
}

// ── Frame tick ──────────────────────────────────────────────────────────────

static bool s_keyWasDown = false;

static bool keyPressed() {
    const bool down = (GetAsyncKeyState(KEY_PROBE) & 0x8000) != 0;
    const bool edge = down && !s_keyWasDown;
    s_keyWasDown = down;
    return edge;
}

static void finish(const char *why) {
    logLine("DONE t+%ums %s", sinceTrigger(), why);
    replayViewerLiveHold(false);
    s_printing = false;
    s_phase = PHASE_IDLE;
    drainPrints();
    MessageBeep(MB_OK);
}

static void startProbe() {
    const bool hold = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool stock = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    uint32_t holdSeconds = 0;
    uint32_t mode = 2;

    if (hold) {
        holdSeconds = HOLD_SECONDS;
    }

    if (stock) {
        mode = 0;
    }

    s_triggerMs = GetTickCount();
    s_triggeredHere = true;
    s_draftWaitLogged = false;
    logLine("TRIGGER hold=%us loadMode=%u tick=%u", holdSeconds, mode, netTick());

    // Single player has no chat to commit through: run on this client alone.
    if (!replayTraceSessionIsNetworked()) {
        s_armSender = 0;
        s_armedLocally = true;
        arm(netTick(), holdSeconds, mode);
        return;
    }

    s_holdSeconds = holdSeconds;
    s_loadMode = mode;
    s_phase = PHASE_POSTING;
}

static void postLine() {
    if (chatDraftPending()) {
        if (!s_draftWaitLogged) {
            logLine("POST waiting: the chat input holds an unsent message");
            s_draftWaitLogged = true;
        }

        return;
    }

    wchar_t line[32];
    const int n = _snwprintf(line, 32, L"%ls%u:%u]", LINE_PREFIX, s_holdSeconds, s_loadMode);

    if (n <= 0 || !chatPost(line, n)) {
        logLine("POST failed");
        s_phase = PHASE_IDLE;
        return;
    }

    logLine("POST %s", utf8(line));
    s_postedMs = GetTickCount();

    // Already armed if the line executed inside chatPost (direct execution).
    if (s_phase == PHASE_POSTING) {
        s_phase = PHASE_POSTED;
    }
}

static void doSave() {
    if (s_stoppedTick != s_saveTick) {
        logLine("SAVE stopped at tick %u, wanted %u", s_stoppedTick, s_saveTick);
    }

    if (!savePath(s_saveTick, s_savePath, MAX_PATH)) {
        finish("SAVE refused: no temp path");
        return;
    }

    logState("PRESAVE");
    const int suppress = replayTraceSessionIsNetworked() ? 2 : 0;
    const uint32_t iter0 = readCursor(ITER0_CURSOR_OFF);
    const uint32_t iter1 = readCursor(ITER1_CURSOR_OFF);
    const int64_t t0 = qpcNow();
    const bool ok = replayCheckpointSave(s_savePath, suppress);
    const int64_t us = qpcMicros(qpcNow() - t0);
    const uint32_t iter0After = readCursor(ITER0_CURSOR_OFF);
    const uint32_t iter1After = readCursor(ITER1_CURSOR_OFF);

    // Put both back, as a resync's host would: the save must not move them.
    if (iter0After != iter0) {
        writeCursor(ITER0_CURSOR_OFF, iter0);
    }

    if (iter1After != iter1) {
        writeCursor(ITER1_CURSOR_OFF, iter1);
    }

    logLine(
        "SAVE ok=%d suppress=%d time=%lld.%03lldms iter0 %u->%u iter1 %u->%u path=%s", ok ? 1 : 0,
        suppress, (long long)(us / 1000), (long long)(us % 1000), iter0, iter0After, iter1,
        iter1After, utf8(s_savePath)
    );

    if (!ok) {
        finish("SAVE failed");
        return;
    }

    logSaveFile(s_savePath);
    s_phase = PHASE_WAIT_LOAD;
}

static void startHold() {
    if (s_stoppedTick != s_loadTick) {
        logLine("LOAD stopped at tick %u, wanted %u", s_stoppedTick, s_loadTick);
    }

    // Held even with no hold time: nothing may run until the load is done.
    const bool held = replayViewerLiveHold(true);
    s_holdStartMs = GetTickCount();
    s_lastHoldReportMs = s_holdStartMs;
    logLine("HOLD start seconds=%u held=%d", s_holdSeconds, held ? 1 : 0);

    // Unheld, the world would run on for the hold time: load at once instead.
    if (!held) {
        s_holdSeconds = 0;
    }

    s_phase = PHASE_HOLDING;
}

static void doLoad() {
    logState("PRELOAD");
    bool suppressed = false;

    if (s_loadMode == 2) {
        suppressed = setLoadStateSuppressed(true);

        if (!suppressed) {
            logLine("LOAD announcement site did not match: loading stock");
        }
    }

    const uint32_t iter0 = readCursor(ITER0_CURSOR_OFF);
    const uint16_t tick = netTick();
    const int64_t t0 = qpcNow();
    const bool ok = replayLoadSave(s_savePath);
    const int64_t us = qpcMicros(qpcNow() - t0);

    if (suppressed) {
        setLoadStateSuppressed(false);
    }

    replayViewerLiveHold(false);
    logLine(
        "LOAD ok=%d suppressed=%d held=%ums time=%lld.%03lldms tick %u->%u iter0 %u->%u",
        ok ? 1 : 0, suppressed ? 1 : 0, GetTickCount() - s_holdStartMs, (long long)(us / 1000),
        (long long)(us % 1000), tick, netTick(), iter0, readCursor(ITER0_CURSOR_OFF)
    );
    logState("POSTLOAD");
    s_loadMs = GetTickCount();
    s_lastHeartbeatMs = s_loadMs;
    s_phase = PHASE_AFTER;
}

static void abortIfOutOfGame(uint32_t now) {
    const bool waiting = s_phase == PHASE_POSTED || s_phase == PHASE_ARMED ||
                         s_phase == PHASE_WAIT_LOAD || s_phase == PHASE_POSTING;

    if (!waiting || replayInGame()) {
        s_outOfGameSinceMs = 0;
        return;
    }

    if (!s_outOfGameSinceMs) {
        s_outOfGameSinceMs = now;
    } else if (now - s_outOfGameSinceMs >= OUT_OF_GAME_ABORT_MS) {
        s_outOfGameSinceMs = 0;
        finish("aborted: left the match before the load");
    }
}

static void probeTick() {
    // Formatting, file and engine calls below; the frame tick is mid-function.
    ObserverFpScope fp;

    if (!s_log) {
        openLog();
    }

    drainPrints();
    watchTransitions();
    const uint32_t now = GetTickCount();
    const bool key = keyPressed();

    if (s_armLogPending) {
        s_armLogPending = false;

        // Another player's line: time everything from its execution here.
        if (!s_triggeredHere) {
            s_triggerMs = now;
        }

        logLine(
            "ARMED tick=%u save=%u load=%u printUntil=%u hold=%us loadMode=%u sender=%u local=%d",
            s_armTick, s_saveTick, s_loadTick, s_printUntil, s_holdSeconds, s_loadMode, s_armSender,
            s_armedLocally ? 1 : 0
        );
        logPeers();
        logState("ARMSTATE");
    }

    abortIfOutOfGame(now);

    switch (s_phase) {
    case PHASE_IDLE:
        if (key && gameWindowFocused() && !chatOpen() && replayInGame() &&
            !spectatorGuardActive()) {
            startProbe();
        }

        break;

    case PHASE_POSTING:
        postLine();
        break;

    case PHASE_POSTED:
        if (now - s_postedMs >= POST_TIMEOUT_MS) {
            finish("aborted: the line never executed");
        }

        break;

    case PHASE_SAVE_READY:
        doSave();
        break;

    case PHASE_LOAD_READY:
        startHold();

        if (s_holdSeconds == 0 && !replayScreenPopupOn()) {
            doLoad();
        }

        break;

    case PHASE_HOLDING:
        if (now - s_holdStartMs >= s_holdSeconds * 1000 && !replayScreenPopupOn()) {
            doLoad();
        } else if (now - s_lastHoldReportMs >= HOLD_REPORT_MS) {
            s_lastHoldReportMs = now;
            logState("HOLDING");
        }

        break;

    case PHASE_AFTER:
        if (now - s_lastHeartbeatMs >= HEARTBEAT_MS) {
            s_lastHeartbeatMs = now;
            logState("HB");
        }

        if (now - s_loadMs >= WATCH_AFTER_MS && !s_printing) {
            finish("watch over");
        }

        break;

    default:
        break;
    }
}

void installResyncProbe() {
    LARGE_INTEGER f;

    if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) {
        return;
    }

    s_qpcFreq = f.QuadPart;
    s_base = exeBase();

    if (!s_base || !replayPlayerInstalled() || !replayViewerInstalled()) {
        return;
    }

    if (!replayPlayerAddLiveJobObserver(onLiveJob)) {
        return;
    }

    registerChatObserver(onChatLine);
    registerFrameTick(probeTick);
}

#endif
