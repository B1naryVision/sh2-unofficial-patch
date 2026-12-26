#pragma once
#include <cstdint>

// Which game screen is on display. Each screen is registered once at startup and
// kept for the process lifetime; the one on display is the one whose Pane parent
// (+0x80) is set. Two plain reads each, so safe from any hook.
// See docs/features/lobby-panel.md.

// The multiplayer lobby (ScenarioLobbyScreen).
bool lobbyScreenUp();

// A match in progress (GameScreen), single- or multiplayer.
bool gameScreenUp();

// The GameScreen object, whose panels are inline members, or 0 before startup
// has created it. It stays valid for the process lifetime, on display or not.
uintptr_t gameScreenAddress();
