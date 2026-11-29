#include "rankCap.h"
#include "endgameStats/gameOffsets.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/features/rank-cap.md.
//
// Every promotion in a match, the player's and the AI's, is a ChangeRankChore, so
// one check where it executes caps everyone on the same tick on every client. The
// decision reads only the command and the player's current rank.
static const uintptr_t EXECUTE_SLOT_RVA = 0x5c5c68; // ChangeRankChore vtable 0x9c5c60, slot 2
static const uintptr_t EXECUTE_RVA = 0x1df280;

static const uintptr_t CHORE_RANK_OFF = 0x8; // the rank the command sets
static const uintptr_t CHORE_SLOT_OFF = 0x10; // the player's slot

// The promotion screen's own "is there a rank above this one" tests, each
// `cmp reg, 0xa` on rank + 1. Lowering the immediate to cap + 1 makes the screen
// show the stock "Highest Rank Achieved" page at the cap, and a click there plays
// the stock "cannot be promoted" line instead of posting a command.
static const uintptr_t SCREEN_SITE_RVAS[3] = {
    0x2673b7, // PromotionRankPopup::OnActivate: show the next rank
    0x267a42, // the screen's rank setup: show the next rank
    0x267d7f, // the screen's click: post a promotion
};

static const uint8_t SCREEN_SITE_STOCK[3][3] = {
    {0x83, 0xf9, 0x0a}, // cmp ecx, 0xa
    {0x83, 0xfa, 0x0a}, // cmp edx, 0xa
    {0x83, 0xf9, 0x0a}, // cmp ecx, 0xa
};

static const uint8_t STOCK_RANK_COUNT = 0x0a;

static const char *RANK_NAMES[10] = {
    "Freeman",       "Yeoman",         "Squire", "Knight", "Knight Bachelor",
    "Knight Errant", "Royal Champion", "Baron",  "Earl",   "Duke",
};

typedef void(__attribute__((thiscall)) * ExecuteFn)(void *chore);

static ExecuteFn s_stockExecute = nullptr;
static bool s_ready = false;
static bool s_enabled = false;
static int s_limit = 0;
static uint8_t s_screenImm = STOCK_RANK_COUNT;

static bool limitValid(int rank) { return rank >= RANK_CAP_LOWEST && rank <= RANK_CAP_HIGHEST; }

// A command that would set a rank above the cap is lowered to the cap. When that
// would not raise the player's rank, it is dropped: no honour spent, no change.
static void __attribute__((thiscall)) changeRankExecuteHook(void *chore) {
    uintptr_t c = (uintptr_t)chore;
    int *target = (int *)(c + CHORE_RANK_OFF);
    uint32_t slot = *(uint32_t *)(c + CHORE_SLOT_OFF);
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    uintptr_t player = 0;
    int asked = *target;

    if (!s_enabled || !limitValid(s_limit) || asked <= s_limit) {
        s_stockExecute(chore);
        return;
    }

    // The stock code ignores an out-of-range slot or an empty one itself.
    if (slot >= (uint32_t)PLAYER_TABLE_SLOTS) {
        s_stockExecute(chore);
        return;
    }

    player = playerTable(base)[slot];

    if (!player) {
        s_stockExecute(chore);
        return;
    }

    if (*(int *)(player + OFF_TITLE) >= s_limit) {
        return;
    }

    *target = s_limit;
    s_stockExecute(chore);
    *target = asked;
}

static void writeScreenImm(uint8_t imm) {
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);

    if (imm == s_screenImm) {
        return;
    }

    for (int i = 0; i < 3; ++i) {
        uint8_t *site = (uint8_t *)(base + SCREEN_SITE_RVAS[i] + 2);
        DWORD oldProtect = 0;

        if (!VirtualProtect(site, 1, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            continue;
        }

        *site = imm;
        VirtualProtect(site, 1, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), site, 1);
    }

    s_screenImm = imm;
}

static void applyScreen() {
    uint8_t imm = STOCK_RANK_COUNT;

    if (s_enabled && limitValid(s_limit)) {
        imm = (uint8_t)(s_limit + 1);
    }

    writeScreenImm(imm);
}

bool installRankCap() {
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    uintptr_t *slot = (uintptr_t *)(base + EXECUTE_SLOT_RVA);
    DWORD oldProtect = 0;

    // The slot holds a relocated absolute address, so compare against the rebuilt
    // one. The screen tests are register-only and carry no address.
    if (*slot != base + EXECUTE_RVA) {
        return false;
    }

    for (int i = 0; i < 3; ++i) {
        const uint8_t *site = (const uint8_t *)(base + SCREEN_SITE_RVAS[i]);

        if (memcmp(site, SCREEN_SITE_STOCK[i], sizeof(SCREEN_SITE_STOCK[i])) != 0) {
            return false;
        }
    }

    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    s_stockExecute = (ExecuteFn)(base + EXECUTE_RVA);
    *slot = (uintptr_t)(void *)&changeRankExecuteHook;
    VirtualProtect(slot, sizeof(*slot), oldProtect, &oldProtect);
    s_ready = true;

    return true;
}

void rankCapSetLimit(int rank) {
    s_limit = rank;

    if (s_ready) {
        applyScreen();
    }
}

void rankCapSetEnabled(bool enabled) {
    s_enabled = enabled;

    if (s_ready) {
        applyScreen();
    }
}

const char *rankCapName(int rank) {
    if (rank < 0 || rank > 9) {
        return nullptr;
    }

    return RANK_NAMES[rank];
}
