#include "lagProbe.h"

#ifndef DEBUG

void installLagProbe() {}

#else

#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/gameWString.h"
#include "../core/lockstepQueues.h"
#include "../core/maintChannel.h"
#include "../core/observerContext.h"
#include "../core/readableMemory.h"
#include "../patches/turnBuffer.h"
#include "checksumVote.h"
#include "replayCommon.h"
#include "replayPlayer.h"
#include "replayTrace.h"
#include "spectatorGuard.h"

#include <climits>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <windows.h>

// World (RVA 0xd781d0) fields the update loop FUN_00421e00 writes every frame.
static const uintptr_t WORLD_RVA = 0xd781d0;
static const uintptr_t W_UPDATE_COUNT_OFF = 0xce30c; // pacer's updates for this frame
static const uintptr_t W_MS_PER_UPDATE_OFF = 0xce2f8; // loop time / count, engine ms
static const uintptr_t W_GAME_SPEED_OFF = 0xce348;
static const uintptr_t W_DEBT_OFF = 0xce34c; // pacer's owed time, engine ms
static const uintptr_t W_ITER0_CURSOR_OFF = 0x40078; // set to 0 at match start (VA 0x42b5ed)
static const uintptr_t W_MAP_PATH_OFF = 0xce3a8; // std::wstring, set at match start (VA 0x42b433)
static const uintptr_t WORLD_TICK_RVA = 0x6e8bd4; // bumped once per world update

// NetGameMgr (VA 0x1be6a30). The remote players' queues come from
// core/lockstepQueues; a queue's job count is at +0x10.
static const uintptr_t NET_MGR_RVA = 0x17e6a30;
static const uintptr_t NET_TICK_OFF = 0x6;
static const uintptr_t NET_DESYNC_OFF =
    0x9; // set by the job-record hash compare (0x767cb9) or 0x767daf
static const uintptr_t NET_DESYNC_PENDING_OFF =
    0xa; // turned into +9 at the next job bump (0x767daf)
static const uintptr_t NET_LAST_SYNC_OFF =
    0xe4; // maintNowMs() when every input was last in (0x767ae3)
static const uintptr_t NET_LOCAL_QUEUE_OFF = 0x10;
static const uintptr_t QUEUE_FRONT_OFF = 0x8;
static const uintptr_t QUEUE_COUNT_OFF = 0x10;

// A queue's front entry, the job about to run. tick() compares the checksum and
// the job number across players (0x767c9e) after it has popped the entries.
static const uintptr_t JOB_CHECKSUM_OFF = 0x10;
static const uintptr_t JOB_TICK_OFF = 0x14;
static const uintptr_t JOB_CLOSED_OFF = 0x16;

// GameSpy::Network (VA 0x2acd7d8): the host's peer id and ours.
static const uintptr_t NETWORK_RVA = 0x26cd7d8;
static const uintptr_t NETWORK_HOST_PEER_OFF = 0x50;
static const uintptr_t NETWORK_LOCAL_PEER_OFF = 0xdc;

static const int PEERS_MAX = 16;
static const int64_t WINDOW_US = 1000000;
static const int64_t STALL_LOG_US = 250000;
static const int64_t GAP_SLOW_US = 250000;
static const int64_t GAP_VERY_SLOW_US = 500000;
static const uint32_t CHECKSUM_ROWS = 32;
static const uint32_t CHECKSUM_HISTORY = 12; // jobs logged before the mismatch

struct PeerWindow {
    uint32_t id;
    uint32_t minBuf;
    uint32_t maxBuf;
    uint32_t emptyWhileWaiting; // frames with a refused update and nothing buffered
    uint32_t keepaliveAgeMax; // ms since its last keepalive, worst frame
};

// One player over one stall episode.
struct StallPeer {
    uint32_t id;
    uint32_t emptyFrames; // stalled frames with nothing buffered from it
    uint32_t lowestFrames; // stalled frames where it had the fewest jobs buffered
    uint32_t minBuf;
    uint32_t keepaliveAgeMax;
};

struct Window {
    uint32_t frames;
    int64_t frameUsMax;
    uint32_t scheduled;
    uint32_t ran;
    uint32_t refused;
    uint32_t jobs;
    uint32_t loopMsSum;
    uint32_t loopMsMax;
    int64_t otherUsMax; // frame time outside the update loop: drawing, events
    int32_t debtMax; // signed: the pacer runs ahead (negative) between frames
    uint32_t sinceSyncMax; // ms since every player's input was last in, worst frame
    int64_t stallUs; // frames in which updates were due and none ran
    uint32_t localMinBuf;
    uint32_t localMaxBuf;
    int peerCount;
    PeerWindow peers[PEERS_MAX];
};

struct PeerBuffer {
    uint32_t id;
    uint32_t jobs;
};

// One job's checksum from every player, as the engine is about to compare them.
struct ChecksumEntry {
    uint32_t peer;
    uint32_t sum;
    uint16_t tick;
};

struct ChecksumRow {
    uint16_t job;
    uint16_t cursor; // our iterator 0 before the job
    uint32_t worldTick;
    int count;
    ChecksumEntry entries[PEERS_MAX];
};

struct Totals {
    uint32_t seconds;
    uint64_t scheduled;
    uint64_t ran;
    int64_t stallUs;
    int64_t worstStallUs;
    uint32_t stallsLogged;
    int64_t worstGapUs;
    uint32_t gapsSlow;
};

static FILE *s_log = nullptr;
static uintptr_t s_base = 0;
static int64_t s_qpcFreq = 0;

static bool s_active = false;
static bool s_primed = false;
static int64_t s_matchStartQpc = 0;
static int64_t s_lastFrameQpc = 0;
static int64_t s_windowStartQpc = 0;
static uint32_t s_prevWorldTick = 0;
static uint16_t s_prevJobTick = 0;
static int s_loggedPeerCount = -1;
static Window s_win;
static Totals s_total;

// Stall episode: consecutive frames where updates were due and none ran.
static bool s_inStall = false;
static int64_t s_stallStartQpc = 0;
static uint32_t s_stallFrames = 0;
static uint16_t s_stallTick = 0;
static StallPeer s_stallPeers[PEERS_MAX];
static int s_stallPeerCount = 0;

// The last in-match peer table and buffers, for the match-end report: the
// network may already be torn down when the match end is noticed.
static MaintPeer s_snap[PEERS_MAX];
static int s_snapCount = 0;
static uint32_t s_snapNowMs = 0;
static PeerBuffer s_lastBuffers[PEERS_MAX];
static int s_lastBufferCount = 0;
static uint32_t s_lastSinceSync = 0;
static uint32_t s_loggedHostPeer = 0;
static int64_t s_peerLeftQpc = 0;

// Lockstep desync flags. The pump latches the first job that sees them set,
// since the match screen goes to the menu in the same frame.
static uint8_t s_prevDesync = 0;
static uint8_t s_prevDesyncPending = 0;
static volatile bool s_desyncLatched = false;
static volatile uint16_t s_desyncJob = 0;
static volatile int64_t s_desyncQpc = 0;
static bool s_desyncLogged = false;

// Written by the pump (same thread as the frame tick).
static ChecksumRow s_rows[CHECKSUM_ROWS];
static uint32_t s_rowCount = 0; // rows ever started; the newest is s_rowCount - 1
static bool s_checksumsLogged = false;
static uint16_t s_lastJobSeen = 0;
static int64_t s_lastJobQpc = 0;
static int64_t s_gapUsMax = 0;
static uint32_t s_gapsSlow = 0;
static uint32_t s_gapsVerySlow = 0;

// ── Plain reads ─────────────────────────────────────────────────────────────

static int64_t qpcNow() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static int64_t qpcMicros(int64_t delta) { return delta * 1000000 / s_qpcFreq; }

static uint32_t load32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static uint32_t world32(uintptr_t off) { return load32(s_base + WORLD_RVA + off); }

static uint16_t jobTick() {
    return *(const volatile uint16_t *)(s_base + NET_MGR_RVA + NET_TICK_OFF);
}

static uint32_t worldTick() { return load32(s_base + WORLD_TICK_RVA); }

static uint8_t netByte(uintptr_t off) {
    return *(const volatile uint8_t *)(s_base + NET_MGR_RVA + off);
}

static uint32_t sinceSync(uint32_t nowMs) {
    return nowMs - load32(s_base + NET_MGR_RVA + NET_LAST_SYNC_OFF);
}

static uint32_t keepaliveAge(const MaintPeer &p, uint32_t nowMs) {
    if (!p.lastKeepalive) {
        return 0xffffffffu;
    }

    return nowMs - p.lastKeepalive;
}

static const MaintPeer *snapPeer(uint32_t id) {
    for (int i = 0; i < s_snapCount; ++i) {
        if (s_snap[i].peerId == id) {
            return &s_snap[i];
        }
    }

    return nullptr;
}

static uint32_t queueJobs(uintptr_t queue) {
    if (!queue || !observerReadable(queue + QUEUE_COUNT_OFF, 4)) {
        return 0xffffffffu;
    }

    return load32(queue + QUEUE_COUNT_OFF);
}

struct BufferList {
    PeerBuffer *out;
    int max;
    int count;
};

static bool addBuffer(uint32_t peerId, uintptr_t queue, void *ctx) {
    BufferList *list = (BufferList *)ctx;

    if (list->count >= list->max) {
        return false;
    }

    list->out[list->count].id = peerId;
    list->out[list->count].jobs = queueJobs(queue);
    ++list->count;
    return true;
}

// Jobs each remote player has buffered, from the lockstep queue map.
static int readPeerBuffers(PeerBuffer *out, int max) {
    BufferList list = {out, max, 0};

    lockstepRemoteQueues(addBuffer, &list);
    return list.count;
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
}

static const char *utf8(const wchar_t *text) {
    static char buf[256];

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

    if (!slash || (slash - path) + sizeof("\\lag_probe.txt") > MAX_PATH) {
        return;
    }

    strcpy(slash + 1, "lag_probe.txt");
    s_log = fopen(path, "a");
    SYSTEMTIME st;
    GetLocalTime(&st);
    logLine(
        "# lag probe session %04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
        st.wMinute, st.wSecond
    );
    fflush(s_log);
}

static uint32_t matchSeconds(int64_t now) {
    return (uint32_t)(qpcMicros(now - s_matchStartQpc) / 1000000);
}

static void logPeers(int64_t now) {
    const uintptr_t net = s_base + NETWORK_RVA;
    const uint32_t hostPeer = load32(net + NETWORK_HOST_PEER_OFF);
    logLine(
        "PEERS t=%us count=%d local=%llu localPeer=%u hostPeer=%u networked=%d", matchSeconds(now),
        s_snapCount, (unsigned long long)maintLocalSteamId(), load32(net + NETWORK_LOCAL_PEER_OFF),
        hostPeer, replayTraceSessionIsNetworked() ? 1 : 0
    );

    for (int i = 0; i < s_snapCount; ++i) {
        logLine(
            "  peer id=%u steam=%llu name=%s", s_snap[i].peerId,
            (unsigned long long)s_snap[i].steamId, utf8(s_snap[i].name)
        );
    }

    s_loggedPeerCount = s_snapCount;
    s_loggedHostPeer = hostPeer;
}

// Every player's state as last seen in the match: jobs buffered, keepalive age.
static void logPeerState(const char *tag) {
    for (int i = 0; i < s_snapCount; ++i) {
        const MaintPeer &p = s_snap[i];
        uint32_t jobs = 0xffffffffu;

        for (int b = 0; b < s_lastBufferCount; ++b) {
            if (s_lastBuffers[b].id == p.peerId) {
                jobs = s_lastBuffers[b].jobs;
            }
        }

        const uint32_t age = keepaliveAge(p, s_snapNowMs);
        char jobsText[16];
        char ageText[16];
        snprintf(jobsText, sizeof(jobsText), "%u", jobs);
        snprintf(ageText, sizeof(ageText), "%ums", age);

        logLine(
            "  %s id=%u buffered=%s keepaliveAge=%s name=%s", tag, p.peerId,
            jobs == 0xffffffffu ? "?" : jobsText, age == 0xffffffffu ? "?" : ageText, utf8(p.name)
        );
    }
}

static void latchDesync(uint16_t job, int64_t now) {
    if (s_desyncLatched || (!netByte(NET_DESYNC_OFF) && !netByte(NET_DESYNC_PENDING_OFF))) {
        return;
    }

    s_desyncJob = job;
    s_desyncQpc = now;
    s_desyncLatched = true;
}

static void logDesync(int64_t now) {
    if (s_desyncLogged || !s_desyncLatched) {
        return;
    }

    s_desyncLogged = true;
    const int64_t agoUs = qpcMicros(now - s_desyncQpc);
    logLine(
        "DESYNC t=%us atJob=%u seenAgo=%lldms desync=%u pending=%u sinceSync=%ums (peers as last "
        "seen:)",
        (uint32_t)(qpcMicros(s_desyncQpc - s_matchStartQpc) / 1000000), s_desyncJob,
        (long long)(agoUs / 1000), netByte(NET_DESYNC_OFF), netByte(NET_DESYNC_PENDING_OFF),
        s_lastSinceSync
    );
    logPeerState("desync");
    fflush(s_log);
}

// Every player's checksum for the job that mismatched, who stands apart, and
// the jobs before it. Once per rise of the desync flag, in a match or not: a
// mismatch can also end the loading screen.
static void logChecksums() {
    if (!netByte(NET_DESYNC_OFF)) {
        s_checksumsLogged = false;
        return;
    }

    if (s_checksumsLogged) {
        return;
    }

    s_checksumsLogged = true;

    if (!s_rowCount) {
        logLine("CHECKSUM none captured");
        fflush(s_log);
        return;
    }

    const uint32_t localPeer = load32(s_base + NETWORK_RVA + NETWORK_LOCAL_PEER_OFF);
    const ChecksumRow &last = s_rows[(s_rowCount - 1) % CHECKSUM_ROWS];
    uint32_t sums[PEERS_MAX];
    bool ticksDiffer = false;

    for (int i = 0; i < last.count; ++i) {
        sums[i] = last.entries[i].sum;

        if (last.entries[i].tick != last.job) {
            ticksDiffer = true;
        }
    }

    const ChecksumVote vote = checksumVote(sums, last.count);
    const char *verdict = "split, no majority";

    if (vote.agree == last.count) {
        verdict = ticksDiffer ? "checksums equal, job numbers differ" : "no difference found";
    } else if (vote.decided) {
        verdict = "majority found, see DIFFERS";
    }

    // The job counter is bumped after the compare, so the failing job is one
    // behind it.
    logLine(
        "CHECKSUM job=%u counter=%u players=%d agree=%d verdict=%s", last.job, jobTick(),
        last.count, vote.agree, verdict
    );

    for (int i = 0; i < last.count; ++i) {
        const ChecksumEntry &e = last.entries[i];
        const MaintPeer *p = snapPeer(e.peer);
        const char *name = "?";

        if (e.peer == localPeer) {
            name = "(this PC)";
        } else if (p) {
            name = utf8(p->name);
        }

        logLine(
            "  checksum id=%u sum=%08x job=%u%s name=%s", e.peer, e.sum, e.tick,
            vote.decided && e.sum != vote.value ? " DIFFERS" : "", name
        );
    }

    uint32_t rows = s_rowCount;

    if (rows > CHECKSUM_HISTORY + 1) {
        rows = CHECKSUM_HISTORY + 1;
    }

    for (uint32_t n = rows; n > 0; --n) {
        const ChecksumRow &row = s_rows[(s_rowCount - n) % CHECKSUM_ROWS];
        char text[512];
        int len = 0;
        text[0] = 0;

        for (int i = 0; i < row.count && len < (int)sizeof(text) - 24; ++i) {
            len += snprintf(
                text + len, sizeof(text) - len, " %u:%08x", row.entries[i].peer, row.entries[i].sum
            );
        }

        logLine(
            "  history job=%u cursor=%u worldTick=%u%s", row.job, row.cursor, row.worldTick, text
        );
    }

    fflush(s_log);
}

// ── Per job (pump: float-free, no formatting) ───────────────────────────────

static bool addChecksum(uint32_t peerId, uintptr_t queue, void *ctx) {
    ChecksumRow *row = (ChecksumRow *)ctx;

    if (row->count >= PEERS_MAX) {
        return false;
    }

    const uint32_t jobs = queueJobs(queue);

    if (jobs == 0 || jobs == 0xffffffffu) {
        return true;
    }

    const uintptr_t job = load32(queue + QUEUE_FRONT_OFF);

    // An open job is still arriving: its checksum is the last thing in it.
    if (!observerReadable(job, JOB_CLOSED_OFF + 1) ||
        !*(const volatile uint8_t *)(job + JOB_CLOSED_OFF)) {
        return true;
    }

    ChecksumEntry &e = row->entries[row->count];
    e.peer = peerId;
    e.sum = load32(job + JOB_CHECKSUM_OFF);
    e.tick = *(const volatile uint16_t *)(job + JOB_TICK_OFF);
    ++row->count;
    return true;
}

// The pump runs again for the same job while it waits for input, so a row is
// rewritten until the attempt that runs the job, which sees every player's entry.
static void captureChecksums(uint16_t tick) {
    if (!s_rowCount || s_rows[(s_rowCount - 1) % CHECKSUM_ROWS].job != tick) {
        ++s_rowCount;
    }

    ChecksumRow &row = s_rows[(s_rowCount - 1) % CHECKSUM_ROWS];
    row.job = tick;
    row.cursor = *(const volatile uint16_t *)(s_base + WORLD_RVA + W_ITER0_CURSOR_OFF);
    row.worldTick = worldTick();
    row.count = 0;
    addChecksum(
        load32(s_base + NETWORK_RVA + NETWORK_LOCAL_PEER_OFF),
        s_base + NET_MGR_RVA + NET_LOCAL_QUEUE_OFF, &row
    );
    lockstepRemoteQueues(addChecksum, &row);
}

static void onLiveJob(uint16_t tick) {
    captureChecksums(tick);

    if (!s_active) {
        return;
    }

    const int64_t now = qpcNow();

    latchDesync(tick, now);

    if (s_lastJobQpc && tick == s_lastJobSeen) {
        return; // the same job, tried again
    }

    s_lastJobSeen = tick;

    if (s_lastJobQpc) {
        const int64_t gap = qpcMicros(now - s_lastJobQpc);

        if (gap > s_gapUsMax) {
            s_gapUsMax = gap;
        }

        if (gap >= GAP_SLOW_US) {
            ++s_gapsSlow;
        }

        if (gap >= GAP_VERY_SLOW_US) {
            ++s_gapsVerySlow;
        }
    }

    s_lastJobQpc = now;
}

// ── Per frame ───────────────────────────────────────────────────────────────

static void resetWindow(int64_t now) {
    memset(&s_win, 0, sizeof(s_win));
    s_win.localMinBuf = 0xffffffffu;
    s_win.debtMax = INT32_MIN;
    s_windowStartQpc = now;
    s_gapUsMax = 0;
    s_gapsSlow = 0;
    s_gapsVerySlow = 0;
}

static PeerWindow *peerWindow(uint32_t id) {
    for (int i = 0; i < s_win.peerCount; ++i) {
        if (s_win.peers[i].id == id) {
            return &s_win.peers[i];
        }
    }

    if (s_win.peerCount >= PEERS_MAX) {
        return nullptr;
    }

    PeerWindow *p = &s_win.peers[s_win.peerCount];
    ++s_win.peerCount;
    memset(p, 0, sizeof(*p));
    p->id = id;
    p->minBuf = 0xffffffffu;
    return p;
}

static StallPeer *stallPeer(uint32_t id) {
    for (int i = 0; i < s_stallPeerCount; ++i) {
        if (s_stallPeers[i].id == id) {
            return &s_stallPeers[i];
        }
    }

    if (s_stallPeerCount >= PEERS_MAX) {
        return nullptr;
    }

    StallPeer *p = &s_stallPeers[s_stallPeerCount];
    ++s_stallPeerCount;
    memset(p, 0, sizeof(*p));
    p->id = id;
    p->minBuf = 0xffffffffu;
    return p;
}

// The player most often empty during the stall, then most often lowest.
static const StallPeer *stallSuspect() {
    const StallPeer *best = nullptr;

    for (int i = 0; i < s_stallPeerCount; ++i) {
        const StallPeer &p = s_stallPeers[i];

        if (!p.emptyFrames && !p.lowestFrames) {
            continue;
        }

        if (!best || p.emptyFrames > best->emptyFrames ||
            (p.emptyFrames == best->emptyFrames && p.lowestFrames > best->lowestFrames)) {
            best = &p;
        }
    }

    return best;
}

static void endStall(int64_t now) {
    const int64_t us = qpcMicros(now - s_stallStartQpc);
    s_total.stallUs += us;

    if (us > s_total.worstStallUs) {
        s_total.worstStallUs = us;
    }

    if (us >= STALL_LOG_US) {
        char peers[512];
        int len = 0;
        peers[0] = 0;

        for (int i = 0; i < s_stallPeerCount && len < (int)sizeof(peers) - 48; ++i) {
            const StallPeer &p = s_stallPeers[i];
            uint32_t minBuf = p.minBuf;

            if (minBuf == 0xffffffffu) {
                minBuf = 0;
            }

            len += snprintf(
                peers + len, sizeof(peers) - len, " %u:e%u/l%u/min%u/ka%u", p.id, p.emptyFrames,
                p.lowestFrames, minBuf, p.keepaliveAgeMax
            );
        }

        const StallPeer *suspect = stallSuspect();
        char suspectText[16];
        snprintf(suspectText, sizeof(suspectText), "%u", suspect ? suspect->id : 0);

        logLine(
            "STALL t=%us %lldms frames=%u atJob=%u sinceSync=%ums suspect=%s peers:%s",
            matchSeconds(now), (long long)(us / 1000), s_stallFrames, s_stallTick, s_lastSinceSync,
            suspect ? suspectText : "none", s_stallPeerCount ? peers : " -"
        );
        ++s_total.stallsLogged;
    }

    s_inStall = false;
}

static void flushWindow(int64_t now) {
    char peers[640];
    int len = 0;
    peers[0] = 0;

    for (int i = 0; i < s_win.peerCount && len < (int)sizeof(peers) - 48; ++i) {
        const PeerWindow &p = s_win.peers[i];
        uint32_t minBuf = p.minBuf;

        if (minBuf == 0xffffffffu) {
            minBuf = 0;
        }

        len += snprintf(
            peers + len, sizeof(peers) - len, " %u:%u-%u/e%u/ka%u", p.id, minBuf, p.maxBuf,
            p.emptyWhileWaiting, p.keepaliveAgeMax
        );
    }

    uint32_t localMin = s_win.localMinBuf;

    if (localMin == 0xffffffffu) {
        localMin = 0;
    }

    int32_t debt = s_win.debtMax;

    if (!s_win.frames) {
        debt = 0;
    }

    logLine(
        "S t=%us f=%u fmax=%lld sched=%u ran=%u wait=%u jobs=%u gapmax=%lld g250=%u g500=%u "
        "loop=%u/%u other=%lld debt=%d sync=%u stall=%lld speed=%u lead=%d bufL=%u-%u peers:%s",
        matchSeconds(now), s_win.frames, (long long)(s_win.frameUsMax / 1000), s_win.scheduled,
        s_win.ran, s_win.refused, s_win.jobs, (long long)(s_gapUsMax / 1000), s_gapsSlow,
        s_gapsVerySlow, s_win.loopMsSum, s_win.loopMsMax, (long long)(s_win.otherUsMax / 1000),
        debt, s_win.sinceSyncMax, (long long)(s_win.stallUs / 1000), world32(W_GAME_SPEED_OFF),
        turnBufferLead(), localMin, s_win.localMaxBuf, s_win.peerCount ? peers : " -"
    );
    fflush(s_log);

    ++s_total.seconds;
    s_total.scheduled += s_win.scheduled;
    s_total.ran += s_win.ran;
    s_total.gapsSlow += s_gapsSlow;

    if (s_gapUsMax > s_total.worstGapUs) {
        s_total.worstGapUs = s_gapUsMax;
    }

    resetWindow(now);
}

// File name only: the folder holds the Windows user name.
static void logMap() {
    const GameWString *path = (const GameWString *)(s_base + WORLD_RVA + W_MAP_PATH_OFF);
    const wchar_t *text = gameWStringText(path);

    if (!text || !path->size || !observerReadable(text, (path->size + 1) * sizeof(wchar_t))) {
        logLine("MAP ?");
        return;
    }

    const wchar_t *slash = wcsrchr(text, L'\\');
    logLine("MAP %s", utf8(slash ? slash + 1 : text));
}

static void startMatch(int64_t now) {
    s_active = true;
    s_primed = false;
    s_matchStartQpc = now;
    s_lastJobQpc = 0;
    s_inStall = false;
    s_lastBufferCount = 0;
    s_lastSinceSync = 0;
    s_peerLeftQpc = 0;
    s_prevDesync = netByte(NET_DESYNC_OFF);
    s_prevDesyncPending = netByte(NET_DESYNC_PENDING_OFF);
    s_desyncLatched = false;
    s_desyncLogged = false;
    memset(&s_total, 0, sizeof(s_total));
    resetWindow(now);
    logLine("MATCH start desync=%u pending=%u", s_prevDesync, s_prevDesyncPending);
    logMap();
    logPeers(now);
}

static void endMatch(int64_t now) {
    if (s_inStall) {
        endStall(s_lastFrameQpc);
    }

    // No job runs after a mismatch, and the match screen is gone by the next
    // frame tick, so this is usually the first look at the flag.
    latchDesync(jobTick(), now);
    logDesync(now);
    uint64_t waited = 0;

    if (s_total.scheduled > s_total.ran) {
        waited = s_total.scheduled - s_total.ran;
    }

    const char *reason = "other";

    if (s_desyncLatched) {
        reason = "desync";
    } else if (s_peerLeftQpc && qpcMicros(now - s_peerLeftQpc) < 10000000) {
        reason = "peerLeft";
    }

    logLine(
        "MATCH end t=%us reason=%s desyncNow=%u pendingNow=%u sinceSync=%ums scheduled=%llu "
        "ran=%llu waited=%llu stallTotal=%lldms worstStall=%lldms stallsOver250ms=%u "
        "worstJobGap=%lldms jobGapsOver250ms=%u",
        matchSeconds(now), reason, netByte(NET_DESYNC_OFF), netByte(NET_DESYNC_PENDING_OFF),
        s_lastSinceSync, (unsigned long long)s_total.scheduled, (unsigned long long)s_total.ran,
        (unsigned long long)waited, (long long)(s_total.stallUs / 1000),
        (long long)(s_total.worstStallUs / 1000), s_total.stallsLogged,
        (long long)(s_total.worstGapUs / 1000), s_total.gapsSlow
    );
    logPeerState("end");
    fflush(s_log);
    s_active = false;
}

static void watchNetFlags(int64_t now) {
    const uint8_t desync = netByte(NET_DESYNC_OFF);
    const uint8_t pending = netByte(NET_DESYNC_PENDING_OFF);

    latchDesync(jobTick(), now);

    if (desync != s_prevDesync || pending != s_prevDesyncPending) {
        logLine(
            "NET t=%us job=%u desync=%u->%u pending=%u->%u sinceSync=%ums", matchSeconds(now),
            jobTick(), s_prevDesync, desync, s_prevDesyncPending, pending, s_lastSinceSync
        );
        s_prevDesync = desync;
        s_prevDesyncPending = pending;
    }

    logDesync(now);
}

static void measureFrame(int64_t now) {
    const uint32_t wt = worldTick();
    const uint16_t jt = jobTick();

    if (!s_primed) {
        s_primed = true;
        s_prevWorldTick = wt;
        s_prevJobTick = jt;
        s_lastFrameQpc = now;
        return;
    }

    // One update loop ran since the last frame tick (the loop is called later
    // in the same frame body), and its count is still in World+0xce30c.
    const int64_t frameStartQpc = s_lastFrameQpc;
    const int64_t frameUs = qpcMicros(now - frameStartQpc);
    s_lastFrameQpc = now;
    const uint32_t scheduled = world32(W_UPDATE_COUNT_OFF);
    uint32_t ran = wt - s_prevWorldTick;
    s_prevWorldTick = wt;
    const uint32_t jobs = (uint16_t)(jt - s_prevJobTick);
    s_prevJobTick = jt;

    if (ran > scheduled) {
        ran = scheduled;
    }

    const uint32_t refused = scheduled - ran;
    uint32_t loopMs = 0;

    if (scheduled) {
        loopMs = world32(W_MS_PER_UPDATE_OFF) * scheduled;
    }

    int64_t otherUs = frameUs - (int64_t)loopMs * 1000;

    if (otherUs < 0) {
        otherUs = 0;
    }

    Window &w = s_win;
    ++w.frames;
    w.scheduled += scheduled;
    w.ran += ran;
    w.refused += refused;
    w.jobs += jobs;
    w.loopMsSum += loopMs;

    if (frameUs > w.frameUsMax) {
        w.frameUsMax = frameUs;
    }

    if (loopMs > w.loopMsMax) {
        w.loopMsMax = loopMs;
    }

    if (otherUs > w.otherUsMax) {
        w.otherUsMax = otherUs;
    }

    const int32_t debt = (int32_t)world32(W_DEBT_OFF);

    if (debt > w.debtMax) {
        w.debtMax = debt;
    }

    if (s_lastSinceSync > w.sinceSyncMax) {
        w.sinceSyncMax = s_lastSinceSync;
    }

    const uint32_t localJobs = queueJobs(s_base + NET_MGR_RVA + NET_LOCAL_QUEUE_OFF);

    if (localJobs != 0xffffffffu) {
        if (localJobs < w.localMinBuf) {
            w.localMinBuf = localJobs;
        }

        if (localJobs > w.localMaxBuf) {
            w.localMaxBuf = localJobs;
        }
    }

    const int n = readPeerBuffers(s_lastBuffers, PEERS_MAX);
    s_lastBufferCount = n;
    const bool stalled = scheduled > 0 && ran == 0;

    if (stalled && !s_inStall) {
        s_inStall = true;
        s_stallStartQpc = frameStartQpc;
        s_stallFrames = 0;
        s_stallTick = jt;
        s_stallPeerCount = 0;
    }

    if (stalled) {
        w.stallUs += frameUs;
        ++s_stallFrames;
    } else if (s_inStall) {
        endStall(frameStartQpc); // this frame ran updates, so the stall ended before it
    }

    uint32_t lowest = 0xffffffffu;

    for (int i = 0; i < n; ++i) {
        if (s_lastBuffers[i].jobs < lowest) {
            lowest = s_lastBuffers[i].jobs;
        }
    }

    for (int i = 0; i < n; ++i) {
        const PeerBuffer &b = s_lastBuffers[i];

        if (b.jobs == 0xffffffffu) {
            continue;
        }

        uint32_t age = 0;
        const MaintPeer *mp = snapPeer(b.id);

        if (mp) {
            age = keepaliveAge(*mp, s_snapNowMs);
        }

        PeerWindow *p = peerWindow(b.id);

        if (p) {
            if (b.jobs < p->minBuf) {
                p->minBuf = b.jobs;
            }

            if (b.jobs > p->maxBuf) {
                p->maxBuf = b.jobs;
            }

            if (refused && b.jobs == 0) {
                ++p->emptyWhileWaiting;
            }

            if (age != 0xffffffffu && age > p->keepaliveAgeMax) {
                p->keepaliveAgeMax = age;
            }
        }

        if (!stalled) {
            continue;
        }

        StallPeer *sp = stallPeer(b.id);

        if (!sp) {
            continue;
        }

        if (b.jobs == 0) {
            ++sp->emptyFrames;
        }

        if (b.jobs == lowest) {
            ++sp->lowestFrames;
        }

        if (b.jobs < sp->minBuf) {
            sp->minBuf = b.jobs;
        }

        if (age != 0xffffffffu && age > sp->keepaliveAgeMax) {
            sp->keepaliveAgeMax = age;
        }
    }
}

static void snapshotPeers(int64_t now) {
    MaintPeer peers[PEERS_MAX];
    const int n = maintPeers(peers, PEERS_MAX);

    if (n < s_snapCount) {
        s_peerLeftQpc = now;
    }

    memcpy(s_snap, peers, sizeof(MaintPeer) * n);
    s_snapCount = n;
    s_snapNowMs = maintNowMs();
    s_lastSinceSync = sinceSync(s_snapNowMs);
}

static void probeTick() {
    // Formatting and file calls below; the frame tick is mid-function.
    ObserverFpScope fp;

    if (!s_log) {
        openLog();
    }

    const int64_t now = qpcNow();
    const bool inMatch = replayInGame() && !spectatorGuardActive();

    if (!inMatch) {
        if (s_active) {
            endMatch(now);
        }

        logChecksums();
        return;
    }

    snapshotPeers(now);

    if (!s_active) {
        startMatch(now);
        return;
    }

    watchNetFlags(now);
    logChecksums();
    measureFrame(now);

    const uint32_t hostPeer = load32(s_base + NETWORK_RVA + NETWORK_HOST_PEER_OFF);

    if (s_snapCount != s_loggedPeerCount || hostPeer != s_loggedHostPeer) {
        logPeers(now);
    }

    if (qpcMicros(now - s_windowStartQpc) >= WINDOW_US) {
        flushWindow(now);
    }
}

void installLagProbe() {
    LARGE_INTEGER f;

    if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) {
        return;
    }

    s_qpcFreq = f.QuadPart;
    s_base = exeBase();

    if (!s_base || !replayPlayerInstalled() || !replayPlayerAddLiveJobObserver(onLiveJob)) {
        return;
    }

    registerFrameTick(probeTick);
}

#endif
