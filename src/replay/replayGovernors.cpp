#include "replayGovernors.h"
#include "../core/exeBase.h"

#include <vector>

// RVAs, Steam v1.5.0.
static const uintptr_t UPDATE_SLOT_RVA = 0x599ccc; // S2Governor vtable, slot 5
static const uintptr_t UPDATE_RVA = 0x67190; // void __thiscall update()
static const uintptr_t ESTATE_TABLE_RVA = 0x6e8bd8;
static const int ESTATES = 31;
static const uint32_t ESTATE_GOVERNORS_OFF = 0xc; // vector begin, end

struct Governor {
    void *vtable;
    uint8_t enabled;
    uint8_t local; // a person on this machine
    uint8_t pad[2];
    uint32_t estate;
};

struct SwitchedOff {
    Governor *governor;
    uint32_t estate;
};

typedef void(__attribute__((thiscall)) * UpdateFn)(Governor *);

static UpdateFn s_update = nullptr;
static bool s_posting = false;
// The governors that are off in the checkpoint. One that replaces them later in
// the match also appears, and runs, in the replay.
static std::vector<SwitchedOff> s_off;

static void __attribute__((thiscall)) updateHook(Governor *governor) {
    for (const SwitchedOff &off : s_off) {
        s_posting = s_posting || (off.governor == governor && off.estate == governor->estate);
    }

    // A new one has taken over this estate. Forget the old one: its address can be
    // used again.
    for (size_t i = s_posting ? 0 : s_off.size(); i > 0; --i) {
        if (s_off[i - 1].estate == governor->estate) {
            s_off.erase(s_off.begin() + (i - 1));
        }
    }

    s_update(governor);
    s_posting = false;
}

void replayGovernorsSaveBegin(bool networked) {
    s_off.clear();

    if (!networked || !s_update) {
        return;
    }

    const uintptr_t *estates = reinterpret_cast<uintptr_t *>(exeBase() + ESTATE_TABLE_RVA);

    for (int i = 0; i < ESTATES; ++i) {
        if (!estates[i]) {
            continue;
        }

        Governor **const *governors =
            reinterpret_cast<Governor **const *>(estates[i] + ESTATE_GOVERNORS_OFF);

        for (Governor **it = governors[0]; it != governors[1]; ++it) {
            if (*it && (*it)->enabled && !(*it)->local) {
                (*it)->enabled = 0;
                s_off.push_back({*it, (*it)->estate});
            }
        }
    }
}

void replayGovernorsSaveEnd() {
    for (const SwitchedOff &off : s_off) {
        off.governor->enabled = 1;
    }
}

bool replayGovernorPosting() { return s_posting; }

void installReplayGovernors() {
    uintptr_t *slot = reinterpret_cast<uintptr_t *>(exeBase() + UPDATE_SLOT_RVA);
    DWORD old;

    if (*slot != exeBase() + UPDATE_RVA ||
        !VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) {
        return;
    }

    s_update = reinterpret_cast<UpdateFn>(*slot);
    *slot = reinterpret_cast<uintptr_t>(&updateHook);
    VirtualProtect(slot, sizeof(*slot), old, &old);
}
