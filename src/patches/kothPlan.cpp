#include "kothPlan.h"

// See docs/features/king-of-the-hill.md.
static const uint32_t TARGETS[] = {100, 200, 300, 400, 500, 750, 1000, 1500, 2000};
static const char *const LABELS[] = {"100 points",  "200 points",  "300 points",
                                     "400 points",  "500 points",  "750 points",
                                     "1000 points", "1500 points", "2000 points"};
static const int TARGET_COUNT = (int)(sizeof(TARGETS) / sizeof(TARGETS[0]));

static int targetIndex(uint32_t target) {
    for (int i = 0; i < TARGET_COUNT; ++i) {
        if (TARGETS[i] == target) {
            return i;
        }
    }

    return -1;
}

bool kothTargetValid(uint32_t target) { return target >= 1 && target <= KOTH_TARGET_MAX; }

bool kothStateValid(const KothState &state) {
    if (!kothTargetValid(state.target) || state.hill > KOTH_HILL_NONE) {
        return false;
    }

    if (state.hill == KOTH_HILL_PICKED) {
        if (state.estate == 0 || state.estate >= (uint32_t)KOTH_ESTATES) {
            return false;
        }
    } else if (state.estate != 0 || state.tile != 0) {
        return false;
    }

    for (uint32_t points : state.points) {
        if (points > state.target || (points && state.hill != KOTH_HILL_PICKED)) {
            return false;
        }
    }

    return true;
}

static uint32_t squareRoot(uint32_t value) {
    uint32_t root = 0;

    for (uint32_t bit = 1u << 15; bit; bit >>= 1) {
        const uint32_t next = root | bit;

        if (next * next <= value) {
            root = next;
        }
    }

    return root;
}

// In sixteenths of a tile. Maps are 256 tiles across, so the square fits.
static int distance(const KothPlace &a, const KothPlace &b) {
    const int dx = a.x - b.x;
    const int dy = a.y - b.y;

    return (int)squareRoot((uint32_t)(dx * dx + dy * dy) << 8);
}

// Twice the longest way there minus the shortest: the longest way alone would accept
// a village on somebody's doorstep, the difference alone one in a far corner.
int kothPickHill(
    const KothPlace *villages, int villageCount, const KothPlace *castles, int castleCount
) {
    int best = -1;
    int bestCost = 0;

    if (castleCount <= 0) {
        return -1;
    }

    for (int v = 0; v < villageCount; ++v) {
        int nearest = distance(villages[v], castles[0]);
        int furthest = nearest;

        for (int c = 1; c < castleCount; ++c) {
            const int d = distance(villages[v], castles[c]);

            if (d < nearest) {
                nearest = d;
            }

            if (d > furthest) {
                furthest = d;
            }
        }

        const int cost = 2 * furthest - nearest;

        if (best < 0 || cost < bestCost ||
            (cost == bestCost && villages[v].estate < villages[best].estate)) {
            best = v;
            bestCost = cost;
        }
    }

    return best;
}

bool kothAtHill(const KothState &state, int x, int y) {
    const int64_t dx = (int64_t)(x - (int)(state.tile & 0xffff)) * KOTH_TILE;
    const int64_t dy = (int64_t)(y - (int)(state.tile >> 16)) * KOTH_TILE;

    return state.hill == KOTH_HILL_PICKED &&
           dx * dx + dy * dy <= (int64_t)KOTH_RADIUS * KOTH_RADIUS;
}

int kothHolder(const KothSeat *seats) {
    int holder = KOTH_NOBODY;

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (!seats[i].playing || !seats[i].atHill) {
            continue;
        }

        if (holder != KOTH_NOBODY && holder != seats[i].team) {
            return KOTH_CONTESTED;
        }

        holder = seats[i].team;
    }

    return holder;
}

void kothScore(KothState *state, const KothSeat *seats, int holder) {
    if (holder <= 0) {
        return;
    }

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (seats[i].playing && seats[i].team == holder && state->points[i] < state->target) {
            ++state->points[i];
        }
    }
}

uint32_t kothTeamPoints(const KothState &state, const KothSeat *seats, int team) {
    uint32_t points = 0;

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (seats[i].playing && seats[i].team == team && state.points[i] > points) {
            points = state.points[i];
        }
    }

    return points;
}

int kothWinner(const KothState &state, const KothSeat *seats) {
    if (!state.target) {
        return KOTH_NOBODY;
    }

    for (int i = 0; i < KOTH_ESTATES; ++i) {
        if (seats[i].playing && state.points[i] >= state.target) {
            return seats[i].team;
        }
    }

    return KOTH_NOBODY;
}

// Off sits at -1, before the first choice and after the last.
uint32_t kothStepTarget(uint32_t target, bool back) {
    int i = targetIndex(target);

    if (!back) {
        ++i;
    } else if (i < 0) {
        i = TARGET_COUNT - 1;
    } else {
        --i;
    }

    if (i < 0 || i >= TARGET_COUNT) {
        return 0;
    }

    return TARGETS[i];
}

const char *kothTargetLabel(uint32_t target) {
    const int i = targetIndex(target);

    if (i < 0) {
        return nullptr;
    }

    return LABELS[i];
}

const char *kothWidestLabel() { return LABELS[TARGET_COUNT - 1]; }

uint32_t kothParseTarget(const char *text) {
    uint32_t value = 0;
    int i = 0;

    for (i = 0; text[i] && i < 5; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return 0;
        }

        value = value * 10 + (uint32_t)(text[i] - '0');
    }

    if (text[i] || targetIndex(value) < 0) {
        return 0;
    }

    return value;
}
