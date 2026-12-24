#pragma once

#include <cstdint>

// Computer-run estates (S2Governor) in a recorded multiplayer match. Only the
// host's game runs them. They pick building sites with the walking-region map,
// which a match updates piece by piece and a load builds anew, so a replay that
// let them choose again could get another site. The host's checkpoint therefore
// has them switched off, as every other player's has, and what they posted is
// injected like any player's command.

// Around the checkpoint save. Switches the running ones off for the file and
// back on; does nothing unless `networked`.
void replayGovernorsSaveBegin(bool networked);
void replayGovernorsSaveEnd();

// Whether the command being admitted is one that playback has to inject because
// the governor posting it is off in the checkpoint.
bool replayGovernorPosting();

void installReplayGovernors();
