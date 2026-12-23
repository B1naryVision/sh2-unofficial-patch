#pragma once

#include <cstddef>
#include <cstdint>

// Playback of a recorded command log in a fresh process.
//
// Playback injects local UI, remote peer and prior codec input. Remote input
// also includes host-generated autonomous commands. Everything the LOCAL
// simulation derives for itself -- AI decisions, the periodic economy and
// policy passes, the stochastic systems -- is deliberately NOT injected,
// because re-deriving it identically is what makes the replay the match.
//
// The recorded clock is absolute and a fresh process does not resume it, so
// scheduling is relative: an event recorded at tick T fires at
// playbackEpoch + (T - recordEpoch). The playback epoch is the first in-match
// frame after the load, sampled here.
//
// Injection site. Injection is driven by the simulation, not the frame: the
// main loop (FUN_00421e00) runs a do/while over `ticksThisFrame`, so under load
// several simulation updates pass between frames, and a frame-driven pump
// admitted events a tick late. The pump hooks the `call FUN_007676c0` inside
// NetGameMgr's job function FUN_00767950 (RVA 0x367a03, stock `e8 b8 fc ff ff`)
// and runs the instant that callee returns. That call is early in the job,
// after the job's autonomous admissions and before the drain at
// 0x767b29/0x767c6b, so an injected command is ordered after the autonomous
// ones (as every human command was in the recorded matches) and still lands in
// the queue that drain consumes. The tick-counter bump at the end of
// FUN_00767950 (RVA 0x367da5) got the order right too but is after the drain,
// so every injected command executed one job late. The retimer schedules each
// injected command at its live execution job - 1 to match this site.
//
// Three more sites, all verified with the pump before any is written: the MP
// job cadence (0x3679cc), the load's MP rules byte (0x2aec5) and the frame
// pacer's read of it (0x20e4e). See replayPlayer.cpp.

void installReplayPlayer();
bool replayPlayerInstalled();

// Validates a CMDS section (replayFormat.h) and copies it into the playback
// buffer, allocated here. Returns false on any refusal. Unload stops playback
// and frees it.
bool replayPlayerLoadBytes(const void *data, uint32_t bytes);
void replayPlayerUnload();

// 0 = stop, 1 = start, 2 = start with MP job cadence (recorded byte phase).
// Called from inside the stock LoadGame by the replay session, which is the
// checkpoint boundary by construction. Starting only arms the scheduler; the
// first in-match frame supplies the playback epoch. Returns the new state
// (2 = waiting for the epoch on success).
uint32_t replayPlayerControl(uint32_t mode, uint32_t multiplayerPhase = 0);

// The first in-match tick of the current playback, 0 until it is sampled.
uint32_t replayPlayerPlaybackEpoch();

// Samples the epoch now instead of on the next frame tick. A load made from
// inside a frame tick must call it straight after the load returns: the
// player's own tick has already run for this frame, so the frame's update loop
// would otherwise advance the world before the epoch, and every command would
// then land on a world that is ahead of its schedule (a replay restarted that
// way diverged from job 53; the same replay loaded from the menu stayed exact).
// A load from a menu needs nothing: it runs in processEvents, before the frame
// tick. True when the playback is now running.
bool replayPlayerStartNow();

// Replay keyframes. A keyframe is a save taken during playback, at a frame
// with nothing queued; resuming from it reloads the save and carries on at its
// job, exactly where the uninterrupted playback would be.
//
// Save: the playback's position now (relative job, command cursor, the MP
// cadence byte NetGameMgr+4). Rearm: called from inside the keyframe's
// LoadGame by the session; keeps every loaded buffer and waits for the epoch
// again. StartAt: right after that load, like StartNow, but with the epoch set
// back so the relative job continues at `pos.job`. Tile order, projectile
// damage and the iterator-0 cursor are applied at that epoch as for any load;
// the caller loads the keyframe's own before it.
struct ReplayPlayerPosition {
    uint32_t job;
    uint32_t cursorOffset;
    uint8_t multiplayerPhase;
};

bool replayPlayerSavePosition(ReplayPlayerPosition *out);
bool replayPlayerRearmForKeyframe();
bool replayPlayerStartAt(const ReplayPlayerPosition &pos);

// Counts fresh playbacks (a load of a replay save), not keyframe resumes: the
// viewer restarts its tallies when it changes.
uint32_t replayPlayerGeneration();
// Playing (or finished) with an epoch: the current job relative to it.
bool replayPlayerPlaybackJob(uint32_t *relativeJob);
// Armed at all: waiting for the epoch, playing, or finished but not stopped.
bool replayPlayerArmed();

// Called at the pump once per job while a playback has an epoch (playing or
// finished), with the relative job, before that job's injections. The pump is
// a mid-function site: the observer must be float-free and must not format or
// call the OS. One observer; nullptr removes it.
typedef void (*ReplayJobObserver)(uint32_t relativeJob);
void replayPlayerSetJobObserver(ReplayJobObserver fn);

// The same pump, once per job while no playback has an epoch (a live match),
// with the raw lockstep job tick (NetGameMgr+6). Every client of a match sees
// the same tick at the same job. Same rules as the job observer. Register at
// install time; up to four, false when full.
typedef void (*ReplayLiveJobObserver)(uint16_t engineTick);
bool replayPlayerAddLiveJobObserver(ReplayLiveJobObserver fn);

// Occupancy-list order restore. FUN_007875f0 slows an actor by 0.8 per actor
// ahead of it in its head-inserted tile list, and a checkpoint load re-links
// lists in restore order, not live order. Applied once at the playback epoch.
// Returns the list count, or false on refusal; Clear drops a loaded table.
bool replayPlayerLoadTileOrderBytes(const void *data, uint32_t bytes);
void replayPlayerClearTileOrder();

// In-flight projectile damage (sidecar FLYS section), written back once at the
// playback epoch.
bool replayPlayerLoadFlyStateBytes(const void *data, uint32_t bytes);
void replayPlayerClearFlyState();

// Exact path progress (sidecar PATH section), written back once at the playback
// epoch over the whole numbers the checkpoint load gives.
bool replayPlayerLoadPathStateBytes(const void *data, uint32_t bytes);
void replayPlayerClearPathState();

// RandomIter #0 cursor at the checkpoint, written back once at the playback
// epoch. LoadGame draws it where the live save did not (Hovel vt+0xc, see
// replayPlayer.cpp). 0xffffffff = nothing recorded, leave it.
void replayPlayerSetIter0AtSave(uint32_t cursor);

// Intra-drain order plans (sidecar EXOR section), applied at the pump before
// each planned drain. The buffer is allocated here; Clear frees it.
bool replayPlayerLoadExecOrderBytes(const void *data, uint32_t bytes);
void replayPlayerClearExecOrder();
