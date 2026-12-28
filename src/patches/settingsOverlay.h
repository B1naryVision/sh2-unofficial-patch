#pragma once
#include "../core/hotkey.h"

// In-game settings menu: every shortcut, the game's own included, and every
// option of the patch, on six pages. Changes apply immediately and are written
// back to the ini.
//
// Must be installed *after* every feature it lists (it reads their loaded
// bindings) and after the auto-market overlay (window-subclass order decides
// which panel sees input first). See docs/features/settings-overlay.md.

void installSettingsOverlay();

// The key that opens the menu, [hotkeys] SettingsPanel.
Hotkey settingsHotkey();
void settingsSetHotkey(const Hotkey &hk);
