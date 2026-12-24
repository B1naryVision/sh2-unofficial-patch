#include "recoverySettingsText.h"

#include <algorithm>

static const char SHARED_VERSION[] = "1;";
static const uint32_t CASTLE_MAX = 30;
static const uint32_t GOOD_MAX = 47;
static const uint32_t VALUE_MAX = 99999; // what the editor accepts
static const size_t GROUP_TEXT_MAX = 3900; // Steam's limit for a value is said to be 8 KB
static const char DIGITS[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_";

// Reads digits at `at` and the character after them. `end` 0 means the text ends.
static bool
takeNumber(const std::string &text, size_t *at, uint32_t limit, char end, uint32_t *out) {
    const size_t first = *at;
    uint64_t value = 0;

    while (*at < text.size() && text[*at] >= '0' && text[*at] <= '9' && *at - first < 10) {
        value = value * 10 + (uint64_t)(text[*at] - '0');
        ++*at;
    }

    if (*at == first || value > limit) {
        return false;
    }

    *out = (uint32_t)value;

    if (!end) {
        return *at == text.size();
    }

    return *at < text.size() && text[(*at)++] == end;
}

// ── Auto-market ─────────────────────────────────────────────────────────────

std::string marketText(const std::vector<MarketSetting> &settings) {
    std::string text;

    for (const MarketSetting &s : settings) {
        text += text.empty() ? "" : ",";
        text += std::to_string(s.good) + ":" + std::to_string(s.min) + ":" + std::to_string(s.max);
    }

    return text;
}

bool marketParse(const std::string &text, std::vector<MarketSetting> *out) {
    std::vector<MarketSetting> settings;
    size_t at = 0;
    out->clear();

    while (at < text.size()) {
        const bool last = text.find(',', at) == std::string::npos;
        uint32_t good = 0, min = 0, max = 0;

        if (settings.size() > GOOD_MAX || !takeNumber(text, &at, GOOD_MAX, ':', &good) ||
            !takeNumber(text, &at, VALUE_MAX, ':', &min) ||
            !takeNumber(text, &at, VALUE_MAX, last ? 0 : ',', &max) ||
            (!last && at == text.size())) {
            return false;
        }

        settings.push_back({(int)good, (int)min, (int)max});
    }

    out->swap(settings);
    return true;
}

// ── Control groups ──────────────────────────────────────────────────────────

// Five bits a character, lowest first; 32 is added while more follow.
static void putDigits(std::string *text, uint32_t value) {
    for (; value > 31; value >>= 5) {
        text->push_back(DIGITS[32 + (value & 31)]);
    }

    text->push_back(DIGITS[value]);
}

static bool takeDigits(const std::string &text, size_t *at, uint32_t *out) {
    uint32_t value = 0;

    for (int shift = 0; shift < 20 && *at < text.size(); shift += 5) {
        const char *digit =
            text[*at] ? std::char_traits<char>::find(DIGITS, 64, text[*at]) : nullptr;

        if (!digit) {
            return false;
        }

        const uint32_t bits = (uint32_t)(digit - DIGITS);
        ++*at;
        value |= (bits & 31) << shift;

        if (bits < 32) {
            *out = value;
            return value <= 0xffff;
        }
    }

    return false;
}

std::string groupText(const std::vector<uint32_t> &units) {
    std::string text;
    uint32_t last = 0;

    for (uint32_t unit : units) {
        if (text.size() > GROUP_TEXT_MAX - 8) {
            break;
        }

        putDigits(&text, (unit >> 16) - last);
        putDigits(&text, unit & 0xffff);
        last = unit >> 16;
    }

    return text;
}

bool groupParse(const std::string &text, std::vector<uint32_t> *out) {
    std::vector<uint32_t> units;
    uint32_t slot = 0;
    out->clear();

    for (size_t at = 0; at < text.size();) {
        uint32_t step = 0, generation = 0;

        if (!takeDigits(text, &at, &step) || !takeDigits(text, &at, &generation) ||
            slot + step > 0xffff || (!units.empty() && !step)) {
            return false;
        }

        slot += step;
        units.push_back(slot << 16 | generation);
    }

    out->swap(units);
    return true;
}

// ── Lobby and log ───────────────────────────────────────────────────────────

std::string sharedText(int castle, const std::string &text) {
    return SHARED_VERSION + std::to_string(castle) + ";" + text;
}

bool sharedParse(const std::string &value, int kind, int *castle, std::string *text) {
    size_t at = sizeof(SHARED_VERSION) - 1;
    uint32_t number = 0;
    std::vector<MarketSetting> settings;
    std::vector<uint32_t> units;

    if (value.compare(0, at, SHARED_VERSION) != 0 ||
        !takeNumber(value, &at, CASTLE_MAX, ';', &number) || !number) {
        return false;
    }

    *castle = (int)number;
    *text = value.substr(at);
    return kind == SETTING_MARKET ? marketParse(*text, &settings) : groupParse(*text, &units);
}

std::string settingLogLine(uint32_t tick, int castle, int kind, const std::string &text) {
    return std::to_string(tick) + " " + std::to_string(castle) + " " + std::to_string(kind) + " " +
           text + "\n";
}

std::string settingsLogAt(const char *log, size_t bytes, int castle, uint32_t tick) {
    std::string found[SETTING_KINDS];

    for (size_t start = 0; start < bytes;) {
        size_t end = start;

        while (end < bytes && log[end] != '\n') {
            ++end;
        }

        const std::string line(log + start, end - start);
        size_t at = 0;
        uint32_t when = 0, where = 0, kind = 0;

        if (end < bytes && takeNumber(line, &at, 0xffffffffu, ' ', &when) &&
            takeNumber(line, &at, CASTLE_MAX, ' ', &where) &&
            takeNumber(line, &at, SETTING_KINDS - 1, ' ', &kind) && when <= tick &&
            (int)where == castle) {
            found[kind] = line.substr(at);
        }

        start = end + 1;
    }

    std::string settings;

    for (int kind = 0; kind < SETTING_KINDS; ++kind) {
        if (!found[kind].empty()) {
            settings += std::to_string(kind) + " " + found[kind] + "\n";
        }
    }

    return settings;
}

std::string settingOf(const std::string &settings, int kind) {
    const std::string key = std::to_string(kind) + " ";

    for (size_t start = 0; start < settings.size();) {
        const size_t end = std::min(settings.find('\n', start), settings.size());

        if (settings.compare(start, key.size(), key) == 0) {
            return settings.substr(start + key.size(), end - start - key.size());
        }

        start = end + 1;
    }

    return std::string();
}
