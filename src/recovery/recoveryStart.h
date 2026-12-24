#pragma once

#include "recoveryFile.h"

// Starting a match from a recovery map. The stock start loads the map and then
// builds a new match on it: calendar, treasuries, players and castles are all
// reset. For a recovery map the saved match is kept as it stands instead, and
// the people in the lobby are attached to the castles the host gave them.
void installRecoveryStart();

// The recovery fields of the map at `path`; false when it is not a recovery map.
bool recoveryReadMap(const wchar_t *path, RecoveryInfo *out);

// Another save is being loaded: a recovered match that never got going, because
// the lobby broke up while it loaded, is off.
void recoveryForgetStart();

// Puts right the two building fields a load leaves wrong or unset: a Monastery's
// clock and a tunnel's "first engineer" flag. Also run when a replay's checkpoint
// has been loaded, as the recording of a recovered match started that way.
void recoverySettleBuildings();

// The recording of a recovered match begins with a copy of its recovery map, where
// the castles still belong to the original players. `path` is the save a replay was
// loaded from: if it is such a copy, puts in the players its header names.
void recoveryRestorePlayers(const wchar_t *path);

// The players and match rules of the game in memory, for a recovery map saved now.
void recoveryCapturePlayers(RecoveryInfo *out);
