#pragma once

// Peace time: the host picks a number of minutes in the lobby panel, every
// patched player sees it count down in game, and when it runs out the host's
// game posts "PT Over" in chat. Display and chat only: no simulation change, so
// no rule bit, and only the host needs the patch. See
// docs/features/peace-time.md.
void installPeaceTime();

bool peaceTimeInstalled();

// The lobby panel's row: the minutes the host has picked for the next match, as
// "20 min", or nullptr when it is off. Every pointer comes from one static
// table, so two reads of the same value compare equal.
const char *peaceTimeLobbyValue();

// The longest value the row can show, for layout.
const char *peaceTimeWidestValue();

// The host steps the minutes forward (`back`: backward) through Off and the
// offered values, and the choice is saved to the ini. The caller checks that
// this client owns the lobby.
void peaceTimeStep(bool back);
