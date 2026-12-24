#include "recoveryReplay.h"

#include "../core/config.h"
#include "../core/frameTick.h"
#include "../core/observerContext.h"
#include "../replay/prngGuard.h"
#include "../replay/replayCommon.h"
#include "../replay/replayPlayer.h"
#include "../replay/replaySeeker.h"
#include "../replay/replaySession.h"
#include "../replay/replayViewer.h"
#include "recoveryFile.h"
#include "recoverySave.h"

#include <cstdio>
#include <cwchar>
#include <string>
#include <windows.h>

static const char *INI_SECTION = "replay";
static const char *INI_KEY = "RecoverySeconds";
static const char *INI_KEEP_KEY = "MaxRecoverySaves";
static const int SECONDS_DEFAULT = 30;

// A save must not be taken while a command or a building is in flight. When it
// is, the replay moves on a little and tries again; at the end of the recording,
// where there is nothing to move on to, it tries from a little earlier.
static const uint32_t RETRY_JOBS = 20;
static const int TRIES_MAX = 60;

static volatile LONG s_request = 0;
static volatile LONG s_seconds = SECONDS_DEFAULT;
static int s_maxSaves = RECOVERY_KEEP_DEFAULT;
static bool s_running = false;
static bool s_sought = false; // the skip to s_target has been handed to the seeker
static uint32_t s_target = 0; // relative job to save at
static uint32_t s_msPerJob = 0;
static int s_tries = 0;
static wchar_t s_status[RECOVERY_STATUS_LINES][160];

static void report(const wchar_t *first, const wchar_t *second, const wchar_t *advice = L"") {
    const wchar_t *lines[RECOVERY_STATUS_LINES] = {first, second, advice};

    for (int i = 0; i < RECOVERY_STATUS_LINES; ++i) {
        _snwprintf(s_status[i], 160, L"%ls", lines[i]);
        s_status[i][159] = 0;
    }
}

static void finish(const wchar_t *first, const wchar_t *second, const wchar_t *advice = L"") {
    s_running = false;
    report(first, second, advice);
}

// "Recovery_12.31.26_Alice+Bob vs Carol+Dave", the day and names as in a replay's
// file name.
static std::wstring mapName() {
    static const size_t TITLE_MAX = 100;
    wchar_t title[TITLE_MAX + 1], date[32];
    SYSTEMTIME now;
    GetLocalTime(&now);
    _snwprintf(
        date, 32, L"%u.%u.%02u", (unsigned)now.wMonth, (unsigned)now.wDay,
        (unsigned)(now.wYear % 100)
    );
    const bool named = replaySessionMatchTitle(title, TITLE_MAX) != 0;
    return std::wstring(L"Recovery_") + date + L"_" + (named ? title : L"match");
}

static void begin(RecoverySavePoint point, uint32_t end) {
    uint32_t job = 0;

    if (!replayPlayerPlaybackJob(&job)) {
        return;
    }

    s_running = true;
    s_tries = 0;
    s_target = job;
    s_sought = true;

    if (point == RECOVERY_SAVE_NEAR_END) {
        char value[16];
        const uint32_t before = (uint32_t)((uint64_t)s_seconds * 1000 / s_msPerJob);
        s_target = before < end ? end - before : 0;
        s_sought = false;
        snprintf(value, sizeof(value), "%d", (int)s_seconds);
        configSetString(INI_SECTION, INI_KEY, value);
    }

    report(L"Preparing the recovery map...", L"");
}

static void save(uint32_t job, uint32_t end) {
    const std::wstring path = recoveryNewMapPath(mapName());

    if (path.empty()) {
        finish(L"Could not save: the Maps folder was not found.", L"");
        return;
    }

    uint32_t differs = 0, checked = 0;
    const uint32_t differsAt = prngGuardVerifyMismatch(&differs, &checked)
                                   ? (uint32_t)((uint64_t)differs * s_msPerJob / 1000)
                                   : RECOVERY_MATCHES;
    RecoverySaveResult result;
    {
        ObserverFpScope fp;
        result = recoverySaveMap(path.c_str(), differsAt);
    }

    if (result == RECOVERY_SAVE_BUSY && ++s_tries < TRIES_MAX) {
        const uint32_t back = RETRY_JOBS * (uint32_t)(s_tries + 1);
        s_target = job + RETRY_JOBS;

        if (s_target >= end) {
            s_target = back < end ? end - back : 0;
        }

        s_sought = false;
        return;
    }

    if (result != RECOVERY_SAVE_OK) {
        finish(L"Could not save the recovery map.", L"");
        return;
    }

    recoveryPruneMaps(s_maxSaves, path);
    std::wstring name = path.substr(path.rfind(L'\\') + 1);
    name.resize(name.size() - 4); // ".s2m"

    if (differsAt != RECOVERY_MATCHES) {
        const std::wstring warning = L"Saved, but the replay stopped matching the real match at " +
                                     recoveryTimeText(differsAt) + L".";
        finish(
            warning.c_str(), name.c_str(),
            L"Save before that point, or use another player's replay."
        );
        return;
    }

    finish(L"Saved. Pick this map in a multiplayer lobby to continue the match:", name.c_str());
}

static void recoveryReplayTick() {
    uint32_t end = 0, job = 0, seekTarget = 0;
    const LONG request = InterlockedExchange(&s_request, 0);

    if (!replaySessionTimeline(&end, &s_msPerJob) || !s_msPerJob) {
        finish(L"", L"");
        return;
    }

    if (request && !s_running) {
        begin((RecoverySavePoint)request, end);
    }

    // The menu holds the replay still; so does a rewind while it reloads.
    if (!s_running || replayViewerMenuOpen() || !replayInGame() || !replayPlayerPlaybackJob(&job)) {
        return;
    }

    if (!s_sought) {
        s_sought = true;
        replaySeekerRequest(s_target);
        return;
    }

    if (replaySeekerActive(&seekTarget)) {
        if (seekTarget != s_target) {
            finish(L"Recovery map cancelled.", L"");
        }

        return;
    }

    if (job < s_target) {
        finish(L"Recovery map cancelled.", L"");
        return;
    }

    save(job, end);
}

void recoveryReplayRequest(RecoverySavePoint point) { InterlockedExchange(&s_request, point); }

bool recoveryReplayRunning() { return s_running; }

int recoveryReplaySeconds() { return (int)s_seconds; }

void recoveryReplaySetSeconds(int seconds) {
    seconds = seconds < 0 ? 0 : seconds > RECOVERY_SECONDS_MAX ? RECOVERY_SECONDS_MAX : seconds;
    InterlockedExchange(&s_seconds, seconds);
}

int recoveryReplayMaxSaves() { return s_maxSaves; }

void recoveryReplaySetMaxSaves(int keep) {
    s_maxSaves = keep < RECOVERY_KEEP_MIN   ? RECOVERY_KEEP_MIN
                 : keep > RECOVERY_KEEP_MAX ? RECOVERY_KEEP_MAX
                                            : keep;
}

const wchar_t *recoveryReplayStatus(int line) { return s_status[line]; }

bool recoveryReplayWarning() { return s_status[2][0] != 0; }

// After the seeker, so a skip asked for here has started by the next tick.
void installRecoveryReplay() {
    recoveryReplaySetSeconds(configInt(INI_SECTION, INI_KEY, SECONDS_DEFAULT));
    recoveryReplaySetMaxSaves(configInt(INI_SECTION, INI_KEEP_KEY, RECOVERY_KEEP_DEFAULT));
    registerFrameTick(recoveryReplayTick);
}
