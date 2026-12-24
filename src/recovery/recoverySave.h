#pragma once

#include <cstdint>
#include <string>

// Writes a recovery map (recoveryFile.h) from the game in memory: a replay
// standing at the wanted moment. The replay can play on afterwards.

enum RecoverySaveResult {
    RECOVERY_SAVE_OK,
    RECOVERY_SAVE_BUSY, // commands or buildings are in flight: try again next frame
    RECOVERY_SAVE_FAILED,
};

// "<Documents>\Stronghold 2\Maps". False when the folder does not exist.
bool recoveryMapsFolder(wchar_t *out, int cap);

// Game thread, inside an ObserverFpScope. `mapPath` is replaced if it exists, and
// is only ever a complete file. `differsAt` is RecoveryInfo::differsAt.
RecoverySaveResult recoverySaveMap(const wchar_t *mapPath, uint32_t differsAt);

// A copy of the recovery map `mapPath`, naming the players of the match in memory,
// which was started from it: the save its recording begins with.
bool recoveryCopyMap(const wchar_t *mapPath, const wchar_t *copyPath);

// The full path for a new map called `base`, or `base`_2, _3 ... past the highest
// number in use. Empty when there is no Maps folder or the path is too long.
std::wstring recoveryNewMapPath(const std::wstring &base);

// Deletes the oldest maps beyond `keep`, never `newest`. Only ones this install
// made and that still have a "Recovery_" name: a map from another host stays, and
// so does one the player renamed.
void recoveryPruneMaps(int keep, const std::wstring &newest);

// Frees the path of a recovery map. One made here gets a new number, a copy from
// another host is deleted.
bool recoverySetAside(const std::wstring &path);
