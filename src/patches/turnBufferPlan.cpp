#include "turnBufferPlan.h"
#include <cwchar>

// Not `[sh2up:`: the match-rules parser looks for that prefix and accepts only
// its own exact forms.
static const wchar_t TAG_PREFIX[] = L"[sh2up-tb:";
static const int TAG_PREFIX_LEN = (int)(sizeof(TAG_PREFIX) / sizeof(TAG_PREFIX[0])) - 1;

int turnBufferOwed(uint16_t expected, uint16_t tick, int lead) {
    const uint16_t owed = (uint16_t)(tick + 1 + lead - expected);

    if (owed > TURN_BUFFER_MAX) {
        return 0;
    }

    return owed;
}

bool turnBufferParseLine(const wchar_t *text, int length, int *turns) {
    const int start = length - TAG_PREFIX_LEN - 2;

    if (start < 0 || wcsncmp(text + start, TAG_PREFIX, TAG_PREFIX_LEN) != 0) {
        return false;
    }

    const wchar_t digit = text[length - 2];

    if (text[length - 1] != L']' || digit < L'0' || digit > L'0' + TURN_BUFFER_MAX) {
        return false;
    }

    *turns = (int)(digit - L'0');

    return true;
}

int turnBufferParseValue(const char *value) {
    if (value[0] < '0' || value[0] > '0' + TURN_BUFFER_MAX || value[1] != 0) {
        return 0;
    }

    return value[0] - '0';
}
