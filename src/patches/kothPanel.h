#pragma once
#include "../core/hotkey.h"

// The King of the Hill score, drawn over the match while the rule is on, and the key
// that moves the view to the hill. Display only. See docs/features/king-of-the-hill.md.
void installKothPanel();

// Settings panel. Takes effect at once.
Hotkey kothHillBinding();
void kothSetHillBinding(const Hotkey &hk);
bool kothPanelInstalled();
