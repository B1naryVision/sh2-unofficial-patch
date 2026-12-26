#include "formationHotkeys.h"
#include "../core/chatCommand.h"
#include "../core/frameTick.h"
#include "../core/hotkey.h"
#include "../core/keybindWidget.h"
#include "../core/screens.h"
#include <cstdint>
#include <cstring>
#include <windows.h>

// See docs/features/formation-hotkeys.md.
static const uintptr_t ACTOR_HANDLER_RVA = 0xdb8cb8; // S2ActorHandler static global (the `this`)
static const uintptr_t LOCAL_SLOT_RVA = 0x6e8c5c; // int: local player table slot

// S2ActorHandler's formation poster: thiscall (slot, formation class), ret 8.
// Its only callers are the four formation buttons of SubPanelTroops.
static const uintptr_t FORMATE_TROOPS_RVA = 0xf3360;

// The move poster's speaker choice: thiscall (out {Actor *, handle}), ret 4.
static const uintptr_t PICK_SPEAKER_RVA = 0xefac0;

// The troop panel and its formation buttons' radio group, both inline members.
static const uintptr_t GAME_SCREEN_TROOP_PANEL = 0x9ec08;
static const uintptr_t TROOP_PANEL_VTABLE_RVA = 0x5cd4cc; // SubPanelTroops
static const uintptr_t PANEL_FORMATION_GROUP = 0x65cc;
static const uintptr_t BUTTON_GROUP_VTABLE_RVA = 0x5f99f4; // Dragonfly::ButtonGroup

// ButtonGroup::select: thiscall (button id), ret 4. Only changes which button
// is lit; it sends no message, so no second order is posted.
static const uintptr_t GROUP_SELECT_RVA = 0x3fde10;

static const uint8_t SEH_PROLOGUE[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
static const uint8_t PICK_SPEAKER_STOCK[9] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x2c, 0x83, 0xc8, 0xff};
static const uint8_t GROUP_SELECT_STOCK[12] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x20,
                                               0x56, 0x8b, 0xf1, 0x8b, 0x4e, 0x08};

struct FormationDef {
    const char *iniKey;
    Hotkey def;
    int buttonId;
    // The button's `call FormateTroops` site in SubPanelTroops::handleCommand.
    uintptr_t buttonCallRva;
    // The formation class object (Dragonfly::Class) the button passes; 0 for
    // open order, which passes no formation.
    uintptr_t classRva;
    // The soldier voice virtual the button plays afterwards, and the one
    // implementation all 21 voiced soldier classes share.
    uintptr_t voiceSlot;
    uintptr_t voiceRva;
};

// LineFormation, BoxFormation (the "Column" button), KnotFormation, none.
static const FormationDef FORMATIONS[FORMATION_COUNT] = {
    {"FormationLine", {VK_NUMPAD1, 0}, 0x1dc4, 0x22eb7f, 0x1cc135c, 0x1f0, 0xf51e0},
    {"FormationColumn", {VK_NUMPAD2, 0}, 0x1dc3, 0x22eb1b, 0x1cc13f8, 0x1f4, 0xf5210},
    {"FormationKnot", {VK_NUMPAD3, 0}, 0x1dc2, 0x22eab7, 0x1cc142c, 0x1fc, 0xf5270},
    {"FormationOpen", {VK_NUMPAD4, 0}, 0x1dc1, 0x22ea53, 0, 0x1f8, 0xf5240},
};

struct ActorRef {
    const uint8_t *actor;
    uint32_t handle;
};

typedef void(__attribute__((thiscall)) * FormateTroopsFn)(
    void *handler, int playerSlot, void *formationClass
);
typedef ActorRef *(__attribute__((thiscall)) * PickSpeakerFn)(void *handler, ActorRef *out);
typedef void(__attribute__((thiscall)) * VoiceFn)(const void *actor);
typedef void(__attribute__((thiscall)) * GroupSelectFn)(void *group, int buttonId);

static uintptr_t s_base = 0;
static Hotkey s_hotkeys[FORMATION_COUNT];
static bool s_installed = false;

static void playFormationVoice(void *handler, const FormationDef &f) {
    ActorRef speaker = {nullptr, 0};
    PickSpeakerFn pick = (PickSpeakerFn)(s_base + PICK_SPEAKER_RVA);

    pick(handler, &speaker);

    if (!speaker.actor) {
        return;
    }

    // The stock button calls this slot on whatever the pick returns, but the
    // button only exists while troops are selected. A key can be pressed with
    // anything selected, so call it only where it is the soldier voice.
    uintptr_t vtable = *(const uintptr_t *)speaker.actor;
    uintptr_t voice = *(const uintptr_t *)(vtable + f.voiceSlot);

    if (voice != s_base + f.voiceRva) {
        return;
    }

    ((VoiceFn)voice)(speaker.actor);
}

// A click lights the button before the panel handles it, so the panel never does
// it itself; it only re-reads the formation when it is opened.
static void lightFormationButton(const FormationDef &f) {
    uintptr_t screen = gameScreenAddress();

    if (!screen) {
        return;
    }

    uintptr_t panel = screen + GAME_SCREEN_TROOP_PANEL;
    uintptr_t group = panel + PANEL_FORMATION_GROUP;

    if (*(const uintptr_t *)panel != s_base + TROOP_PANEL_VTABLE_RVA ||
        *(const uintptr_t *)group != s_base + BUTTON_GROUP_VTABLE_RVA) {
        return;
    }

    ((GroupSelectFn)(s_base + GROUP_SELECT_RVA))((void *)group, f.buttonId);
}

static void triggerFormation(const FormationDef &f) {
    int playerSlot = *(int *)(s_base + LOCAL_SLOT_RVA);

    if (playerSlot < 0) {
        return;
    }

    void *handler = (void *)(s_base + ACTOR_HANDLER_RVA);
    void *formationClass = nullptr;

    if (f.classRva) {
        formationClass = (void *)(s_base + f.classRva);
    }

    FormateTroopsFn formate = (FormateTroopsFn)(s_base + FORMATE_TROOPS_RVA);
    formate(handler, playerSlot, formationClass);
    lightFormationButton(f);
    playFormationVoice(handler, f);
}

// Runs once per frame on the game thread (via the shared frame-tick
// dispatcher), the thread a real button click is handled on.
static void formationHotkeysTick() {
    static bool prevDown[FORMATION_COUNT] = {};

    for (int i = 0; i < FORMATION_COUNT; ++i) {
        bool down = hotkeyHeld(s_hotkeys[i]);

        // Polling bypasses the window procedure, so a rebind prompt and the
        // chat box cannot swallow these keys: check both explicitly.
        if (down && !prevDown[i] && !keybindCaptureActive() && !chatOpen() && gameWindowFocused()) {
            triggerFormation(FORMATIONS[i]);
        }

        prevDown[i] = down;
    }
}

// call FormateTroops at the button's site, with `push <formation class>`
// (or `push ebx`, ebx = 0, for open order) in front of the slot getter. The
// class address is base-relocated, so the operand is rebuilt, not compared to
// disk bytes.
static bool buttonIsStock(const FormationDef &f) {
    const uint8_t *call = (const uint8_t *)(s_base + f.buttonCallRva);
    int32_t rel = 0;

    if (call[0] != 0xe8) {
        return false;
    }

    memcpy(&rel, call + 1, sizeof(rel));

    if (s_base + f.buttonCallRva + 5 + rel != s_base + FORMATE_TROOPS_RVA) {
        return false;
    }

    // Between the push and the call: mov ecx, <S2Game>; call <slot getter>;
    // push eax; mov ecx, <S2ActorHandler> (5 + 5 + 1 + 5 bytes).
    const int BETWEEN = 16;

    if (!f.classRva) {
        return call[-BETWEEN - 1] == 0x53;
    }

    const uint8_t *push = call - BETWEEN - 5;
    uint32_t operand = 0;

    if (push[0] != 0x68) {
        return false;
    }

    memcpy(&operand, push + 1, sizeof(operand));
    return operand == (uint32_t)(s_base + f.classRva);
}

static bool exeMatches() {
    if (memcmp((const void *)(s_base + FORMATE_TROOPS_RVA), SEH_PROLOGUE, sizeof(SEH_PROLOGUE)) !=
        0) {
        return false;
    }

    if (memcmp(
            (const void *)(s_base + PICK_SPEAKER_RVA), PICK_SPEAKER_STOCK,
            sizeof(PICK_SPEAKER_STOCK)
        ) != 0) {
        return false;
    }

    if (memcmp(
            (const void *)(s_base + GROUP_SELECT_RVA), GROUP_SELECT_STOCK,
            sizeof(GROUP_SELECT_STOCK)
        ) != 0) {
        return false;
    }

    for (int i = 0; i < FORMATION_COUNT; ++i) {
        if (!buttonIsStock(FORMATIONS[i])) {
            return false;
        }
    }

    return true;
}

void installFormationHotkeys() {
    bool anyBound = false;

    for (int i = 0; i < FORMATION_COUNT; ++i) {
        s_hotkeys[i] = hotkeyLoad("hotkeys", FORMATIONS[i].iniKey, FORMATIONS[i].def);

        if (hotkeyIsBound(s_hotkeys[i])) {
            anyBound = true;
        }
    }

    if (!anyBound) {
        return;
    }

    s_base = (uintptr_t)GetModuleHandleA(NULL);

    if (!exeMatches()) {
        OutputDebugStringA(
            "sh2-unofficial-patch: formation hotkeys: exe bytes differ, not installed\n"
        );
        return;
    }

    registerFrameTick(formationHotkeysTick);
    s_installed = true;
}

Hotkey formationHotkeyBinding(int formation) {
    if (formation < 0 || formation >= FORMATION_COUNT) {
        return Hotkey{0, 0};
    }

    return s_hotkeys[formation];
}

void formationHotkeySetBinding(int formation, const Hotkey &hk) {
    if (formation < 0 || formation >= FORMATION_COUNT) {
        return;
    }

    s_hotkeys[formation] = hk;
}

bool formationHotkeysInstalled() { return s_installed; }
