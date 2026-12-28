#include "koth.h"
#include "../core/exeBase.h"
#include "../core/gameWString.h"
#include "kothPanel.h"
#include "kothRing.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/king-of-the-hill.md.
static const uintptr_t CHECK_SITE_RVA = 0x2096c; // the world update's call, every 50 ticks
static const uintptr_t CHECK_VICTORY_RVA = 0x372a0; // thiscall(byte onLoad)
static const uintptr_t WIN_RVA = 0x35960; // thiscall(), the local player wins
static const uintptr_t LOSE_RVA = 0x35920; // thiscall(), the local player loses
static const uintptr_t LORD_FALLEN_RVA = 0x19c40; // estate, thiscall() -> bool
static const uintptr_t KEEP_OF_RVA = 0x6af60; // estate buildings, thiscall(out handle)
static const uintptr_t BUILDING_RESOLVE_RVA = 0x368550;
static const uintptr_t ACTOR_RESOLVE_RVA = 0x369360;
static const uintptr_t BUILDING_POSITION_RVA = 0x377810; // thiscall(float out[3])
static const uintptr_t CAMERA_SET_POSITION_RVA = 0x361890; // thiscall(const float pos[3])

static const uintptr_t GAME_MODE_RVA = 0xdb8454; // dword, 0 = Kingmaker and multiplayer
static const uintptr_t LORDS_MATTER_RVA = 0xdb846a; // byte: the stock check runs at all
static const uintptr_t TEAM_TABLE_RVA = 0xdb8260; // dword per player
static const uintptr_t ESTATE_TABLE_RVA = 0x6e8bd8;
static const uintptr_t LOCAL_ESTATE_RVA = 0x6e8c60;
static const uintptr_t WORLD_TICK_RVA = 0x6e8bd4;
static const uintptr_t GAME_RVA = 0xd781d0; // S2Game
static const uintptr_t CAMERA_RVA = 0x6e5a70;
static const uintptr_t CAMERA_MOVED_RVA = 0x6e5adc;

static const uintptr_t BUILDING_MGR_RVA = 0x6e5f40;
static const uintptr_t BUILDING_CLASS_RVA = 0x19410b0;
static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;
static const uintptr_t ACTOR_CLASS_RVA = 0xeb0e98;

static const int MGR_WON = 0x3a;
static const int MGR_LOST = 0x3b;
static const int MGR_ENDING = 0x3c;

static const int GAME_PLAYERS = 0x8; // S2Player*[], begin and end
static const int PLAYER_NAME = 0x4;
static const int PLAYER_CASTLE = 0xd0;
static const int PLAYER_STATE = 0xd8;
static const int PLAYER_COUNT = 11; // slot 0 is the engine's placeholder
static const int MAX_TEAM = 0x31;

static const int ESTATE_OWNER = 0x4;
static const int ESTATE_BUILDINGS = 0x20;
static const int ESTATE_FLAGS = 0x544; // village flag poles, {ptr, handle}[]: castles have none
static const int ESTATE_UNITS = 0x678; // a vector per unit type
static const int UNIT_TYPES = 0x71;

static const int OBJECT_X = 0x34; // actors and buildings alike
static const int OBJECT_Y = 0x36;
static const int ACTOR_STATE = 0x20;
static const int ACTOR_REMOVED = 3;
static const int ACTOR_HEALTH = 0x4c;
static const int ACTOR_CLASS = 0x174;
static const int ACTOR_FIGHTS = 0x178;
static const int CLASS_TYPE = 0x34;
static const uint32_t TYPE_LADDERMAN = 0x1d;
static const uint32_t TYPE_LORD = 0x20;

static const uint8_t PROLOGUE_CHECK[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
static const uint8_t PROLOGUE_WIN[6] = {0xc6, 0x41, 0x3a, 0x01, 0x83, 0x3d};
static const uint8_t PROLOGUE_LOSE[7] = {0xb0, 0x01, 0x88, 0x41, 0x3b, 0x83, 0x3d};
static const uint8_t PROLOGUE_LORD[10] = {0x55, 0x8b, 0xec, 0x83, 0xec,
                                          0x08, 0x56, 0x57, 0x8b, 0xf9};
static const uint8_t PROLOGUE_KEEP[9] = {0x55, 0x8b, 0xec, 0x53, 0x56, 0x8b, 0xf1, 0x8b, 0x86};
static const uint8_t PROLOGUE_RESOLVE[7] = {0x55, 0x8b, 0xec, 0x0f, 0xb7, 0x45, 0x0c};
static const uint8_t PROLOGUE_POSITION[9] = {0x55, 0x8b, 0xec, 0xd9, 0x41, 0x3c, 0x8b, 0x45, 0x08};
static const uint8_t PROLOGUE_CAMERA[9] = {0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0xd9, 0x00, 0x56};

struct Handle {
    uint8_t *object;
    uint32_t id;
};

typedef void(__attribute__((thiscall)) * CheckVictoryFn)(uint8_t *mgr, uint32_t onLoad);
typedef void(__attribute__((thiscall)) * EndMatchFn)(uint8_t *mgr);
typedef bool(__attribute__((thiscall)) * LordFallenFn)(uint8_t *estate);
typedef Handle *(__attribute__((thiscall)) * KeepOfFn)(uint8_t *buildings, Handle *out);
typedef uint8_t *(__attribute__((thiscall)) * ResolveFn)(
    void *mgr, void *cls, uint32_t index, uint32_t serial
);
typedef void(__attribute__((thiscall)) * PositionOfFn)(uint8_t *building, float *out);
typedef void(__attribute__((thiscall)) * SetCameraFn)(uint8_t *camera, const float *position);

static uintptr_t s_base = 0;
static bool s_enabled = false;
static uint32_t s_target = 0;
static KothState s_state = {};

struct Seats {
    KothSeat at[KOTH_ESTATES];
    int slot[KOTH_ESTATES]; // the player on that seat
};

// The last step's findings, for the panel. It must not look for itself: the stock
// functions behind stillPlaying drop dead handles as they go, which is only the same
// on every client when done on the same tick.
static bool s_stepped = false;
static Seats s_seats = {};
static int s_holder = KOTH_NOBODY;

static uint32_t word(uintptr_t offset) { return *(const uint32_t *)(s_base + offset); }

static uint8_t *resolve(uintptr_t fn, uintptr_t mgr, uintptr_t cls, uint32_t id) {
    if (!id) {
        return nullptr;
    }

    // The callee reads the low word of each: the slot, then the serial.
    return ((ResolveFn)(s_base +
                        fn))((void *)(s_base + mgr), (void *)(s_base + cls), id >> 16, id & 0xffff);
}

static uint8_t *resolveBuilding(uint32_t id) {
    return resolve(BUILDING_RESOLVE_RVA, BUILDING_MGR_RVA, BUILDING_CLASS_RVA, id);
}

static uint8_t *resolveActor(uint32_t id) {
    return resolve(ACTOR_RESOLVE_RVA, ACTOR_MGR_RVA, ACTOR_CLASS_RVA, id);
}

static uint8_t *estateAt(int index) {
    if (index <= 0 || index >= KOTH_ESTATES) {
        return nullptr;
    }

    return *(uint8_t *const *)(s_base + ESTATE_TABLE_RVA + (uintptr_t)index * 4);
}

static uint8_t *playerAt(int slot) {
    uint8_t *const *begin = *(uint8_t *const *const *)(s_base + GAME_RVA + GAME_PLAYERS);
    uint8_t *const *end = *(uint8_t *const *const *)(s_base + GAME_RVA + GAME_PLAYERS + 4);

    if (!begin || slot >= end - begin) {
        return nullptr;
    }

    return begin[slot];
}

// The village's flag pole, or nullptr for a castle or an unused estate.
static uint8_t *flagOf(uint8_t *estate) {
    const Handle *flag = *(const Handle *const *)(estate + ESTATE_FLAGS);
    const Handle *end = *(const Handle *const *)(estate + ESTATE_FLAGS + 4);

    for (; flag && flag < end; ++flag) {
        uint8_t *building = resolveBuilding(flag->id);

        if (building) {
            return building;
        }
    }

    return nullptr;
}

static bool hasFlag(uint8_t *estate) {
    return *(const uint32_t *)(estate + ESTATE_FLAGS) !=
           *(const uint32_t *)(estate + ESTATE_FLAGS + 4);
}

// The stock check's own test for "still in the match", so both agree on who is.
static bool stillPlaying(uint8_t *estate) {
    Handle keep = {nullptr, 0};

    if (((LordFallenFn)(s_base + LORD_FALLEN_RVA))(estate) || hasFlag(estate)) {
        return false;
    }

    const Handle *found = ((KeepOfFn)(s_base + KEEP_OF_RVA))(estate + ESTATE_BUILDINGS, &keep);

    return resolveBuilding(found->id) != nullptr;
}

static int s16At(const uint8_t *object, int offset) { return *(const int16_t *)(object + offset); }

// Who the game's own village capture counts: fighting units but no laddermen, and
// lords. A dying unit is still there while it falls, hence the health test.
static bool countsAtHill(const uint8_t *unit) {
    if (*(const int32_t *)(unit + ACTOR_STATE) >= ACTOR_REMOVED ||
        *(const int32_t *)(unit + ACTOR_HEALTH) <= 0) {
        return false;
    }

    const uint32_t type = *(const uint32_t *)(*(uint8_t *const *)(unit + ACTOR_CLASS) + CLASS_TYPE);

    if (type == TYPE_LORD) {
        return true;
    }

    return unit[ACTOR_FIGHTS] != 0 && type != TYPE_LADDERMAN;
}

// The estate's unit lists rather than the tiles around the flag: a loaded save
// leaves standing units out of the tiles until they move.
static bool troopsAtHill(const uint8_t *estate) {
    const uint8_t *list = estate + ESTATE_UNITS;

    for (int type = 0; type < UNIT_TYPES; ++type, list += 0x10) {
        const Handle *unit = *(const Handle *const *)list;
        const Handle *end = *(const Handle *const *)(list + 4);

        for (; unit && unit < end; ++unit) {
            const uint8_t *actor = resolveActor(unit->id);

            if (actor && countsAtHill(actor) &&
                kothAtHill(s_state, s16At(actor, OBJECT_X), s16At(actor, OBJECT_Y))) {
                return true;
            }
        }
    }

    return false;
}

static void readSeats(Seats *out) {
    memset(out, 0, sizeof(*out));

    for (int slot = 1; slot < PLAYER_COUNT; ++slot) {
        const uint8_t *player = playerAt(slot);

        if (!player || *(const int32_t *)(player + PLAYER_STATE) < -1) {
            continue;
        }

        const int castle = *(const int32_t *)(player + PLAYER_CASTLE);
        const int team = (int)word(TEAM_TABLE_RVA + (uintptr_t)slot * 4);
        uint8_t *estate = estateAt(castle);

        if (!estate || team <= 0 || team > MAX_TEAM || !stillPlaying(estate)) {
            continue;
        }

        out->at[castle].playing = true;
        out->at[castle].team = team;
        out->slot[castle] = slot;
    }
}

static KothPlace placeOf(int estate, const uint8_t *building) {
    return {estate, s16At(building, OBJECT_X), s16At(building, OBJECT_Y)};
}

static void pickHill(const Seats &seats) {
    KothPlace villages[KOTH_ESTATES];
    KothPlace castles[KOTH_ESTATES];
    int villageCount = 0;
    int castleCount = 0;

    for (int i = 1; i < KOTH_ESTATES; ++i) {
        uint8_t *estate = estateAt(i);

        if (!estate) {
            continue;
        }

        const uint8_t *flag = flagOf(estate);

        if (flag) {
            villages[villageCount++] = placeOf(i, flag);
        } else if (seats.at[i].playing) {
            Handle keep = {nullptr, 0};
            const Handle *found =
                ((KeepOfFn)(s_base + KEEP_OF_RVA))(estate + ESTATE_BUILDINGS, &keep);
            const uint8_t *building = resolveBuilding(found->id);

            if (building) {
                castles[castleCount++] = placeOf(i, building);
            }
        }
    }

    const int best = kothPickHill(villages, villageCount, castles, castleCount);

    if (best < 0) {
        s_state.hill = KOTH_HILL_NONE;
        return;
    }

    s_state.hill = KOTH_HILL_PICKED;
    s_state.estate = (uint32_t)villages[best].estate;
    s_state.tile = (uint32_t)villages[best].x | (uint32_t)villages[best].y << 16;
}

#ifdef DEBUG
// One line per step in koth_debug.txt beside the game: two players' files of the same
// match must be identical line for line.
static void logStep(const Seats &seats) {
    static FILE *file = nullptr;
    static uint32_t lastTick = 0;
    const uint32_t tick = word(WORLD_TICK_RVA);

    if (!file) {
        file = fopen("koth_debug.txt", "a");
    }

    if (!file) {
        return;
    }

    if (tick < lastTick || !lastTick) {
        fprintf(file, "---- target %u\n", s_state.target);
    }

    lastTick = tick;
    fprintf(
        file, "tick %u hill %u estate %u at %u,%u holder %d", tick, s_state.hill, s_state.estate,
        s_state.tile & 0xffff, s_state.tile >> 16, s_holder
    );

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (seats.at[i].playing) {
            fprintf(
                file, " [%d team %d%s %u]", i, seats.at[i].team, seats.at[i].atHill ? " here" : "",
                s_state.points[i]
            );
        }
    }

    fputc('\n', file);
    fflush(file);
}
#endif

static bool matchRuns() {
    return s_enabled && s_state.target && word(GAME_MODE_RVA) == 0 &&
           *(const uint8_t *)(s_base + LORDS_MATTER_RVA) != 0;
}

// Which screen comes up is this player's own; everything before it is the same on
// every client.
static void endMatch(uint8_t *mgr, const Seats &seats, int winner) {
    const uint8_t *estate = *(const uint8_t *const *)(s_base + LOCAL_ESTATE_RVA);

    if (mgr[MGR_WON] || mgr[MGR_LOST] || mgr[MGR_ENDING] || !estate) {
        return;
    }

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (seats.at[i].playing && seats.at[i].team == winner && estateAt(i) == estate) {
            ((EndMatchFn)(s_base + WIN_RVA))(mgr);
            return;
        }
    }

    ((EndMatchFn)(s_base + LOSE_RVA))(mgr);
}

static void step(uint8_t *mgr) {
    Seats &seats = s_seats;
    readSeats(&seats);
    s_stepped = true;

    if (s_state.hill == KOTH_HILL_UNPICKED) {
        pickHill(seats);
    }

    if (s_state.hill == KOTH_HILL_PICKED) {
        for (int i = 0; i < KOTH_ESTATES; ++i) {
            seats.at[i].atHill = seats.at[i].playing && troopsAtHill(estateAt(i));
        }
    }

    s_holder = kothHolder(seats.at);

    if (kothWinner(s_state, seats.at) == KOTH_NOBODY) {
        kothScore(&s_state, seats.at, s_holder);
    }

#ifdef DEBUG
    logStep(seats);
#endif

    const int winner = kothWinner(s_state, seats.at);

    if (winner != KOTH_NOBODY) {
        endMatch(mgr, seats, winner);
    }
}

// Stands in for the call to the stock victory check, on the same tick on every client.
static void __attribute__((thiscall)) checkVictory(uint8_t *mgr, uint32_t onLoad) {
    ((CheckVictoryFn)(s_base + CHECK_VICTORY_RVA))(mgr, onLoad);

    if (matchRuns()) {
        step(mgr);
    }
}

void kothSetTarget(uint32_t target) { s_target = target; }

void kothSetEnabled(bool enabled) {
    memset(&s_state, 0, sizeof(s_state));
    s_stepped = false;
    s_enabled = enabled && kothTargetValid(s_target);

    if (s_enabled) {
        s_state.target = s_target;
    }
}

void kothCapture(KothState *out) { *out = s_state; }

void kothRestore(const KothState &state) {
    if (s_enabled && kothStateValid(state)) {
        s_state = state;
    }
}

static void addName(wchar_t *names, int cap, int slot) {
    const uint8_t *player = playerAt(slot);
    const GameWString *name = nullptr;
    int length = (int)wcslen(names);

    if (player) {
        name = (const GameWString *)(player + PLAYER_NAME);
    }

    const wchar_t *text = gameWStringText(name);

    if (!text) {
        return;
    }

    if (length) {
        for (const wchar_t *p = L", "; *p && length < cap - 1; ++p) {
            names[length++] = *p;
        }
    }

    for (uint32_t i = 0; i < name->size && length < cap - 1; ++i) {
        names[length++] = text[i];
    }

    names[length] = 0;
}

void kothRead(KothView *out) {
    memset(out, 0, sizeof(*out));

    if (!matchRuns() || !s_stepped) {
        return;
    }

    const Seats &seats = s_seats;
    out->target = s_state.target;
    out->hill = s_state.hill;
    out->contested = s_holder == KOTH_CONTESTED;

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (!seats.at[i].playing) {
            continue;
        }

        const int team = seats.at[i].team;
        KothTeamView *view = nullptr;

        for (int t = 0; t < out->teamCount; ++t) {
            if (out->teams[t].team == team) {
                view = &out->teams[t];
            }
        }

        if (!view && out->teamCount < (int)(sizeof(out->teams) / sizeof(out->teams[0]))) {
            view = &out->teams[out->teamCount++];
            view->team = team;
            view->points = kothTeamPoints(s_state, seats.at, team);
            view->holds = s_holder == team;
        }

        if (view) {
            addName(view->names, sizeof(view->names) / sizeof(view->names[0]), seats.slot[i]);
        }
    }

    for (int i = 1; i < out->teamCount; ++i) {
        for (int j = i; j > 0 && out->teams[j].points > out->teams[j - 1].points; --j) {
            const KothTeamView moved = out->teams[j];
            out->teams[j] = out->teams[j - 1];
            out->teams[j - 1] = moved;
        }
    }
}

bool kothHillTile(int *x, int *y) {
    if (!matchRuns() || s_state.hill != KOTH_HILL_PICKED) {
        return false;
    }

    *x = (int)(s_state.tile & 0xffff);
    *y = (int)(s_state.tile >> 16);
    return true;
}

void kothShowHill() {
    if (!matchRuns() || s_state.hill != KOTH_HILL_PICKED) {
        return;
    }

    uint8_t *estate = estateAt((int)s_state.estate);
    uint8_t *flag = nullptr;
    float position[3] = {0, 0, 0};

    if (estate) {
        flag = flagOf(estate);
    }

    if (!flag) {
        return;
    }

    ((PositionOfFn)(s_base + BUILDING_POSITION_RVA))(flag, position);
    ((SetCameraFn)(s_base + CAMERA_SET_POSITION_RVA))((uint8_t *)(s_base + CAMERA_RVA), position);
    *(uint8_t *)(s_base + CAMERA_MOVED_RVA) = 1;
}

template <size_t N> static bool starts(uintptr_t rva, const uint8_t (&bytes)[N]) {
    return memcmp((const void *)(s_base + rva), bytes, N) == 0;
}

bool installKoth() {
    s_base = exeBase();
    uint8_t *site = (uint8_t *)(s_base + CHECK_SITE_RVA);
    int32_t rel = 0;
    memcpy(&rel, site + 1, sizeof(rel));

    if (site[0] != 0xe8 || (uintptr_t)site + 5 + rel != s_base + CHECK_VICTORY_RVA ||
        !starts(CHECK_VICTORY_RVA, PROLOGUE_CHECK) || !starts(WIN_RVA, PROLOGUE_WIN) ||
        !starts(LOSE_RVA, PROLOGUE_LOSE) || !starts(LORD_FALLEN_RVA, PROLOGUE_LORD) ||
        !starts(KEEP_OF_RVA, PROLOGUE_KEEP) || !starts(BUILDING_RESOLVE_RVA, PROLOGUE_RESOLVE) ||
        !starts(ACTOR_RESOLVE_RVA, PROLOGUE_RESOLVE) ||
        !starts(BUILDING_POSITION_RVA, PROLOGUE_POSITION) ||
        !starts(CAMERA_SET_POSITION_RVA, PROLOGUE_CAMERA)) {
        return false;
    }

    const int32_t ours = (int32_t)((uintptr_t)&checkVictory - ((uintptr_t)site + 5));
    DWORD oldProtect = 0;

    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }

    memcpy(site + 1, &ours, sizeof(ours));
    VirtualProtect(site, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    installKothPanel();
    installKothRing();
    return true;
}
