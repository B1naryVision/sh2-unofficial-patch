#pragma once

// Keeps a unit thrown through the air flying until it lands, as an automatic
// match fix: an order that wipes its flight mid-air (Stop) left it hanging there
// for good. Install verifies the site without writing it; patches/matchRules.cpp
// switches it on whenever every player has it. See docs/bugs/stuck-in-air.md.

// False when the site does not hold the stock bytes; the fix is then unavailable.
bool installThrownFlightGuard();

// Simulation thread only.
void thrownFlightGuardSetEnabled(bool enabled);
