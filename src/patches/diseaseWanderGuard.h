#pragma once

// Keeps the spot a diseased unit staggers to on the map, as an automatic match
// fix. Install verifies the site without writing it; patches/matchRules.cpp
// switches it on whenever every player has it. See docs/bugs/disease-wander-crash.md.

// False when the site does not hold the stock bytes; the fix is then unavailable.
bool installDiseaseWanderGuard();

// Simulation thread only.
void diseaseWanderGuardSetEnabled(bool enabled);

bool diseaseWanderGuardAvailable();
