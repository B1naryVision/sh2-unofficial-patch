# Waiting Notice

**Status:** Unreleased (planned for v0.11.0). Built 2026-12-12; not yet seen in a live match.
**Config**: `[multiplayer] WaitingNotice = 1` (default on), or *Who the match waits for* in
the settings panel (`Ctrl+Shift+O`).
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

Nothing in the game is patched: the feature reads memory and draws a panel.

---

## What it does

In lockstep multiplayer no client can advance until every player's input for the next job is
in, so one player's bad connection stops the match for everyone, for up to 25 seconds
([mp-lag.md](mp-lag.md)). The stock game then writes "Waiting for players..." without saying
who. Once the match has stood still for a second, a small panel at the top centre reads:

| Text | When |
|------|------|
| `Waiting for Ann, 5s` | Ann's input is missing, but her game is still sending keepalives |
| `Waiting for Ann, 12s (dropped at 25s)` | Nothing has arrived from Ann for 3 s or more; counts that silence. Drawn in gold |
| `Waiting for Ann and 1 more, 4s ...` | Several are missing; the quietest is named |
| `No player is answering, 8s (check your connection)` | Two or more other players, all silent: the fault is probably at this end |

It goes away when the match moves on, but stays up for at least a second so it can be read.
Short hitches under a second show nothing.

## How it works

`src/patches/waitNotice.cpp` (tick, panel), `waitNoticeText.cpp` (the wording: pure, covered by
`make test`), `src/core/lockstepQueues.cpp` (the queue walk, shared with the lag probe).

- **Is the match waiting?** `NetGameMgr+8` (VA `0x1be6a38`). `NetGameMgr::tick` (`0x767950`)
  sets it at `0x767aa5` when it refuses an update, and clears it at `0x767ad9` when the job
  runs. The wait is timed from the first frame that sees it, and restarts when the job tick
  (`+6`) changes, so a job that ran between two frames ends the wait.
- **Who is missing?** The test `0x7652d0` that the engine gates the job on, applied per queue
  in the map at `NetGameMgr+0x50` (node key = peer id, value = queue):

  | Queue field | Meaning |
  |-------------|---------|
  | `+0x38` state | `0` and `3` are skipped (`3`: the player left); `1` counts only when `+0x34` equals the job tick |
  | `+0x10` | jobs buffered; `0` = missing |
  | `+0x8` | front job; its byte `+0x16` clear = the job has not fully arrived = missing |

- **How long silent?** The peer entry's last-heard stamp (`+0x14`) against the same Dragonfly
  clock. A connected player sends a keepalive every 2 s even while waiting itself, hence the
  3 s limit.
- **Dropped at 25 s**: `UpdateKeepAlive` (`0x7dd8e0`) disconnects past 25000 ms, only while byte
  `[net+0x14]` is set. When it is clear the text leaves the limit out.
- **Gates**: match screen up, `[net+0x18] == 2` (as the stock message), not a replay.

The common path per frame is four plain reads. Only while a wait is on screen does the tick
enter an out-of-line function under `ObserverFpScope` (clock, text measuring, quad).

### The stock message

`GameScreen::draw` (`0x5f4989`) puts `multiplayer/connect/waitingforplayers` into the label at
`GameScreen+0x227c` when the last sync is over 1000 ms old. That label is the status line above
the bottom panel (design position 282 from the left, 176 from the bottom), which every tooltip
also writes to, so a later message in the same frame replaces it. Retargeting its `assign` call
(`0x5f4a79`) to our own text was considered and dropped for that reason. The stock message is
left as it is.

### Limits

- The countdown is this client's own. Each client runs its own timer, so after this one drops
  a player the match can stop again until the others do the same. In the measured match the
  host needed 6.3 s more, during which this panel would name the host.
- A silent player may have a dead connection or a frozen game; the notice cannot tell.
- It does not shorten the wait.

### Render callback limit

`registerD3DRender` held 8 callbacks and all 8 were taken. A ninth would have silently dropped
the last one registered, the settings panel. `MAX_RENDER_CBS` is now 16.

---

## Multiplayer Compatibility

**Safe for version mismatch.** It reads state and draws locally. It sends nothing, posts no
command and touches no simulation state, so it needs no rule bit and nothing in the replay
header.

---

## Testing

1. **Wording.** `make test`; `make skin-preview` writes `notice-100.bmp`.
2. **A silent player.** In a match of three, one player pulls their network cable. On the
   others the panel appears after a second, adds `(dropped at 25s)` at three, counts to 25 and
   disappears as that player is dropped. It may then name another player for a few seconds.
3. **Own connection.** Pull your own cable in a match of three: `No player is answering`.
4. **Nothing to show.** Single player, the lobby, a paused match and a replay show no panel.
5. **Peace time.** With the countdown up, the notice sits under it and does not overlap.
6. **Switch.** Turning it off in the settings panel hides it at once. The settings panel itself
   still opens (the render callback limit above).
7. **Off screen size.** Check at another resolution and `[ui] Scale`.
