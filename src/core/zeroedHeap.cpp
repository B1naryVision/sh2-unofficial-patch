#include "zeroedHeap.h"

#include "exeBase.h"

#include <cstring>
#include <windows.h>

// Import slots of MSVCR100's operator new.
static const uintptr_t EXE_NEW_IAT_RVA = 0x500240;
static const uintptr_t DRAGONFLY_NEW_IAT_RVA = 0x3c0ec;

typedef void *(__cdecl *NewFn)(size_t);

// Other threads allocate too, so a stock pointer stays set once it is known.
static NewFn s_exeNew = nullptr;
static NewFn s_dragonflyNew = nullptr;
static bool s_active = false;

static void *zeroed(void *block, size_t bytes) {
    if (block) {
        memset(block, 0, bytes);
    }

    return block;
}

static void *__cdecl exeNewZeroed(size_t bytes) { return zeroed(s_exeNew(bytes), bytes); }

static void *__cdecl dragonflyNewZeroed(size_t bytes) {
    return zeroed(s_dragonflyNew(bytes), bytes);
}

static void writeSlot(uintptr_t slot, NewFn to) {
    DWORD protection;

    if (VirtualProtect((void *)slot, sizeof(to), PAGE_READWRITE, &protection)) {
        *(NewFn volatile *)slot = to;
        VirtualProtect((void *)slot, sizeof(to), protection, &protection);
    }
}

void zeroedHeapBegin() {
    if (s_active) {
        return;
    }

    const uintptr_t exe = exeBase() + EXE_NEW_IAT_RVA;
    const uintptr_t dragonfly = (uintptr_t)GetModuleHandleA("dragonfly.dll");

    if (!dragonfly) {
        return;
    }

    s_exeNew = *(const NewFn *)exe;
    s_dragonflyNew = *(const NewFn *)(dragonfly + DRAGONFLY_NEW_IAT_RVA);
    s_active = true;
    writeSlot(exe, exeNewZeroed);
    writeSlot(dragonfly + DRAGONFLY_NEW_IAT_RVA, dragonflyNewZeroed);
}

void zeroedHeapEnd() {
    if (!s_active) {
        return;
    }

    s_active = false;
    writeSlot(exeBase() + EXE_NEW_IAT_RVA, s_exeNew);
    writeSlot((uintptr_t)GetModuleHandleA("dragonfly.dll") + DRAGONFLY_NEW_IAT_RVA, s_dragonflyNew);
}
