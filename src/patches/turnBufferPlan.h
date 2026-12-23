#pragma once
#include <cstdint>

// The turn buffer's arithmetic and parsing, kept free of game and Windows code
// so the host tests can run it (tests/replayTests.cpp). Integer-only.

static const int TURN_BUFFER_MAX = 3;

// `expected` is the next record number the local queue accepts, `tick` the job
// about to run. The stock code posts one record per job; this is how many more
// must go out first so that the stock one, numbered tick + 1 + lead, is accepted.
// 0 when nothing is owed, and when the queue is already ahead (a lowered lead):
// the stock records are then ignored by every queue until the job catches up.
int turnBufferOwed(uint16_t expected, uint16_t tick, int lead);

// Exactly `[sh2up-tb:<0-3>]` closing the line. The text is another player's.
bool turnBufferParseLine(const wchar_t *text, int length, int *turns);

// One digit 0-3 and nothing else, from lobby data or the ini. Anything else is 0.
int turnBufferParseValue(const char *value);
