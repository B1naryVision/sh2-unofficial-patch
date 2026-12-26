#include "thrownFlightGuard.h"
#include "../core/exeBase.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/bugs/stuck-in-air.md.

// S2Actor slot 17 (0x4e5c70), the per-tick height update: `cmp dword
// [esi+0x214], 1 / je <return>` skips the ground snap while the unit flies.
static const uintptr_t SITE_RVA = 0xe5c8d;
static const uintptr_t CONTINUE_RVA = 0xe5c9a; // stock: the remaining snap tests
static const uintptr_t SKIP_RVA = 0xe5d9f; // stock: return

static const uint8_t SITE_STOCK[13] = {
    0x83, 0xbe, 0x14, 0x02, 0x00, 0x00, 0x01, // cmp dword [esi+0x214], 1
    0x0f, 0x84, 0x05, 0x01, 0x00, 0x00 // je 0x4e5d9f
};
static const uint8_t CONTINUE_STOCK[7] = {0x83, 0xbe, 0xb4, 0x00, 0x00, 0x00, 0x00};
static const uint8_t SKIP_STOCK[5] = {0x5e, 0x8b, 0xe5, 0x5d, 0xc3};

static const uintptr_t PUSH_INTERRUPT_RVA = 0x38a0c0;
static const uintptr_t SCRIPT_ACTION_CTOR_RVA = 0x390440;
static const uintptr_t SCRIPT_ACTION_VT_RVA = 0x5f47b0;
static const uintptr_t OPERATOR_NEW_IAT_RVA = 0x500240;

static const uint8_t PROLOGUE_PUSH_INTERRUPT[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
static const uint8_t PROLOGUE_SCRIPT_CTOR[8] = {0x55, 0x8b, 0xec, 0x8b, 0x55, 0x0c, 0x8b, 0xc1};

static const uintptr_t ACTOR_STATE = 0x20;
static const uintptr_t ACTOR_ACTIONS = 0x158;
static const uintptr_t ACTOR_ACTIONS_ENABLED = 0x139; // pushes are refused while 0
static const uintptr_t ACTOR_FLIGHT = 0x214; // 1 while thrown through the air
static const uintptr_t SCRIPT_ID = 0x24;

static const uint32_t ACTIVE = 2;
static const uint32_t IN_FLIGHT = 1;
static const uint32_t THROWN_SCRIPT = 0xbc4;
static const uint32_t THROWN_FLIGHT_STEP = 1;
static const uint32_t THROWN_FLAGS = 0x80000000; // the stock throw's flags
static const uint32_t SCRIPT_ACTION_SIZE = 0x28;

typedef void *(__cdecl *OperatorNewFn)(uint32_t size);
typedef void *(__attribute__((thiscall)) * ScriptActionCtorFn)(
    void *self, uint32_t id, uint32_t step
);
typedef void(__attribute__((thiscall)) * PushInterruptFn)(
    void *actor, void *action, uint32_t flags
);

static uintptr_t s_base = 0;
static uint8_t s_sitePatched[sizeof(SITE_STOCK)];
static bool s_ready = false;
static bool s_enabled = false;

static uintptr_t rva(uintptr_t offset) { return s_base + offset; }

static bool flightScriptOnStack(const uint8_t *actor) {
    const uint8_t *const *action = *(const uint8_t *const *const *)(actor + ACTOR_ACTIONS);
    const uint8_t *const *end = *(const uint8_t *const *const *)(actor + ACTOR_ACTIONS + 4);

    for (; action && action < end; ++action) {
        const uint8_t *a = *action;

        if (a && *(const uint32_t *)a == (uint32_t)rva(SCRIPT_ACTION_VT_RVA) &&
            *(const uint32_t *)(a + SCRIPT_ID) == THROWN_SCRIPT) {
            return true;
        }
    }

    return false;
}

// The thrown script (0xbc4) flies the unit in its step 1 and is the only code
// that ends a flight. An order that clears the action stack mid-air removes it
// and leaves the unit hanging, still at health 0, for the rest of the match.
// Pushed back at its flight step, as the throw pushes it, the script carries on
// from the flight state the unit still holds and lands it the stock way.
// Simulation: reads the unit's own saved state only.
extern "C" {
uintptr_t g_thrownFlightContinue = 0;
uintptr_t g_thrownFlightSkip = 0;
void thrownFlightResume(uint8_t *actor);
void thrownFlightHook();
}

void thrownFlightResume(uint8_t *actor) {
    if (!s_enabled || *(const uint32_t *)(actor + ACTOR_STATE) != ACTIVE ||
        actor[ACTOR_ACTIONS_ENABLED] == 0 || flightScriptOnStack(actor)) {
        return;
    }

    OperatorNewFn allocate = *(OperatorNewFn *)rva(OPERATOR_NEW_IAT_RVA);
    void *memory = allocate(SCRIPT_ACTION_SIZE);

    if (!memory) {
        return;
    }

    ScriptActionCtorFn construct = (ScriptActionCtorFn)rva(SCRIPT_ACTION_CTOR_RVA);
    void *action = construct(memory, THROWN_SCRIPT, THROWN_FLIGHT_STEP);
    ((PushInterruptFn)rva(PUSH_INTERRUPT_RVA))(actor, action, THROWN_FLAGS);
}

// In place of the 13-byte test; esi is the actor, eax, ecx and edx are dead and
// the x87 stack is empty here.
__declspec(naked) void thrownFlightHook() {
    __asm__ volatile("cmpl $1, 0x214(%esi)\n\t"
                     "jne 1f\n\t"
                     "pushl %esi\n\t"
                     "call _thrownFlightResume\n\t"
                     "addl $4, %esp\n\t"
                     "jmp *_g_thrownFlightSkip\n\t"
                     "1:\n\t"
                     "jmp *_g_thrownFlightContinue\n\t");
}

static bool matches(uintptr_t offset, const uint8_t *bytes, size_t length) {
    return memcmp((const void *)rva(offset), bytes, length) == 0;
}

static void writeCode(uintptr_t address, const uint8_t *bytes, size_t length) {
    DWORD oldProtect = 0;

    VirtualProtect((void *)address, length, PAGE_EXECUTE_READWRITE, &oldProtect);
    memcpy((void *)address, bytes, length);
    VirtualProtect((void *)address, length, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void *)address, length);
}

bool installThrownFlightGuard() {
    s_base = exeBase();

    if (!matches(SITE_RVA, SITE_STOCK, sizeof(SITE_STOCK)) ||
        !matches(CONTINUE_RVA, CONTINUE_STOCK, sizeof(CONTINUE_STOCK)) ||
        !matches(SKIP_RVA, SKIP_STOCK, sizeof(SKIP_STOCK)) ||
        !matches(PUSH_INTERRUPT_RVA, PROLOGUE_PUSH_INTERRUPT, sizeof(PROLOGUE_PUSH_INTERRUPT)) ||
        !matches(SCRIPT_ACTION_CTOR_RVA, PROLOGUE_SCRIPT_CTOR, sizeof(PROLOGUE_SCRIPT_CTOR))) {
        return false;
    }

    g_thrownFlightContinue = rva(CONTINUE_RVA);
    g_thrownFlightSkip = rva(SKIP_RVA);

    const uintptr_t site = rva(SITE_RVA);
    const int32_t disp = (int32_t)((uintptr_t)thrownFlightHook - (site + 5));

    memset(s_sitePatched, 0x90, sizeof(s_sitePatched));
    s_sitePatched[0] = 0xe9;
    memcpy(s_sitePatched + 1, &disp, sizeof(disp));
    s_ready = true;

    return true;
}

// Called on the simulation thread only, so no unit is inside the site while its
// bytes are rewritten.
void thrownFlightGuardSetEnabled(bool enabled) {
    if (!s_ready || enabled == s_enabled) {
        return;
    }

    if (enabled) {
        writeCode(rva(SITE_RVA), s_sitePatched, sizeof(s_sitePatched));
    } else {
        writeCode(rva(SITE_RVA), SITE_STOCK, sizeof(SITE_STOCK));
    }

    s_enabled = enabled;
}
