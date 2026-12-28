#pragma once
#include "kothPlan.h"
#include <cstdint>

// Host-chosen match rules: non-vanilla gameplay switched on for one match when
// every player supports it. The host's choice is posted as a chat line at match
// start; lockstep executes that line on the same tick on every client, which is
// where each patched client switches the rules on. See
// docs/features/match-rules.md.
//
// Install before the handshake publishes (it sets the advertised rule bits) and
// before the lobby panel (it reads the rule list).
void installMatchRules();

// What the lobby panel shows for one rule.
struct MatchRuleView {
    const char *label;
    bool fix; // a bug fix: on whenever everyone supports it, never switchable
    bool everyoneSupports; // every player in the lobby can run it
    bool proposed; // the host has it on for the next match
    bool multiplayerOnly; // a host option, shown outside multiplayer
    bool locked; // a recovery map decides it, not the host
    const char *value; // a rule with a setting, when proposed: shown instead of "on"
    const char *widestValue; // a rule with a setting: its longest value, for layout
};

// Single player: fixes this build can run show as on, options as multiplayer only.
int matchRulesView(MatchRuleView *out, int max);

// No Steam lobby and no other network peer: the lobby screen is a single-player
// setup (Kingmaker), and a match started from it gets every fix.
bool matchRulesSinglePlayer();

// The host switches rule `index` (as listed by matchRulesView) for the next match
// and saves it to the ini; a rule with a setting steps to its next value instead,
// or its previous one with `back`. False, and nothing changes, when this client is
// not the lobby owner, the rule is a fix, or it is not available to everyone.
bool matchRuleToggle(int index, bool back);

// MatchRulesState::rankCap with RULE_RANK_CAP clear. Not 0: that is Freeman, a cap.
static const uint32_t RANK_CAP_NONE = 0xffffffff;

// A recovery map is picked in the lobby: its match goes on under the rules it was
// played with, so they stand in for the host's choice and nobody can switch them.
// Unlock when another map is picked. The host's own choice is kept throughout.
void matchRulesLock(uint32_t rules, uint32_t rankCap, uint32_t kothTarget);
void matchRulesUnlock();

// A recovered match runs its first update, at the same lockstep job on every
// client: its rules are on from there, and no rules line is posted or listened to.
// `koth` is the score the match goes on from.
void matchRulesRecover(uint32_t rules, uint32_t rankCap, const KothState &koth);

// What a replay needs to run a match under the rules it was played with.
struct MatchRulesState {
    uint32_t active; // rules on at the checkpoint
    uint32_t hostPeer; // the host's peer id, which a rules line must come from
    bool committed; // a rules line had already executed
    uint32_t rankCap; // with RULE_RANK_CAP in `active`: the highest rank allowed
    KothState koth; // with RULE_KING_OF_THE_HILL in `active`: the hill and the score
};

// Game thread, on the frame the replay checkpoint is saved.
void matchRulesCapture(MatchRulesState *out);

// A replay load: the recorded state replaces the live one until ReplayEnd, and a
// rules line in the replay commits exactly as it did live. `state` null is an
// older sidecar that did not record it: playback then starts vanilla and takes
// the first rules line from anyone.
void matchRulesReplayBegin(const MatchRulesState *state);
void matchRulesReplayEnd();

// A replay keyframe: the playback's rules as they stand now, taken while a
// replay plays and put back when the playback resumes from that keyframe. Unlike
// matchRulesCapture it keeps the replay's own host, not the live session's.
struct MatchRulesReplayPosition {
    MatchRulesState state;
    bool anyHost; // an older sidecar: a rules line from anyone commits
};

void matchRulesReplaySave(MatchRulesReplayPosition *out);
void matchRulesReplayRestore(const MatchRulesReplayPosition &in);
