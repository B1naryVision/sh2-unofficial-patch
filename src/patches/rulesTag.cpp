#include "rulesTag.h"
#include <cwchar>

// See docs/features/match-rules.md.
static const wchar_t PREFIX[] = L"[sh2up:";
static const int PREFIX_LENGTH = 7;
static const wchar_t HEX[] = L"0123456789abcdef";

struct Cursor {
    const wchar_t *text;
    int length;
    int at;

    bool take(wchar_t c) {
        if (at >= length || text[at] != c) {
            return false;
        }

        ++at;
        return true;
    }

    // 1..maxDigits digits; a longer number leaves a digit behind, which the next
    // take refuses.
    bool number(uint32_t base, int maxDigits, uint32_t *out) {
        uint32_t value = 0;
        int n = 0;

        for (; at < length && n < maxDigits; ++n, ++at) {
            const wchar_t c = text[at];
            uint32_t digit = 16;

            if (c >= L'0' && c <= L'9') {
                digit = (uint32_t)(c - L'0');
            } else if (c >= L'a' && c <= L'f') {
                digit = (uint32_t)(c - L'a') + 10;
            } else if (c >= L'A' && c <= L'F') {
                digit = (uint32_t)(c - L'A') + 10;
            }

            if (digit >= base) {
                break;
            }

            value = value * base + digit;
        }

        *out = value;
        return n > 0;
    }
};

bool rulesTagParse(const wchar_t *text, int length, RulesTag *out) {
    RulesTag tag = {0, 0, RULES_TAG_NO_CAP, 0};
    int start = length - PREFIX_LENGTH;

    while (start >= 0 && wmemcmp(text + start, PREFIX, PREFIX_LENGTH) != 0) {
        --start;
    }

    if (start < 0) {
        return false;
    }

    Cursor in = {text, length, start + PREFIX_LENGTH};

    if (!in.number(10, 4, &tag.protocol) || !in.take(L':') || !in.number(16, 8, &tag.rules)) {
        return false;
    }

    bool more = in.take(L':');

    if (more && !(in.at < length && text[in.at] == L'k')) {
        if (!in.number(10, 2, &tag.rankCap)) {
            return false;
        }

        more = in.take(L':');
    }

    if (more && (!in.take(L'k') || !in.number(10, 5, &tag.kothTarget) || !tag.kothTarget)) {
        return false;
    }

    if (!in.take(L']') || in.at != length) {
        return false;
    }

    *out = tag;
    return true;
}

static void put(wchar_t *out, int *length, wchar_t c) {
    if (*length < RULES_TAG_MAX - 1) {
        out[(*length)++] = c;
    }
}

static void putNumber(wchar_t *out, int *length, uint32_t value, uint32_t base) {
    wchar_t digits[10];
    int n = 0;

    do {
        digits[n++] = HEX[value % base];
        value /= base;
    } while (value);

    while (n) {
        put(out, length, digits[--n]);
    }
}

int rulesTagFormat(const RulesTag &tag, wchar_t (&out)[RULES_TAG_MAX]) {
    int length = 0;

    for (int i = 0; i < PREFIX_LENGTH; ++i) {
        put(out, &length, PREFIX[i]);
    }

    putNumber(out, &length, tag.protocol, 10);
    put(out, &length, L':');
    putNumber(out, &length, tag.rules, 16);

    if (tag.rankCap != RULES_TAG_NO_CAP) {
        put(out, &length, L':');
        putNumber(out, &length, tag.rankCap, 10);
    }

    if (tag.kothTarget) {
        put(out, &length, L':');
        put(out, &length, L'k');
        putNumber(out, &length, tag.kothTarget, 10);
    }

    put(out, &length, L']');
    out[length] = 0;
    return length;
}
