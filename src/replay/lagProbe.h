#pragma once

// Lag measurement. Debug builds only (make debug); a no-op otherwise. Runs by
// itself in every match that is not a replay: once a second it logs how many
// simulation updates the pacer scheduled, how many lockstep let through, the
// gaps between jobs, the time spent simulating and everything else, and how
// many jobs each peer has buffered. Stalls are logged with the peers that had
// nothing buffered. Results go to lag_probe.txt next to the exe. See
// docs/features/mp-lag.md.
void installLagProbe();
