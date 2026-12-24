#pragma once

#include "recoveryFile.h"

// What every player has set on their own machine, for recovered matches: the
// auto-market's live values and the control groups. The game never sends either,
// so during a match every patch shares its player's through the Steam lobby, as it
// does its version, and a recording keeps a log of all of them. A recovery map
// carries what each castle had at its moment, and the player who gets the castle
// gets them back. Nothing here reaches the simulation.
// See docs/features/recovery-saves.md. Game thread only.

void installRecoverySettings();

// The log as the replay stores it (section PLYR, which older versions skip). It
// only grows until the next recording or replay starts, so the replay writer may
// read what it was given.
const char *recoverySettingsLog(uint32_t *bytes);
void recoverySettingsClearLog();
void recoverySettingsLoadLog(const void *data, uint32_t bytes);

// Fills in what every player had at the current moment of the running replay.
void recoverySettingsCapture(RecoveryInfo *info);

// Gives this machine's player the settings that came with their castle.
void recoverySettingsRestore(const RecoveryInfo &info);
