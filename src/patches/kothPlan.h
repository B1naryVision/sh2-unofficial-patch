#pragma once
#include <cstdint>

// King of the Hill without the game: which village is the hill, who holds it and
// who has won. Integer-only and free of game memory, so every client computes the
// same answer and tests/replayTests.cpp can run it. See
// docs/features/king-of-the-hill.md.

// Estates as the game numbers them. Index 0 is never a player's castle.
static const int KOTH_ESTATES = 32;

// The hill is a circle around the flag, in the game's units. A unit is on it when the
// middle of its tile is; patches/kothRing.cpp draws the same circle. 6.2 tiles takes in 121
// tiles, as many as the square of the game's own village capture.
static const int KOTH_TILE = 1024;
static const int KOTH_RADIUS = 6349;

static const uint32_t KOTH_TARGET_MAX = 10000;

enum KothHill : uint32_t {
    KOTH_HILL_UNPICKED = 0,
    KOTH_HILL_PICKED = 1,
    KOTH_HILL_NONE = 2, // no village on the map: nobody can score
};

// Everything the rule carries from one step to the next. Written to replays as is.
struct KothState {
    uint32_t target; // points a team needs, 0 when the rule is off
    uint32_t hill; // KothHill
    uint32_t estate; // the hill's village estate
    uint32_t tile; // its flag: x in the low half, y in the high half
    uint32_t points[KOTH_ESTATES]; // by the player's castle estate
};

static_assert(sizeof(KothState) == 144, "KothState is stored in replays");

bool kothTargetValid(uint32_t target);

// False for anything this build could not have written itself.
bool kothStateValid(const KothState &state);

struct KothPlace {
    int estate;
    int x, y;
};

// The village about equally far from every castle and not far from any of them, as an
// index into `villages`; -1 without a village or a castle. Order does not matter.
int kothPickHill(
    const KothPlace *villages, int villageCount, const KothPlace *castles, int castleCount
);

bool kothAtHill(const KothState &state, int x, int y);

// A player still in the match, at the index of their castle estate.
struct KothSeat {
    bool playing;
    int team;
    bool atHill; // has troops at the flag
};

static const int KOTH_NOBODY = 0;
static const int KOTH_CONTESTED = -1;

// The team that alone has troops at the hill, or one of the two above.
int kothHolder(const KothSeat *seats);

// Every player of the holding team gets the point, so a team keeps its score when
// one of them falls.
void kothScore(KothState *state, const KothSeat *seats, int holder);

uint32_t kothTeamPoints(const KothState &state, const KothSeat *seats, int team);

// The team that has reached the target, or KOTH_NOBODY.
int kothWinner(const KothState &state, const KothSeat *seats);

// The host's choices. Steps walk off -> lowest -> highest -> off; `back` the other way.
uint32_t kothStepTarget(uint32_t target, bool back);

// "500 points", or nullptr for a target that is not one of the choices.
const char *kothTargetLabel(uint32_t target);
const char *kothWidestLabel();

// The ini value: one of the choices, or 0 for anything else ("None" included).
uint32_t kothParseTarget(const char *text);
