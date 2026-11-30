#include "riderProbe.h"

#ifndef DEBUG

void installRiderProbe() {}

#else

#include "../core/cleanFpu.h"
#include "../core/config.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/hotkey.h"
#include "../core/keybindWidget.h"
#include "../core/readableMemory.h"
#include "../core/screens.h"
#include "matchRules.h"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>

static const uintptr_t ACTOR_HANDLER_RVA = 0xdb8cb8;
static const uintptr_t SELECTION_BEGIN_OFF = 0xc;
static const uintptr_t SELECTION_END_OFF = 0x10;
static const uintptr_t SELECTION_CLASS_RVA = 0x1d71d98;
static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;
static const uintptr_t MEMBER_CLASS_RVA = 0xeb0e98;
static const uintptr_t CARRIER_CLASS_RVA = 0xebd3e8;
static const uintptr_t ACTOR_RESOLVE_RVA = 0x369360;
static const uintptr_t CLEAR_ACTIONS_RVA = 0x389f70;
static const uintptr_t PUSH_ACTION_RVA = 0x38a020;
static const uintptr_t SCRIPT_ACTION_CTOR_RVA = 0x390440;
static const uintptr_t OPERATOR_NEW_IAT_RVA = 0x500240;
static const uintptr_t SET_POSITION_RVA = 0x389080;
static const uintptr_t ROTY_IAT_RVA = 0x5007c0;
static const uintptr_t SCRIPT_ACTION_VT_RVA = 0x5f47b0;
static const uintptr_t TOWER_SMALL_VT_RVA = 0x5c18a4;
static const uintptr_t TOWER_LARGE_VT_RVA = 0x5c1c4c;

static const uintptr_t ACTOR_STATE = 0x20;
static const uintptr_t ACTOR_TILE = 0x30;
static const uintptr_t ACTOR_POS = 0x38;
static const uintptr_t ACTOR_HEALTH = 0x4c;
static const uintptr_t ACTOR_SPEED = 0xe0;
static const uintptr_t ACTOR_YAW = 0xec;
static const uintptr_t ACTOR_AT_REST = 0x137;
static const uintptr_t ACTOR_RENDER_POS = 0x13c;
static const uintptr_t ACTOR_RENDER_YAW = 0x148;
static const uintptr_t ACTOR_HANDLE = 0x154;
static const uintptr_t ACTOR_ACTIONS = 0x158;
static const uintptr_t ACTOR_DEFAULT_FLAGS_SLOT = 0x228;
static const uintptr_t RIDER_FLAG = 0x24b;
static const uintptr_t RIDER_OFFSET = 0x24c;
static const uintptr_t RIDER_REL_YAW = 0x258;
static const uintptr_t RIDER_CARRIER = 0x25c;
static const uintptr_t RIDER_CARRIER_ID = 0x260;
static const uintptr_t TOWER_FLAGS = 0x340;

static const int SEATS_PER_TOWER = 25;
static const int MAX_RIDERS = 200;
static const int MAX_TOWERS = 16;
static const int GRID = 5;
static const float GRID_HALF = 768.0f;
static const float DISMOUNT_X = 2304.0f;
static const float DEFAULT_DECK_SMALL = 3328.0f;
static const float DEFAULT_DECK_LARGE = 7000.0f;
static const float DEFAULT_SHIFT_SMALL = 0.0f;
static const float DEFAULT_SHIFT_LARGE = 384.0f;
static const DWORD REPORT_MS = 500;
static const int MAX_SELECTION = 256;
static const uint32_t SCRIPT_ACTION_SIZE = 0x28;

static const Hotkey KEY_ATTACH = {VK_F5, HK_CTRL | HK_SHIFT};
static const Hotkey KEY_DETACH = {VK_F6, HK_CTRL | HK_SHIFT};
static const Hotkey KEY_DUMP = {VK_F7, HK_CTRL | HK_SHIFT};

typedef void *(__attribute__((thiscall)) * ResolveFn)(
    void *mgr, void *cls, uint32_t index, uint32_t gen
);
typedef void(__attribute__((thiscall)) * ClearActionsFn)(void *actor);
typedef void(__attribute__((thiscall)) * PushActionFn)(
    void *actor, void *action, int parentStep, uint32_t flags
);
typedef void *(__attribute__((thiscall)) * ScriptActionCtorFn)(
    void *self, uint32_t id, uint32_t step
);
typedef uint32_t(__attribute__((thiscall)) * DefaultFlagsFn)(void *actor);
typedef void *(__cdecl *OperatorNewFn)(uint32_t size);
typedef void(__attribute__((thiscall)) * SetPositionFn)(void *actor, const float *pos);
typedef void(__attribute__((thiscall)) * RotyFn)(float *vec, float degrees);

struct Rider {
    uint32_t id;
    uint32_t towerId;
    int slot;
    bool gone;
    bool riding;
    uint32_t state;
    uint32_t actionSig;
};

static FILE *s_log = nullptr;
static Rider s_riders[MAX_RIDERS];
static int s_riderCount = 0;
static uint32_t s_lastTowerId = 0;
static uint32_t s_goneTowers[MAX_TOWERS];
static int s_goneTowerCount = 0;
static DWORD s_lastReport = 0;

static void plog(const char *fmt, ...) {
    if (!s_log) {
        return;
    }

    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(s_log, "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);

    va_list ap;
    va_start(ap, fmt);
    vfprintf(s_log, fmt, ap);
    va_end(ap);

    fputc('\n', s_log);
    fflush(s_log);
}

static void openLog() {
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);

    if (n == 0 || n >= MAX_PATH) {
        return;
    }

    char *slash = strrchr(path, '\\');

    if (!slash || (size_t)(slash + 1 - path) + sizeof("rider_probe.txt") > MAX_PATH) {
        return;
    }

    strcpy(slash + 1, "rider_probe.txt");
    s_log = fopen(path, "a");
    plog("=== rider probe loaded, exe base %08x", (unsigned)exeBase());
}

static const char *className(const uint8_t *object) {
    if (!observerReadable(object, 4)) {
        return "?";
    }

    const uintptr_t vtable = *(const uint32_t *)object;

    if (!observerReadable((const void *)(vtable - 4), 4)) {
        return "?";
    }

    const uintptr_t col = *(const uint32_t *)(vtable - 4);

    if (!observerReadable((const void *)col, 16)) {
        return "?";
    }

    const uintptr_t td = *(const uint32_t *)(col + 12);

    if (!observerReadable((const void *)(td + 8), 64)) {
        return "?";
    }

    const char *name = (const char *)(td + 8);

    if (strncmp(name, ".?AV", 4) == 0) {
        name += 4;
    }

    return name;
}

static uint32_t handleOf(const uint8_t *actor) {
    const uint32_t raw = *(const uint32_t *)(actor + ACTOR_HANDLE);
    return (raw << 16) | (raw >> 16);
}

static uint8_t *resolveActor(uintptr_t classRva, uint32_t id) {
    if (!id) {
        return nullptr;
    }

    const uintptr_t base = exeBase();
    ResolveFn resolve = (ResolveFn)(base + ACTOR_RESOLVE_RVA);
    return (uint8_t *)resolve(
        (void *)(base + ACTOR_MGR_RVA), (void *)(base + classRva), id >> 16, id
    );
}

static bool isTower(const uint8_t *actor) {
    const uintptr_t base = exeBase();
    const uintptr_t vtable = *(const uint32_t *)actor;
    return vtable == base + TOWER_SMALL_VT_RVA || vtable == base + TOWER_LARGE_VT_RVA;
}

static bool isLargeTower(const uint8_t *actor) {
    return *(const uint32_t *)actor == exeBase() + TOWER_LARGE_VT_RVA;
}

static int selectedActors(uint8_t **out, int max) {
    const uint8_t *handler = (const uint8_t *)(exeBase() + ACTOR_HANDLER_RVA);
    const uint32_t *entry = *(const uint32_t *const *)(handler + SELECTION_BEGIN_OFF);
    const uint32_t *end = *(const uint32_t *const *)(handler + SELECTION_END_OFF);
    int n = 0;

    for (; entry && entry < end && n < max; entry += 2) {
        uint8_t *actor = resolveActor(SELECTION_CLASS_RVA, entry[1]);

        if (actor) {
            out[n++] = actor;
        }
    }

    return n;
}

static int actionCount(const uint8_t *actor) {
    const uint32_t *begin = *(const uint32_t *const *)(actor + ACTOR_ACTIONS);
    const uint32_t *end = *(const uint32_t *const *)(actor + ACTOR_ACTIONS + 4);

    if (!begin || end <= begin) {
        return 0;
    }

    return (int)(end - begin);
}

static const uint8_t *topAction(const uint8_t *actor) {
    if (actionCount(actor) == 0) {
        return nullptr;
    }

    const uint32_t *end = *(const uint32_t *const *)(actor + ACTOR_ACTIONS + 4);
    return (const uint8_t *)end[-1];
}

static uint32_t actionSignature(const uint8_t *actor) {
    const uint8_t *top = topAction(actor);

    if (!top) {
        return 0;
    }

    const uint32_t count = (uint32_t)actionCount(actor) << 24;
    const uint32_t vtable = *(const uint32_t *)top;

    if (vtable == exeBase() + SCRIPT_ACTION_VT_RVA) {
        const uint32_t id = *(const uint32_t *)(top + 0x24);
        const uint32_t step = *(const uint32_t *)(top + 0x8);
        return (id << 8) ^ step ^ count;
    }

    return vtable ^ count;
}

static void pushBaseScript(uint8_t *unit) {
    const uintptr_t base = exeBase();
    OperatorNewFn allocate = *(OperatorNewFn *)(base + OPERATOR_NEW_IAT_RVA);
    void *memory = allocate(SCRIPT_ACTION_SIZE);

    if (!memory) {
        return;
    }

    void *action = ((ScriptActionCtorFn)(base + SCRIPT_ACTION_CTOR_RVA))(memory, 0, 0);
    DefaultFlagsFn defaultFlags =
        *(DefaultFlagsFn *)(*(const uint32_t *)unit + ACTOR_DEFAULT_FLAGS_SLOT);
    ((PushActionFn)(base + PUSH_ACTION_RVA))(unit, action, -1, defaultFlags(unit));
}

static void resetActions(uint8_t *unit) {
    ((ClearActionsFn)(exeBase() + CLEAR_ACTIONS_RVA))(unit);
    pushBaseScript(unit);
}

static void slotOffset(int slot, float shift, float *x, float *z) {
    const float step = (2.0f * GRID_HALF) / (float)(GRID - 1);
    *x = -GRID_HALF + (float)(slot % GRID) * step;
    *z = -GRID_HALF + (float)(slot / GRID) * step + shift;
}

static void towerFramePosition(const uint8_t *tower, float x, float y, float z, float *out) {
    float v[3] = {x, y, z};
    RotyFn roty = *(RotyFn *)(exeBase() + ROTY_IAT_RVA);
    roty(v, *(const float *)(tower + ACTOR_YAW));

    const float *tp = (const float *)(tower + ACTOR_POS);

    for (int i = 0; i < 3; ++i) {
        out[i] = tp[i] + v[i];
    }
}

static void expectedPosition(const uint8_t *rider, const uint8_t *tower, float *out) {
    const float *offset = (const float *)(rider + RIDER_OFFSET);
    towerFramePosition(tower, offset[0], offset[1], offset[2], out);
}

static void
attach(uint8_t *unit, uint8_t *tower, uint32_t towerId, int slot, float deckHeight, float shift) {
    resetActions(unit);

    float x = 0.0f;
    float z = 0.0f;
    slotOffset(slot, shift, &x, &z);

    const float towerYaw = *(const float *)(tower + ACTOR_YAW);
    const float relYaw = *(const float *)(unit + ACTOR_YAW) - towerYaw;

    *(float *)(unit + ACTOR_SPEED) = 0.0f;
    unit[ACTOR_AT_REST] = 1;
    unit[RIDER_FLAG] = 1;
    *(uint8_t **)(unit + RIDER_CARRIER) = tower;
    *(uint32_t *)(unit + RIDER_CARRIER_ID) = towerId;

    float *offset = (float *)(unit + RIDER_OFFSET);
    offset[0] = x;
    offset[1] = deckHeight;
    offset[2] = z;
    *(float *)(unit + RIDER_REL_YAW) = relYaw;

    float pos[3];
    expectedPosition(unit, tower, pos);
    ((SetPositionFn)(exeBase() + SET_POSITION_RVA))(unit, pos);
    *(float *)(unit + ACTOR_RENDER_YAW) = fmodf(towerYaw + relYaw, 360.0f);
}

static void detach(uint8_t *unit, const uint8_t *tower) {
    const float seatX = *(const float *)(unit + RIDER_OFFSET);
    const float seatZ = *(const float *)(unit + RIDER_OFFSET + 8);

    unit[RIDER_FLAG] = 0;
    unit[ACTOR_AT_REST] = 0;
    *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
    *(uint8_t **)(unit + RIDER_CARRIER) = nullptr;

    if (tower) {
        float pos[3];
        float x = DISMOUNT_X;

        if (seatX < 0.0f) {
            x = -DISMOUNT_X;
        }

        towerFramePosition(tower, x, 0.0f, seatZ, pos);
        ((SetPositionFn)(exeBase() + SET_POSITION_RVA))(unit, pos);
    }

    resetActions(unit);
}

static void logTower(const char *what, uint32_t towerId, const uint8_t *tower, int riders) {
    if (!tower) {
        plog("%s tower %08x: does not resolve, %d riders", what, (unsigned)towerId, riders);
        return;
    }

    const float *p = (const float *)(tower + ACTOR_POS);
    const uint8_t *f = tower + TOWER_FLAGS;
    int hp = *(const int32_t *)(tower + ACTOR_HEALTH) > 0;

    plog(
        "%s tower %08x %s state %u hp>0 %d pos (%.0f %.0f %.0f) yaw %.1f built %u docked %u "
        "destroyed %u "
        "dockPending %u, %d riders",
        what, (unsigned)towerId, className(tower),
        (unsigned)*(const uint32_t *)(tower + ACTOR_STATE), hp, p[0], p[1], p[2],
        *(const float *)(tower + ACTOR_YAW), f[0], f[1], f[2], f[3], riders
    );
}

static void describeActions(const uint8_t *actor, char *buf, size_t len) {
    const int count = actionCount(actor);
    const uint8_t *top = topAction(actor);

    if (!top) {
        snprintf(buf, len, "actions %d", count);
        return;
    }

    if (*(const uint32_t *)top == exeBase() + SCRIPT_ACTION_VT_RVA) {
        snprintf(
            buf, len, "actions %d top Script %#x step %u flags %08x", count,
            (unsigned)*(const uint32_t *)(top + 0x24), (unsigned)*(const uint32_t *)(top + 0x8),
            (unsigned)*(const uint32_t *)(top + 0x18)
        );
        return;
    }

    snprintf(
        buf, len, "actions %d top %s flags %08x", count, className(top),
        (unsigned)*(const uint32_t *)(top + 0x18)
    );
}

static void logRider(const char *what, const Rider &r, const uint8_t *unit, const uint8_t *tower) {
    if (!unit) {
        plog(
            "%s rider %d %08x on %08x: does not resolve (removed)", what, r.slot, (unsigned)r.id,
            (unsigned)r.towerId
        );
        return;
    }

    const float *p = (const float *)(unit + ACTOR_POS);
    const float *rp = (const float *)(unit + ACTOR_RENDER_POS);
    const uint32_t tile = *(const uint32_t *)(unit + ACTOR_TILE);
    char actions[128];
    describeActions(unit, actions, sizeof(actions));

    char error[64] = "no tower";

    if (tower && unit[RIDER_FLAG]) {
        float e[3];
        expectedPosition(unit, tower, e);
        snprintf(
            error, sizeof(error), "off-seat (%.0f %.0f %.0f)", p[0] - e[0], p[1] - e[1], p[2] - e[2]
        );
    }

    plog(
        "%s rider %d %08x on %08x %s state %u hp %.1f riding %u pos (%.0f %.0f %.0f) render (%.0f "
        "%.0f %.0f) %s "
        "tile %02x:%04x speed %.1f yaw %.1f %s",
        what, r.slot, (unsigned)r.id, (unsigned)r.towerId, className(unit),
        (unsigned)*(const uint32_t *)(unit + ACTOR_STATE), *(const float *)(unit + ACTOR_HEALTH),
        unit[RIDER_FLAG], p[0], p[1], p[2], rp[0], rp[1], rp[2], error, tile & 0xff, tile >> 8,
        *(const float *)(unit + ACTOR_SPEED), *(const float *)(unit + ACTOR_YAW), actions
    );
}

static int towersOfRiders(uint32_t *out, int max) {
    int n = 0;

    for (int i = 0; i < s_riderCount; ++i) {
        bool seen = false;

        for (int k = 0; k < n; ++k) {
            if (out[k] == s_riders[i].towerId) {
                seen = true;
                break;
            }
        }

        if (!seen && n < max) {
            out[n++] = s_riders[i].towerId;
        }
    }

    return n;
}

static int ridersOn(uint32_t towerId) {
    int n = 0;

    for (int i = 0; i < s_riderCount; ++i) {
        if (s_riders[i].towerId == towerId) {
            ++n;
        }
    }

    return n;
}

static void report(const char *what) {
    uint32_t towers[MAX_TOWERS];
    const int n = towersOfRiders(towers, MAX_TOWERS);

    for (int t = 0; t < n; ++t) {
        const uint8_t *tower = resolveActor(CARRIER_CLASS_RVA, towers[t]);
        logTower(what, towers[t], tower, ridersOn(towers[t]));

        for (int i = 0; i < s_riderCount; ++i) {
            if (s_riders[i].towerId == towers[t]) {
                logRider(what, s_riders[i], resolveActor(MEMBER_CLASS_RVA, s_riders[i].id), tower);
            }
        }
    }
}

static int freeSlot(uint32_t towerId) {
    for (int slot = 0; slot < SEATS_PER_TOWER; ++slot) {
        bool used = false;

        for (int i = 0; i < s_riderCount; ++i) {
            if (s_riders[i].towerId == towerId && s_riders[i].slot == slot) {
                used = true;
                break;
            }
        }

        if (!used) {
            return slot;
        }
    }

    return -1;
}

static void onAttach() {
    if (!gameScreenUp() || !matchRulesSinglePlayer()) {
        plog("attach refused: needs a single-player match");
        MessageBeep(MB_ICONHAND);
        return;
    }

    uint8_t *selected[MAX_SELECTION];
    const int n = selectedActors(selected, MAX_SELECTION);
    uint8_t *tower = nullptr;

    for (int i = 0; i < n; ++i) {
        if (isTower(selected[i])) {
            tower = selected[i];
            break;
        }
    }

    if (tower) {
        s_lastTowerId = handleOf(tower);
    } else {
        tower = resolveActor(CARRIER_CLASS_RVA, s_lastTowerId);
    }

    if (!tower) {
        plog("attach refused: no siege tower selected (selection has %d actors)", n);
        MessageBeep(MB_ICONHAND);
        return;
    }

    const uint32_t towerId = handleOf(tower);
    float deckHeight = configFloat("riderProbe", "DeckHeightSmall", DEFAULT_DECK_SMALL);
    float shift = configFloat("riderProbe", "SeatShiftSmall", DEFAULT_SHIFT_SMALL);

    if (isLargeTower(tower)) {
        deckHeight = configFloat("riderProbe", "DeckHeightLarge", DEFAULT_DECK_LARGE);
        shift = configFloat("riderProbe", "SeatShiftLarge", DEFAULT_SHIFT_LARGE);
    }

    int attached = 0;

    for (int i = 0; i < n; ++i) {
        uint8_t *unit = selected[i];

        if (isTower(unit) || unit[RIDER_FLAG]) {
            continue;
        }

        if (*(const uint32_t *)(unit + ACTOR_STATE) != 2 ||
            *(const int32_t *)(unit + ACTOR_HEALTH) <= 0) {
            plog(
                "skipped %s %08x: not alive and active", className(unit), (unsigned)handleOf(unit)
            );
            continue;
        }

        const int slot = freeSlot(towerId);

        if (slot < 0 || s_riderCount >= MAX_RIDERS) {
            plog(
                "tower %08x full (%d seats), %s not attached", (unsigned)towerId, SEATS_PER_TOWER,
                className(unit)
            );
            break;
        }

        attach(unit, tower, towerId, slot, deckHeight, shift);

        Rider &r = s_riders[s_riderCount++];
        r.id = handleOf(unit);
        r.towerId = towerId;
        r.slot = slot;
        r.gone = false;
        r.riding = true;
        r.state = *(const uint32_t *)(unit + ACTOR_STATE);
        r.actionSig = actionSignature(unit);
        ++attached;
    }

    plog(
        "attached %d of %d selected to %s %08x, deck height %.0f, seat shift %.0f, %d riders on "
        "it, %d riders in all",
        attached, n, className(tower), (unsigned)towerId, deckHeight, shift, ridersOn(towerId),
        s_riderCount
    );
    report("after attach:");
    MessageBeep(attached ? MB_OK : MB_ICONHAND);
}

static bool selectionHas(uint8_t *const *selected, int n, uint32_t id) {
    for (int i = 0; i < n; ++i) {
        if (handleOf(selected[i]) == id) {
            return true;
        }
    }

    return false;
}

static bool riderSelected(const Rider &r, uint8_t *const *selected, int n) {
    return selectionHas(selected, n, r.towerId) || selectionHas(selected, n, r.id);
}

static void onDetach() {
    uint8_t *selected[MAX_SELECTION];
    const int n = selectedActors(selected, MAX_SELECTION);
    bool scoped = false;

    for (int i = 0; i < s_riderCount; ++i) {
        if (riderSelected(s_riders[i], selected, n)) {
            scoped = true;
            break;
        }
    }

    const int before = s_riderCount;
    int detached = 0;

    for (int i = s_riderCount - 1; i >= 0; --i) {
        if (scoped && !riderSelected(s_riders[i], selected, n)) {
            continue;
        }

        uint8_t *unit = resolveActor(MEMBER_CLASS_RVA, s_riders[i].id);

        if (unit && unit[RIDER_FLAG]) {
            detach(unit, resolveActor(CARRIER_CLASS_RVA, s_riders[i].towerId));
            ++detached;
        }

        s_riders[i] = s_riders[--s_riderCount];
    }

    const char *scope = "all riders, nothing relevant selected";

    if (scoped) {
        scope = "riders of the selected towers and selected riders";
    }

    plog("detached %d (%s), %d of %d riders left", detached, scope, s_riderCount, before);
    report("after detach:");

    int repaired = 0;

    for (int i = 0; i < n; ++i) {
        uint8_t *unit = selected[i];

        if (isTower(unit) || unit[RIDER_FLAG] || actionCount(unit) != 0) {
            continue;
        }

        if (*(const uint32_t *)(unit + ACTOR_STATE) != 2 ||
            *(const int32_t *)(unit + ACTOR_HEALTH) <= 0) {
            continue;
        }

        pushBaseScript(unit);
        ++repaired;
    }

    if (repaired) {
        plog("gave %d selected units with no actions their base script", repaired);
    }

    MessageBeep(MB_OK);
}

static void onDump() {
    uint8_t *selected[MAX_SELECTION];
    const int n = selectedActors(selected, MAX_SELECTION);
    plog("dump: selection has %d actors", n);

    for (int i = 0; i < n; ++i) {
        const float *p = (const float *)(selected[i] + ACTOR_POS);
        char actions[128];
        describeActions(selected[i], actions, sizeof(actions));
        plog(
            "  selected %08x %s state %u riding %u pos (%.0f %.0f %.0f) yaw %.1f %s",
            (unsigned)handleOf(selected[i]), className(selected[i]),
            (unsigned)*(const uint32_t *)(selected[i] + ACTOR_STATE), selected[i][RIDER_FLAG], p[0],
            p[1], p[2], *(const float *)(selected[i] + ACTOR_YAW), actions
        );
    }

    report("dump:");
}

static bool towerAlreadyGone(uint32_t towerId) {
    for (int i = 0; i < s_goneTowerCount; ++i) {
        if (s_goneTowers[i] == towerId) {
            return true;
        }
    }

    return false;
}

static void watchRiders() {
    uint32_t towers[MAX_TOWERS];
    const int nTowers = towersOfRiders(towers, MAX_TOWERS);

    for (int t = 0; t < nTowers; ++t) {
        if (!resolveActor(CARRIER_CLASS_RVA, towers[t]) && !towerAlreadyGone(towers[t])) {
            plog("event: tower %08x no longer resolves", (unsigned)towers[t]);

            if (s_goneTowerCount < MAX_TOWERS) {
                s_goneTowers[s_goneTowerCount++] = towers[t];
            }
        }
    }

    for (int i = 0; i < s_riderCount; ++i) {
        Rider &r = s_riders[i];

        if (r.gone) {
            continue;
        }

        const uint8_t *tower = resolveActor(CARRIER_CLASS_RVA, r.towerId);
        const uint8_t *unit = resolveActor(MEMBER_CLASS_RVA, r.id);

        if (!unit) {
            r.gone = true;
            logRider("event:", r, nullptr, tower);
            continue;
        }

        const bool riding = unit[RIDER_FLAG] != 0;
        const uint32_t state = *(const uint32_t *)(unit + ACTOR_STATE);
        const uint32_t sig = actionSignature(unit);

        if (riding != r.riding || state != r.state || sig != r.actionSig) {
            const char *what = "event: action changed:";

            if (state != r.state) {
                what = "event: state changed:";
            }

            if (riding != r.riding) {
                what = "event: riding flag changed:";
            }

            logRider(what, r, unit, tower);
            r.riding = riding;
            r.state = state;
            r.actionSig = sig;
        }
    }

    const DWORD now = GetTickCount();

    if (now - s_lastReport >= REPORT_MS) {
        s_lastReport = now;
        report("tick:");
    }
}

static bool pressed(const Hotkey &hk, bool &prev) {
    const bool down = hotkeyHeld(hk);
    const bool edge = down && !prev && !keybindCaptureActive() && gameWindowFocused();
    prev = down;
    return edge;
}

static void riderProbeTick() {
    static bool attachPrev = false;
    static bool detachPrev = false;
    static bool dumpPrev = false;

    const bool doAttach = pressed(KEY_ATTACH, attachPrev);
    const bool doDetach = pressed(KEY_DETACH, detachPrev);
    const bool doDump = pressed(KEY_DUMP, dumpPrev);

    if (s_riderCount > 0 && !gameScreenUp()) {
        plog("match over: forgetting %d riders", s_riderCount);
        s_riderCount = 0;
        s_lastTowerId = 0;
        s_goneTowerCount = 0;
    }

    if (!doAttach && !doDetach && !doDump && s_riderCount == 0) {
        return;
    }

    cleanFpu([&] {
        if (doAttach) {
            onAttach();
        }

        if (doDetach) {
            onDetach();
        }

        if (doDump) {
            onDump();
        }

        if (s_riderCount > 0) {
            watchRiders();
        }
    });
}

void installRiderProbe() {
    openLog();
    registerFrameTick(riderProbeTick);
}

#endif
