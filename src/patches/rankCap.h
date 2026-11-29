#pragma once

// "Max rank" match option: while on, no promotion takes any player, human or AI,
// past the host's chosen rank, and the promotion screen shows that rank as the
// highest. Switched on and off per match by patches/matchRules.cpp. See
// docs/features/rank-cap.md.

// Ranks as the game numbers them: 0 Freeman ... 7 Baron, 8 Earl, 9 Duke. A cap is
// one of Freeman..Earl; Duke is the stock limit, so capping there would be no rule.
static const int RANK_CAP_LOWEST = 0;
static const int RANK_CAP_HIGHEST = 8;

// Swaps the promotion command's execute slot and verifies the promotion screen's
// three "is there a next rank" tests; false, and nothing written, unless all four
// sites hold the stock values.
bool installRankCap();

// The cap the rule applies. Set before switching it on; a value outside
// RANK_CAP_LOWEST..RANK_CAP_HIGHEST leaves the rule inert even when enabled.
// Simulation thread only.
void rankCapSetLimit(int rank);

// Simulation thread only.
void rankCapSetEnabled(bool enabled);

// "Baron", or nullptr for a rank outside 0..9.
const char *rankCapName(int rank);
