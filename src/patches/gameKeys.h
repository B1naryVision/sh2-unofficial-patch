#pragma once
#include "../core/hotkey.h"
#include "../core/keyMap.h"

// Rebinding of the game's own shortcuts. The window procedure below ours in the
// chain is the game's, so a key is translated there, on its way in, and no game
// code changes. See docs/features/game-keys.md.
//
// Must be installed before every other patch that subclasses the window: they
// have to see the key the player pressed, not the one the game is given.
void installGameKeys();

// The game's event entry point was not found, so nothing is translated.
bool gameKeysFailed();

// The binding as stored, and the key the action really answers to: unbound while
// another shortcut holds it.
Hotkey gameKeyBinding(int action);
Hotkey gameKeyEffective(int action);

// Applies a binding and writes it to [gamekeys]; false when the file could not be
// written. A stock key is stored as no entry at all.
bool gameKeySetBinding(int action, const Hotkey &hk);

// The patch's own shortcuts, which take a key from the game. Call again whenever
// one changes. Window thread, or before the window exists.
void gameKeysSetPatchKeys(const PatchKey *keys, int count);

// The virtual-key code whose stock meaning a press of `vk` has now, or 0 when the
// game would not see it. For the replay guard, which lets only camera keys by.
int gameKeysStockVk(int vk);
