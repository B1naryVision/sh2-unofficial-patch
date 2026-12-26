#include "recoverySettings.h"

#include "../core/cleanFpu.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/readableMemory.h"
#include "../core/steamLobby.h"
#include "../patches/autoMarket/autoMarket.h"
#include "../patches/handshake.h"
#include "../replay/replayCommon.h"
#include "../replay/replayPlayer.h"
#include "../replay/replayRecorder.h"
#include "../replay/replayTrace.h"
#include "../replay/spectatorGuard.h"
#include "recoverySettingsText.h"

#include <algorithm>
#include <cstring>
#include <windows.h>

static const uintptr_t LOCAL_CASTLE_RVA = 0x6e8c5c; // estate number, 0 for none
static const uint32_t CASTLES = 31;

// S2ActorHandler's ten control groups, 0x1a8 bytes each, begin with a list of
// {actor, handle}. A handle is an ActorMgr slot (high half) and its generation.
static const uintptr_t ACTOR_HANDLER_RVA = 0xdb8cb8;
static const uint32_t HANDLER_GROUPS_OFF = 0x1b4;
static const uint32_t GROUP_BYTES = 0x1a8;
static const uint32_t GROUPS = 10;
static const uintptr_t LIST_APPEND_RVA = 0xcde30;
static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;
static const uint32_t ACTOR_OWNER_OFF = 0x58;
static const uint32_t ACTOR_HANDLE_OFF = 0x154; // the halves the other way round
static const uint32_t ACTOR_BYTES = 0x158;

struct GroupEntry {
    uintptr_t actor;
    uint32_t handle;
};

typedef void(__attribute__((thiscall)) * ListAppendFn)(uintptr_t list, const GroupEntry *entry);

static const DWORD SHARE_MS = 1000;
static const int SHARED_MAX = 4096;

static char s_log[2 * 1024 * 1024];
static uint32_t s_logBytes = 0;
static std::string s_logged[CASTLES][SETTING_KINDS]; // the last text in the log

static bool s_newMatch = true;
static std::vector<uint32_t> s_groups[GROUPS]; // as last shared, sorted
static std::string s_shared[SETTING_KINDS];
static uint64_t s_sharedLobby = 0;

static inline uint32_t load32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static uint32_t localCastle() { return load32(exeBase() + LOCAL_CASTLE_RVA); }

static uintptr_t groupList(uint32_t group) {
    return exeBase() + ACTOR_HANDLER_RVA + HANDLER_GROUPS_OFF + group * GROUP_BYTES;
}

// The actor a handle stands for, 0 once it is gone.
static uintptr_t actorOf(uint32_t handle) {
    const uintptr_t manager = exeBase() + ACTOR_MGR_RVA;
    const uintptr_t begin = load32(manager + 8), end = load32(manager + 12);
    const uintptr_t slot = begin + (handle >> 16) * 4;

    if (slot >= end || !observerReadable(slot, 4)) {
        return 0;
    }

    const uintptr_t actor = load32(slot);

    if (!actor || !observerReadable(actor, ACTOR_BYTES)) {
        return 0;
    }

    return load32(actor + ACTOR_HANDLE_OFF) == (handle << 16 | handle >> 16) ? actor : 0;
}

// ── During a match ──────────────────────────────────────────────────────────

static std::string currentMarket() {
    std::vector<MarketSetting> settings;

    for (int row = 0; row < autoMarketGoodCount(); ++row) {
        const int good = autoMarketGoodId(row);
        const int min = autoMarketGetMin(good), max = autoMarketGetMax(good);

        if (min || max) {
            settings.push_back({good, min, max});
        }
    }

    return marketText(settings);
}

// The shared text holds one handle a slot. A group can list a dead unit's handle
// beside the unit that now has its slot, a later generation, so keep the one that
// still stands, or else the newer. `units` is sorted, so a slot's handles are
// adjacent and in generation order.
static void keepOnePerSlot(std::vector<uint32_t> *units) {
    std::vector<uint32_t> kept;

    for (uint32_t unit : *units) {
        if (kept.empty() || (kept.back() >> 16) != (unit >> 16)) {
            kept.push_back(unit);
            continue;
        }

        if (actorOf(unit) || !actorOf(kept.back())) {
            kept.back() = unit;
        }
    }

    units->swap(kept);
}

// A group whose units only died since stays as it was shared: whoever reads it
// leaves the dead out, and a battle would have it sent every second.
static std::string currentGroup(uint32_t group) {
    const uintptr_t list = groupList(group);
    const uintptr_t begin = load32(list), end = load32(list + 4);
    std::vector<uint32_t> units;
    std::vector<uint32_t> &last = s_groups[group];

    if (end > begin && observerReadable(begin, end - begin)) {
        for (uintptr_t entry = begin; entry < end; entry += sizeof(GroupEntry)) {
            const uint32_t handle = load32(entry + offsetof(GroupEntry, handle));

            if (handle) {
                units.push_back(handle);
            }
        }
    }

    std::sort(units.begin(), units.end());
    units.erase(std::unique(units.begin(), units.end()), units.end());
    keepOnePerSlot(&units);
    bool changed = !std::includes(last.begin(), last.end(), units.begin(), units.end());

    for (size_t i = 0; i < last.size() && !changed; ++i) {
        changed = !std::binary_search(units.begin(), units.end(), last[i]) && actorOf(last[i]);
    }

    if (changed) {
        last.swap(units);
    }

    return groupText(last);
}

static std::string memberKey(int kind) { return "sh2own" + std::to_string(kind); }

static void logSetting(uint32_t castle, int kind, const std::string &text) {
    // Counted from the recording's start: the game's own count began with the process.
    const uint32_t tick = replayTraceCurrentSimulationTick() - replayRecorderEpochTick();
    const std::string line = settingLogLine(tick, (int)castle, kind, text);

    if (castle >= CASTLES || text == s_logged[castle][kind] ||
        line.size() > sizeof(s_log) - s_logBytes) {
        return;
    }

    memcpy(s_log + s_logBytes, line.data(), line.size());
    s_logBytes += (uint32_t)line.size();
    s_logged[castle][kind] = text;
}

static void shareOwn(uint32_t castle, bool recording) {
    const uint64_t lobby = lobbyId();

    if (lobby != s_sharedLobby) {
        s_sharedLobby = lobby;

        for (std::string &value : s_shared) {
            value.clear();
        }
    }

    for (int kind = 0; kind < SETTING_KINDS; ++kind) {
        const std::string text = kind == SETTING_MARKET
                                     ? currentMarket()
                                     : currentGroup((uint32_t)(kind - SETTING_GROUP));
        const std::string value = sharedText((int)castle, text);

        if (recording) {
            logSetting(castle, kind, text);
        }

        // Nothing set and nothing shared needs no message.
        if (lobby && value != s_shared[kind] && !(text.empty() && s_shared[kind].empty())) {
            lobbySetMemberData(memberKey(kind).c_str(), value.c_str());
            s_shared[kind] = value;
        }
    }
}

// A player who leaves keeps the last settings: only what they send while playing
// can change them.
static void logOthers(uint32_t mine) {
    LobbyPlayer players[LOBBY_MAX_MEMBERS];
    const int count = handshakePlayers(players, LOBBY_MAX_MEMBERS);

    for (int i = 0; i < count; ++i) {
        for (int kind = 0; kind < SETTING_KINDS && !players[i].isLocal; ++kind) {
            static char s_value[SHARED_MAX];
            std::string text;
            int castle = 0;

            if (lobbyMemberData(
                    players[i].steamId, memberKey(kind).c_str(), s_value, sizeof(s_value)
                ) &&
                sharedParse(s_value, kind, &castle, &text) && (uint32_t)castle != mine) {
                logSetting((uint32_t)castle, kind, text);
            }
        }
    }
}

static void share() {
    const uint32_t mine = localCastle();
    const bool recording = replayRecorderIsRecording();

    if (mine > 0 && mine < CASTLES) {
        shareOwn(mine, recording);
    }

    if (recording) {
        logOthers(mine);
    }
}

static void recoverySettingsTick() {
    static DWORD s_lastMs = 0;
    const DWORD now = GetTickCount();

    if (!replayInGame() || spectatorGuardActive()) {
        s_newMatch = true;
        return;
    }

    if (now - s_lastMs < SHARE_MS) {
        return;
    }

    if (s_newMatch) {
        s_newMatch = false;

        for (std::vector<uint32_t> &units : s_groups) {
            units.clear();
        }
    }

    s_lastMs = now;
    cleanFpu(share);
}

// ── Replay and recovery map ─────────────────────────────────────────────────

const char *recoverySettingsLog(uint32_t *bytes) {
    *bytes = s_logBytes;
    return s_log;
}

void recoverySettingsClearLog() {
    s_logBytes = 0;

    for (auto &castle : s_logged) {
        for (std::string &text : castle) {
            text.clear();
        }
    }
}

void recoverySettingsLoadLog(const void *data, uint32_t bytes) {
    recoverySettingsClearLog();

    if (bytes <= sizeof(s_log)) {
        memcpy(s_log, data, bytes);
        s_logBytes = bytes;
    }
}

void recoverySettingsCapture(RecoveryInfo *info) {
    const uint32_t now = replayTraceCurrentSimulationTick() - replayPlayerPlaybackEpoch();

    for (RecoveryPlayer &player : info->players) {
        if (player.used && player.alive) {
            player.settings = settingsLogAt(s_log, s_logBytes, player.castle, now);
        }
    }
}

void recoverySettingsRestore(const RecoveryInfo &info) {
    const uint32_t mine = localCastle();
    std::vector<MarketSetting> market;
    std::vector<uint32_t> units;
    std::string settings;

    for (const RecoveryPlayer &player : info.players) {
        if (player.used && player.alive && (uint32_t)player.castle == mine) {
            settings = player.settings;
        }
    }

    autoMarketResetThresholds();
    marketParse(settingOf(settings, SETTING_MARKET), &market);

    for (const MarketSetting &s : market) {
        autoMarketSetMin(s.good, s.min);
        autoMarketSetMax(s.good, s.max);
    }

    // The groups are empty: the start has just cleared the replay viewer's.
    for (uint32_t group = 0; group < GROUPS; ++group) {
        groupParse(settingOf(settings, SETTING_GROUP + (int)group), &units);

        for (uint32_t handle : units) {
            const GroupEntry entry = {actorOf(handle), handle};

            if (entry.actor && load32(entry.actor + ACTOR_OWNER_OFF) == mine) {
                ((ListAppendFn)(exeBase() + LIST_APPEND_RVA))(groupList(group), &entry);
            }
        }
    }
}

void installRecoverySettings() { registerFrameTick(recoverySettingsTick); }
