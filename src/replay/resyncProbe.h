#pragma once

// Resync feasibility probe. Debug builds only (make debug); a no-op otherwise.
// In a live match, F6 posts a chat line; every patched client that executes it
// saves at a fixed job after it and reloads that save at a later fixed job,
// then logs whether the session survives and stays in step. Shift+F6 holds the
// simulation for a while before the load, Ctrl+F6 loads with the stock state
// announcement. Results go to resync_probe.txt next to the exe. See
// docs/features/mp-resync.md.
void installResyncProbe();
