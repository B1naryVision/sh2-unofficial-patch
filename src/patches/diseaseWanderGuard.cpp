#include "diseaseWanderGuard.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// S2Actor::handleMessage, script 0xbc1 step 0: the candidate tile was just
// offset by rand%11-5 on each axis. Two register-only instructions; eax and edx
// are dead here.
static const uintptr_t SITE_RVA = 0xeaf0a;
static const uintptr_t RESUME_RVA = 0xeaf10; // stock: build the table index
static const uintptr_t RETRY_RVA = 0xeae80; // stock: tile taken, draw another

static const uint8_t SITE_STOCK[6] = {0x8b, 0x45, 0xac, 0x0f, 0xb6, 0xd0};
static const uint8_t RESUME_STOCK[5] = {0x8b, 0xc8, 0xc1, 0xe9, 0x08};
static const uint8_t RETRY_STOCK[6] = {0x8b, 0x45, 0xa0, 0x8b, 0x4d, 0xa4};
static const uintptr_t LOOKUP_RVA = 0xeaf1a; // cmp byte [ecx*2+<table>], 0
static const uint8_t LOOKUP_OPCODE[3] = {0x80, 0x3c, 0x4d};

static const int CAVE_LEN = 32;

// x and y are the signed words at [ebp-0x50] and [ebp-0x4e]; the grid is 256x256.
static const uint8_t CAVE_TEMPLATE[CAVE_LEN] = {
    0x66, 0x81, 0x7d, 0xb0, 0x00, 0x01, // cmp word [ebp-0x50], 0x100
    0x73, 0x13, // jae off_map
    0x66, 0x81, 0x7d, 0xb2, 0x00, 0x01, // cmp word [ebp-0x4e], 0x100
    0x73, 0x0b, // jae off_map
    0x8b, 0x45, 0xac, // mov eax, [ebp-0x54]
    0x0f, 0xb6, 0xd0, // movzx edx, al
    0xe9, 0x00, 0x00, 0x00, 0x00, // jmp resume
    0xe9, 0x00, 0x00, 0x00, 0x00 // off_map: jmp retry
};

static const int CAVE_RESUME_DISP = 0x17;
static const int CAVE_RETRY_DISP = 0x1c;

static uint8_t *s_cave = nullptr;
static uint8_t s_sitePatched[6];
static bool s_ready = false;
static bool s_enabled = false;

static uintptr_t gameBase() { return (uintptr_t)GetModuleHandleA(NULL); }

static void writeRel32(uint8_t *at, uintptr_t from, uintptr_t to) {
    int32_t disp = (int32_t)(to - from);

    memcpy(at, &disp, sizeof(disp));
}

static void writeCode(uintptr_t address, const uint8_t *bytes, size_t len) {
    DWORD oldProtect = 0;

    VirtualProtect((void *)address, len, PAGE_EXECUTE_READWRITE, &oldProtect);
    memcpy((void *)address, bytes, len);
    VirtualProtect((void *)address, len, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void *)address, len);
}

static bool matches(uintptr_t base, uintptr_t rva, const uint8_t *bytes, size_t len) {
    return memcmp((const void *)(base + rva), bytes, len) == 0;
}

bool installDiseaseWanderGuard() {
    uintptr_t base = gameBase();

    if (!matches(base, SITE_RVA, SITE_STOCK, sizeof(SITE_STOCK))) {
        return false;
    }

    if (!matches(base, RESUME_RVA, RESUME_STOCK, sizeof(RESUME_STOCK))) {
        return false;
    }

    if (!matches(base, RETRY_RVA, RETRY_STOCK, sizeof(RETRY_STOCK))) {
        return false;
    }

    if (!matches(base, LOOKUP_RVA, LOOKUP_OPCODE, sizeof(LOOKUP_OPCODE))) {
        return false;
    }

    s_cave =
        (uint8_t *)VirtualAlloc(NULL, CAVE_LEN, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);

    if (!s_cave) {
        return false;
    }

    memcpy(s_cave, CAVE_TEMPLATE, CAVE_LEN);
    writeRel32(
        s_cave + CAVE_RESUME_DISP, (uintptr_t)s_cave + CAVE_RESUME_DISP + 4, base + RESUME_RVA
    );
    writeRel32(s_cave + CAVE_RETRY_DISP, (uintptr_t)s_cave + CAVE_RETRY_DISP + 4, base + RETRY_RVA);

    memset(s_sitePatched, 0x90, sizeof(s_sitePatched));
    s_sitePatched[0] = 0xe9;
    writeRel32(s_sitePatched + 1, base + SITE_RVA + 5, (uintptr_t)s_cave);

    s_ready = true;

    return true;
}

// Called on the simulation thread only, so no unit is half-way through the
// site while its bytes are rewritten.
void diseaseWanderGuardSetEnabled(bool enabled) {
    uintptr_t base = gameBase();

    if (!s_ready || enabled == s_enabled) {
        return;
    }

    if (enabled) {
        writeCode(base + SITE_RVA, s_sitePatched, sizeof(s_sitePatched));
    } else {
        writeCode(base + SITE_RVA, SITE_STOCK, sizeof(SITE_STOCK));
    }

    s_enabled = enabled;
}

bool diseaseWanderGuardAvailable() { return s_ready; }
