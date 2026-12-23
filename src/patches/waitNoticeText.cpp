#include "waitNoticeText.h"

static void append(wchar_t *out, int cap, int *len, const wchar_t *text) {
    for (int i = 0; text[i] && *len < cap - 1; ++i) {
        out[(*len)++] = text[i];
    }

    out[*len] = 0;
}

static void appendUint(wchar_t *out, int cap, int *len, uint32_t value) {
    wchar_t digits[11];
    int n = 10;

    digits[10] = 0;

    do {
        digits[--n] = (wchar_t)(L'0' + value % 10);
        value /= 10;
    } while (value);

    append(out, cap, len, digits + n);
}

static void appendSeconds(wchar_t *out, int cap, int *len, uint32_t ms) {
    appendUint(out, cap, len, ms / 1000);
    append(out, cap, len, L"s");
}

int waitNoticeFormat(const WaitView &view, wchar_t *out, int cap, bool *silent) {
    const WaitPeer *worst = nullptr;
    int missing = 0;
    int silentCount = 0;
    int len = 0;

    out[0] = 0;
    *silent = false;

    for (int i = 0; i < view.peerCount; ++i) {
        const WaitPeer &p = view.peers[i];

        if (p.silentMs >= WAIT_SILENT_MS) {
            ++silentCount;
        }

        if (!p.missing) {
            continue;
        }

        ++missing;

        if (!worst || p.silentMs > worst->silentMs) {
            worst = &p;
        }
    }

    if (!worst) {
        return 0;
    }

    *silent = worst->silentMs >= WAIT_SILENT_MS;

    // Everyone going quiet at once points at this end, not at all of them.
    if (silentCount == view.peerCount && view.peerCount >= 2) {
        append(out, cap, &len, L"No player is answering, ");
        appendSeconds(out, cap, &len, worst->silentMs);
        append(out, cap, &len, L" (check your connection)");
        return len;
    }

    append(out, cap, &len, L"Waiting for ");

    if (worst->name && worst->name[0]) {
        append(out, cap, &len, worst->name);
    } else {
        append(out, cap, &len, L"a player");
    }

    if (missing > 1) {
        append(out, cap, &len, L" and ");
        appendUint(out, cap, &len, (uint32_t)(missing - 1));
        append(out, cap, &len, L" more");
    }

    append(out, cap, &len, L", ");

    if (!*silent) {
        appendSeconds(out, cap, &len, view.waitMs);
        return len;
    }

    appendSeconds(out, cap, &len, worst->silentMs);

    if (view.dropMs) {
        append(out, cap, &len, L" (dropped at ");
        appendSeconds(out, cap, &len, view.dropMs);
        append(out, cap, &len, L")");
    }

    return len;
}
