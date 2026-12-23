#pragma once
#include <cstdint>

// Which lockstep checksum most players agree on. `decided` needs a strict
// majority: with two players, or an even split, nobody can be singled out.
// Free of game and Windows dependencies; tested by tests/replayTests.cpp.
struct ChecksumVote {
    uint32_t value;
    int agree;
    bool decided;
};

inline ChecksumVote checksumVote(const uint32_t *values, int count) {
    ChecksumVote best = {0, 0, false};

    for (int i = 0; i < count; ++i) {
        int agree = 0;

        for (int k = 0; k < count; ++k) {
            if (values[k] == values[i]) {
                ++agree;
            }
        }

        if (agree > best.agree) {
            best.value = values[i];
            best.agree = agree;
        }
    }

    best.decided = best.agree * 2 > count;
    return best;
}
