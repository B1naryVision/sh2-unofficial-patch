#pragma once
#include <cstdint>

// Typing "!ping" in multiplayer chat measures the round trip to every peer and
// broadcasts the result as a normal chat message. See docs/features/ping-command.md.
void installPingCommand();

// Smoothed round trip to `steamId`, measured while the lobby screen is up. False
// for ourselves, players without the patch, and anyone who has stopped answering.
bool pingLobbyMs(uint64_t steamId, uint32_t *ms);
