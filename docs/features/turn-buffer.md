# Turn Buffer ("Lag buffer")

**Status:** Added in v0.11.0. Built 2026-12-13, host-tested, and playtested by
2026-12-26 (see [Testing](#testing) for the test plan).
**Config**: the host clicks *Lag buffer* in the [lobby panel](lobby-panel.md) to step through
off, 1, 2 and 3 turns (right-click steps back). Remembered as `[matchrules] LagBuffer = 0..3`
(`0`, the default, is off; anything else is off too).
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

---

## Symptom

Matches with many players stutter although every PC keeps up. The measurements are in
[mp-lag.md](mp-lag.md): in six-player matches 18% to 30% of the scheduled updates were refused
because some player's turn had not arrived, while two-player matches with the same people ran
with almost no waiting.

## Root cause

The engine is lockstep. One turn ("job") is five world updates, about 110 ms at Game Speed 50,
and a job runs only when every player's record for it has arrived. `NetGameMgr::tick`
(VA `0x767950`) posts the record for job `tick + 1` while running job `tick`, so a record has
exactly one job to reach everybody. Anything later stops everyone.

Every player sends every record to every other player directly, over Steam's reliable channel.
Six players are 30 one-way links, and the slowest of them at any moment sets the pace.

## What it does

With a lead of `k`, every client posts the record for job `tick + 1 + k` instead. A message
then has `k + 1` turns to arrive. The price is that a player's own orders run `k` turns later
than before, about 0.1 s each.

Estimates from the measured 5004 s match, which lost 451 s to pauses of 250 ms and longer:
about 254 s with two extra turns and 159 s with three. A match that is slow from distance
alone (152 ms a turn instead of 109 ms) should be mostly cured by one. These are calculations
from logs, not results.

It does nothing for a PC that is too slow, and it does not help a pause longer than the buffer.

---

## Which setting to recommend

Starting points for the host, by player count and the highest ping between any two players:

| Highest ping | 2-3 players | 4-5 players | 6+ players |
| --- | --- | --- | --- |
| Under 100 ms | Off | 1 | 1 |
| 100-200 ms | 1 | 1 | 2 |
| 200-350 ms | 2 | 2 | 2 |
| Over 350 ms | 3 | 3 | 3 |

If a match still stutters with short, frequent pauses, go up one next time. If it is smooth but
orders feel slow, go down one.

**These cut-offs are estimates**, worked out from the turn length and the logs in
[mp-lag.md](mp-lag.md). The settings have not been compared side by side; [test 4](#testing) is
the one that would confirm or correct them.

- **Ping.** A record travels one way, roughly half the ping, and has `k + 1` turns of about
  110 ms to arrive. A perfectly steady link therefore copes with a ping of about
  `220 * (k + 1)` ms. The table stays well below that, because late turns come from spikes.
- **Player count.** The slowest link sets the pace, and there are `n * (n - 1)` one-way links:
  2 with two players, 30 with six. A spike on one of them is that much more likely.
- **Every pair counts, not just the host's links.** The lobby panel shows pings from the local
  computer only. `!ping` in a match posts its result in chat, so have each player type it.
- **The shown ping includes frame time** ([ping-command.md](ping-command.md#in-the-lobby-panel)):
  about one extra frame on average, up to two. A ping that rises as the frame rate falls points
  to a slow PC, which the buffer does not help.
- **Game Speed.** Turns are shorter above 50, so the same setting covers less delay. Go up one
  if it stutters.

---

## Patch

One site, 7 bytes at VA `0x767a08` (RVA `0x367a08`), position-independent:

```text
767a08  0f b7 46 06        movzx eax, word [esi+6]     ; job tick
767a0c  8b d8              mov   ebx, eax
767a0e  40                 inc   eax
767a0f  23 05 00 5d ae 00  and   eax, [0xae5d00]       ; 0xffff, resumes here
```

becomes `jmp turnBufferHook` plus two `nop`. The stub keeps `ebx` as the job tick and returns
`tick + 1 + lead` in `eax`. Verified before writing: the 7 bytes, the `and` with its rebuilt
operand, the mask's value, and that the call at VA `0x767a95` still reaches the post function
`0x767050`. The replay pump hooks the call just before this site (VA `0x767a03`) and returns to
`0x767a08`, so the two do not overlap.

### Why every client must change on the same job

A record carries the sender's checksum (`NetGameMgr+0xd8`) as it stands **when it is posted**,
and the engine compares those checksums between players (VA `0x767c9e`). Two clients with
different leads send checksums from different moments for the same job, which is a desync. So:

- the lead changes only when a chat line executes, which lockstep does on the same job
  everywhere, as for the [match rules](match-rules.md);
- it is never dropped on one client alone. It falls to 0 only when the local queue is not
  active (`NetGameMgr+0x48 != 2`): a session reset (`0x766e10`, run when a client leaves the
  session) restarts the count and leaves the queue *joining* until its first job has run.

The match start does **not** reset the count, so a reset is not a match signal.

### Raising and lowering

A queue (`0x766c00`) takes a record only if it carries the next expected number
(`queue+0x36`) and silently releases any other. Hence:

- **Raising** by `k` first posts the `k` records in between (`turnBufferOwed`), each built as
  the stock code does at VA `0x767a38`. They go out at the start of the next job, when every
  client holds the same checksum.
- **Lowering** needs nothing. The stock records carry numbers already taken, every queue
  ignores them, and orders wait in the open entry until the count catches up.
- While the game waits (`+8` set) the stock code posts nothing, so neither does the hook.

### The line

The host posts `Lag buffer: 2 turns [sh2up-tb:2]` about 2.5 s after the match screen appears,
waiting up to 10 s for a chat line the host is typing. Accepted only from the host's peer id
and only in exactly that form. It has its own tag because older builds reject a rules line
with an extra field ([peace-time.md](peace-time.md)).

### Who can run it

`CAP_TURN_BUFFER` (`0x1000`) is advertised in the handshake beside the rule bits. It is not a
match rule: it never appears in a rules line or in a replay's rules word. The host can only
pick the buffer when every player in the lobby advertises it, and the choice is checked when
the match starts and again when the line is posted.

---

## Replays

Nothing is recorded for it and nothing needs to be. A recorded command is replayed on the job
it *executed* on, whatever its delay was, and the retimer accepts delays up to 64 jobs. The
chat line is in the recording, and the observer ignores it during playback.

The recorder takes its checkpoint at a moment with no queued commands, normally before the
line is posted. If that comes later, a deeper queue gives it somewhat fewer such moments.

---

## Multiplayer Compatibility

**Requires all clients**, and enforces that itself: the row reads `unavailable` when anyone in
the lobby lacks it, and the match is then played as stock.

It does not change the simulation. The same commands run in the same order; each runs up to
three turns later after the click.

Known limit: when a player's connection is cut (not a normal exit), the others may hold
different numbers of that player's last turns. Stock has the same gap with one turn in flight;
the buffer widens it to as many as four. It matters only if those last turns held orders. A
normal exit is itself a command, executed on the same job by everyone.

---

## Tests

`make test` runs the parsers, the catch-up arithmetic across the 16-bit wrap, and a model of
the engine's queues: four clients, random ordered delays, random orders, with the lead going
up, down and off across the wrap. All clients must run the same orders with the same checksums
on every job, waiting must fall as the lead rises, and a control in which one client changes
one job late must be seen as a desync. The model is our reading of the engine, not the engine.

## Testing

1. **Solo host with an AI, 3 turns:** the line appears in chat, the match runs, orders answer
   noticeably later. In `lag_probe.txt` (debug build) the `S` lines show `lead=3` and a local
   buffer (`bufL`) three higher than before the line. Leave, host again with it off: `lead=0`.
2. **Two patched players, 1 turn, then 3:** no desync over at least 15 minutes. One player
   leaves normally: the other plays on.
3. **An older patch in the lobby:** the row reads `unavailable` and no line is posted.
4. **Six players, 1 turn, then 2:** compare `wait`, `STALL` and `jobs` with the matches in
   [mp-lag.md](mp-lag.md).
5. **Replay:** record test 2 and play it at 1x and 5x to the recorded outcome.
