#pragma once

// "Decom/Recom" match option: a disbanded troop turns into a peasant where it
// stood and walks back to the keep, as before Firefly's patch 1.4.1, instead of
// a peasant appearing at a hovel. Install verifies the sites without writing
// them; patches/matchRules.cpp switches it on per match, and only together with
// the disband peasant fix. See docs/features/decom-recom.md.

// False when a site does not hold the stock bytes; the option is then unavailable.
bool installDecomRecom();

// Simulation thread only.
void decomRecomSetEnabled(bool enabled);

bool decomRecomAvailable();
