# Max Rank — Match Option

**Status:** Added in v0.10.0. Built 2026-11-29 from static analysis; playtested before
the release. No replay test result (test 8 below) is recorded.
**Config**: the host clicks *Max rank* in the [lobby panel](lobby-panel.md) to step through
the ranks (right-click steps back): Off, Freeman, Yeoman, Squire, Knight, Knight Bachelor, Knight
Errant, Royal Champion, Baron, Earl. The choice is remembered as
`[matchrules] MaxRank = <rank>` (`None`, the default, is off; any unrecognised value is off).
Rule bit `0x100`.
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

All addresses below are VAs at ImageBase `0x400000`; the code uses the RVAs.

---

## What it does

For the match, nobody can be promoted past the chosen rank: not the players and not the AI
lords. Content that needs a higher rank stays locked. The promotion screen treats the cap as
the top rank: it shows the stock "Highest Rank Achieved" page there, and clicking promote
plays the stock "cannot be promoted further" line.

The cap only stops promotions. A player who starts the match above it (the map's or the
lobby's starting rank) keeps that rank and cannot go higher. Ranks that map triggers set
(`SetRankAction`) are also left alone.

---

## How ranks work

The rank is an int at player `+0xF58`: 0 Freeman, 1 Yeoman, 2 Squire, 3 Knight, 4 Knight
Bachelor, 5 Knight Errant, 6 Royal Champion, 7 Baron, 8 Earl, 9 Duke (the same table as the
endgame stats). Rank gates content: a switch at `0x435f40` returns "rank ≥ 3/5/6/7/8" per case,
and `0x4189b1` compares the rank with a per-class required rank at `+0xbc`.

### Every promotion is one lockstep command

`ChangeRankChore`: vtable `0x9c5c60` (the class name string follows it), 0x14 bytes, ctor
`0x5df420`.

| Field | Meaning |
| --- | --- |
| `+0x8` | the rank to set |
| `+0xc` | honour cost, passed to `0x41c0e0` |
| `+0x10` | player slot |

`execute` (slot 2, `0x5df280`, thiscall, no arguments) resolves the player from the table at
`0xae8bd8`, spends the cost, writes `+0xF58`, then, for the local player, plays a per-rank
promotion line (advisor ids from `0xab`) through the jump table at `0x5df3f4`.

It has three posters, all through `S2Game+0x20`:

| Poster | VA | Posts |
| --- | --- | --- |
| Promotion screen click | `0x667d50` (in `PromotionRankPopup::process`, vtable `0x9d4344` slot 0 `0x667ca0`) | `{rank + 1, cost table [0x1177e74 + rank * 0x20], local slot}`, when `rank + 1 < 10` and honour `+0x1c` ≥ cost |
| AI lord, every 410 ticks | `0x4619d0` | its personality's target rank at cost 0, or `rank + 1` at the table cost when it can afford it |
| AI lord, mode 2, every 800 ticks | `0x45b9b0` | Duke (9) at cost 0, unless already Duke |

Both AI routines are reached from the AI tick `0x467190`, which picks one by mode `+0x18`.

### Writers that are not promotions

| VA | Writer |
| --- | --- |
| `0x42bb99` | match setup: the starting rank, from setup data `+0x64a` |
| `0x443a72`…`0x443ace` | `SetRankAction` (vtable `0x90e334`, slot 6 `0x443a50`), the map trigger action: every player |
| `0x41341d`, `0x41364d`, `0x413bcb` | campaign mission setup |

The option leaves all of these alone.

---

## The patch

### The command

At install, `ChangeRankChore`'s execute slot (VA `0x9c5c68`, RVA `0x5c5c68`) is swapped for a
thiscall wrapper. The slot holds a relocated pointer, so it is compared with the rebuilt
`base + 0x1df280`. It is the function's only reference. With the option on and cap `C`:

- A command naming a rank `≤ C` runs unchanged.
- A command naming a rank `> C` for a player whose rank is below `C` is lowered to `C` for
  the stock call, then restored. In practice this only happens for an AI's free jump to its
  target rank, so an AI aiming for Duke lands on the cap.
- A command naming a rank `> C` for a player already at or above `C` is dropped. No rank
  change, no honour spent, no advisor line.

A command with an out-of-range slot or an empty one goes to the stock code, which ignores it
itself. The decision reads only the command and the player's current rank, both simulation
state, so it is the same on every client and in a replay.

### The promotion screen

Three `cmp reg, 0xa` tests on `rank + 1` decide whether a next rank exists. With the option
on, each immediate becomes `C + 1`. They are register-only and carry no address, so install
`memcmp`s them directly.

| VA (RVA) | Before | After | Function |
| --- | --- | --- | --- |
| `0x6673b7` (`0x2673b7`) | `83 f9 0a` | `83 f9 <C+1>` | `PromotionRankPopup::OnActivate` (vtable slot 2 `0x666ea0`): next rank's name and cost, else "Highest Rank" (`0x6675ed`) |
| `0x667a42` (`0x267a42`) | `83 fa 0a` | `83 fa <C+1>` | the screen's rank setup `0x6679a0`: next rank, else "Highest Rank Achieved" (`0x667bc7`) |
| `0x667d7f` (`0x267d7f`) | `83 f9 0a` | `83 f9 <C+1>` | the click: post a promotion, else advisor `0xb5` (`0x667e82`, `FXT_PROMOTE_FAIL_DUKE`) |

All three branch with `jae`, so a cap of Freeman (immediate `1`) shows every rank as the
top one: nobody can be promoted at all.

These are client-side only: they decide what the screen shows and whether a click posts a
command. The command check above is what enforces the cap. The stock bytes go back when the
option switches off.

The rank button on the game screen has no "promotion available" state to adjust: its setup
at `0x5f0c38` only picks the current rank's tooltip and three fixed textures (`0x12c0e60`,
`0x12c0d88`).

### The value

This is the first rule that carries a value. It travels next to its bit:

- **Lobby data:** the host publishes `sh2up_rankcap` (decimal) alongside `sh2up_rules`. It
  is display only.
- **The rules line:** with bit `0x100` set, the tag is `[sh2up:<protocol>:<hex>:<cap>]`, for
  example `Match rules: Max rank Baron [sh2up:1:100:7]`. Without the bit it keeps the old
  form, so a build that predates the option never sees the longer tag (the host only offers
  the bit when every player advertises it). A line with the bit and a cap outside 0..8, or a
  cap without the bit, is rejected, so the client stays vanilla.
- **No cap** is `0xffffffff` (`RANK_CAP_NONE`) in every variable, never `0`, because `0` is
  Freeman, a real cap.
- **Replays:** `MatchRulesState.rankCap`, written to sidecar `reserved[4]` under flag
  `REPLAY_BUNDLE_RANK_CAP` (`0x400`). Keyframes carry it in memory with the rest of the
  rules state.

The rules line's readable part is cut short if it would not leave room for the tag, so a
match with every rule on still commits.

---

## Multiplayer Compatibility

**Requires all clients, self-enforced.** A rank is simulation state: it gates what a player
can build and recruit, so a client that refused a promotion an unpatched client granted
would desync. The option is only on when:

- the host picks a cap,
- every lobby member advertises bit `0x100`, and
- the rules chat line commits it on the same lockstep tick everywhere
  ([match-rules.md](match-rules.md)).

It is off in single player, like every option. Replays record and restore it: the cap is in
the sidecar header next to the rules word.

---

## Investigation notes

- **No hook on the posters.** The promotion screen and both AI routines post the same
  command, so the command's execute is the one place that covers players and AI alike, on
  the lockstep tick.
- **Clamp, not refuse, for the AI's free jumps.** Refusing a jump past the cap would leave
  that AI at its current rank for the whole match, while the players reach the cap.
- **The advisor line at the cap.** A click at the cap plays the stock line for having no
  higher rank (`FXT_PROMOTE_FAIL_DUKE`, `kg_promote_12.wav`). Its wording has not been
  checked; if it names Duke, it is slightly off for a lower cap.
- **"Sire you now have enough honour for a promotion"** is a campaign hint (`Hint10.wav`),
  not a Kingmaker or multiplayer line, so it is not gated.

---

## Testing

The host can run tests 1–4 alone: a Steam lobby with only the host, with
[MP AI](mp-ai-enable.md) players as opponents.

1. **Lobby.** Click *Max rank* to step through Off → Freeman → Yeoman → … → Earl → Off. Right-click
   steps back. The panel does not resize as it steps. Restart the game: the last choice is
   still selected, and `MaxRank` in the ini names it.
2. **Cap Baron, player.** Earn honour and promote up to Baron. The promotion screen then
   shows "Highest Rank Achieved", and clicking promote plays the "cannot be promoted" line
   and spends no honour. Earl-only content stays locked.
3. **Cap Freeman.** On a Freeman start, nobody is promoted: the promotion screen shows
   "Highest Rank Achieved" from the start, and AI lords stay Freeman too.
4. **Cap Baron, AI.** An AI lord stops at Baron, including one that would go straight to
   Duke.
5. **Two patched clients, cap on.** Promote on both sides, once as host and once joining: no
   "Out of sync". The joining player's panel shows the same cap as the host's.
6. **An older build in the lobby.** The row shows as unavailable, the rules line has no cap
   field, and promotions go up to Duke.
7. **Revert.** After a capped match, go back to the lobby, set Off, and play again: the
   promotion screen goes up to Duke. In a dump, the bytes at base+`0x2673b9`,
   base+`0x267a44` and base+`0x267d81` read `0x0a` with the option off and `C + 1` while it is
   on.
8. **Replay** (test 6 in [match-rules.md](match-rules.md)). Record a match with the cap on,
   including a refused promotion, and one with it off. Play each at 1x and at 5x, and jump
   back across the refused promotion: ranks and the outcome match the live match.
