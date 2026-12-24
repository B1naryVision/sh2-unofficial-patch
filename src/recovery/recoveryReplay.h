#pragma once

// The replay panel's recovery rows: save the match a replay shows as a recovery
// map, either where the replay stands or, in one click, a chosen number of
// seconds before the recording ends, which is where a crashed match stopped. See
// docs/features/recovery-saves.md.

static const int RECOVERY_SECONDS_MAX = 120;

enum RecoverySavePoint { RECOVERY_SAVE_HERE = 1, RECOVERY_SAVE_NEAR_END = 2 };

// Any thread; the frame tick starts it. Ignored while an earlier one runs.
void recoveryReplayRequest(RecoverySavePoint point);
bool recoveryReplayRunning();

// How long before the end of the recording the one-click save is taken.
int recoveryReplaySeconds();
void recoveryReplaySetSeconds(int seconds);

// How many recovery maps made here to keep ([replay] MaxRecoverySaves). Applied by
// the next save. The setter does not write the ini -- the settings panel does.
static const int RECOVERY_KEEP_MIN = 1;
static const int RECOVERY_KEEP_MAX = 99;
static const int RECOVERY_KEEP_DEFAULT = 5;
int recoveryReplayMaxSaves();
void recoveryReplaySetMaxSaves(int keep);

// What the last request is doing or did. Line 1 is the map's name, line 2 is only
// used by a warning. Empty when there is nothing to say. Game thread.
static const int RECOVERY_STATUS_LINES = 3;
const wchar_t *recoveryReplayStatus(int line);
// The map was saved after the replay had stopped matching the match.
bool recoveryReplayWarning();

void installRecoveryReplay();
