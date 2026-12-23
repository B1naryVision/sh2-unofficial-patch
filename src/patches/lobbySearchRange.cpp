#include "lobbySearchRange.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/bugs/lobby-search-range.md.

static const uintptr_t SITE_RVA = 0x3e07b5;
static const uintptr_t SET_RANGE_IAT_RVA = 0x5009a8; // OnlineLobbyLister::SetLobbyListingRange

// mov ecx, [esi+4] ; test ecx, ecx ; je +0x11 ; push 1 ; call [SetLobbyListingRange]
static const uint8_t STOCK[] = {0x8b, 0x4e, 0x04, 0x85, 0xc9, 0x74, 0x11, 0x6a, 0x01, 0xff, 0x15};
static const size_t RANGE_OFF = 8;

// Steam's ELobbyDistanceFilter: 0 close, 1 default, 2 far, 3 worldwide.
static const uint8_t RANGE_WORLDWIDE = 3;

void installLobbySearchRange() {
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    uint8_t *site = (uint8_t *)(base + SITE_RVA);
    uint32_t operand = 0;

    if (memcmp(site, STOCK, sizeof(STOCK)) != 0) {
        return;
    }

    // The call's operand is base-relocated, so compare it with a rebuilt one.
    memcpy(&operand, site + sizeof(STOCK), sizeof(operand));

    if (operand != (uint32_t)(base + SET_RANGE_IAT_RVA)) {
        return;
    }

    uint8_t *range = site + RANGE_OFF;
    DWORD oldProtect;

    if (!VirtualProtect(range, sizeof(*range), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return;
    }

    *range = RANGE_WORLDWIDE;
    VirtualProtect(range, sizeof(*range), oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), range, sizeof(*range));
}
