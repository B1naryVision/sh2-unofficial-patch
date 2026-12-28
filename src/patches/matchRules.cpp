#include "matchRules.h"
#include "../core/chatCommand.h"
#include "../core/cleanFpu.h"
#include "../core/config.h"
#include "../core/frameTick.h"
#include "../core/maintChannel.h"
#include "../core/screens.h"
#include "../core/steamLobby.h"
#include "ballistaAutoFire.h"
#include "crimeExclusion.h"
#include "deadShieldPassThrough.h"
#include "decomRecom.h"
#include "disbandRefundGuard.h"
#include "diseaseWanderGuard.h"
#include "handshake.h"
#include "koth.h"
#include "moatTileGuard.h"
#include "noMarket.h"
#include "peaceTime.h"
#include "rangedWalkGuard.h"
#include "rankCap.h"
#include "rulesTag.h"
#include "thrownFlightGuard.h"
#include "towerRiders.h"
#include "turnBuffer.h"
#include "unitCapRaise.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/match-rules.md.
//
// Two kinds of rule. An *option* is the host's choice. A *fix* is a bug fix that
// changes the simulation: never a choice, on whenever every player has it.
//
// Three phases, and only the last one changes the simulation:
//   lobby   - the host's choice plus every fix, narrowed to what everyone
//             supports, is published as lobby data for every player's panel.
//   start   - the host's client posts it as a chat line ending in a tag.
//   execute - every client sees that line on the same lockstep tick (ChatChore::
//             execute) and switches the tagged rules on there.
static const uintptr_t NETWORK_RVA = 0x26cd7d8; // GameSpy::Network
static const uintptr_t NET_HOST_PEER_OFF = 0x50; // the host's peer id, as this client knows it

static const char *LOBBY_RULES_KEY = "sh2up_rules";
static const char *LOBBY_RANK_CAP_KEY = "sh2up_rankcap"; // decimal, beside RULE_RANK_CAP
static const char *LOBBY_KOTH_KEY = "sh2up_koth"; // decimal, beside RULE_KING_OF_THE_HILL
static const char *INI_SECTION = "matchrules";
static const char *RANK_CAP_INI_KEY = "MaxRank";
static const char *KOTH_INI_KEY = "KingOfTheHill";

static const uint32_t REFRESH_MS = 1000;
static const uint32_t POST_DELAY_MS = 2000; // after the match screen appears

// A rules line ends in a tag (rulesTag.h); the readable text before it is for
// players without the patch.
static const int LINE_CAP = 200;

static const char *PEACE_TIME_LABEL = "Peace time";
static const char *TURN_BUFFER_LABEL = "Lag buffer";

struct Rule {
    uint32_t bit;
    const char *label;
    bool fix;
    const char *iniKey; // options only: where the host's choice is remembered
    bool (*install)();
    void (*setEnabled)(bool);
    bool solo; // an option that single player runs from the player's own choice
};

// Table order is display order: the lobby panel lists the rules as they appear
// here and its click index is a position in this table. Fixes come first and
// the host's options last, so the two kinds read as separate groups. Each rule
// carries its own bit and ini key, so reordering changes nothing on the wire.
static const Rule RULES[] = {
    {RULE_DISBAND_FIX, "Disband peasant fix", true, nullptr, installDisbandRefundGuard,
     disbandRefundGuardSetEnabled, false},
    {RULE_CRIME_EXCLUSION_FIX, "Stuck-worker crime fix", true, nullptr, installCrimeExclusion,
     crimeExclusionSetEnabled, false},
    {RULE_RANGED_WALK_FIX, "Ranged move-order fix", true, nullptr, installRangedWalkGuard,
     rangedWalkGuardSetEnabled, false},
    {RULE_MOAT_TILE_FIX, "Outlaw moat crash fix", true, nullptr, installMoatTileGuard,
     moatTileGuardSetEnabled, false},
    {RULE_DISEASE_WANDER_FIX, "Disease wander crash fix", true, nullptr, installDiseaseWanderGuard,
     diseaseWanderGuardSetEnabled, false},
    {RULE_THROWN_FLIGHT_FIX, "Stuck-in-air fix", true, nullptr, installThrownFlightGuard,
     thrownFlightGuardSetEnabled, false},
    {RULE_TOWER_RIDER_FIX, "Tower rider fix", true, nullptr, installTowerRiderFix,
     towerRiderFixSetEnabled, false},
    {RULE_BALLISTA_AUTOFIRE, "Ballista auto-fire", false, "BallistaAutoFire",
     installBallistaAutoFire, ballistaAutoFireSetEnabled, false},
    {RULE_NO_MARKET, "No market", false, "NoMarket", installNoMarket, noMarketSetEnabled, false},
    {RULE_UNIT_CAP_RAISE, "Unit cap 550", false, "UnitCap550", installUnitCapRaise,
     unitCapRaiseSetEnabled, false},
    {RULE_DEAD_SHIELD_PASS, "Dead shields let shots through", false, "DeadShieldPassThrough",
     installDeadShieldPassThrough, deadShieldPassThroughSetEnabled, false},
    {RULE_RANK_CAP, "Max rank", false, RANK_CAP_INI_KEY, installRankCap, rankCapSetEnabled, false},
    {RULE_DECOM_RECOM, "Decom/Recom", false, "DecomRecom", installDecomRecom, decomRecomSetEnabled,
     false},
    {RULE_TOWER_RIDERS, "Troops ride siege towers", false, "TowerRiders", installTowerRiders,
     towerRidersSetEnabled, true},
    {RULE_KING_OF_THE_HILL, "King of the Hill", false, KOTH_INI_KEY, installKoth, kothSetEnabled,
     false},
};

static const int RULE_COUNT = (int)(sizeof(RULES) / sizeof(RULES[0]));

static uint32_t s_supported = 0; // rules whose sites verified on this machine
static uint32_t s_fixes = 0; // the fix rules among them
static uint32_t s_soloOptions = 0; // the options single player runs from the player's choice
static uint32_t s_chosen = 0; // the host's options, from the ini and the lobby panel
static uint32_t s_proposed = 0; // what the lobby shows for the next match
static uint32_t s_active = 0; // switched on in the current match
static bool s_committed = false; // a rules line has executed in this match
static bool s_posted = false; // as host, this match's rules line has been sent
static uint32_t s_gameSeenMs = 0;
static uint32_t s_lastRefreshMs = 0;
static uint32_t s_published = 0xffffffff;
static bool s_inSteamLobby = false; // cached by the refresh, which may call Steam
static bool s_wasInLobbyScreen = false;
static bool s_wasInGame = false;
static bool s_solo = false; // this match has no one to stay in step with, decided at its start
static bool s_replay = false; // a replay is loaded: its recorded rules, not the lobby's
static bool s_replayAnyHost = false; // older sidecar: the host's peer id was not recorded
static uint32_t s_replayHostPeer = 0;

// The rules that carry a value. Each value is its "none" exactly when the bit
// beside it is clear.
struct RuleValues {
    uint32_t rankCap; // the highest rank anyone may be promoted to; 0 is Freeman, a cap
    uint32_t kothTarget; // points to win, 0 is none
};

static const RuleValues NO_VALUES = {RANK_CAP_NONE, 0};
static RuleValues s_chosenValues = NO_VALUES;
static RuleValues s_proposedValues = NO_VALUES;
static RuleValues s_activeValues = NO_VALUES;
static RuleValues s_publishedValues = NO_VALUES;

// A recovery map's rules, while one is picked in the lobby.
static bool s_locked = false;
static uint32_t s_lockedRules = 0;
static RuleValues s_lockedValues = NO_VALUES;
// A recovered match has just started and its rules are on, ahead of the first look
// at its match screen, which must not take it for single player.
static bool s_recovering = false;

// RANK_CAP_LOWEST is 0, so the unsigned test needs only the upper bound.
static bool rankCapValid(uint32_t rank) { return rank <= (uint32_t)RANK_CAP_HIGHEST; }

// What the host offers for the next match: its options plus every fix, or the
// recovered match's rules, then only what everyone in the lobby can run.
static uint32_t hostProposal() {
    const uint32_t wanted = s_locked ? s_lockedRules : s_chosen | s_fixes;

    return wanted & handshakeCommonRules();
}

// Clears a value rule without a valid value, and a value without its rule.
static void matchValues(uint32_t *rules, RuleValues *values) {
    if (!(*rules & RULE_RANK_CAP) || !rankCapValid(values->rankCap)) {
        *rules &= ~RULE_RANK_CAP;
        values->rankCap = RANK_CAP_NONE;
    }

    if (!(*rules & RULE_KING_OF_THE_HILL) || !kothTargetValid(values->kothTarget)) {
        *rules &= ~RULE_KING_OF_THE_HILL;
        values->kothTarget = 0;
    }
}

// The values beside `rules`, the host's proposal.
static RuleValues hostValues(uint32_t rules) {
    RuleValues values = s_locked ? s_lockedValues : s_chosenValues;

    matchValues(&rules, &values);
    return values;
}

// Another player in the network session's peer table, the session signal that
// does not depend on Steam.
static bool networkSession() {
    MaintPeer peers[1];

    return maintPeers(peers, 1) > 0;
}

static uint32_t hostPeer() {
    return *(uint32_t *)((uintptr_t)GetModuleHandleA(NULL) + NETWORK_RVA + NET_HOST_PEER_OFF);
}

// A replay plays offline, where the network holds no host: the recorded one
// stands in. The rebuilt line carries its live sender (ChatChore's serial writes
// +8 before the text).
static bool fromHost(uint32_t senderPeer) {
    if (!s_replay) {
        return senderPeer == hostPeer();
    }

    return s_replayAnyHost || senderPeer == s_replayHostPeer;
}

// Decom/Recom spawns its peasant behind the disband fix's guard, so without the fix
// one disband per click would each leave a peasant on the field.
static void setActive(uint32_t rules, RuleValues values) {
    matchValues(&rules, &values);

    if (!(rules & RULE_DISBAND_FIX)) {
        rules &= ~RULE_DECOM_RECOM;
    }

    rankCapSetLimit((int)values.rankCap);
    kothSetTarget(values.kothTarget);

    for (int i = 0; i < RULE_COUNT; ++i) {
        RULES[i].setEnabled((rules & RULES[i].bit) != 0);
    }

    s_active = rules;
    s_activeValues = values;
}

static int hexValue(wchar_t c) {
    if (c >= L'0' && c <= L'9') {
        return c - L'0';
    }

    if (c >= L'a' && c <= L'f') {
        return c - L'a' + 10;
    }

    if (c >= L'A' && c <= L'F') {
        return c - L'A' + 10;
    }

    return -1;
}

// Simulation thread, at the tick the chat line executes. Every input to the
// decision is the same on every client: the line and its sender travel inside
// the lockstep command, and "already committed" follows from the command order.
static void onChatExecuted(uint32_t senderPeer, const wchar_t *text, int length) {
    RulesTag tag;

    if (s_committed || !rulesTagParse(text, length, &tag)) {
        return;
    }

    if (!fromHost(senderPeer) || tag.protocol != HANDSHAKE_PROTOCOL) {
        return;
    }

    // A rule this build cannot run: switching on the rest would still leave us
    // out of step with whoever runs that one, so stay vanilla. The host only
    // offers what everyone advertised, so this means a modified or broken host.
    if ((tag.rules & ~s_supported) != 0) {
        return;
    }

    // A value comes with its bit or not at all; anything else is a broken host.
    uint32_t rules = tag.rules;
    RuleValues values = {tag.rankCap, tag.kothTarget};

    matchValues(&rules, &values);

    if (rules != tag.rules || values.rankCap != tag.rankCap ||
        values.kothTarget != tag.kothTarget) {
        return;
    }

    s_committed = true;
    setActive(rules, values);
}

static void appendText(wchar_t *buf, int cap, int *len, const wchar_t *text) {
    for (int i = 0; text[i] && *len < cap - 1; ++i) {
        buf[(*len)++] = text[i];
    }

    buf[*len] = 0;
}

static void appendAscii(wchar_t *buf, int cap, int *len, const char *text) {
    for (int i = 0; text[i] && *len < cap - 1; ++i) {
        buf[(*len)++] = (wchar_t)(unsigned char)text[i];
    }

    buf[*len] = 0;
}

// What the panel and the rules line show for a rule with a value; nullptr for the rest.
static const char *valueText(uint32_t bit, const RuleValues &values) {
    if (bit == RULE_RANK_CAP) {
        return rankCapName((int)values.rankCap);
    }

    if (bit == RULE_KING_OF_THE_HILL) {
        return kothTargetLabel(values.kothTarget);
    }

    return nullptr;
}

// The readable part is cut short if need be: the tag at the end is what commits
// the rules, so it always gets its room.
static void postRules(uint32_t rules, const RuleValues &values) {
    wchar_t line[LINE_CAP];
    wchar_t tag[RULES_TAG_MAX];
    int len = 0;
    int textCap = 0;
    bool first = true;

    // One less for the space in front of the tag.
    textCap = LINE_CAP - 1 -
              rulesTagFormat({HANDSHAKE_PROTOCOL, rules, values.rankCap, values.kothTarget}, tag);
    appendText(line, textCap, &len, L"Match rules:");

    for (int i = 0; i < RULE_COUNT; ++i) {
        if (!(rules & RULES[i].bit)) {
            continue;
        }

        if (!first) {
            appendText(line, textCap, &len, L",");
        }

        appendText(line, textCap, &len, L" ");
        appendAscii(line, textCap, &len, RULES[i].label);

        if (valueText(RULES[i].bit, values)) {
            appendText(line, textCap, &len, L" ");
            appendAscii(line, textCap, &len, valueText(RULES[i].bit, values));
        }

        first = false;
    }

    appendText(line, LINE_CAP, &len, L" ");
    appendText(line, LINE_CAP, &len, tag);
    chatPost(line, len);
}

static const uint32_t NOT_A_NUMBER = 0xffffffff; // no value rule accepts it

static uint32_t parseDecimal(const char *value) {
    uint32_t v = 0;
    int i = 0;

    for (i = 0; value[i] && i < 5; ++i) {
        if (value[i] < '0' || value[i] > '9') {
            return NOT_A_NUMBER;
        }

        v = v * 10 + (uint32_t)(value[i] - '0');
    }

    if (i == 0 || value[i]) {
        return NOT_A_NUMBER;
    }

    return v;
}

static uint32_t lobbyNumber(const char *key) {
    char value[LOBBY_MAX_VALUE];

    if (!lobbyData(key, value, sizeof(value))) {
        return NOT_A_NUMBER;
    }

    return parseDecimal(value);
}

// Display only, like the rules key beside it. "None" is never published; a client
// reads the key only beside the rule's bit.
static void publishValue(const char *key, uint32_t value, uint32_t none, uint32_t *published) {
    char text[LOBBY_MAX_VALUE];

    if (value == none || value == *published) {
        return;
    }

    snprintf(text, sizeof(text), "%u", value);
    lobbySetData(key, text);
    *published = value;
}

// The lobby view, refreshed once a second. Steam calls, so inside cleanFpu.
static void refreshLobby() {
    char value[LOBBY_MAX_VALUE];
    uint32_t proposed = 0;
    RuleValues values = NO_VALUES;

    s_inSteamLobby = lobbyActive();

    if (!s_inSteamLobby) {
        s_proposed = 0;
        s_proposedValues = NO_VALUES;
        s_published = 0xffffffff;
        s_publishedValues = NO_VALUES;
        return;
    }

    if (lobbyIsLocalOwner()) {
        proposed = hostProposal();

        values = hostValues(proposed);

        publishValue(
            LOBBY_RANK_CAP_KEY, values.rankCap, NO_VALUES.rankCap, &s_publishedValues.rankCap
        );
        publishValue(
            LOBBY_KOTH_KEY, values.kothTarget, NO_VALUES.kothTarget, &s_publishedValues.kothTarget
        );

        if (proposed != s_published) {
            snprintf(value, sizeof(value), "%x", proposed);
            lobbySetData(LOBBY_RULES_KEY, value);
            s_published = proposed;
        }
    } else if (lobbyData(LOBBY_RULES_KEY, value, sizeof(value))) {
        for (int i = 0; value[i] && i < 8; ++i) {
            int h = hexValue((wchar_t)value[i]);

            if (h < 0) {
                proposed = 0;
                break;
            }

            proposed = (proposed << 4) | (uint32_t)h;
        }

        // Display only: narrow to what this lobby can actually run.
        proposed &= handshakeCommonRules();

        values.rankCap = lobbyNumber(LOBBY_RANK_CAP_KEY);
        values.kothTarget = lobbyNumber(LOBBY_KOTH_KEY);
        matchValues(&proposed, &values);
    }

    s_proposed = proposed;
    s_proposedValues = values;
}

static void matchRulesTick() {
    uint32_t now = GetTickCount();
    bool inLobby = lobbyScreenUp();
    bool inGame = gameScreenUp();

    // A replay is offline with no lobby, which below would mean "single player"
    // and switch the recorded match's options off. Its rules are the recorded
    // ones (matchRulesReplayBegin), and there is no one to post to.
    if (s_replay) {
        return;
    }

    if (now - s_lastRefreshMs >= REFRESH_MS || s_lastRefreshMs == 0) {
        s_lastRefreshMs = now;
        cleanFpu(refreshLobby);
    }

    // Single player (Kingmaker, a campaign mission, a loaded save) is decided once,
    // as the match screen comes up: no Steam lobby and no network peers. Latched
    // for the whole match, so a multiplayer client that loses its Steam lobby
    // mid-match never turns solo and switches a rule off while the others still
    // run it.
    if (inGame && !s_wasInGame) {
        cleanFpu(refreshLobby);
        s_solo = !s_recovering && !s_inSteamLobby && !networkSession();
    }

    // The flag only carries a recovered start up to the match screen. The start
    // can also run after the screen is up, which leaves no edge to clear it on.
    if (inGame) {
        s_recovering = false;
    } else {
        s_solo = false;
    }

    s_wasInGame = inGame;

    // A match with nobody to stay in step with: a bug fix needs no agreement, so
    // every fix is simply on, and so is any option the player chose that is marked
    // for single player. Everywhere else outside a Steam lobby (the menus), vanilla.
    if (s_solo || (!s_inSteamLobby && !inGame && !s_recovering)) {
        uint32_t solo = 0;

        if (s_solo) {
            solo = s_fixes | (s_chosen & s_soloOptions);
        }

        if (s_active != solo) {
            setActive(solo, NO_VALUES);
        }

        s_committed = false;
        s_posted = false;
        s_gameSeenMs = 0;
        s_wasInLobbyScreen = inLobby;

        return;
    }

    // Back to vanilla only once this client has plainly left the match: on the
    // way *into* the lobby screen. An edge, not a level, and never on the match
    // screen merely detaching: a defeat screen or a menu on one client, or a lobby
    // screen still attached on a slow one, must not switch a rule off while the
    // others are simulating with it.
    if (inLobby && !s_wasInLobbyScreen) {
        if (s_active) {
            setActive(0, NO_VALUES);
        }

        s_committed = false;
        s_posted = false;
        s_gameSeenMs = 0;
        s_recovering = false;
    }

    s_wasInLobbyScreen = inLobby;

    if (!inGame || s_posted) {
        return;
    }

    if (s_gameSeenMs == 0) {
        s_gameSeenMs = now;
        return;
    }

    if (now - s_gameSeenMs < POST_DELAY_MS) {
        return;
    }

    s_posted = true;

    // The narrowed choice as it stood in the lobby. Nothing to post means a
    // vanilla match, which needs no message at all.
    if (lobbyIsLocalOwner() && s_proposed) {
        postRules(s_proposed, s_proposedValues);
    }
}

bool matchRulesSinglePlayer() { return !s_inSteamLobby && !networkSession(); }

int matchRulesView(MatchRuleView *out, int max) {
    uint32_t common = handshakeCommonRules();
    uint32_t proposed = s_proposed;
    RuleValues values = s_proposedValues;
    bool solo = matchRulesSinglePlayer();
    int n = 0;

    // Single player has only this build to agree with, and runs every fix plus
    // the single-player options the player chose.
    if (solo) {
        common = s_supported;
        proposed = s_fixes | (s_chosen & s_soloOptions);
    }

    // Read from the map file, which every player has, so it shows at once.
    if (s_locked) {
        proposed = s_lockedRules;
        values = s_lockedValues;
    }

    for (int i = 0; i < RULE_COUNT && n < max; ++i) {
        out[n].label = RULES[i].label;
        out[n].fix = RULES[i].fix;
        out[n].everyoneSupports = (common & RULES[i].bit) != 0;
        out[n].proposed = (proposed & RULES[i].bit) != 0;
        out[n].multiplayerOnly = solo && !RULES[i].fix && !RULES[i].solo;
        out[n].locked = s_locked;
        out[n].value = nullptr;
        out[n].widestValue = nullptr;

        if (RULES[i].bit == RULE_RANK_CAP) {
            out[n].widestValue = rankCapName(4); // "Knight Bachelor"
        } else if (RULES[i].bit == RULE_KING_OF_THE_HILL) {
            out[n].widestValue = kothWidestLabel();
        }

        if (out[n].proposed) {
            out[n].value = valueText(RULES[i].bit, values);
        }

        ++n;
    }

    // Peace time is not a rule: no bit, nothing to agree on, only the host needs
    // the patch. It shares the panel so the host sets everything in one place.
    if (!solo && n < max && peaceTimeInstalled()) {
        out[n].label = PEACE_TIME_LABEL;
        out[n].fix = false;
        out[n].everyoneSupports = true;
        out[n].value = peaceTimeLobbyValue();
        out[n].proposed = out[n].value != nullptr;
        out[n].multiplayerOnly = false;
        out[n].locked = false;
        out[n].widestValue = peaceTimeWidestValue();
        ++n;
    }

    // Nor is the lag buffer, but everyone has to be able to run it.
    if (!solo && n < max && turnBufferInstalled()) {
        out[n].label = TURN_BUFFER_LABEL;
        out[n].fix = false;
        out[n].everyoneSupports = turnBufferAvailable();
        out[n].value = turnBufferLobbyValue();
        out[n].proposed = out[n].value != nullptr;
        out[n].multiplayerOnly = false;
        out[n].locked = false;
        out[n].widestValue = turnBufferWidestValue();
        ++n;
    }

    return n;
}

// Off, then each cap from the lowest to the highest, then off again; `back` walks
// the other way.
static void cycleRankCap(bool back) {
    uint32_t cap = s_chosenValues.rankCap;

    if (back) {
        if (cap == RANK_CAP_NONE) {
            cap = RANK_CAP_HIGHEST;
        } else if (cap == (uint32_t)RANK_CAP_LOWEST) {
            cap = RANK_CAP_NONE;
        } else {
            --cap;
        }
    } else if (cap == RANK_CAP_NONE) {
        cap = RANK_CAP_LOWEST;
    } else {
        ++cap;
    }

    if (!rankCapValid(cap)) {
        cap = RANK_CAP_NONE;
    }

    s_chosenValues.rankCap = cap;
    s_chosen &= ~RULE_RANK_CAP;

    if (cap != RANK_CAP_NONE) {
        s_chosen |= RULE_RANK_CAP;
        configSetString(INI_SECTION, RANK_CAP_INI_KEY, rankCapName((int)cap));
    } else {
        configSetString(INI_SECTION, RANK_CAP_INI_KEY, "None");
    }
}

static void cycleKothTarget(bool back) {
    const uint32_t target = kothStepTarget(s_chosenValues.kothTarget, back);
    char text[12] = "None";

    s_chosenValues.kothTarget = target;
    s_chosen &= ~RULE_KING_OF_THE_HILL;

    if (target) {
        s_chosen |= RULE_KING_OF_THE_HILL;
        snprintf(text, sizeof(text), "%u", target);
    }

    configSetString(INI_SECTION, KOTH_INI_KEY, text);
}

static uint32_t loadKothTarget() {
    char value[32];

    if (!configString(INI_SECTION, KOTH_INI_KEY, value, sizeof(value))) {
        return 0;
    }

    return kothParseTarget(value);
}

// The ini names the rank; anything that is not a cap this build offers is None.
static uint32_t loadRankCap() {
    char value[32];

    if (!configString(INI_SECTION, RANK_CAP_INI_KEY, value, sizeof(value))) {
        return RANK_CAP_NONE;
    }

    for (int r = RANK_CAP_LOWEST; r <= RANK_CAP_HIGHEST; ++r) {
        if (_stricmp(value, rankCapName(r)) == 0) {
            return (uint32_t)r;
        }
    }

    return RANK_CAP_NONE;
}

// The rows after the rules, in the order matchRulesView lists them.
static bool stepExtraRow(int row, bool back) {
    if (matchRulesSinglePlayer() || !lobbyIsLocalOwner()) {
        return false;
    }

    if (peaceTimeInstalled()) {
        if (row == 0) {
            peaceTimeStep(back);
            return true;
        }

        --row;
    }

    if (row == 0 && turnBufferInstalled() && turnBufferAvailable()) {
        turnBufferStep(back);
        return true;
    }

    return false;
}

// The host clicked a rule in the lobby panel. Persisted at once, so the host's
// lobby starts with the same rules next time.
bool matchRuleToggle(int index, bool back) {
    if (index >= RULE_COUNT) {
        return stepExtraRow(index - RULE_COUNT, back);
    }

    if (index < 0 || s_locked) {
        return false;
    }

    const Rule &rule = RULES[index];
    const bool soloChoice = rule.solo && matchRulesSinglePlayer() && (s_supported & rule.bit);

    if (!soloChoice && !lobbyIsLocalOwner()) {
        return false;
    }

    // A fix is not the host's to switch off.
    if (rule.fix || (!soloChoice && !(handshakeCommonRules() & rule.bit))) {
        return false;
    }

    if (rule.bit == RULE_RANK_CAP || rule.bit == RULE_KING_OF_THE_HILL) {
        if (rule.bit == RULE_RANK_CAP) {
            cycleRankCap(back);
        } else {
            cycleKothTarget(back);
        }

        s_proposed = hostProposal();
        s_proposedValues = hostValues(s_proposed);
        return true;
    }

    s_chosen ^= rule.bit;

    if (s_chosen & rule.bit) {
        configSetString(INI_SECTION, rule.iniKey, "1");
    } else {
        configSetString(INI_SECTION, rule.iniKey, "0");
    }

    // Shown straight away; published to the lobby on the next refresh.
    s_proposed = hostProposal();

    return true;
}

void matchRulesLock(uint32_t rules, uint32_t rankCap, uint32_t kothTarget) {
    s_locked = true;
    s_lockedRules = rules;
    s_lockedValues = {rankCap, kothTarget};
    matchValues(&s_lockedRules, &s_lockedValues);
}

void matchRulesUnlock() { s_locked = false; }

void matchRulesRecover(uint32_t rules, uint32_t rankCap, const KothState &koth) {
    s_committed = true;
    s_posted = true;
    s_recovering = true;
    setActive(rules & s_supported, {rankCap, koth.target});
    kothRestore(koth);
}

void matchRulesCapture(MatchRulesState *out) {
    out->active = s_active;
    out->hostPeer = hostPeer();
    out->committed = s_committed;
    out->rankCap = s_activeValues.rankCap;
    kothCapture(&out->koth);
}

// A rule this build cannot run stays off, as a rules line naming one would leave
// it live: the replay then diverges, which nothing here can avoid.
// An older sidecar without the recorded state starts vanilla: in single player
// those builds switched fixes on only in a handful of campaign missions.
void matchRulesReplayBegin(const MatchRulesState *state) {
    uint32_t active = 0;
    RuleValues values = NO_VALUES;

    s_replay = true;
    s_replayAnyHost = state == nullptr;
    s_replayHostPeer = 0;
    s_committed = false;
    s_posted = true;

    if (state) {
        active = state->active;
        values = {state->rankCap, state->koth.target};
        s_replayHostPeer = state->hostPeer;
        s_committed = state->committed;
    }

    setActive(active & s_supported, values);

    if (state) {
        kothRestore(state->koth);
    }
}

void matchRulesReplaySave(MatchRulesReplayPosition *out) {
    out->state.active = s_active;
    out->state.hostPeer = s_replayHostPeer;
    out->state.committed = s_committed;
    out->state.rankCap = s_activeValues.rankCap;
    kothCapture(&out->state.koth);
    out->anyHost = s_replayAnyHost;
}

void matchRulesReplayRestore(const MatchRulesReplayPosition &in) {
    s_replay = true;
    s_replayAnyHost = in.anyHost;
    s_replayHostPeer = in.state.hostPeer;
    s_committed = in.state.committed;
    s_posted = true;
    setActive(in.state.active & s_supported, {in.state.rankCap, in.state.koth.target});
    kothRestore(in.state.koth);
}

// Back to the live rules: vanilla, until the frame tick decides otherwise.
void matchRulesReplayEnd() {
    if (!s_replay) {
        return;
    }

    s_replay = false;
    s_replayAnyHost = false;
    s_committed = false;
    s_posted = false;
    s_gameSeenMs = 0;
    s_wasInGame = false; // decide afresh: a pause-menu load can end playback in game
    s_solo = false;
    setActive(0, NO_VALUES);
}

void installMatchRules() {
    for (int i = 0; i < RULE_COUNT; ++i) {
        const Rule &rule = RULES[i];

        if (!rule.install()) {
            continue;
        }

        s_supported |= rule.bit;

        if (rule.solo) {
            s_soloOptions |= rule.bit;
        }

        if (rule.fix) {
            s_fixes |= rule.bit;
        } else if (rule.bit == RULE_RANK_CAP) {
            s_chosenValues.rankCap = loadRankCap();

            if (s_chosenValues.rankCap != RANK_CAP_NONE) {
                s_chosen |= rule.bit;
            }
        } else if (rule.bit == RULE_KING_OF_THE_HILL) {
            s_chosenValues.kothTarget = loadKothTarget();

            if (s_chosenValues.kothTarget) {
                s_chosen |= rule.bit;
            }
        } else if (configInt(INI_SECTION, rule.iniKey, 0) == 1) {
            s_chosen |= rule.bit;
        }
    }

    handshakeSetSupportedRules(s_supported);

    if (!s_supported) {
        return;
    }

    registerChatObserver(onChatExecuted);
    registerFrameTick(matchRulesTick);
}
