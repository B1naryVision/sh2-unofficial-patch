# Peace Time

**Status:** Added in v0.10.0. Built 2026-12-02; playtested before the release.
**Config**: the host clicks *Peace time* in the [lobby panel](lobby-panel.md) to step
through Off, 5, 10, 15, 20, 25, 30, 40, 50 and 60 minutes (right-click steps back). The
choice is remembered as `[matchrules] PeaceTime = <minutes>` (`None`, the default, is off;
any other value outside that list is off).
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

No new game addresses: this feature is built entirely from the patch's own plumbing (chat
observer, chat post, frame tick, overlay panel, Steam lobby data).

---

## What it does

Players agreeing on "no attacks for the first N minutes" used to keep time themselves. Now
the host picks the minutes in the lobby, and in the match:

- the host's game posts `Peace time: 20 minutes [sh2up-pt:20]` in chat, about three
  seconds after the match screen appears (one second after the [match rules](match-rules.md)
  line);
- every patched player sees a small panel at the top centre of the screen counting down,
  `Peace time 19:59`, turning gold in the last minute;
- when it runs out, the panel reads `Peace time is over` for 15 seconds, and the host's game
  posts `PT Over` in chat.

It is a timer and a chat line, not a rule: nothing stops anyone attacking during peace time.
It is off in single player (the row is not shown there), because the AI would not keep to it.

---

## How it works (`src/patches/peaceTime.cpp`)

### Lobby

The host's minutes are written to the lobby-wide key `sh2up_pt` (decimal, `0` for off) by a
once-a-second refresh inside `cleanFpu`, and republished whenever the lobby changes. Other
players read the key for their own panel. It is display only: the chat line is what starts
anyone's countdown.

The row shares the lobby panel with the match rules, as the entry after the last rule
(`matchRulesView` appends it, `matchRuleToggle` routes index `RULE_COUNT` to
`peaceTimeStep`). It has no rule bit and nothing is ANDed, so it is available to the host
whatever the other players run, unpatched players included.

### Start: a chat line of its own

At the match start the host's client latches its choice (the host is the Steam lobby owner,
as for the rules line) and posts the line through `chatPost`. The tag is deliberately not the
rules tag:

- **Extending the rules tag would desync mixed lobbies.** The rules parser in 0.9.x accepts
  only `[sh2up:<protocol>:<hex>]` or `[sh2up:<protocol>:<hex>:<cap>]` closing the line. A
  fourth field would make an older patched client reject the whole rules line and play
  vanilla while the others switch their rules on.
- `[sh2up-pt:` does not contain `[sh2up:`, so older builds' rules parser never sees it.

`ChatChore` is a lockstep command, so the observer (`registerChatObserver`) runs on the same
simulation tick on every client. That is the common start point. The observer accepts exactly
`[sh2up-pt:<1-3 digits>]` closing the line, 1 to 180 minutes, only from the host's peer id
(`GameSpy::Network+0x50`), and only the first such line in a match, so a later line from
anyone cannot restart the countdowns.

### Countdown: real time

The user's call: peace time is real minutes, and a laggy match must not stretch it. Each
client starts `GetTickCount()` when the line executes and counts wall-clock time from there.
Lockstep executes the line on every client within network latency of each other, so the
countdowns agree to a fraction of a second.

Consequences of that choice:

- **Pausing does not stop it.** The game's pause stops the world, not the clock.
- **Game speed does not change it.** The stock pacer (`0x420e30`) runs 40 or 45 ticks a
  second at normal speed, and live matches measure ~135 ms per job (about 37 updates a
  second), so a countdown on world ticks would run 5–10% slow. It does not use them.

The tick is integer-only. The panel is laid out (the quad is float work) in an out-of-line
`relayout` wrapped in `ObserverFpScope`, only when the UI scale or the render size changes, so
the per-frame path carries no unwind bookkeeping. Text is formatted with integer code, not
`snprintf`. The render callback paints with `SKIN_FRAME_HUD` and swallows no input.

### End: `PT Over`

When the host's own countdown reaches zero, the client that posted the start line posts
`PT Over`. `chatPost` replaces whatever is in the chat input, so if the host has a line typed
and unsent (`chatDraftPending`, new in `core/chatCommand`), the post waits for it to be sent,
for up to 10 seconds. Nobody else ever posts it.

### Replays

Both lines are chat commands, so they are in the recording, and the observer sees the start
line execute during playback. A replay is offline (no host to check the sender against) and
plays at any speed, so there the start is the playback job (`replayPlayerPlaybackJob`) and the
countdown runs on jobs, at the match time per job the replay timeline uses
(`replaySessionTimeline`, 135 ms when the replay has no end). Jumping back before the line
hides the panel; the line executes again on its own job. A new playback
(`replayPlayerGeneration`) or a switch between live and replay starts with no countdown.
`PT Over` is never posted from a replay: the recorded one plays instead.

---

## Multiplayer Compatibility

**Safe for version mismatch.** Nothing in the simulation changes: the countdown is drawn
locally, and the two lines are ordinary chat, a command the stock game sends from player
input. No rule bit, not a match rule, nothing for the replay header.

- Only the host needs the patch for the chat lines. Unpatched players read
  `Peace time: 20 minutes [sh2up-pt:20]` and `PT Over`.
- Patched non-hosts also see the countdown and the lobby row (read-only).
- **The host leaves before it ends:** nobody posts `PT Over`. Patched players' countdowns
  still reach zero. Accepted (2026-12-02): picking a stand-in risks two lines.

---

## Testing

1. **Lobby.** As host, click *Peace time* to step Off → 5 → … → 60 → Off; right-click steps
   back; the panel does not resize. Restart: the choice is still there and `PeaceTime` in the
   ini holds it. A joining player's panel shows the same value, read-only.
2. **Mixed lobby.** With an unpatched player in the lobby, the row is still a button for the
   host, and the match shows both chat lines to the unpatched player.
3. **Countdown.** A 5-minute match: the panel appears about three seconds in on both patched
   clients, the two agree to within a second, the last minute is gold, and `Peace time is
   over` shows for 15 seconds. The host's game posts `PT Over` once, at the same moment.
4. **Draft.** Have the host type a line without sending it as the timer ends: `PT Over` waits
   until it is sent, or 10 seconds, and the typed line is not lost if sent in time.
5. **Pause.** Pause for 30 seconds mid-countdown: the countdown keeps going.
6. **Off.** With peace time off, no line is posted and no panel appears. In single player
   (Kingmaker) the row is absent.
7. **Replay.** Record a match with peace time on. Play it at 1x and 5x: the countdown follows
   match time, `PT Over` appears once (the recorded line). Jump back past the start line: the
   panel hides, then comes back when the line replays.
8. **Older patched client.** A 0.9.1 client in the lobby still commits the match rules
   (it ignores the peace-time line) and does not desync.
