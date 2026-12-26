#include "towerRiders.h"
#include "../core/chatCommand.h"
#include "../core/cleanFpu.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/keybindWidget.h"
#include "../core/screens.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/features/tower-riders.md.

static const uintptr_t ATTACK_ACTOR_EXECUTE_SLOT_RVA = 0x5c667c;
static const uintptr_t ATTACK_ACTOR_EXECUTE_RVA = 0x1e3400;
static const uintptr_t TOWER_SMALL_THINK_SLOT_RVA = 0x5c18f0;
static const uintptr_t TOWER_LARGE_THINK_SLOT_RVA = 0x5c1c98;
static const uintptr_t TOWER_THINK_RVA = 0x186870;
static const uintptr_t CAN_ATTACK_SITE_RVA = 0x23151e;
static const uintptr_t CAN_ATTACK_RVA = 0xf0a20;
static const uintptr_t HOVER_TARGET_SITE_RVA = 0x2316d9;
static const uintptr_t HOVER_TARGET_RVA = 0xf0af0;
static const uintptr_t CURSOR_INDEX_RVA = 0x6892ac; // MouseCursors+4: the cursor drawn
static const uint32_t CURSOR_LADDER = 4;
static const uintptr_t PICK_RELATION_SITE_RVA = 0xf1b4b; // in the target picker 0x4f19f0
static const uintptr_t IS_ENEMY_RVA = 0x21a30;
static const uintptr_t GAME_RVA = 0xd781d0; // S2Game
static const uintptr_t ATTACK_ACTOR_POST_RVA = 0xf38a0;

static const uintptr_t ACTOR_HANDLER_RVA = 0xdb8cb8;
static const uintptr_t SELECTION_BEGIN_OFF = 0xc;
static const uintptr_t SELECTION_END_OFF = 0x10;
static const uintptr_t LOCAL_SLOT_RVA = 0x6e8c5c;
static const uintptr_t PLAYER_TABLE_RVA = 0x6e8bd8;
static const uintptr_t GAME_FLAGS_RVA = 0xd781d5; // byte S2Game+5: order sounds off when set

static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;
static const uintptr_t ACTOR_RESOLVE_RVA = 0x369360;
static const uintptr_t SELECTION_CLASS_RVA = 0x1d71d98;
static const uintptr_t MEMBER_CLASS_RVA = 0xeb0e98;
static const uintptr_t CARRIER_CLASS_RVA = 0xebd3e8;
static const uintptr_t HORSE_CLASS_RVA = 0xeb6578;
static const uintptr_t CLAN_MGR_RVA = 0xc7937c;
static const uintptr_t CLAN_RESOLVE_RVA = 0x374e20;
static const uintptr_t CLAN_BY_SERIAL_RVA = 0x374ee0;
static const uintptr_t CLAN_CLASS_RVA = 0x1941184;
static const uintptr_t TROOP_CLAN_CLASS_RVA = 0xebee58;
static const uintptr_t GROUP_SOUND_RVA = 0x1993d0;

static const uintptr_t CLEAR_ACTIONS_RVA = 0x389f70;
static const uintptr_t PUSH_ACTION_RVA = 0x38a020;
static const uintptr_t SCRIPT_ACTION_CTOR_RVA = 0x390440;
static const uintptr_t SET_POSITION_RVA = 0x389080;
static const uintptr_t OPERATOR_NEW_IAT_RVA = 0x500240;
static const uintptr_t ROTY_IAT_RVA = 0x5007c0;
static const uintptr_t GOTO_LOCATION_VT_RVA = 0x5f4738;
static const uintptr_t SCRIPT_ACTION_VT_RVA = 0x5f47b0;

// The rider fix. S2Actor::handleMessage, thrown script 0xbc4 step 0, calls the
// flight launch here (its only caller), and vtable +0x170 is "can attack this
// building" (thiscall, 3 args, ret 0xc), asked by orders, the cursor and
// Soldier::attackBuilding before it clears the action stack.
static const uintptr_t LAUNCH_SITE_RVA = 0xeb28a;
static const uintptr_t LAUNCH_RVA = 0xe3670;
static const uintptr_t VT_CAN_ATTACK_BUILDING = 0x170;
static const uintptr_t CAN_ATTACK_BUILDING_RVAS[] = {
    0xe5230, // most actors: the caller's own answer
    0x175ba0, // Outlaw: always
    0x111a80, // Thief: only the buildings it steals from
};
static const uintptr_t NEVER_ATTACKS_BUILDING_RVA = 0xfda80; // ranged classes
static const uintptr_t TOWER_SMALL_VT_RVA = 0x5c18a4;
static const uintptr_t TOWER_LARGE_VT_RVA = 0x5c1c4c;
static const uintptr_t KNIGHT_VT_RVA = 0x5ac234;

// Every Soldier class that walks: the census in the doc, less HorseArcher and
// LightCavalry, which are always mounted. A Knight boards only on foot.
static const uintptr_t FOOT_SOLDIER_VT_RVAS[] = {
    0x5b0d3c, // Archer
    0x5aace4, // ArmedPeasant
    0x5ab22c, // Assassin
    0x5ae9ec, // AxeThrower
    0x5aef4c, // Berserker
    0x5af9fc, // BoatWarrior
    0x5ab784, // Crossbowman
    0x5abcfc, // Engineer
    0x5ac234, // Knight
    0x5ac73c, // Ladderman
    0x5acc34, // Maceman
    0x5ad10c, // Monk
    0x5afeb4, // Outlaw
    0x5ad5ac, // Pikeman
    0x5ada84, // Spearman
    0x5adf74, // Swordsman
    0x5b0894, // Thief
    0x5ae48c, // WarriorMonk
};

static const int FOOT_SOLDIER_COUNT =
    sizeof(FOOT_SOLDIER_VT_RVAS) / sizeof(FOOT_SOLDIER_VT_RVAS[0]);

static const uintptr_t ACTOR_STATE = 0x20;
static const uintptr_t ACTOR_TILE = 0x30;
static const uintptr_t ACTOR_POS = 0x38;
static const uintptr_t ACTOR_HEALTH = 0x4c;
static const uintptr_t ACTOR_OWNER = 0x58;
static const uintptr_t ACTOR_SPEED = 0xe0;
static const uintptr_t ACTOR_YAW = 0xec;
static const uintptr_t ACTOR_AT_REST = 0x137;
static const uintptr_t ACTOR_RENDER_YAW = 0x148;
static const uintptr_t ACTOR_HANDLE = 0x154;
static const uintptr_t ACTOR_ACTIONS = 0x158;
static const uintptr_t VT_MOVE_TO = 0x98;
static const uintptr_t VT_DEFAULT_FLAGS = 0x228;
static const uintptr_t RIDER_FLAG = 0x24b;
static const uintptr_t RIDER_OFFSET = 0x24c;
static const uintptr_t RIDER_REL_YAW = 0x258;
static const uintptr_t RIDER_CARRIER = 0x25c;
static const uintptr_t RIDER_CARRIER_ID = 0x260;
static const uintptr_t KNIGHT_HORSE_ID = 0x444;
static const uintptr_t KNIGHT_MOUNTED = 0x448;
static const uintptr_t TOWER_BUILT = 0x340;
static const uintptr_t TOWER_DESTROYED = 0x342;
static const uintptr_t PLAYER_UNITS = 0x674;
static const uintptr_t GOTO_TARGET_X = 0x24;
static const uintptr_t GOTO_TARGET_Z = 0x28;
static const uintptr_t ACTION_FLAGS = 0x18;
static const uintptr_t SCRIPT_ID = 0x24;
static const uintptr_t ACTOR_MASK_CACHE = 0x16c;

static const uintptr_t CHORE_CLAN = 0x8;
static const uintptr_t CHORE_CLAN_ID = 0xc;
static const uintptr_t CHORE_SERIAL = 0x10;
static const uintptr_t CHORE_PLAYER = 0x14;
static const uintptr_t CHORE_TARGET_ID = 0x1c;

static const int UNIT_TYPES = 0x71;
static const int MAX_PLAYERS = 0x20;
static const int ACTIVE = 2;
static const uint32_t ACCEPTS_MOVE = 0x80;
static const uint32_t SCRIPT_ACTION_SIZE = 0x28;

static const int SEATS = 25;
static const int GRID = 5;
static const float GRID_HALF = 768.0f;
static const float SMALL_DECK_HEIGHT = 3328.0f;
static const float LARGE_DECK_HEIGHT = 7000.0f;
static const float SMALL_SEAT_SHIFT = 0.0f;
static const float LARGE_SEAT_SHIFT = 384.0f;
static const float DISMOUNT_BEHIND = -2304.0f;
static const float BOARD_RANGE = 1792.0f;
static const float WALK_TARGET_RANGE = 3072.0f;

static const int MAX_DISMOUNT_TOWERS = 16;
static const int MAX_DISMOUNT_RIDERS = 256;
static const int MAX_SELECTION = 256;

static const uint8_t PROLOGUE_RESOLVE[7] = {0x55, 0x8b, 0xec, 0x0f, 0xb7, 0x45, 0x0c};
static const uint8_t PROLOGUE_CLAN_BY_SERIAL[7] = {0x55, 0x8b, 0xec, 0x56, 0x8b, 0x71, 0x1c};
static const uint8_t PROLOGUE_CLEAR_ACTIONS[7] = {0x53, 0x8b, 0xd9, 0x80, 0xbb, 0x39, 0x01};
static const uint8_t PROLOGUE_PUSH_ACTION[7] = {0x55, 0x8b, 0xec, 0x56, 0x8b, 0xf1, 0x80};
static const uint8_t PROLOGUE_SCRIPT_CTOR[8] = {0x55, 0x8b, 0xec, 0x8b, 0x55, 0x0c, 0x8b, 0xc1};
static const uint8_t PROLOGUE_SET_POSITION[8] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x10, 0x56, 0x57};
static const uint8_t PROLOGUE_GROUP_SOUND[6] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x48};
static const uint8_t PROLOGUE_SEH[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
static const uint8_t PROLOGUE_CAN_ATTACK[7] = {0x55, 0x8b, 0xec, 0x8b, 0x45, 0x0c, 0x83};
static const uint8_t PROLOGUE_IS_ENEMY[8] = {0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x0c, 0x57};
static const uint8_t PROLOGUE_EXECUTE[6] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x08};
static const uint8_t PROLOGUE_LAUNCH[7] = {0x55, 0x8b, 0xec, 0xd9, 0x45, 0x0c, 0x56};

typedef void *(__attribute__((thiscall)) * ResolveFn)(
    void *mgr, void *cls, uint32_t index, uint32_t gen
);
typedef uint32_t *(__attribute__((thiscall)) * ClanBySerialFn)(
    void *mgr, uint32_t *out, uint32_t serial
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
typedef void(__attribute__((thiscall)) * MoveToFn)(void *actor, float x, float z, int layer);
typedef void(__attribute__((thiscall)) * GroupSoundFn)(void *clan, bool isMove);
typedef void(__attribute__((thiscall)) * AttackPostFn)(
    void *handler, int slot, void *target, uint32_t targetId
);
typedef void(__attribute__((thiscall)) * ExecuteFn)(void *chore);
typedef bool(__attribute__((thiscall)) * ThinkFn)(void *tower);
typedef uint32_t(__attribute__((thiscall)) * CanAttackFn)(void *handler, void *actor, uint32_t id);
typedef void(__attribute__((thiscall)) * HoverTargetFn)(void *handler, void *actor, uint32_t id);
typedef bool(__attribute__((thiscall)) * CanAttackBuildingFn)(
    void *unit, uint32_t allowed, uint32_t building, uint32_t buildingId
);

struct DeckSpec {
    float height;
    float shift;
};

static uintptr_t s_base = 0;
static bool s_ready = false;
static bool s_enabled = false;
static bool s_dismountInstalled = false;
static Hotkey s_dismountKey = {'U', 0};

static bool s_fixReady = false;
static bool s_fixEnabled = false;
static uint32_t s_canAttackBuildingStock[FOOT_SOLDIER_COUNT]; // 0: slot left alone

static uintptr_t rva(uintptr_t offset) { return s_base + offset; }

static uint32_t handleOf(const uint8_t *actor) {
    const uint32_t raw = *(const uint32_t *)(actor + ACTOR_HANDLE);
    return (raw << 16) | (raw >> 16);
}

static uint8_t *resolveActor(uintptr_t classRva, uint32_t id) {
    if (!id) {
        return nullptr;
    }

    ResolveFn resolve = (ResolveFn)rva(ACTOR_RESOLVE_RVA);
    return (uint8_t *)resolve((void *)rva(ACTOR_MGR_RVA), (void *)rva(classRva), id >> 16, id);
}

static uint8_t *resolveClan(uintptr_t classRva, uint32_t id) {
    if (!id) {
        return nullptr;
    }

    ResolveFn resolve = (ResolveFn)rva(CLAN_RESOLVE_RVA);
    return (uint8_t *)resolve((void *)rva(CLAN_MGR_RVA), (void *)rva(classRva), id >> 16, id);
}

static uint32_t vtableOf(const uint8_t *object) { return *(const uint32_t *)object; }

static bool isTower(const uint8_t *actor) {
    const uint32_t vtable = vtableOf(actor);
    return vtable == rva(TOWER_SMALL_VT_RVA) || vtable == rva(TOWER_LARGE_VT_RVA);
}

static DeckSpec deckOf(const uint8_t *tower) {
    DeckSpec spec = {SMALL_DECK_HEIGHT, SMALL_SEAT_SHIFT};

    if (vtableOf(tower) == rva(TOWER_LARGE_VT_RVA)) {
        spec.height = LARGE_DECK_HEIGHT;
        spec.shift = LARGE_SEAT_SHIFT;
    }

    return spec;
}

static bool alive(const uint8_t *actor) {
    return *(const uint32_t *)(actor + ACTOR_STATE) == ACTIVE &&
           *(const int32_t *)(actor + ACTOR_HEALTH) > 0;
}

static bool towerAccepts(const uint8_t *tower) {
    return alive(tower) && tower[TOWER_BUILT] != 0 && tower[TOWER_DESTROYED] == 0;
}

static bool knightMounted(const uint8_t *knight) {
    const uint32_t horse = *(const uint32_t *)(knight + KNIGHT_HORSE_ID);

    if (!resolveActor(HORSE_CLASS_RVA, horse)) {
        return false;
    }

    return knight[KNIGHT_MOUNTED] != 0;
}

static bool footSoldier(const uint8_t *actor) {
    const uint32_t vtable = vtableOf(actor);

    for (int i = 0; i < FOOT_SOLDIER_COUNT; ++i) {
        if (vtable != rva(FOOT_SOLDIER_VT_RVAS[i])) {
            continue;
        }

        if (vtable == rva(KNIGHT_VT_RVA)) {
            return !knightMounted(actor);
        }

        return true;
    }

    return false;
}

static bool canBoard(const uint8_t *unit, uint32_t player) {
    return footSoldier(unit) && alive(unit) && unit[RIDER_FLAG] == 0 &&
           *(const uint32_t *)(unit + ACTOR_OWNER) == player;
}

static const uint8_t *playerObject(uint32_t player) {
    if (player >= (uint32_t)MAX_PLAYERS) {
        return nullptr;
    }

    return *(const uint8_t *const *)(rva(PLAYER_TABLE_RVA) + player * 4);
}

// The player's own unit list, one vector per unit type, in the order the
// simulation keeps it: the same on every client.
template <typename Fn> static void forEachUnit(uint32_t player, Fn fn) {
    const uint8_t *object = playerObject(player);

    if (!object) {
        return;
    }

    const uint8_t *record = object + PLAYER_UNITS + 4;

    for (int type = 0; type < UNIT_TYPES; ++type, record += 0x10) {
        const uint32_t *entry = *(const uint32_t *const *)record;
        const uint32_t *end = *(const uint32_t *const *)(record + 4);

        for (; entry && entry < end; entry += 2) {
            uint8_t *unit = resolveActor(MEMBER_CLASS_RVA, entry[1]);

            if (unit) {
                fn(unit);
            }
        }
    }
}

static void towerFramePoint(const uint8_t *tower, float x, float y, float z, float *out) {
    float v[3] = {x, y, z};
    RotyFn roty = *(RotyFn *)rva(ROTY_IAT_RVA);
    roty(v, *(const float *)(tower + ACTOR_YAW));

    const float *p = (const float *)(tower + ACTOR_POS);

    for (int i = 0; i < 3; ++i) {
        out[i] = p[i] + v[i];
    }
}

static float groundDistanceSquared(float ax, float az, float bx, float bz) {
    const float dx = ax - bx;
    const float dz = az - bz;
    return dx * dx + dz * dz;
}

static void seatOffset(int seat, float shift, float *x, float *z) {
    const float step = (2.0f * GRID_HALF) / (float)(GRID - 1);
    *x = -GRID_HALF + (float)(seat % GRID) * step;
    *z = -GRID_HALF + (float)(seat / GRID) * step + shift;
}

static int seatOf(const uint8_t *rider, float shift) {
    const float step = (2.0f * GRID_HALF) / (float)(GRID - 1);
    const float *offset = (const float *)(rider + RIDER_OFFSET);
    const int column = (int)floorf((offset[0] + GRID_HALF) / step + 0.5f);
    const int row = (int)floorf((offset[2] - shift + GRID_HALF) / step + 0.5f);

    if (column < 0 || column >= GRID || row < 0 || row >= GRID) {
        return -1;
    }

    return row * GRID + column;
}

static void pushBaseScript(uint8_t *unit, uint32_t clearFlags) {
    OperatorNewFn allocate = *(OperatorNewFn *)rva(OPERATOR_NEW_IAT_RVA);
    void *memory = allocate(SCRIPT_ACTION_SIZE);

    if (!memory) {
        return;
    }

    void *action = ((ScriptActionCtorFn)rva(SCRIPT_ACTION_CTOR_RVA))(memory, 0, 0);
    DefaultFlagsFn defaultFlags = *(DefaultFlagsFn *)(vtableOf(unit) + VT_DEFAULT_FLAGS);
    const uint32_t flags = defaultFlags(unit) & ~clearFlags;
    ((PushActionFn)rva(PUSH_ACTION_RVA))(unit, action, -1, flags);
}

static void resetActions(uint8_t *unit, uint32_t clearFlags) {
    ((ClearActionsFn)rva(CLEAR_ACTIONS_RVA))(unit);
    pushBaseScript(unit, clearFlags);
}

// A rider's base script lacks the "accepts a move" bit, so Soldier::moveTo
// refuses every move order until the Dismount command sets it down.
static void seat(uint8_t *unit, uint8_t *tower, uint32_t towerId, int seatIndex) {
    const DeckSpec deck = deckOf(tower);
    float x = 0.0f;
    float z = 0.0f;
    seatOffset(seatIndex, deck.shift, &x, &z);

    resetActions(unit, ACCEPTS_MOVE);

    const float towerYaw = *(const float *)(tower + ACTOR_YAW);
    const float relYaw = *(const float *)(unit + ACTOR_YAW) - towerYaw;

    *(float *)(unit + ACTOR_SPEED) = 0.0f;
    unit[ACTOR_AT_REST] = 1;
    unit[RIDER_FLAG] = 1;
    *(uint8_t **)(unit + RIDER_CARRIER) = tower;
    *(uint32_t *)(unit + RIDER_CARRIER_ID) = towerId;

    float *offset = (float *)(unit + RIDER_OFFSET);
    offset[0] = x;
    offset[1] = deck.height;
    offset[2] = z;
    *(float *)(unit + RIDER_REL_YAW) = relYaw;

    float pos[3];
    towerFramePoint(tower, x, deck.height, z, pos);
    ((SetPositionFn)rva(SET_POSITION_RVA))(unit, pos);
    *(float *)(unit + ACTOR_RENDER_YAW) = fmodf(towerYaw + relYaw, 360.0f);
}

static void setDown(uint8_t *unit, const uint8_t *tower) {
    const float seatX = *(const float *)(unit + RIDER_OFFSET);

    unit[RIDER_FLAG] = 0;
    unit[ACTOR_AT_REST] = 0;
    *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
    *(uint8_t **)(unit + RIDER_CARRIER) = nullptr;

    if (tower) {
        float pos[3];
        towerFramePoint(tower, seatX, 0.0f, DISMOUNT_BEHIND, pos);
        ((SetPositionFn)rva(SET_POSITION_RVA))(unit, pos);
    }

    resetActions(unit, 0);
}

static bool walkingTo(const uint8_t *unit, float x, float z) {
    const uint32_t *action = *(const uint32_t *const *)(unit + ACTOR_ACTIONS);
    const uint32_t *end = *(const uint32_t *const *)(unit + ACTOR_ACTIONS + 4);
    const float range = WALK_TARGET_RANGE * WALK_TARGET_RANGE;

    for (; action && action < end; ++action) {
        const uint8_t *a = (const uint8_t *)*action;

        if (!a || vtableOf(a) != rva(GOTO_LOCATION_VT_RVA)) {
            continue;
        }

        const float gx = *(const float *)(a + GOTO_TARGET_X);
        const float gz = *(const float *)(a + GOTO_TARGET_Z);

        if (groundDistanceSquared(gx, gz, x, z) <= range) {
            return true;
        }
    }

    return false;
}

// Simulation: runs inside the tower's own per-tick update, on every client in
// the same order, and reads nothing but saved game state.
static void seatArrivals(uint8_t *tower) {
    if (!towerAccepts(tower)) {
        return;
    }

    const uint32_t towerId = handleOf(tower);
    const uint32_t owner = *(const uint32_t *)(tower + ACTOR_OWNER);
    const DeckSpec deck = deckOf(tower);
    const float tx = *(const float *)(tower + ACTOR_POS);
    const float tz = *(const float *)(tower + ACTOR_POS + 8);
    const float range = BOARD_RANGE * BOARD_RANGE;
    bool taken[SEATS] = {};
    bool pending = false;

    forEachUnit(owner, [&](uint8_t *unit) {
        if (*(const uint32_t *)(unit + RIDER_CARRIER_ID) != towerId) {
            return;
        }

        if (unit[RIDER_FLAG] == 0) {
            pending = true;
            return;
        }

        const int s = seatOf(unit, deck.shift);

        if (s >= 0) {
            taken[s] = true;
        }
    });

    if (!pending) {
        return;
    }

    forEachUnit(owner, [&](uint8_t *unit) {
        if (unit[RIDER_FLAG] != 0 || *(const uint32_t *)(unit + RIDER_CARRIER_ID) != towerId) {
            return;
        }

        const float ux = *(const float *)(unit + ACTOR_POS);
        const float uz = *(const float *)(unit + ACTOR_POS + 8);

        if (!alive(unit)) {
            *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
            return;
        }

        if (groundDistanceSquared(ux, uz, tx, tz) > range) {
            if (!walkingTo(unit, tx, tz)) {
                *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
            }

            return;
        }

        int free = -1;

        for (int s = 0; s < SEATS; ++s) {
            if (!taken[s]) {
                free = s;
                break;
            }
        }

        if (free < 0) {
            *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
            return;
        }

        taken[free] = true;
        seat(unit, tower, towerId, free);
    });
}

// The stock executor's own clan lookup: by handle, or rebuilt from the
// selection serial when the handle no longer resolves.
static uint8_t *choreTroopClan(uint8_t *chore) {
    uint32_t id = *(uint32_t *)(chore + CHORE_CLAN_ID);
    uint8_t *clan = resolveClan(CLAN_CLASS_RVA, id);

    if (clan) {
        *(uint8_t **)(chore + CHORE_CLAN) = clan;
    } else {
        uint32_t handle[2] = {0, 0};
        ClanBySerialFn bySerial = (ClanBySerialFn)rva(CLAN_BY_SERIAL_RVA);
        bySerial((void *)rva(CLAN_MGR_RVA), handle, *(uint32_t *)(chore + CHORE_SERIAL));
        *(uint32_t *)(chore + CHORE_CLAN) = handle[0];
        *(uint32_t *)(chore + CHORE_CLAN_ID) = handle[1];
        id = handle[1];
    }

    return resolveClan(TROOP_CLAN_CLASS_RVA, id);
}

template <typename Fn> static void forEachMember(const uint8_t *troopClan, Fn fn) {
    const uint32_t *group = *(const uint32_t *const *)(troopClan + 0x14);
    const uint32_t *groupEnd = *(const uint32_t *const *)(troopClan + 0x18);

    for (; group && group < groupEnd; ++group) {
        const uint8_t *g = (const uint8_t *)*group;

        if (!g) {
            continue;
        }

        const uint32_t *entry = *(const uint32_t *const *)(g + 0x8);
        const uint32_t *entryEnd = *(const uint32_t *const *)(g + 0xc);

        for (; entry && entry < entryEnd; entry += 2) {
            uint8_t *unit = resolveActor(MEMBER_CLASS_RVA, entry[1]);

            if (unit) {
                fn(unit);
            }
        }
    }
}

static void board(uint8_t *chore, uint8_t *tower, uint32_t player) {
    uint8_t *troopClan = choreTroopClan(chore);

    if (!troopClan || !towerAccepts(tower)) {
        return;
    }

    const uint32_t towerId = handleOf(tower);
    const float tx = *(const float *)(tower + ACTOR_POS);
    const float tz = *(const float *)(tower + ACTOR_POS + 8);
    const int layer = *(const uint8_t *)(tower + ACTOR_TILE);
    bool ordered = false;

    forEachMember(troopClan, [&](uint8_t *unit) {
        if (!canBoard(unit, player)) {
            return;
        }

        *(uint32_t *)(unit + RIDER_CARRIER_ID) = towerId;
        *(uint8_t **)(unit + RIDER_CARRIER) = nullptr;

        MoveToFn moveTo = *(MoveToFn *)(vtableOf(unit) + VT_MOVE_TO);
        moveTo(unit, tx, tz, layer);
        ordered = true;
    });

    const int local = *(const int *)rva(LOCAL_SLOT_RVA);

    if (ordered && (int)player == local && *(const uint8_t *)rva(GAME_FLAGS_RVA) == 0) {
        ((GroupSoundFn)rva(GROUP_SOUND_RVA))(troopClan, true);
    }
}

static bool ridesOn(const uint8_t *unit, uint32_t towerId, uint32_t player) {
    return unit[RIDER_FLAG] != 0 && *(const uint32_t *)(unit + RIDER_CARRIER_ID) == towerId &&
           *(const uint32_t *)(unit + ACTOR_OWNER) == player;
}

// The order's own selection decides who gets off: with the tower in it, every
// rider of that tower; otherwise only the selected riders of that tower. The
// riders are gathered first, since setting one down changes its actions.
static void dismount(uint8_t *chore, uint8_t *target, uint32_t player) {
    const uint32_t towerId = *(const uint32_t *)(target + RIDER_CARRIER_ID);
    const uint8_t *tower = resolveActor(CARRIER_CLASS_RVA, towerId);
    const uint8_t *troopClan = choreTroopClan(chore);
    uint8_t *riders[MAX_DISMOUNT_RIDERS];
    int count = 0;
    bool wholeTower = false;

    if (troopClan) {
        forEachMember(troopClan, [&](uint8_t *unit) {
            if (handleOf(unit) == towerId) {
                wholeTower = true;
            }
        });
    }

    if (wholeTower) {
        forEachUnit(player, [&](uint8_t *unit) {
            if (ridesOn(unit, towerId, player) && count < MAX_DISMOUNT_RIDERS) {
                riders[count++] = unit;
            }
        });
    } else if (troopClan) {
        forEachMember(troopClan, [&](uint8_t *unit) {
            if (ridesOn(unit, towerId, player) && count < MAX_DISMOUNT_RIDERS) {
                riders[count++] = unit;
            }
        });
    }

    if (count == 0) {
        riders[count++] = target;
    }

    for (int i = 0; i < count; ++i) {
        setDown(riders[i], tower);
    }
}

// AttackActorChore aimed at its own player's siege tower means "board it", and
// aimed at its own player's seated rider means "set that rider's tower down".
// The stock interface never orders an attack on its own units.
static void __attribute__((thiscall)) attackActorExecute(uint8_t *chore) {
    ExecuteFn stock = (ExecuteFn)rva(ATTACK_ACTOR_EXECUTE_RVA);

    if (!s_enabled) {
        stock(chore);
        return;
    }

    const uint32_t player = chore[CHORE_PLAYER];
    uint8_t *target = resolveActor(MEMBER_CLASS_RVA, *(const uint32_t *)(chore + CHORE_TARGET_ID));

    if (!target || *(const uint32_t *)(target + ACTOR_OWNER) != player) {
        stock(chore);
        return;
    }

    if (isTower(target)) {
        board(chore, target, player);
        return;
    }

    if (target[RIDER_FLAG] != 0) {
        dismount(chore, target, player);
        return;
    }

    stock(chore);
}

static bool __attribute__((thiscall)) towerThink(uint8_t *tower) {
    const bool result = ((ThinkFn)rva(TOWER_THINK_RVA))(tower);

    if (s_enabled) {
        seatArrivals(tower);
    }

    return result;
}

template <typename Fn> static void forEachSelected(Fn fn) {
    const uint8_t *handler = (const uint8_t *)rva(ACTOR_HANDLER_RVA);
    const uint32_t *entry = *(const uint32_t *const *)(handler + SELECTION_BEGIN_OFF);
    const uint32_t *end = *(const uint32_t *const *)(handler + SELECTION_END_OFF);

    for (; entry && entry < end; entry += 2) {
        uint8_t *actor = resolveActor(SELECTION_CLASS_RVA, entry[1]);

        if (actor) {
            fn(actor);
        }
    }
}

// Interface only: a right-click on your own siege tower with foot soldiers
// selected counts as an attack, so the stock dispatcher posts the order.
// Interface only: the local player's built, standing siege tower, clicked or
// hovered with at least one unit selected that can board it.
static bool boardableByLocalSelection(uint32_t id) {
    const int local = *(const int *)rva(LOCAL_SLOT_RVA);
    const uint8_t *tower = resolveActor(MEMBER_CLASS_RVA, id);

    if (local < 0 || !tower || !isTower(tower) || !towerAccepts(tower) ||
        *(const uint32_t *)(tower + ACTOR_OWNER) != (uint32_t)local) {
        return false;
    }

    bool boarder = false;

    forEachSelected([&](uint8_t *unit) {
        if (canBoard(unit, (uint32_t)local)) {
            boarder = true;
        }
    });

    return boarder;
}

// A right-click on your own siege tower with foot soldiers selected counts as an
// attack, so the stock dispatcher posts the order.
static uint32_t __attribute__((thiscall)) canAttack(void *handler, void *actor, uint32_t id) {
    const uint32_t result = ((CanAttackFn)rva(CAN_ATTACK_RVA))(handler, actor, id);

    if (result || !s_enabled) {
        return result;
    }

    if (boardableByLocalSelection(id)) {
        return 1;
    }

    return result;
}

// The dispatcher's hover pass has just set the attack cursor for that "attack";
// a boardable tower gets the ladder cursor instead, and skips the stock marking of
// units that cannot attack the target.
static void __attribute__((thiscall)) hoverTarget(void *handler, void *actor, uint32_t id) {
    if (s_enabled && boardableByLocalSelection(id)) {
        *(uint32_t *)rva(CURSOR_INDEX_RVA) = CURSOR_LADDER;
        return;
    }

    ((HoverTargetFn)rva(HOVER_TARGET_RVA))(handler, actor, id);
}

// The order dispatcher's target picker (0x4f19f0) skips every candidate its
// owner does not count as an enemy, so it never returns the player's own units.
// This stands in for that one relation test, with the candidate in esi: the
// local player's boardable siege tower passes, everything else gets the stock
// answer.
extern "C" {
uintptr_t g_towerRidersIsEnemy = 0;
bool towerRidersPickOwnTower(const uint8_t *actor);
void towerRidersPickRelation();
}

bool towerRidersPickOwnTower(const uint8_t *actor) {
    return s_enabled && isTower(actor) && boardableByLocalSelection(handleOf(actor));
}

// thiscall (S2Game, owner, slot), ret 8, like the stock test it replaces.
__declspec(naked) void towerRidersPickRelation() {
    __asm__ volatile("pushl %ecx\n\t"
                     "pushl %esi\n\t"
                     "call _towerRidersPickOwnTower\n\t"
                     "addl $4, %esp\n\t"
                     "popl %ecx\n\t"
                     "testb %al, %al\n\t"
                     "jz 1f\n\t"
                     "movb $1, %al\n\t"
                     "ret $8\n\t"
                     "1:\n\t"
                     "jmp *_g_towerRidersIsEnemy\n\t");
}

// One order per tower. Its target is a selected rider when there is one, so the
// executor's fallback (no selection to read) only sets down a rider the player
// chose; with only the tower selected, any rider of it marks the order.
static void postDismounts() {
    const int local = *(const int *)rva(LOCAL_SLOT_RVA);

    if (local < 0) {
        return;
    }

    uint32_t towers[MAX_DISMOUNT_TOWERS];
    uint8_t *targets[MAX_DISMOUNT_TOWERS];
    int count = 0;

    forEachSelected([&](uint8_t *actor) {
        if (*(const uint32_t *)(actor + ACTOR_OWNER) != (uint32_t)local) {
            return;
        }

        uint32_t towerId = 0;
        uint8_t *rider = nullptr;

        if (isTower(actor)) {
            towerId = handleOf(actor);
        } else if (actor[RIDER_FLAG] != 0) {
            towerId = *(const uint32_t *)(actor + RIDER_CARRIER_ID);
            rider = actor;
        }

        if (!towerId) {
            return;
        }

        for (int i = 0; i < count; ++i) {
            if (towers[i] == towerId) {
                if (!targets[i]) {
                    targets[i] = rider;
                }

                return;
            }
        }

        if (count < MAX_DISMOUNT_TOWERS) {
            towers[count] = towerId;
            targets[count] = rider;
            ++count;
        }
    });

    AttackPostFn post = (AttackPostFn)rva(ATTACK_ACTOR_POST_RVA);

    for (int i = 0; i < count; ++i) {
        uint8_t *rider = targets[i];

        if (!rider) {
            forEachUnit((uint32_t)local, [&](uint8_t *unit) {
                if (!rider && ridesOn(unit, towers[i], (uint32_t)local)) {
                    rider = unit;
                }
            });
        }

        if (rider) {
            post((void *)rva(ACTOR_HANDLER_RVA), local, rider, handleOf(rider));
        }
    }
}

static void dismountTick() {
    static bool prev = false;
    const bool down = hotkeyHeld(s_dismountKey);
    const bool edge = down && !prev && !keybindCaptureActive() && gameWindowFocused();
    prev = down;

    if (!edge || !s_enabled || !gameScreenUp() || chatOpen()) {
        return;
    }

    cleanFpu(postDismounts);
}

static bool bytesAre(uintptr_t offset, const uint8_t *expected, size_t length) {
    return memcmp((const void *)rva(offset), expected, length) == 0;
}

static bool slotHolds(uintptr_t slotRva, uintptr_t functionRva) {
    return *(const uint32_t *)rva(slotRva) == (uint32_t)rva(functionRva);
}

// mov ecx, <object> / call <target>; the object's address is base-relocated,
// so the operand is rebuilt rather than compared to disk bytes.
static bool thiscallSiteIsStock(uintptr_t siteRva, uintptr_t objectRva, uintptr_t targetRva) {
    const uint8_t *site = (const uint8_t *)rva(siteRva);
    uint32_t operand = 0;
    int32_t rel = 0;

    memcpy(&operand, site - 4, sizeof(operand));
    memcpy(&rel, site + 1, sizeof(rel));

    return site[-5] == 0xb9 && operand == (uint32_t)rva(objectRva) && site[0] == 0xe8 &&
           (uintptr_t)site + 5 + rel == rva(targetRva);
}

static void writeDword(uintptr_t address, uint32_t value) {
    DWORD oldProtect = 0;

    VirtualProtect((void *)address, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
    memcpy((void *)address, &value, 4);
    VirtualProtect((void *)address, 4, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void *)address, 4);
}

static void retargetCall(uintptr_t site, uintptr_t target) {
    writeDword(site + 1, (uint32_t)(target - (site + 5)));
}

// Seating took the "accepts a move" bit off the rider's base script. A thrown
// rider that survives the landing gets it back, or it would refuse every order.
static void restoreMoveOrders(uint8_t *unit) {
    DefaultFlagsFn defaultFlags = *(DefaultFlagsFn *)(vtableOf(unit) + VT_DEFAULT_FLAGS);
    const uint32_t flags = defaultFlags(unit);
    const uint32_t seated = flags & ~ACCEPTS_MOVE;
    uint8_t *const *action = *(uint8_t *const *const *)(unit + ACTOR_ACTIONS);
    uint8_t *const *end = *(uint8_t *const *const *)(unit + ACTOR_ACTIONS + 4);

    for (; action && action < end; ++action) {
        uint8_t *a = *action;

        if (!a || vtableOf(a) != rva(SCRIPT_ACTION_VT_RVA) || *(const uint32_t *)(a + SCRIPT_ID)) {
            continue;
        }

        if (*(const uint32_t *)(a + ACTION_FLAGS) == seated) {
            *(uint32_t *)(a + ACTION_FLAGS) = flags;
        }
    }

    *(int32_t *)(unit + ACTOR_MASK_CACHE) = -1;
}

// A lethal hit's thrown script launches the unit from where it stands, but slot
// 17 puts a rider back on its seat every tick, so the flight never moves and the
// unit lies on the deck. Leaving the seat at the launch lets the stock flight,
// landing and fall damage run. Simulation: called from the unit's own script.
extern "C" {
uintptr_t g_towerRidersLaunch = 0;
void towerRidersThrown(uint8_t *unit);
void towerRidersLaunchHook();
}

void towerRidersThrown(uint8_t *unit) {
    if (!s_fixEnabled || unit[RIDER_FLAG] == 0) {
        return;
    }

    unit[RIDER_FLAG] = 0;
    *(uint32_t *)(unit + RIDER_CARRIER_ID) = 0;
    *(uint8_t **)(unit + RIDER_CARRIER) = nullptr;
    restoreMoveOrders(unit);
}

// thiscall (actor, 8 stack args), ret 0x20, like the launch it stands in front of.
__declspec(naked) void towerRidersLaunchHook() {
    __asm__ volatile("pushl %ecx\n\t"
                     "pushl %ecx\n\t"
                     "call _towerRidersThrown\n\t"
                     "addl $4, %esp\n\t"
                     "popl %ecx\n\t"
                     "jmp *_g_towerRidersLaunch\n\t");
}

// A rider cannot reach a building from its seat, but the stock answer ignores
// height, so melee riders struck any building beside the tower. Saying no here
// also keeps Soldier::attackBuilding from replacing the rider's base script.
static bool __attribute__((thiscall))
riderCanAttackBuilding(uint8_t *unit, uint32_t allowed, uint32_t building, uint32_t buildingId) {
    const uint32_t vtable = vtableOf(unit);

    for (int i = 0; i < FOOT_SOLDIER_COUNT; ++i) {
        if (!s_canAttackBuildingStock[i] || vtable != rva(FOOT_SOLDIER_VT_RVAS[i])) {
            continue;
        }

        if (s_fixEnabled && unit[RIDER_FLAG] != 0) {
            return false;
        }

        CanAttackBuildingFn stock = (CanAttackBuildingFn)s_canAttackBuildingStock[i];
        return stock(unit, allowed, building, buildingId);
    }

    return false;
}

static bool knownCanAttackBuilding(uint32_t function) {
    const int count = sizeof(CAN_ATTACK_BUILDING_RVAS) / sizeof(CAN_ATTACK_BUILDING_RVAS[0]);

    for (int i = 0; i < count; ++i) {
        if (function == (uint32_t)rva(CAN_ATTACK_BUILDING_RVAS[i])) {
            return true;
        }
    }

    return false;
}

bool installTowerRiderFix() {
    s_base = exeBase();

    const uint8_t *site = (const uint8_t *)rva(LAUNCH_SITE_RVA);
    int32_t rel = 0;
    memcpy(&rel, site + 1, sizeof(rel));

    if (site[0] != 0xe8 || (uintptr_t)site + 5 + rel != rva(LAUNCH_RVA) ||
        !bytesAre(LAUNCH_RVA, PROLOGUE_LAUNCH, sizeof(PROLOGUE_LAUNCH))) {
        return false;
    }

    uint32_t stock[FOOT_SOLDIER_COUNT];

    for (int i = 0; i < FOOT_SOLDIER_COUNT; ++i) {
        const uint32_t slot =
            *(const uint32_t *)(rva(FOOT_SOLDIER_VT_RVAS[i]) + VT_CAN_ATTACK_BUILDING);

        if (slot == (uint32_t)rva(NEVER_ATTACKS_BUILDING_RVA)) {
            stock[i] = 0;
        } else if (knownCanAttackBuilding(slot)) {
            stock[i] = slot;
        } else {
            return false;
        }
    }

    memcpy(s_canAttackBuildingStock, stock, sizeof(stock));
    g_towerRidersLaunch = rva(LAUNCH_RVA);
    s_fixReady = true;

    return true;
}

// Called on the simulation thread only, like towerRidersSetEnabled.
void towerRiderFixSetEnabled(bool enabled) {
    if (!s_fixReady || enabled == s_fixEnabled) {
        return;
    }

    for (int i = 0; i < FOOT_SOLDIER_COUNT; ++i) {
        if (!s_canAttackBuildingStock[i]) {
            continue;
        }

        uint32_t value = s_canAttackBuildingStock[i];

        if (enabled) {
            value = (uint32_t)(uintptr_t)riderCanAttackBuilding;
        }

        writeDword(rva(FOOT_SOLDIER_VT_RVAS[i]) + VT_CAN_ATTACK_BUILDING, value);
    }

    if (enabled) {
        retargetCall(rva(LAUNCH_SITE_RVA), (uintptr_t)towerRidersLaunchHook);
    } else {
        retargetCall(rva(LAUNCH_SITE_RVA), rva(LAUNCH_RVA));
    }

    s_fixEnabled = enabled;
}

bool installTowerRiders() {
    s_base = exeBase();

    if (!slotHolds(ATTACK_ACTOR_EXECUTE_SLOT_RVA, ATTACK_ACTOR_EXECUTE_RVA) ||
        !slotHolds(TOWER_SMALL_THINK_SLOT_RVA, TOWER_THINK_RVA) ||
        !slotHolds(TOWER_LARGE_THINK_SLOT_RVA, TOWER_THINK_RVA) ||
        !thiscallSiteIsStock(CAN_ATTACK_SITE_RVA, ACTOR_HANDLER_RVA, CAN_ATTACK_RVA) ||
        !thiscallSiteIsStock(HOVER_TARGET_SITE_RVA, ACTOR_HANDLER_RVA, HOVER_TARGET_RVA) ||
        !thiscallSiteIsStock(PICK_RELATION_SITE_RVA, GAME_RVA, IS_ENEMY_RVA)) {
        return false;
    }

    if (!bytesAre(ACTOR_RESOLVE_RVA, PROLOGUE_RESOLVE, sizeof(PROLOGUE_RESOLVE)) ||
        !bytesAre(CLAN_RESOLVE_RVA, PROLOGUE_RESOLVE, sizeof(PROLOGUE_RESOLVE)) ||
        !bytesAre(CLAN_BY_SERIAL_RVA, PROLOGUE_CLAN_BY_SERIAL, sizeof(PROLOGUE_CLAN_BY_SERIAL)) ||
        !bytesAre(CLEAR_ACTIONS_RVA, PROLOGUE_CLEAR_ACTIONS, sizeof(PROLOGUE_CLEAR_ACTIONS)) ||
        !bytesAre(PUSH_ACTION_RVA, PROLOGUE_PUSH_ACTION, sizeof(PROLOGUE_PUSH_ACTION)) ||
        !bytesAre(SCRIPT_ACTION_CTOR_RVA, PROLOGUE_SCRIPT_CTOR, sizeof(PROLOGUE_SCRIPT_CTOR)) ||
        !bytesAre(SET_POSITION_RVA, PROLOGUE_SET_POSITION, sizeof(PROLOGUE_SET_POSITION)) ||
        !bytesAre(GROUP_SOUND_RVA, PROLOGUE_GROUP_SOUND, sizeof(PROLOGUE_GROUP_SOUND)) ||
        !bytesAre(ATTACK_ACTOR_POST_RVA, PROLOGUE_SEH, sizeof(PROLOGUE_SEH)) ||
        !bytesAre(CAN_ATTACK_RVA, PROLOGUE_CAN_ATTACK, sizeof(PROLOGUE_CAN_ATTACK)) ||
        !bytesAre(HOVER_TARGET_RVA, PROLOGUE_CAN_ATTACK, sizeof(PROLOGUE_CAN_ATTACK)) ||
        !bytesAre(IS_ENEMY_RVA, PROLOGUE_IS_ENEMY, sizeof(PROLOGUE_IS_ENEMY)) ||
        !bytesAre(ATTACK_ACTOR_EXECUTE_RVA, PROLOGUE_EXECUTE, sizeof(PROLOGUE_EXECUTE))) {
        return false;
    }

    g_towerRidersIsEnemy = rva(IS_ENEMY_RVA);
    s_ready = true;
    s_dismountKey = hotkeyLoad("hotkeys", "DismountTower", s_dismountKey);

    if (hotkeyIsBound(s_dismountKey)) {
        registerFrameTick(dismountTick);
        s_dismountInstalled = true;
    }

    return true;
}

// Called on the simulation thread only: no order is being dispatched or
// executed while the slots and the call are rewritten.
void towerRidersSetEnabled(bool enabled) {
    if (!s_ready || enabled == s_enabled) {
        return;
    }

    if (enabled) {
        writeDword(rva(ATTACK_ACTOR_EXECUTE_SLOT_RVA), (uint32_t)(uintptr_t)attackActorExecute);
        writeDword(rva(TOWER_SMALL_THINK_SLOT_RVA), (uint32_t)(uintptr_t)towerThink);
        writeDword(rva(TOWER_LARGE_THINK_SLOT_RVA), (uint32_t)(uintptr_t)towerThink);
        retargetCall(rva(CAN_ATTACK_SITE_RVA), (uintptr_t)canAttack);
        retargetCall(rva(HOVER_TARGET_SITE_RVA), (uintptr_t)hoverTarget);
        retargetCall(rva(PICK_RELATION_SITE_RVA), (uintptr_t)towerRidersPickRelation);
    } else {
        writeDword(rva(ATTACK_ACTOR_EXECUTE_SLOT_RVA), (uint32_t)rva(ATTACK_ACTOR_EXECUTE_RVA));
        writeDword(rva(TOWER_SMALL_THINK_SLOT_RVA), (uint32_t)rva(TOWER_THINK_RVA));
        writeDword(rva(TOWER_LARGE_THINK_SLOT_RVA), (uint32_t)rva(TOWER_THINK_RVA));
        retargetCall(rva(CAN_ATTACK_SITE_RVA), rva(CAN_ATTACK_RVA));
        retargetCall(rva(HOVER_TARGET_SITE_RVA), rva(HOVER_TARGET_RVA));
        retargetCall(rva(PICK_RELATION_SITE_RVA), rva(IS_ENEMY_RVA));
    }

    s_enabled = enabled;
}

Hotkey towerRidersDismountBinding() { return s_dismountKey; }

void towerRidersSetDismountBinding(const Hotkey &hk) { s_dismountKey = hk; }

bool towerRidersDismountInstalled() { return s_dismountInstalled; }
