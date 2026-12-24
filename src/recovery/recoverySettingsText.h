#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// What a player has set on their own machine, as text: the auto-market's live
// values and the ten control groups. The same text goes over the lobby, into the
// replay and into the recovery map. Pure code: no game memory. Every parser is
// strict, since the text may come from another player.

enum SettingKind { SETTING_MARKET = 0, SETTING_GROUP = 1 }; // + the group, 0..9
static const int SETTING_KINDS = 11;

struct MarketSetting {
    int good;
    int min; // buy up to, 0 = off
    int max; // sell down to, 0 = off
};

// `1:100:0,23:50:200`: good, min, max.
std::string marketText(const std::vector<MarketSetting> &settings);
bool marketParse(const std::string &text, std::vector<MarketSetting> *out);

// The units of a group, sorted, each as slot << 16 | generation: two or three
// characters a unit. A group too big for one lobby value loses its last units.
std::string groupText(const std::vector<uint32_t> &units);
bool groupParse(const std::string &text, std::vector<uint32_t> *out);

// What a player shares, `1;<castle>;<text>`.
std::string sharedText(int castle, const std::string &text);
bool sharedParse(const std::string &value, int kind, int *castle, std::string *text);

// The replay's log: a line `<tick> <castle> <kind> <text>` for every change.
std::string settingLogLine(uint32_t tick, int castle, int kind, const std::string &text);

// Everything `castle` had set at `tick`: a line `<kind> <text>` for each kind.
std::string settingsLogAt(const char *log, size_t bytes, int castle, uint32_t tick);

// One kind's text from settingsLogAt's, empty when it is not there.
std::string settingOf(const std::string &settings, int kind);
