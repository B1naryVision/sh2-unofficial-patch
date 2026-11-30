#pragma once

// Siege tower riders, phase 0. Debug builds only (make debug); a no-op otherwise.
// Single player, in a match:
//   Ctrl+Shift+F5  attach the selected units to the siege tower in the selection
//                  (or, with no tower selected, to the last one used)
//   Ctrl+Shift+F6  detach the riders of the selected towers and any selected
//                  riders (everyone when neither is selected)
//   Ctrl+Shift+F7  log the selection, the riders and their tower now
// Results go to rider_probe.txt next to the exe. See
// docs/features/siege-tower-riders.md.
void installRiderProbe();
