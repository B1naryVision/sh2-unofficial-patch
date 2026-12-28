#pragma once
#include "kothPlan.h"
#include <cstdint>

// "King of the Hill" match option: one village is the hill, a team scores while it
// alone has troops at the flag, and the first to the host's target wins. Destroying
// every enemy lord still wins too. Switched on and off per match by
// patches/matchRules.cpp; the panel is patches/kothPanel.cpp. See
// docs/features/king-of-the-hill.md.

// Puts the scoring behind the game's own victory check; false, and nothing written,
// unless every function it uses is the stock one.
bool installKoth();

// Points needed to win. Set before switching the rule on; with 0 it stays inert.
// Simulation thread only.
void kothSetTarget(uint32_t target);

// Simulation thread only. Either way the match's hill and points are forgotten.
void kothSetEnabled(bool enabled);

// The score as it stands, for replays, keyframes and recovery maps; target 0 while
// the rule is off. Restore after kothSetEnabled(true).
void kothCapture(KothState *out);
void kothRestore(const KothState &state);

// What the panel shows. Game thread.
struct KothTeamView {
    int team;
    uint32_t points;
    bool holds;
    wchar_t names[64]; // "Anna, Ben"
};

struct KothView {
    uint32_t target; // 0 while the rule is off
    uint32_t hill; // KothHill
    bool contested;
    int teamCount;
    KothTeamView teams[10]; // most points first
};

void kothRead(KothView *out);

// The hill's tile, for the ring around it; false while there is no hill to show.
bool kothHillTile(int *x, int *y);

// Moves the player's own view to the hill. Uses floats: not from a bare frame tick.
void kothShowHill();
