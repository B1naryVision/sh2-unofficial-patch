# Multiplayer Resync (recover from a desync instead of ending the match)

**Status:** Feasibility probe built, 2026-12-06. Not yet playtested. Nothing
ships to players; the probe is debug-only (`make debug`).
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** Investigation.

---

## Goal

A desync ends a Stronghold 2 match: the engine posts `"%s: Out of sync-- Going
to main menu!"` and leaves. Stronghold Crusader 2 (same studio, 2014) instead
resyncs: its host hashes every entity each frame, and on a mismatch sends either
the differing entities (a light resync) or the whole state (a full resync).
`autoresync` is on by default there.

## Why a full resync, not a light one

A light resync needs a "load this one object into the live world" primitive, and
Stronghold 2 has none. Its serializers expect a freshly built object, and much
of a unit's state is not in its own fields:

- **Heap objects:** each unit's behaviour is a stack of heap `Action` objects.
- **List links:** units sit in intrusive tile and region lists whose order
  changes movement speed.
- **Rebuilt state:** handle caches and cluster formation records are rebuilt
  after a load rather than restored ([replay seeking](replay-seeking.md)).

The engine *does* have a whole-world save and load, and the replay work made it
exact at quiet jobs. So the design is: **every client loads the same save at the
same job**, the host included. The load does not have to reproduce the host's
live world, only to produce the same world on every machine. Two restores of one
save are identical, which the replay keyframe work established.

| Piece | Exists | Where |
|-------|--------|-------|
| Mid-match save in a live session | Yes, with the state announcement NOPed | `replayCheckpointSave(path, 2)`, recorder checkpoint, MP save recovery |
| Load at a job, from a frame tick | Yes, offline | `replayLoadSave`, replay rewind |
| A tick every client agrees on | Yes | chat chores execute on the same lockstep tick (`registerChatObserver`) |
| Stop every client at the same job | Yes | per-job pump + zeroing the update count (seeker) |
| Hold the simulation | Yes, in playback | viewer loop-site detour (`g_viewerSimPaused`) |
| Transfer a save to peers | No | maintenance channel, chunked |
| Detect which job diverged | No | per-job hash exchange (phase 2) |

## Open questions the probe answers

1. **Does `World::LoadGame` in a live MP session keep the session?** Every load
   so far was offline. `LoadGame` contains the same 21-byte state announcement
   as `SaveGame` (VA `0x42acf6`, after `mov eax, 6` at `0x42acf1`:
   `push eax; mov ecx, 0xa892a8; mov [0xa892b0], eax; mov [0xa892ac], eax;
   call 0x40c2a0`). The save survives only with its copy NOPed, so the probe
   loads both ways.
2. **Can every client sit at one job for seconds?** Lockstep peers wait for the
   slowest client; whether something times out is unknown.
3. **Is the loaded world identical on both machines?** Compared through the
   per-job fingerprint after the load.
4. **Does `SaveGame` draw from the shared random iterators?** The probe logs the
   cursors either side of the save (also an open question for MP recording).

## The probe

`src/replay/resyncProbe.cpp`, compiled only by `make debug`. It writes
`resync_probe.txt` next to `Stronghold2.exe`.

| Key | Action |
|-----|--------|
| `F6` | Run the probe: load with the announcement NOPed, no hold |
| `Shift+F6` | The same, holding the simulation 10 s before the load |
| `Ctrl+F6` | Load with the stock announcement (expected to end the session) |

`Shift+Ctrl+F6` combines the two modifiers. `F6` is outside `GameScreen`'s key
switch (VK `0x30`..`0x52`), and is ignored while the chat box is open.

What happens:

1. The pressing client posts `[sh2up-lp:<hold>:<mode>]` in chat. Lockstep
   executes that line on tick `T` on every client. Older builds' parsers do not
   match the `[sh2up-lp:` prefix.
2. At job `T + 8` each client stops its update loop (the replay player's pump,
   now also called in live matches through `replayPlayerAddLiveJobObserver`),
   saves to `%TEMP%\sh2up-resyncprobe\rp-<tick>.sh2` with the save
   announcement NOPed, and restores both random cursors.
3. At job `T + 128` each client stops again and holds the simulation
   (`replayViewerLiveHold`). After the hold time, with no popup up, it loads the
   save and releases the hold. The world visibly jumps back about 16 s.
4. It then logs session state every 2 s for 3 minutes, and every job's
   fingerprint until `T + 1028`, then beeps.

In single player (no network session) the probe runs on that client alone, which
is a dry run of the mechanics.

### Log lines

| Line | Meaning |
|------|---------|
| `TRIGGER` / `POST` | This client pressed F6 and posted the line |
| `ARMED` | The line executed: its tick, the save and load ticks, the sender's peer id |
| `PEERS` | Local SteamID and the session's peers, to tell the two logs apart |
| `PRESAVE` / `PRELOAD` / `POSTLOAD` / `HOLDING` / `HB` | Snapshot: tick, cadence byte, world tick, both cursors, player-state hash, networked, peers, desync flag, in-game, game screen, popup, queued commands, deferred placements, match rules |
| `SAVE` | Result, time, cursor movement across the save |
| `SAVEFILE` | Size and FNV-64 of everything after the property block (the block holds the save time, which differs) |
| `HOLD` | Whether the simulation hold took |
| `LOAD` | Result, whether the announcement was NOPed, hold length, time, tick and cursor across the load |
| `CHANGE` | Desync flag, in-game, game screen, networked or peer count changed |
| `J <tick> <hash> <iter0> <worldTick> <cadence> p<phase>` | One per job from `T` |
| `DONE` | Finished or aborted, and why |

## Test procedure

Both players run the same debug build. Turn replay recording off (a load ends a
recording, and a new one would take its own checkpoint save mid-test).

1. **Dry run in single player:** start a skirmish, press `F6`, and check that the
   world jumps back about 16 s and the log reads `SAVE ok=1` and `LOAD ok=1`.
2. **Two-player match, `F6`:** play normally for a minute, then hands off the
   mouse and press `F6` on one client. Don't open menus until the beep.
   Collect both `resync_probe.txt` files.
3. If that survives, a new match with **`Shift+F6`** (the hold).
4. Last, **`Ctrl+F6`**, to learn whether the stock announcement is what ends a
   session.

### Reading the result

- **Session survives:** no `CHANGE ... networked 1->0`, no `peers` drop, no
  `ingame 1->0`, and `desync` stays 0 for the 3 minutes.
- **The loaded world matches:** for every common tick, the `J` lines' hash and
  `iter0` agree between the two logs. Compare with:

  ```bash
  join <(grep '^J ' a.txt | awk '{print $2, $3, $4}' | sort -k1,1) \
       <(grep '^J ' b.txt | awk '{print $2, $3, $4}' | sort -k1,1) \
    | awk '$2 != $4 || $3 != $5 {print; n++} END {print n+0, "differ"}'
  ```

  The tick wraps at 65536. In a match shorter than about two hours it does not
  wrap during the probe window.
- `SAVEFILE` hashes that agree between the machines mean the two saves are
  byte-identical. Hashes that differ do not prove a desync: a save can contain
  uninitialised padding. The `J` lines decide.

## Results

None yet.

## Multiplayer Compatibility

The probe is debug-only and never in a release build. Both players must run it:
on a client without it, the chat line is ordinary text, so that client never
reloads while the others do. That desyncs the match, which is the stock outcome
the probe is investigating.

The two hooks added for it are inert in release builds. The live job observer is
a null function pointer, and the live hold is never switched on.
