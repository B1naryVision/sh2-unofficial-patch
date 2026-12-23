#pragma once
#include <cstdint>

// The wording of the waiting notice, kept free of game and Windows code so the
// host tests can run it (tests/replayTests.cpp). Integer-only.

// A connected player sends a keepalive every 2 s even while waiting itself, so
// nothing for this long means it is not reaching us.
static const uint32_t WAIT_SILENT_MS = 3000;

struct WaitPeer {
    const wchar_t *name; // null or empty when unknown
    uint32_t silentMs; // since anything was last heard from it
    bool missing; // its input is what the game is waiting for
};

struct WaitView {
    const WaitPeer *peers; // every other player in the session
    int peerCount;
    uint32_t waitMs; // how long the match has stood still
    uint32_t dropMs; // silence after which the game drops a player, 0 when it will not
};

// Writes the notice into `out` (always terminated) and returns its length, 0 when
// nobody is missing. `silent` is set when the player named has gone quiet.
int waitNoticeFormat(const WaitView &view, wchar_t *out, int cap, bool *silent);
