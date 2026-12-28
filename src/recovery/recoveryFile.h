#pragma once

#include "../patches/kothPlan.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The recovery map: an ordinary game save under the map extension (.s2m), with
// the original match's players added to the save's own header. The header is two
// lists of named fields that the game reads into maps, so it ignores ours, and a
// player without the patch still sees a normal map. Pure code: no game memory.

// Player slots in a match. Slot 0 is the engine's own placeholder player.
static const int RECOVERY_PLAYERS = 11;

struct RecoveryPlayer {
    bool used = false; // a human played this slot
    bool alive = false; // and still held their castle at the save
    int castle = -1; // estate number, as the lobby numbers castles
    int colour = 0;
    int team = -1;
    std::u16string name;
    std::string settings; // what they had set themselves (recoverySettingsText.h)
};

// RecoveryInfo::differsAt of a map whose replay matched the match all the way.
static const uint32_t RECOVERY_MATCHES = 0xffffffff;

struct RecoveryInfo {
    uint32_t rules = 0; // match rules in force (RULE_* bits, matchRules.h)
    uint32_t rankCap = 0xffffffff; // RANK_CAP_NONE
    KothState koth = {}; // King of the Hill's hill and score, target 0 when off
    uint32_t maker = 0; // the install that made it (replaySessionRecorderId), 0 unknown
    uint32_t local = 0; // the slot of the player on the machine that saved it
    uint32_t differsAt = RECOVERY_MATCHES; // seconds into the replay it stopped matching the match
    RecoveryPlayer players[RECOVERY_PLAYERS];
};

// The recovery fields of a save's header. `data` may be just the start of the
// file. False for anything that is not a recovery map.
bool recoveryReadHeader(const uint8_t *data, size_t length, RecoveryInfo *out);

// `save` with `info` in its header. False when `save` is not a readable save.
bool recoveryAddHeader(
    const std::vector<uint8_t> &save, const RecoveryInfo &info, std::vector<uint8_t> *out
);

// "2:06", or "1:02:06" from an hour on.
std::wstring recoveryTimeText(uint32_t seconds);

// `file` is "<base>.s2m" (1) or "<base>_<number>.s2m" (the number); 0 for any
// other name.
uint32_t recoveryNameNumber(const std::wstring &file, const std::wstring &base);

// Enough of the start of a file to hold any header recoveryAddHeader writes.
static const size_t RECOVERY_HEADER_MAX = 1024 * 1024;
// And without players' settings, or with ordinary ones.
static const size_t RECOVERY_HEADER_USUAL = 32 * 1024;
