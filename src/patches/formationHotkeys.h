#pragma once
#include "../core/hotkey.h"

// The four formations on the troop command panel, in the order the game loads
// their voice lines.
enum Formation {
    FORMATION_LINE = 0,
    FORMATION_COLUMN = 1,
    FORMATION_KNOT = 2,
    FORMATION_OPEN = 3,
    FORMATION_COUNT = 4,
};

void installFormationHotkeys();

// Live bindings, for the settings overlay. A setter takes effect on the next
// frame and does not persist the value: the overlay writes the ini itself.
// formationHotkeysInstalled() is false when every key was unbound at startup
// (or the exe did not match), in which case nothing was registered and a new
// binding applies only after a restart.
Hotkey formationHotkeyBinding(int formation);
void formationHotkeySetBinding(int formation, const Hotkey &hk);
bool formationHotkeysInstalled();
