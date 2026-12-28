#pragma once
#include <cstdint>

// The tag that makes a chat line a rules line, at the very end of it:
//
//   [sh2up:<protocol>:<hex rules>[:<rank cap>][:k<hill points>]]
//
// Older builds accept only the forms they know, so a field is present only beside
// its rule's bit, which the host offers only when everyone advertises it. Pure code:
// tests/replayTests.cpp runs it. See docs/features/match-rules.md.

// RulesTag::rankCap without that field. Not 0: that is Freeman, a cap.
static const uint32_t RULES_TAG_NO_CAP = 0xffffffff;

struct RulesTag {
    uint32_t protocol;
    uint32_t rules;
    uint32_t rankCap;
    uint32_t kothTarget; // 0 without that field
};

static const int RULES_TAG_MAX = 48; // characters, with the NUL

// Another player's text: true only for exactly the form above closing the line.
// Whether the values fit the rules is the caller's to check.
bool rulesTagParse(const wchar_t *text, int length, RulesTag *out);

// Writes the tag, NUL-terminated, and returns its length.
int rulesTagFormat(const RulesTag &tag, wchar_t (&out)[RULES_TAG_MAX]);
