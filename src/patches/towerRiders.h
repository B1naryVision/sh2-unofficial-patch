#pragma once
#include "../core/hotkey.h"

// "Troops ride siege towers" match option: foot soldiers board a siege tower
// (select them and right-click your own tower), ride on its deck while it moves
// and fight from there, until the Dismount hotkey sets them down behind it.
// Install verifies the sites without writing them; patches/matchRules.cpp
// switches it on per match. See docs/features/tower-riders.md.

// False when a site does not hold the stock bytes; the option is then unavailable.
bool installTowerRiders();

// Simulation thread only.
void towerRidersSetEnabled(bool enabled);

// The rider fix, an automatic match fix of its own: a rider thrown by a hit
// leaves its seat and flies, and a rider never attacks a building. It acts on
// riders only, so it changes nothing while the option is off.
bool installTowerRiderFix();
void towerRiderFixSetEnabled(bool enabled);

// Live binding of the Dismount hotkey, for the settings overlay.
Hotkey towerRidersDismountBinding();
void towerRidersSetDismountBinding(const Hotkey &hk);
bool towerRidersDismountInstalled();
