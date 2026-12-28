#pragma once

#include <cstdint>
#include <windows.h>

#include "../core/hotkey.h"

// Replay viewer: a live stats and game-speed panel for someone watching a
// playback. `]` (rebindable) toggles it while playback is armed (spectatorGuardActive());
// it is inert and invisible otherwise.
//
// Seeking. The panel shows the match time and a timeline. Clicking ahead on it,
// the skip-ahead buttons or the skip key run the simulation fast to that point;
// clicking behind, the jump-back buttons or the jump-back key reload the replay
// and run it fast to that point (replaySeeker.h). `P` during a seek stops it and
// pauses.
//
// Pause and exit. `P` toggles a pause and the ESC menu (stock popup) pauses
// while it is open. Pausing skips whole simulation updates in the main loop
// (the stock pause flag would desync the job counter); see replayViewer.cpp.
// Leaving the match from that menu ends the playback (the replay session does
// that), which releases the spectator guard.
//
// Content follows the end-of-game statistics screen (title, gold, honour,
// popularity, troops, siege, gold and honour by source, units recruited), plus
// units killed per type, refreshed live, plus a Game Speed slider that
// writes the stock tick-rate setting (Stronghold2.exe+0xe46518). The setting
// is put back when the playback ends.
//
// Sources: player object fields (endgameStats/gameOffsets.h, the same offsets
// the endgame overlay reads), the unitTracker and killTracker tallies.
// Everything is read and written on the game thread from the frame tick; the
// window procedure only records requests.

void installReplayViewer();

// The show / hide key ([hotkeys] ReplayPanel, `]` by default), for the settings
// panel. The setter applies at once and does not write the ini.
Hotkey replayViewerBinding();
void replayViewerSetBinding(const Hotkey &hk);

// Pause and resume ([hotkeys] ReplayPause, `P` by default).
Hotkey replayViewerPauseBinding();
void replayViewerSetPauseBinding(const Hotkey &hk);

// Skip ahead a minute ([hotkeys] ReplaySkip, `.` by default). The panel's
// timeline and +30 s / +1 min / +5 min buttons skip too (replaySeeker.h).
Hotkey replayViewerSkipBinding();
void replayViewerSetSkipBinding(const Hotkey &hk);

// Jump back a minute ([hotkeys] ReplaySkipBack, `,` by default). The panel's
// timeline behind the current point and its -30 s / -1 min / -5 min / Start
// buttons rewind too: the replay is reloaded and skipped forward to the point.
Hotkey replayViewerSkipBackBinding();
void replayViewerSetSkipBackBinding(const Hotkey &hk);

bool replayViewerInstalled();

// Called first by the spectator guard's window procedure while playback is
// armed. Returns true when the message was consumed by the viewer (the toggle
// key, or mouse input over the visible panel).
bool replayViewerHandleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

void replayViewerRequestToggle();

// True while an in-match popup (the ESC menu) is up during playback. The
// spectator guard lets mouse buttons through then, so the menu is usable.
bool replayViewerMenuOpen();
// Requests a Game Speed value exactly as the slider would (clamped).
void replayViewerRequestSpeed(uint32_t speed);

// Runs exactly `updates` simulation updates per frame instead of the pacer's
// count (0 = stock). Game thread. Ignored while paused, refused outside a
// playback, and cleared when the playback ends. The caller zeroes the pacer's
// time debt when it stops overriding, or the next frames burst.
bool replayViewerSetUpdateOverride(uint32_t updates);

// Skips every simulation update while on, through the same loop-site detour as
// the viewer's pause, in a live match. Neither the job counter nor the world
// advances, so lockstep peers wait for this client. Refused during playback.
// The caller turns it off; the viewer never touches it outside a playback.
bool replayViewerLiveHold(bool on);

// The replay session reports the end of the recording: the viewer holds the
// simulation paused and shows the panel with an end notice. Cleared when the
// playback ends.
void replayViewerSetEnded(bool ended);
bool replayViewerEnded();
// Shown in the panel title (the replay save's name). Empty = "Replay viewer".
void replayViewerSetReplayName(const wchar_t *name);
