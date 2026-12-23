# Multiplayer Lag (measurement)

**Status:** Probe built 2026-12-10, playtested in two laggy matches. The
second one had the desync logging, but no desync happened in it. Debug-only (`make debug`).
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** Investigation.

---

## Question

Players report that Stronghold 2 matches lag where Stronghold Crusader 2 does
not. Crusader 2 picks its simulation rate automatically
(`network simrate <#> ... (default 0 == auto)`, `Meas. SimRate:`) and caps
catch-up updates per frame. Stronghold 2 has neither.

Stronghold 2's pacer (VA `0x420e30`) turns Game Speed into an update count per
frame. Each update must pass `NetGameMgr::tick` (`0x767950`), which refuses it
until every player's input for the next job is in. Lag is therefore either
**waiting** (refused updates, for a peer's input) or **slowness** (this PC's own
simulation and drawing). The probe tells the two apart, and names the peer
being waited on.

## What the engine already measures

The update loop `0x421e00` times itself in engine milliseconds (Dragonfly
`Time::getMilliSeconds`, IAT `0x900894`):

| World field | Meaning |
|-------------|---------|
| `+0xce30c` | updates the pacer scheduled for this frame |
| `+0xce2f4` | time the loop started (written only when the count is non-zero) |
| `+0xce2f8` | loop time divided by the count, after the loop |
| `+0xce2fc` / `+0xce308` | this frame's start, time since the last frame's start |
| `+0xce34c` | pacer debt |

The frame tick (`0x4300c0`) runs at the top of the frame body, and the loop is
called later in that body (VA `0x43024c`), so exactly one loop runs between two
frame ticks. The world tick `0xae8bd4` is bumped once per world update. So
`scheduled - (world tick delta)` is the number of updates lockstep refused.

## How a match ends on a desync

`NetGameMgr` (VA `0x1be6a30`) carries the lockstep state:

| Field | Meaning |
|-------|---------|
| `+6` | job tick, bumped at `0x767da5` |
| `+8` | waiting for inputs: set at `0x767aa5`, cleared at `0x767ad9` once every queue has the next job |
| `+9` | **desync**. Set at `0x767cb9` when a peer's job record (a dword and a word, the sync hash) differs from ours, or at `0x767daf` when `+0xa` is set at the job bump |
| `+0xa` | desync pending, turned into `+9` at the next job bump (writer not found) |
| `+0xe4` | `Time::getMilliSeconds` when every input was last in (written at `0x767ae3`, next to the clear of `+8`) |

`0x764e60` returns `now - [+0xe4]`. `GameScreen::draw` calls it at
`0x5f49a1`; over 1000 ms it prints "time since last sync" to the console and
shows "Waiting for players..." in the status line. The patch names the player
([wait-notice.md](wait-notice.md)). The same `draw` polls `+9` at `0x5f48a9` and goes to
the main menu in the frame the flag is seen, so the match screen is gone by
the next frame tick. No job runs after a mismatch either (`tick` returns early at
`0x7679ac`), so the probe also checks the flag when the match ends.

**What the hash covers.** The dword in a job record is `NetGameMgr+0xd8`, the
running sum of the `GlowWorm::SyncCheck` at `+0x7c`. Its one feeder in the world
update is `RandomIter::serial` on iterator 0 (VA `0x76acbd`), which writes the
2-byte cursor. So it covers how many random numbers the simulation has drawn,
not positions, health or goods. Two worlds can differ for a while and only
"desync" when the difference changes a draw.

**Every match starts from the same numbers.** The start code seeds the random
table with `0x42a` (`0x42b5d1`) and zeroes both cursors (`0x42b5ed`), and the
start chore resets the checksum (`0x765700`). So a mismatch in the first jobs
cannot come from a leftover random position: the starting worlds differed.

**Each job carries every player's checksum.** A queue's front entry (queue
`+0x8`, 0x18 bytes) holds the checksum at `+0x10`, the job number at `+0x14`
and a closed byte at `+0x16`. `tick()` copies and pops the entries, runs the
commands, then compares entry by entry against the first (`0x767c9e`), so after
a mismatch they are gone. The probe reads them at the pump (`0x767a03`), which
runs after the network read and before the pop. The pump runs again for the same
job while the game waits, so a job's row is rewritten until the attempt that runs
it.

## How a silent player is dropped

`GameSpy::Network::UpdateKeepAlive` (VA `0x7dd8e0`) sends a keepalive every
2000 ms and checks each active peer's last-heard time (entry `+0x14`). Past
25000 ms (`cmp ebx, 0x61a8` at `0x7dd989`) it logs "KeepAlive Timed out" and
disconnects the peer. With byte `[net+0x14]` clear it only logs and restarts the
timer. Until then every player's match stands still. Each client runs its own
timer.

## The probe

`src/replay/lagProbe.cpp`. It needs no key: it runs in every match that is not
a replay, and appends to `lag_probe.txt` next to `Stronghold2.exe`.

| Line | Meaning |
|------|---------|
| `MATCH start` / `PEERS` | Local and host peer ids, then each peer's id, SteamID and name. Logged again when the peer count or the host changes |
| `MAP <file>` | The map's file name, at match start |
| `S t=<s> ...` | One per second, fields below |
| `STALL t=<s> <ms> frames=<n> atJob=<tick> sinceSync=<ms> suspect=<id> peers: <id>:e<n>/l<n>/min<n>/ka<ms>` | Frames in a row where updates were due and none ran, if 250 ms or longer. Per peer, over the whole stall: frames with nothing buffered from it (`e`), frames where it had the fewest jobs buffered (`l`), its fewest jobs, and its longest keepalive silence. `suspect` is the peer most often empty, then most often lowest |
| `NET t=<s> job=<tick> desync=<a>-><b> pending=<a>-><b>` | `NetGameMgr+9` or `+0xa` changed |
| `DESYNC t=<s> atJob=<tick> ...` | The first job that saw either flag set, followed by every peer's buffered jobs and keepalive age as last seen |
| `CHECKSUM job=<n> counter=<n> players=<n> agree=<n> verdict=<v>` | After a mismatch, in a match or on the loading screen: how many players share the most common checksum. `counter` is one past `job` when the row is the failing job. `majority found` needs more than half |
| `  checksum id=<id> sum=<hex> job=<n> [DIFFERS] name=<n>` | One per player. `DIFFERS` marks whoever is outside the majority |
| `  history job=<n> cursor=<n> worldTick=<n> <id>:<sum> ...` | The failing job and up to 12 before it, with our own random cursor before each |
| `MATCH end t=<s> reason=<r> ...` | `reason` is `desync` (a flag was seen), `peerLeft` (the peer count fell in the last 10 s) or `other`. Then totals, and an `end` line per peer as last seen in the match |

`S` fields:

| Field | Meaning |
|-------|---------|
| `f`, `fmax` | frames this second, longest frame (ms) |
| `sched`, `ran`, `wait` | updates scheduled, run, refused by lockstep |
| `jobs` | lockstep jobs completed (about 9 a second at Game Speed 50) |
| `gapmax`, `g250`, `g500` | longest gap between jobs (ms), gaps of 250 ms+ and 500 ms+. In logs before 2026-12-13 a retry of a waiting job counted as a new one, so these never showed a stall |
| `loop` | update-loop time this second / longest in one frame (ms, from the engine's own figures) |
| `other` | longest frame time outside the loop: drawing, input, network pump (ms) |
| `debt` | the pacer's largest debt (engine ms, signed: negative means it ran ahead) |
| `sync` | longest time since every player's input was last in (ms, `NetGameMgr+0xe4`) |
| `stall` | time this second in frames that ran nothing although updates were due (ms) |
| `speed` | Game Speed setting (`World+0xce348`) |
| `bufL` | jobs in our own queue, min-max |
| `peers: <id>:<min>-<max>/e<n>/ka<ms>` | jobs buffered from that peer, min-max, frames in which we waited with nothing from it, and its longest keepalive silence |

## Reading it

- **Waiting on the network or on another player:** `wait` and `stall` high,
  `loop` and `other` small, and one peer with `min` 0 and a high `e` count. That
  peer's id in `PEERS` names the player. When it is the host, look at the host's
  connection or PC.
- **This PC is slow:** `fmax`, `loop` or `other` high, with `wait` near 0. A big
  `loop` means the simulation, a big `other` means drawing.
- **Smooth but slow:** `jobs` below about 9 at Game Speed 50 with no stalls: the match runs at
  the slowest player's pace without hitching.
- **Who desynced:** the `DIFFERS` line. It names the client that disagrees with the
  most players, not the cause. Two players, or an even split, cannot be told
  apart.
- In-game pause also refuses updates and looks like a stall.
- **A silent player:** `ka` is the time since anything was last heard from that
  peer (turns refresh it too, so it stays near 200 ms in normal play). A player
  who is only waiting for someone else stops sending turns but still sends a
  keepalive every 2 s, so it reads up to about 2030 ms. Well past that, nothing
  is arriving: a lost connection, or a game that has frozen or closed. The
  probe cannot tell those two apart.
- **Desync against a dropped player:** `reason=desync` says the hash compare
  (or the pending flag) ended the match. `reason=peerLeft` with no `DESYNC`
  line says a player left; `other` with neither is a normal quit or a stock
  end the probe cannot see.

Typing `!ping` in chat during the match gives the round-trip time to each peer
([ping command](ping-command.md)), which separates connection latency from a
slow PC on the other end.

## Multiplayer Compatibility

**Safe for version mismatch.** Debug-only, and it only reads memory and writes a
local file. It changes no simulation state and sends nothing.

## Results

**2026-12-10, five-player match, 1407 s, ended in what looked like a desync**
(first build: no desync logging, and the stall attribution read only a
stall's last frame).

- This PC was fine: about 46 fps, the simulation about 7% of frame time,
  worst frame 174 ms.
- Lockstep refused 6.5% of the scheduled updates, about 91 s of stall in all.
- Frames spent waiting with nothing buffered, per player: one player 2371,
  the others 239, 178 and 169 (the host). In most big stalls that player had
  0 or 1 jobs buffered while the others had 3.
- The match ended after an 8.2 s stall in which only that player had nothing
  buffered. One job ran, then the match ended with that player still in the
  peer list.
- An earlier short match ended 3 s after the host left (host peer changed).

Two flaws were fixed after it. `STALL` named only the peers empty on the
stall's last frame, which is when the late input had just arrived, so many
lines read "(none)". It now counts every frame of the stall. `debt` was
printed unsigned (4294967295 was -1). Whether the end was a hash mismatch or
something else is what the desync lines are for.

**2026-12-11, three-player match, 594 s, one player timed out.** No desync: both
flags stayed 0, and the match ended with `reason=peerLeft`.

- This PC was fine: 46 fps, the update loop about 35 ms of each second.
- Lockstep refused 25% of the scheduled updates, 149 s of stall in all. Stalls
  of 250 ms and longer made up 61 s of it. The other 87 s were short waits.
  Only 4 of 587 seconds had no wait at all.
- One client (not the host) was empty in 5585 waiting frames, the host in 908.
  That client was the suspect in 52 s of the 61 s of long stalls.
- It went silent for 9.7 s at t=318 and recovered. At t=446 it went silent
  again and was dropped after exactly 25000 ms. The host's keepalives kept
  arriving throughout (at most 2034 ms apart), so this PC's connection was up.
- After the drop the host sent no turns for another 6.3 s while its keepalives
  continued, which fits its own 25 s timer running out later.
- Refused updates fell from 22% (t=2 to 317) to 8% once that client was gone.
- 21 of the 34 logged stalls lasted 500 to 799 ms, with the suspect silent for
  about the same time. Cause not established.

The 8.2 s stall that ended the first match is far below the 25 s limit, so a
keepalive timeout does not explain that ending. Its replay records "left the
match", with no victory or defeat screen.

**2026-12-12, two-player match, 10 s, a true desync.** `desyncNow=1`, with the
connection healthy: no stall over 61 ms, the peer heard 3 ms earlier and its next
job already buffered.

- The log said `reason=other` with no `DESYNC` line, because the flag was only
  looked at by the pump and the in-match frame tick. Fixed: `endMatch` checks it.
- No match rule was on: the replay has no rules line and its rules word is 0.
- The map starts with troops on the field. The peer ordered 32 of them to move at
  job 73, the random cursor jumped by 355 draws at job 76, and the last job is 92.
  The cursors agreed through the jump, so the difference was small.
- Prime suspect, not proven: the replay recorder. Its checkpoint is a stock
  `SaveGame` on this client only, which truncates every live actor's path progress
  (`+0xdc`) and zeroes dead handles ([replay-seeking.md](replay-seeking.md)).
  Against it: nine earlier recorded multiplayer matches did not end this way
  within seconds. Recording off on the same map is the test. The recorder no
  longer changes the live match ([multiplayer-replays.md](multiplayer-replays.md)).
- With two players a mismatch cannot say which side differs from a correct run.

**2026-12-12 evening, four six-player matches and one two-player.**

| Match | End | Recorded |
|-------|-----|----------|
| A, 162 s | players left, 72% of updates refused | yes |
| B, 0 s | desync at the first checksums of the match | no |
| C, 2 s | desync after 8 updates | no |
| D, 5004 s | normal, 18% of updates refused | yes |
| E (two players), 1286 s | normal, under 1% refused | yes |

- The recorder is not the cause of B and C. B was over before the recorder's 30
  frame delay, and neither left a checkpoint file.
- A, D and E stored empty `PATH` sections: the old checkpoint would have moved no
  unit in them. That weakens the recorder theory for the two-player desync above.
- A, B and C had the same six players, and A ran 418 jobs without a mismatch. So
  the cause is something that changed between them (map, settings, leftover
  state), not one install that always differs. D had another host and one other
  player.
- Cause not established. The `CHECKSUM` and `MAP` lines were added for this.
- D's replay was watched for 24,898 jobs at several speeds, and iterator 0 matched
  the recording at every one.
- In D the host was the suspect in 812 of 896 stalls of 250 ms and longer.

**Correction, 2026-12-13.** `stallTotal` and each `STALL` length up to this date count one
frame too many per stall (the first frame that ran again). The 5004 s match lost about 851 s,
not the 1197 s its line says. Fixed in the probe.

**2026-12-13, six players, 6088 s, no desync.** 30% of the updates refused, spread over every
second, with few long pauses: 152 ms a turn against about 109 ms. The late turns were nearly
all from two players, the host among them. This is the shape of distance, not of drop-outs.

**Number of links, not one player.** In match D, waiting fell from about 17% to about 6% and
one player's pauses from about 8 to 1 a minute after *another* player left. Another player
leaving changed almost nothing. That same player has had smooth two-player matches. So a
"suspect" names the far end of the link that was late to this PC or to somebody else, not a
weak connection. The [turn buffer](turn-buffer.md) was built on this; the probe's `S` lines
now carry `lead=`, the extra turns in force.
