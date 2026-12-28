#include "registry.h"
#include "../core/config.h"
#include "../recovery/recoveryLobby.h"
#include "../recovery/recoveryReplay.h"
#include "../recovery/recoverySettings.h"
#include "../recovery/recoveryStart.h"
#include "../replay/lagProbe.h"
#include "../replay/prngGuard.h"
#include "../replay/replayGovernors.h"
#include "../replay/replayKeyframes.h"
#include "../replay/replayOrderSounds.h"
#include "../replay/replayPlayer.h"
#include "../replay/replaySeeker.h"
#include "../replay/replaySession.h"
#include "../replay/replayTrace.h"
#include "../replay/replayViewer.h"
#include "../replay/replayVision.h"
#include "../replay/resyncProbe.h"
#include "../replay/seekProbe.h"
#include "../replay/spectatorGuard.h"
#include "attackHotkey.h"
#include "attackVoices.h"
#include "autoMarket/autoMarket.h"
#include "barracksCrash.h"
#include "endgameStats.h"
#include "formationHotkeys.h"
#include "gameKeys.h"
#include "handshake.h"
#include "introSkip.h"
#include "knightCatapultCrash.h"
#include "lobbyInProgressFilter.h"
#include "lobbyPanel.h"
#include "lobbySearchRange.h"
#include "mapEdgeCrash.h"
#include "matchRules.h"
#include "mpAiEnable.h"
#include "mpConnectCompleteCrash.h"
#include "panSpeed.h"
#include "peaceTime.h"
#include "pingCommand.h"
#include "settingsOverlay.h"
#include "shiftRecruit.h"
#include "siegeCampHotkey.h"
#include "startupQuitCrash.h"
#include "steamWarningCrash.h"
#include "stopTroopsHotkey.h"
#include "turnBuffer.h"
#include "waitNotice.h"
#include "zoomLimit.h"
#include "zoomSpeed.h"

void applyUnofficialPatches() {
    loadConfig();

    // Before every other patch that subclasses the window: it hands the game its
    // keys, and the others must see what the player pressed.
    installGameKeys();
    installKnightCatapultCrashFix();
    installMpAiEnable();
    installIntroSkip();
    installMpConnectCompleteCrashFix();
    installLobbyInProgressFilter();
    installLobbySearchRange();
    installPingCommand();
    installMatchRules();
    installPeaceTime();
    installTurnBuffer();
    installWaitNotice();
    installHandshake();
    installLobbyPanel();
    installEndgameStats();
    installBarracksCrashFix();
    installMapEdgeCrashFix();
    installStartupQuitCrashFix();
    installSteamWarningCrashFix();
    installStopTroopsHotkey();
    installAttackHotkey();
    installFormationHotkeys();
    installZoomSpeed();
    installPanSpeed();
    installZoomLimit();
    installShiftRecruit();
    installAutoMarket();
    installSiegeCampHotkey();
    installAttackVoices();

    // Multiplayer replays (src/replay/). Every hook is stock-byte verified
    // and each module installs all of its sites or none. The session comes
    // last: it refuses to record unless the modules before it are in.
    installReplayTrace();
    installReplayGovernors();
    installReplayPlayer();
    installPrngGuard();
    installReplayOrderSounds();
    installSpectatorGuard();
    installReplayKeyframes();
    installReplaySeeker();
    installReplayViewer();
    // After the spectator guard: its window subclass must sit outside the
    // guard's so the free-view key is seen before the guard swallows it.
    installReplayVision();
    installReplaySession();
    // After the replays and the lobby panel, both of which it builds on.
    installRecoveryStart();
    installRecoveryLobby();
    installRecoveryReplay();
    installRecoverySettings();
    // Debug builds only: replay seeking measurements (seek_probe.txt).
    installSeekProbe();
    // Debug builds only: mid-match save and reload in a live match
    // (resync_probe.txt). After the chat observer's other users and the player.
    installResyncProbe();
    // Debug builds only: per-second lag measurements in every live match
    // (lag_probe.txt).
    installLagProbe();

    // Last: it reads every other feature's loaded binding, and its window
    // subclass must sit outside the auto-market editor's so it sees input first.
    installSettingsOverlay();
}
