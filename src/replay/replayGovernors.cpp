#include "replayGovernors.h"
#include "../core/exeBase.h"

#include <vector>

// RVAs, Steam v1.5.0.
static const uintptr_t DELETE_SLOT_RVA = 0x599cb8; // S2Governor vtable, slot 0
// void *__thiscall scalar deleting destructor(unsigned flags), the only caller of
// the destructor, so every governor that goes away passes through it.
static const uintptr_t DELETE_RVA = 0x64580;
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
typedef void *(__attribute__((thiscall)) * DeleteFn)(Governor *, unsigned);

static UpdateFn s_update = nullptr;
static DeleteFn s_delete = nullptr;
static bool s_posting = false;
// The governors that are off in the checkpoint, for as long as they exist. One that
// replaces them later in the match also appears, and runs, in the replay. An estate
// can hold several, and an older one that still runs is still off in the replay.
static std::vector<SwitchedOff> s_off;

static void __attribute__((thiscall)) updateHook(Governor *governor) {
    for (const SwitchedOff &off : s_off) {
        s_posting = s_posting || (off.governor == governor && off.estate == governor->estate);
    }

    s_update(governor);
    s_posting = false;
}

// Forget a governor as it goes: a new one can be given its address.
static void *__attribute__((thiscall)) deleteHook(Governor *governor, unsigned flags) {
    for (size_t i = s_off.size(); i > 0; --i) {
        if (s_off[i - 1].governor == governor) {
            s_off.erase(s_off.begin() + (i - 1));
        }
    }

    return s_delete(governor, flags);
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

// Both slots or neither: without the destructor, a record could outlive its
// governor and mark the commands of whatever later takes its address.
void installReplayGovernors() {
    uintptr_t *update = reinterpret_cast<uintptr_t *>(exeBase() + UPDATE_SLOT_RVA);
    uintptr_t *remove = reinterpret_cast<uintptr_t *>(exeBase() + DELETE_SLOT_RVA);
    DWORD old;

    if (*update != exeBase() + UPDATE_RVA || *remove != exeBase() + DELETE_RVA) {
        return;
    }

    if (!VirtualProtect(
            remove, UPDATE_SLOT_RVA - DELETE_SLOT_RVA + sizeof(*update), PAGE_READWRITE, &old
        )) {
        return;
    }

    s_update = reinterpret_cast<UpdateFn>(*update);
    s_delete = reinterpret_cast<DeleteFn>(*remove);
    *update = reinterpret_cast<uintptr_t>(&updateHook);
    *remove = reinterpret_cast<uintptr_t>(&deleteHook);
    VirtualProtect(remove, UPDATE_SLOT_RVA - DELETE_SLOT_RVA + sizeof(*update), old, &old);
}
