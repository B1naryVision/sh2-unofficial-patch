#include "steamWarningCrash.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/bugs/steam-warning-crash.md.

static const DWORD ONLINELIB_TIMESTAMP = 0x5e9e199e;
static const uintptr_t WARNING_HOOK_RVA = 0x14c0;

// The stock bytes on either side of a base-relocated operand at +9..+12.
static const uint8_t STOCK_HEAD[] = {0x55, 0x8b, 0xec, 0x8b, 0x45, 0x0c, 0x56, 0x8b, 0x35};
static const uint8_t STOCK_TAIL[] = {0x57, 0x50, 0xff, 0xd6};
static const size_t STOCK_TAIL_OFF = 13;

static const uint8_t RET = 0xc3;

void installSteamWarningCrashFix() {
    uintptr_t base = (uintptr_t)GetModuleHandleA("ffonlinelib.dll");

    if (!base) {
        return;
    }

    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);

    if (nt->FileHeader.TimeDateStamp != ONLINELIB_TIMESTAMP) {
        return;
    }

    uint8_t *site = (uint8_t *)(base + WARNING_HOOK_RVA);

    if (memcmp(site, STOCK_HEAD, sizeof(STOCK_HEAD)) != 0 ||
        memcmp(site + STOCK_TAIL_OFF, STOCK_TAIL, sizeof(STOCK_TAIL)) != 0) {
        return;
    }

    DWORD oldProtect;
    VirtualProtect(site, sizeof(RET), PAGE_EXECUTE_READWRITE, &oldProtect);
    *site = RET;
    VirtualProtect(site, sizeof(RET), oldProtect, &oldProtect);
}
