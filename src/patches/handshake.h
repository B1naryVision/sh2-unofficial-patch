#pragma once
#include <cstdint>

// Tells every player in a Steam lobby which patch version everyone else has, so
// the host can only offer match rules every player supports.
// See docs/features/patch-handshake.md.

// One bit per match rule, and one rule per *behaviour*. The lobby agrees on
// rules by ANDing these bits; the version string is display only. Two builds
// advertising the same bit are assumed to simulate it identically, so:
//
// - Never reuse a bit: an older build reads it as the old rule.
// - Never change what an existing bit does to the simulation. A revised fix or
//   option gets a new bit. Keep the old implementation behind the old bit and
//   advertise both, so a lobby with an older build still runs the old version
//   and old replays (which record the bits they ran with) still reproduce.
//   Dropping the old bit is the minimum: a mixed lobby then runs vanilla, which
//   is safe, rather than two versions of the rule, which desyncs.
// - Changes that leave the simulation identical (UI, logging, a refactor with
//   the same result) keep their bit.
static const uint32_t RULE_BALLISTA_AUTOFIRE = 1u << 0;
static const uint32_t RULE_DISBAND_FIX = 1u << 1;
static const uint32_t RULE_NO_MARKET = 1u << 2;
static const uint32_t RULE_CRIME_EXCLUSION_FIX = 1u << 3;
static const uint32_t RULE_RANGED_WALK_FIX = 1u << 4;
static const uint32_t RULE_UNIT_CAP_RAISE = 1u << 5;
static const uint32_t RULE_DEAD_SHIELD_PASS = 1u << 6;
static const uint32_t RULE_MOAT_TILE_FIX = 1u << 7;
// Carries a value, the cap, in the rules line and the lobby data beside the bits.
static const uint32_t RULE_RANK_CAP = 1u << 8;
// Only ever active together with RULE_DISBAND_FIX, whose guard it relies on.
static const uint32_t RULE_DECOM_RECOM = 1u << 9;
static const uint32_t RULE_TOWER_RIDERS = 1u << 10;
static const uint32_t RULE_DISEASE_WANDER_FIX = 1u << 11;
// Not a match rule: no simulation change, never in a rules line or a replay. It
// shares the bits because every player must be able to run it, and the same
// never-reuse, never-change promise applies. See turnBuffer.h.
static const uint32_t CAP_TURN_BUFFER = 1u << 12;
// Not a match rule either: this build can continue a recovered match (its start,
// castles and shared settings). A change to how a recovered match starts gets a
// new bit. See docs/features/recovery-saves.md.
static const uint32_t CAP_RECOVERY = 1u << 13;
// Acts on tower riders only, so it changes nothing unless RULE_TOWER_RIDERS is on.
static const uint32_t RULE_TOWER_RIDER_FIX = 1u << 14;
static const uint32_t RULE_THROWN_FLIGHT_FIX = 1u << 15;
// Carries a value, the points to win, beside the bits like the rank cap.
static const uint32_t RULE_KING_OF_THE_HILL = 1u << 16;

// Bumped whenever the member-data format changes; a player on another protocol
// is treated as supporting nothing.
static const uint32_t HANDSHAKE_PROTOCOL = 1;

enum PatchState {
    PATCH_NONE, // no key: unpatched, or 0.7.0 and older, which predate the handshake
    PATCH_FOUND,
    PATCH_UNREADABLE, // a key we cannot parse; treated as supporting nothing
    // In the network session but not in the Steam lobby, so its data cannot be
    // read: the game accepts sessions from non-members. Supports nothing.
    PATCH_NOT_IN_LOBBY,
};

struct LobbyPlayer {
    uint64_t steamId;
    PatchState state;
    uint32_t protocol;
    uint32_t rules;
    bool isOwner;
    bool isLocal;
    char version[16];
    wchar_t name[32];
};

// Snapshot of the lobby as of the last refresh (about once a second), plus every
// network session peer that is not a lobby member (PATCH_NOT_IN_LOBBY).
int handshakePlayers(LobbyPlayer *out, int max);

// The rules this build can switch on and off per match, as advertised to the
// lobby. Set by matchRules at install, from the rules whose sites verified.
void handshakeSetSupportedRules(uint32_t rules);
uint32_t handshakeSupportedRules();

// Advertises a bit that is not a match rule, beside the rules. Install time only.
void handshakeAddCapability(uint32_t bit);

// The rules and capabilities every player in the lobby and the session supports;
// 0 outside a lobby.
uint32_t handshakeCommonRules();

void installHandshake();
