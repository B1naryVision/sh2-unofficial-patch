#pragma once

// Names the player a multiplayer match is standing still for. Display only.
// See docs/features/wait-notice.md.
void installWaitNotice();

// Live on/off, for the settings overlay. Nothing is hooked in the game, so it
// takes effect at once and cannot fail.
bool waitNoticeEnabled();
void waitNoticeSetEnabled(bool enabled);
