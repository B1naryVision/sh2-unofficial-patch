#pragma once

// Turn buffer (shown to players as "Lag buffer"): the host picks 0 to 3 extra
// turns, and every player then sends its orders that many turns further ahead,
// so a late message no longer stops the match. See docs/features/turn-buffer.md.
//
// Install before the handshake publishes: it advertises a capability bit.
void installTurnBuffer();

bool turnBufferInstalled();

// The extra turns this client sends ahead right now.
int turnBufferLead();

// Everyone in the lobby can run it.
bool turnBufferAvailable();

// The lobby panel's row: the host's pick for the next match, or nullptr when it
// is off. Every pointer comes from one static table.
const char *turnBufferLobbyValue();
const char *turnBufferWidestValue();

// The host steps through Off, 1, 2 and 3 turns. The caller checks that this
// client owns the lobby and that everyone can run it.
void turnBufferStep(bool back);
