#include "recoveryFile.h"

#include <cstring>
#include <cwchar>
#include <cwctype>
#include <utility>

// Save header, little-endian: a count of text fields {key length, key, character
// count, UTF-16 text}, then a count of number fields {key length, key, u32}. The
// compressed save data follows directly.

static const char KEY_VERSION[] = "recovery";
static const char KEY_RULES[] = "recoveryRules";
static const char KEY_RANK_CAP[] = "recoveryRankCap";
static const char KEY_KOTH_TARGET[] = "recoveryKothTarget"; // these only with the rule on
static const char KEY_KOTH_HILL[] = "recoveryKothHill";
static const char KEY_KOTH_ESTATE[] = "recoveryKothEstate";
static const char KEY_KOTH_TILE[] = "recoveryKothTile";
static const char KEY_KOTH_POINTS[] = "recoveryKothPoints"; // + the castle estate, likewise
static const char KEY_MAKER[] = "recoveryMaker";
static const char KEY_LOCAL[] = "recoveryLocal";
static const char KEY_DIFFERS[] = "recoveryDiffersAt"; // only when it does
static const char KEY_PLAYER[] = "recoveryPlayer"; // + the slot, '0'..':'
static const char KEY_SETTINGS[] = "recoverySettings"; // + the slot, likewise
static const uint32_t FORMAT_VERSION = 1;

static const uint32_t MAX_FIELDS = 64;
static const uint32_t MAX_KEY = 64;
static const uint32_t MAX_TEXT = 48 * 1024; // ten full control groups
static const size_t MAX_NAME = 64;

struct Header {
    std::vector<std::pair<std::string, std::u16string>> texts;
    std::vector<std::pair<std::string, uint32_t>> numbers;
    size_t size = 0;
};

struct Reader {
    const uint8_t *data;
    size_t length;
    size_t at = 0;
    bool ok = true;

    bool take(void *out, size_t bytes) {
        if (!ok || bytes > length - at) {
            ok = false;
            return false;
        }

        if (bytes) {
            memcpy(out, data + at, bytes);
        }

        at += bytes;
        return true;
    }

    uint32_t number() {
        uint32_t value = 0;
        take(&value, 4);
        return value;
    }

    // A count or length, refused above `limit` so a bad file cannot ask for memory.
    uint32_t bounded(uint32_t limit) {
        const uint32_t value = number();

        if (value > limit) {
            ok = false;
            return 0;
        }

        return value;
    }

    std::string key() {
        std::string text(bounded(MAX_KEY), '\0');
        take(&text[0], text.size());
        return text;
    }

    std::u16string text() {
        std::u16string value(bounded(MAX_TEXT), u'\0');
        take(&value[0], value.size() * 2);
        return value;
    }
};

static bool parseHeader(const uint8_t *data, size_t length, Header *out) {
    Reader in{data, length};
    const uint32_t texts = in.bounded(MAX_FIELDS);

    for (uint32_t i = 0; i < texts && in.ok; ++i) {
        std::string key = in.key();
        std::u16string value = in.text();
        out->texts.emplace_back(std::move(key), std::move(value));
    }

    const uint32_t numbers = in.bounded(MAX_FIELDS);

    for (uint32_t i = 0; i < numbers && in.ok; ++i) {
        std::string key = in.key();
        const uint32_t value = in.number();
        out->numbers.emplace_back(std::move(key), value);
    }

    out->size = in.at;
    return in.ok;
}

static void putNumber(std::vector<uint8_t> *out, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out->push_back((uint8_t)(value >> (i * 8)));
    }
}

static void putKey(std::vector<uint8_t> *out, const std::string &key) {
    putNumber(out, (uint32_t)key.size());
    out->insert(out->end(), key.begin(), key.end());
}

static bool isRecoveryKey(const std::string &key) {
    return key.compare(0, sizeof(KEY_VERSION) - 1, KEY_VERSION) == 0;
}

static std::string slotKey(const char *key, int slot) {
    return key + std::string(1, (char)('0' + slot));
}

static void appendInt(std::u16string *text, int value) {
    for (char c : std::to_string(value)) {
        text->push_back((char16_t)c);
    }

    text->push_back(u' ');
}

// "alive castle colour team name": the name comes last because it can hold
// anything, spaces included.
static std::u16string playerText(const RecoveryPlayer &player) {
    std::u16string text;
    appendInt(&text, player.alive ? 1 : 0);
    appendInt(&text, player.castle);
    appendInt(&text, player.colour);
    appendInt(&text, player.team);
    return text + player.name.substr(0, MAX_NAME);
}

static bool takeInt(const std::u16string &text, size_t *at, int *out) {
    bool negative = false;
    int value = 0;
    size_t digits = 0;

    if (*at < text.size() && text[*at] == u'-') {
        negative = true;
        ++*at;
    }

    while (*at < text.size() && text[*at] >= u'0' && text[*at] <= u'9' && digits < 6) {
        value = value * 10 + (text[*at] - u'0');
        ++*at;
        ++digits;
    }

    if (!digits || *at >= text.size() || text[*at] != u' ') {
        return false;
    }

    ++*at;
    *out = negative ? -value : value;
    return true;
}

static bool parsePlayer(const std::u16string &text, RecoveryPlayer *out) {
    size_t at = 0;
    int alive = 0;

    if (!takeInt(text, &at, &alive) || !takeInt(text, &at, &out->castle) ||
        !takeInt(text, &at, &out->colour) || !takeInt(text, &at, &out->team)) {
        return false;
    }

    out->used = true;
    out->alive = alive != 0;
    out->name = text.substr(at, MAX_NAME);
    return true;
}

static void readKoth(const std::pair<std::string, uint32_t> &field, KothState *koth) {
    if (field.first == KEY_KOTH_TARGET) {
        koth->target = field.second;
    } else if (field.first == KEY_KOTH_HILL) {
        koth->hill = field.second;
    } else if (field.first == KEY_KOTH_ESTATE) {
        koth->estate = field.second;
    } else if (field.first == KEY_KOTH_TILE) {
        koth->tile = field.second;
    }

    for (int estate = 0; estate < KOTH_ESTATES; ++estate) {
        if (field.first == slotKey(KEY_KOTH_POINTS, estate)) {
            koth->points[estate] = field.second;
        }
    }
}

static void writeKoth(const KothState &koth, Header *header) {
    if (!koth.target) {
        return;
    }

    header->numbers.emplace_back(KEY_KOTH_TARGET, koth.target);
    header->numbers.emplace_back(KEY_KOTH_HILL, koth.hill);
    header->numbers.emplace_back(KEY_KOTH_ESTATE, koth.estate);
    header->numbers.emplace_back(KEY_KOTH_TILE, koth.tile);

    for (int estate = 0; estate < KOTH_ESTATES; ++estate) {
        if (koth.points[estate]) {
            header->numbers.emplace_back(slotKey(KEY_KOTH_POINTS, estate), koth.points[estate]);
        }
    }
}

bool recoveryReadHeader(const uint8_t *data, size_t length, RecoveryInfo *out) {
    Header header;

    if (!data || !out || !parseHeader(data, length, &header)) {
        return false;
    }

    RecoveryInfo info;
    bool found = false;

    for (const auto &field : header.numbers) {
        if (field.first == KEY_VERSION) {
            found = field.second == FORMAT_VERSION;
        } else if (field.first == KEY_RULES) {
            info.rules = field.second;
        } else if (field.first == KEY_RANK_CAP) {
            info.rankCap = field.second;
        } else if (field.first == KEY_MAKER) {
            info.maker = field.second;
        } else if (field.first == KEY_LOCAL) {
            info.local = field.second;
        } else if (field.first == KEY_DIFFERS) {
            info.differsAt = field.second;
        } else {
            readKoth(field, &info.koth);
        }
    }

    if (!kothStateValid(info.koth)) {
        info.koth = {}; // the rule has no target then, and stays off
    }

    if (!found) {
        return false;
    }

    for (const auto &field : header.texts) {
        for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
            RecoveryPlayer &player = info.players[slot];

            if (field.first == slotKey(KEY_PLAYER, slot) && !parsePlayer(field.second, &player)) {
                return false;
            }

            if (field.first == slotKey(KEY_SETTINGS, slot)) {
                player.settings.clear();

                for (char16_t c : field.second) {
                    player.settings.push_back(c < 0x80 ? (char)c : '?');
                }
            }
        }
    }

    *out = info;
    return true;
}

bool recoveryAddHeader(
    const std::vector<uint8_t> &save, const RecoveryInfo &info, std::vector<uint8_t> *out
) {
    Header old;

    // Data must follow the header: a file that ends with it is not a save.
    if (!out || !parseHeader(save.data(), save.size(), &old) || old.size >= save.size()) {
        return false;
    }

    Header header;

    for (const auto &field : old.texts) {
        if (!isRecoveryKey(field.first)) {
            header.texts.push_back(field);
        }
    }

    for (const auto &field : old.numbers) {
        if (!isRecoveryKey(field.first)) {
            header.numbers.push_back(field);
        }
    }

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const RecoveryPlayer &player = info.players[slot];

        if (player.used) {
            header.texts.emplace_back(slotKey(KEY_PLAYER, slot), playerText(player));
        }

        if (player.used && !player.settings.empty() && player.settings.size() <= MAX_TEXT) {
            const std::u16string settings(player.settings.begin(), player.settings.end());
            header.texts.emplace_back(slotKey(KEY_SETTINGS, slot), settings);
        }
    }

    header.numbers.emplace_back(KEY_VERSION, FORMAT_VERSION);
    header.numbers.emplace_back(KEY_RULES, info.rules);
    header.numbers.emplace_back(KEY_RANK_CAP, info.rankCap);
    header.numbers.emplace_back(KEY_MAKER, info.maker);
    header.numbers.emplace_back(KEY_LOCAL, info.local);

    writeKoth(info.koth, &header);

    if (info.differsAt != RECOVERY_MATCHES) {
        header.numbers.emplace_back(KEY_DIFFERS, info.differsAt);
    }

    std::vector<uint8_t> result;
    result.reserve(save.size() + 2048);
    putNumber(&result, (uint32_t)header.texts.size());

    for (const auto &field : header.texts) {
        putKey(&result, field.first);
        putNumber(&result, (uint32_t)field.second.size());

        for (char16_t c : field.second) {
            result.push_back((uint8_t)c);
            result.push_back((uint8_t)(c >> 8));
        }
    }

    putNumber(&result, (uint32_t)header.numbers.size());

    for (const auto &field : header.numbers) {
        putKey(&result, field.first);
        putNumber(&result, field.second);
    }

    result.insert(result.end(), save.begin() + (ptrdiff_t)old.size, save.end());
    out->swap(result);
    return true;
}

std::wstring recoveryTimeText(uint32_t seconds) {
    const uint32_t hours = seconds / 3600;
    wchar_t text[24];

    if (hours) {
        swprintf(text, 24, L"%u:%02u:%02u", hours, seconds / 60 % 60, seconds % 60);
    } else {
        swprintf(text, 24, L"%u:%02u", seconds / 60, seconds % 60);
    }

    return text;
}

uint32_t recoveryNameNumber(const std::wstring &file, const std::wstring &base) {
    static const wchar_t EXTENSION[] = L".s2m";
    static const size_t EXTENSION_LENGTH = 4;

    if (file.size() < base.size() + EXTENSION_LENGTH) {
        return 0;
    }

    const size_t end = file.size() - EXTENSION_LENGTH;

    // Windows does not tell names apart by case.
    for (size_t i = 0; i < file.size(); ++i) {
        const wchar_t want = i < base.size() ? base[i] : i >= end ? EXTENSION[i - end] : file[i];

        if (std::towlower((wint_t)file[i]) != std::towlower((wint_t)want)) {
            return 0;
        }
    }

    if (end == base.size()) {
        return 1;
    }

    uint32_t value = 0;

    for (size_t i = base.size() + 1; i < end; ++i) {
        if (file[i] < L'0' || file[i] > L'9' || value > 99999) {
            return 0;
        }

        value = value * 10 + (uint32_t)(file[i] - L'0');
    }

    return file[base.size()] == L'_' ? value : 0;
}
