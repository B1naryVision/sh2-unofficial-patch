#include "decomRecom.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// A disbanded troop hands its peasant back where it stood, and the peasant walks
// to the keep, instead of the stock "new peasant arrives at a hovel". A gameplay
// change, so a match option switched by patches/matchRules.cpp. Sites, bytes and
// the reverse-engineering trail live in docs/features/decom-recom.md.

// Soldier::disband (vtable slot 0x15c of the 20 troop classes), right after the
// state write: `mov eax,[ecx+0x58]` / `cmp eax,0x20`, the start of the refund.
static const uintptr_t SITE_RVA = 0xf6423;
static const uintptr_t EPILOGUE_RVA = 0xf6468;
static const uint8_t SITE_STOCK[6] = {0x8b, 0x41, 0x58, 0x83, 0xf8, 0x20};

// The engine calls and globals the stock refund uses, every one checked at
// install against the stock instruction that uses it.
static const uintptr_t PLAYER_TABLE_RVA = 0x6e8bd8;
static const uintptr_t KEEP_OF_RVA = 0x6af60; // thiscall (player+0x20, out), ret 4
static const uintptr_t BUILDING_MGR_RVA = 0x6e5f40;
static const uintptr_t RESOLVE_BUILDING_RVA = 0x368550; // ret 0xc
static const uintptr_t KEEP_CLASS_RVA = 0xea3c20;
static const uintptr_t PEASANT_ARRIVES_RVA = 0x8fa20; // the stock refund, also population growth
static const uintptr_t DOOR_OF_RVA = 0x8f370; // thiscall (building, out), ret 4
static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;
static const uintptr_t CREATE_ACTOR_RVA = 0x369dd0; // ret 0x10
static const uintptr_t RESOLVE_ACTOR_RVA = 0x369360; // ret 0xc
static const uintptr_t PEASANT_CLASS_RVA = 0xeb4610;
static const uintptr_t REGION_MAP_RVA = 0x1d01788;
static const uintptr_t REACHABLE_RVA = 0x383f70; // ret 0xc
static const uintptr_t HOVEL_HANDOFF_RVA = 0x11f7b0;
static const uintptr_t NO_TILE_RVA = 0xc794d0;

// The stock refund's hovel loop, entered with its own frame: esi = keep,
// [ebp-0x20] = the new peasant, [ebp-0x18] = the location reachability is
// tested from. It returns through the stock function's epilogue.
static const uintptr_t HOVEL_LOOP_RVA = 0x8fa76;

static const uintptr_t ACTOR_LOCATION = 0x30;
static const uintptr_t OWNER_SLOT = 0x58; // actors and buildings alike
static const uintptr_t ACTOR_MOVER = 0x60; // what the reachability test reads
static const uintptr_t PLAYER_BUILDINGS = 0x20;
static const uint32_t PLAYER_SLOTS = 0x20;
static const uint32_t PEASANT_TYPE = 0x12;

enum AnchorKind { ANCHOR_BYTES, ANCHOR_CALL, ANCHOR_OPERAND };

struct Anchor {
    uintptr_t rva;
    AnchorKind kind;
    uintptr_t value; // call target or operand, as an RVA
    const uint8_t *bytes;
    size_t length;
};

static const uint8_t EPILOGUE_STOCK[4] = {0x8b, 0xe5, 0x5d, 0xc3};
static const uint8_t ARRIVES_PROLOGUE[9] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x30, 0x53, 0x56, 0x57};
static const uint8_t PUSH_PEASANT_TYPE[2] = {0x6a, 0x12};
static const uint8_t LOOP_HEAD[12] = {0x8b, 0x76, 0x58, 0x83, 0xfe, 0x20,
                                      0x0f, 0x83, 0xe0, 0x00, 0x00, 0x00};
static const uint8_t LOOP_REACH_ARGS[12] = {0x8b, 0x4d, 0xe0, 0x50, 0x8d, 0x45,
                                            0xe8, 0x83, 0xc1, 0x60, 0x50, 0x51};
static const uint8_t LOOP_HANDOFF_ARGS[5] = {0x8b, 0x4d, 0xe0, 0x57, 0x56};
static const uint8_t LOOP_EPILOGUE[7] = {0x5f, 0x5e, 0x5b, 0x8b, 0xe5, 0x5d, 0xc3};

static const Anchor ANCHORS[] = {
    {SITE_RVA, ANCHOR_BYTES, 0, SITE_STOCK, sizeof(SITE_STOCK)},
    {EPILOGUE_RVA, ANCHOR_BYTES, 0, EPILOGUE_STOCK, sizeof(EPILOGUE_STOCK)},
    {0xf642e, ANCHOR_OPERAND, PLAYER_TABLE_RVA, nullptr, 0},
    {0xf643d, ANCHOR_CALL, KEEP_OF_RVA, nullptr, 0},
    {0xf644f, ANCHOR_OPERAND, KEEP_CLASS_RVA, nullptr, 0},
    {0xf6454, ANCHOR_OPERAND, BUILDING_MGR_RVA, nullptr, 0},
    {0xf6458, ANCHOR_CALL, RESOLVE_BUILDING_RVA, nullptr, 0},
    {0xf6463, ANCHOR_CALL, PEASANT_ARRIVES_RVA, nullptr, 0},
    {PEASANT_ARRIVES_RVA, ANCHOR_BYTES, 0, ARRIVES_PROLOGUE, sizeof(ARRIVES_PROLOGUE)},
    {0x8fa2f, ANCHOR_CALL, DOOR_OF_RVA, nullptr, 0},
    {0x8fa3b, ANCHOR_BYTES, 0, PUSH_PEASANT_TYPE, sizeof(PUSH_PEASANT_TYPE)},
    {0x8fa43, ANCHOR_OPERAND, ACTOR_MGR_RVA, nullptr, 0},
    {0x8fa47, ANCHOR_CALL, CREATE_ACTOR_RVA, nullptr, 0},
    {0x8fa5d, ANCHOR_OPERAND, PEASANT_CLASS_RVA, nullptr, 0},
    {0x8fa66, ANCHOR_CALL, RESOLVE_ACTOR_RVA, nullptr, 0},
    {HOVEL_LOOP_RVA, ANCHOR_BYTES, 0, LOOP_HEAD, sizeof(LOOP_HEAD)},
    {0x8fb08, ANCHOR_OPERAND, NO_TILE_RVA, nullptr, 0},
    {0x8fb28, ANCHOR_BYTES, 0, LOOP_REACH_ARGS, sizeof(LOOP_REACH_ARGS)},
    {0x8fb35, ANCHOR_OPERAND, REGION_MAP_RVA, nullptr, 0},
    {0x8fb39, ANCHOR_CALL, REACHABLE_RVA, nullptr, 0},
    {0x8fb58, ANCHOR_BYTES, 0, LOOP_HANDOFF_ARGS, sizeof(LOOP_HANDOFF_ARGS)},
    {0x8fb5d, ANCHOR_CALL, HOVEL_HANDOFF_RVA, nullptr, 0},
    {0x8fb62, ANCHOR_BYTES, 0, LOOP_EPILOGUE, sizeof(LOOP_EPILOGUE)},
};

static const int ANCHOR_COUNT = (int)(sizeof(ANCHORS) / sizeof(ANCHORS[0]));

struct Location {
    uint32_t lo;
    uint32_t hi;
};

struct HandleRef {
    void *object;
    uint32_t handle;
};

typedef HandleRef *(__attribute__((thiscall)) * KeepOfFn)(void *buildings, HandleRef *out);
typedef uint8_t *(__attribute__((thiscall)) * ResolveFn)(
    void *manager, void *classId, uint32_t high, uint32_t handle
);
typedef void(__attribute__((thiscall)) * PeasantArrivesFn)(void *keep);
typedef Location *(__attribute__((thiscall)) * DoorOfFn)(void *building, Location *out);
typedef HandleRef *(__attribute__((thiscall)) * CreateActorFn)(
    void *manager, HandleRef *out, uint32_t slot, uint32_t type, const Location *at
);
typedef bool(__attribute__((thiscall)) * ReachableFn)(
    void *regions, void *mover, const Location *from, const Location *to
);
typedef void (*HovelLoopFn)(void *keep, void *peasant, const Location *from);

extern "C" {
uintptr_t g_decomEpilogue = 0;
uintptr_t g_decomHovelLoop = 0;
void decomDisband(uint8_t *soldier);
void decomDisbandHook();
void decomHovelLoop();
}

static uintptr_t s_base = 0;
static uint8_t s_sitePatched[6];
static bool s_ready = false;
static bool s_enabled = false;

static void *at(uintptr_t rva) { return (void *)(s_base + rva); }

static bool anchorHolds(const Anchor &anchor) {
    const uint8_t *site = (const uint8_t *)at(anchor.rva);
    uint32_t operand = 0;

    if (anchor.kind == ANCHOR_BYTES) {
        return memcmp(site, anchor.bytes, anchor.length) == 0;
    }

    if (anchor.kind == ANCHOR_CALL) {
        int32_t rel = 0;

        if (site[0] != 0xe8) {
            return false;
        }

        memcpy(&rel, site + 1, sizeof(rel));

        return (uintptr_t)site + 5 + rel == s_base + anchor.value;
    }

    // An absolute operand is base-relocated, so it is compared with the rebuilt
    // address, never with the bytes on disk.
    memcpy(&operand, site, sizeof(operand));

    return operand == (uint32_t)(s_base + anchor.value);
}

static bool isNoTile(const Location &location) {
    const Location *noTile = (const Location *)at(NO_TILE_RVA);

    return location.lo == noTile->lo && location.hi == noTile->hi;
}

// A new peasant where the soldier stood. When no path leads from there to the
// keep's door, the stock hovel loop takes over and moves it into the first
// hovel reachable from the door, exactly as it would have the stock peasant.
static void peasantOnTheSpot(const uint8_t *soldier, uint8_t *keep) {
    Location spot = *(const Location *)(soldier + ACTOR_LOCATION);
    Location door = {0, 0};
    HandleRef created = {nullptr, 0};

    // A unit with no tile (the sentinel would index past the region table) gets
    // the stock arrival instead.
    if (isNoTile(spot)) {
        ((PeasantArrivesFn)at(PEASANT_ARRIVES_RVA))(keep);
        return;
    }

    ((DoorOfFn)at(DOOR_OF_RVA))(keep, &door);

    uint32_t slot = *(const uint32_t *)(keep + OWNER_SLOT);
    HandleRef *ref = ((CreateActorFn)at(CREATE_ACTOR_RVA))(
        at(ACTOR_MGR_RVA), &created, slot, PEASANT_TYPE, &spot
    );
    uint32_t handle = ref->handle;

    if (handle == 0) {
        return;
    }

    uint8_t *peasant = ((ResolveFn)at(RESOLVE_ACTOR_RVA))(
        at(ACTOR_MGR_RVA), at(PEASANT_CLASS_RVA), handle >> 16, handle
    );

    if (!peasant) {
        return;
    }

    ReachableFn reachable = (ReachableFn)at(REACHABLE_RVA);

    if (reachable(at(REGION_MAP_RVA), peasant + ACTOR_MOVER, &spot, &door)) {
        return;
    }

    reinterpret_cast<HovelLoopFn>(&decomHovelLoop)(keep, peasant, &door);
}

// The stock refund's own keep lookup, then the peasant. Where the stock code
// would dereference a missing player (and crash) this does nothing.
void decomDisband(uint8_t *soldier) {
    uint32_t slot = *(const uint32_t *)(soldier + OWNER_SLOT);
    HandleRef scratch = {nullptr, 0};

    if (slot >= PLAYER_SLOTS) {
        return;
    }

    uint8_t *player = ((uint8_t **)at(PLAYER_TABLE_RVA))[slot];

    if (!player) {
        return;
    }

    HandleRef *keepRef = ((KeepOfFn)at(KEEP_OF_RVA))(player + PLAYER_BUILDINGS, &scratch);
    uint32_t handle = keepRef->handle;

    if (handle == 0) {
        return;
    }

    uint8_t *keep = ((ResolveFn)at(RESOLVE_BUILDING_RVA))(
        at(BUILDING_MGR_RVA), at(KEEP_CLASS_RVA), handle >> 16, handle
    );

    if (!keep) {
        return;
    }

    peasantOnTheSpot(soldier, keep);
}

// Jumped to from the site with ecx = the soldier and Soldier::disband's frame
// live. esi, edi and ebx survive the cdecl call, which is all its epilogue needs.
__declspec(naked) void decomDisbandHook() {
    __asm__ volatile("pushl %ecx\n\t"
                     "call _decomDisband\n\t"
                     "addl $4, %esp\n\t"
                     "jmp *_g_decomEpilogue\n\t");
}

// cdecl (keep, peasant, from). Builds the frame the stock refund has at its
// hovel loop and jumps in; the loop returns through the stock epilogue, a plain
// `ret`, so the caller pops the arguments.
__declspec(naked) void decomHovelLoop() {
    __asm__ volatile("pushl %ebp\n\t"
                     "movl %esp, %ebp\n\t"
                     "subl $0x30, %esp\n\t"
                     "pushl %ebx\n\t"
                     "pushl %esi\n\t"
                     "pushl %edi\n\t"
                     "movl 8(%ebp), %esi\n\t"
                     "movl 12(%ebp), %eax\n\t"
                     "movl %eax, -0x20(%ebp)\n\t"
                     "movl 16(%ebp), %eax\n\t"
                     "movl (%eax), %ecx\n\t"
                     "movl %ecx, -0x18(%ebp)\n\t"
                     "movl 4(%eax), %ecx\n\t"
                     "movl %ecx, -0x14(%ebp)\n\t"
                     "jmp *_g_decomHovelLoop\n\t");
}

static void writeCode(uintptr_t address, const uint8_t *bytes, size_t len) {
    DWORD oldProtect = 0;

    VirtualProtect((void *)address, len, PAGE_EXECUTE_READWRITE, &oldProtect);
    memcpy((void *)address, bytes, len);
    VirtualProtect((void *)address, len, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void *)address, len);
}

bool installDecomRecom() {
    s_base = (uintptr_t)GetModuleHandleA(NULL);

    // All or nothing: the hook reimplements the stock refund's head and borrows
    // its tail, so every piece of both has to be the stock code.
    for (int i = 0; i < ANCHOR_COUNT; ++i) {
        if (!anchorHolds(ANCHORS[i])) {
            return false;
        }
    }

    g_decomEpilogue = s_base + EPILOGUE_RVA;
    g_decomHovelLoop = s_base + HOVEL_LOOP_RVA;

    int32_t disp = (int32_t)((uintptr_t)&decomDisbandHook - (s_base + SITE_RVA + 5));

    s_sitePatched[0] = 0xe9;
    memcpy(s_sitePatched + 1, &disp, sizeof(disp));
    s_sitePatched[5] = 0x90;
    s_ready = true;

    return true;
}

// Called on the simulation thread only, so no disband is half-way through the
// site while it is rewritten.
void decomRecomSetEnabled(bool enabled) {
    if (!s_ready || enabled == s_enabled) {
        return;
    }

    if (enabled) {
        writeCode(s_base + SITE_RVA, s_sitePatched, sizeof(s_sitePatched));
    } else {
        writeCode(s_base + SITE_RVA, SITE_STOCK, sizeof(SITE_STOCK));
    }

    s_enabled = enabled;
}

bool decomRecomAvailable() { return s_ready; }
