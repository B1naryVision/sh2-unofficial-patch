# King of the Hill — Match Option

**Status:** Added in v0.12.0. Built 2026-12-28 from static analysis. The rules, the stored state and
the chat tag have host tests. Played once, the same day, by a host with no other human player
([results](#playtest-of-2026-12-28)). The ring on the ground and the round scoring area came after
that match; the same player confirmed the ring in the game. Tested with multiple patched clients
before the release. No result is recorded for the hill in replays (test 9) or recovery maps
(test 10).
**Config**: the host clicks *King of the Hill* in the [lobby panel](lobby-panel.md) to step
through the points to win (right-click steps back): Off, 100, 200, 300, 400, 500, 750, 1000,
1500, 2000. The choice is remembered as `[matchrules] KingOfTheHill = <points>` (`None`, the
default, is off; any other value is off). Rule bit `0x10000`. `[hotkeys] ShowHill`, default
`I`, moves the camera to the hill.
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

All addresses below are VAs at ImageBase `0x400000`; the code uses the RVAs.

---

## What it does

- One village is the hill for the whole match. The village itself works as usual: it can be
  taken and owned like any other, and owning it gives no points.
- Every 50 game ticks (1.1 to 1.35 seconds, depending on how fast the match runs) the team that alone
  has troops at the flag gets one point. With two teams there, nobody scores. 500 points are
  about 10 minutes of holding the hill.
- The first team to the target wins. The stock victory, destroying every enemy lord, still
  works, and is checked first.
- A panel at the top left shows the target, who holds the hill and every team's points.
- A green ring on the ground marks the hill. "At the flag" means inside it: a circle of 6.2 tiles
  around the flag pole. The same units count as for a village capture: fighting units and lords,
  but no laddermen and no peasants.

### Limits of this version

- **Computer players do not contest the hill.** Nothing sends their troops there. Troops that
  happen to be there count for their team.
- **A map without a village has no hill.** The panel says so for 20 seconds, and the match is
  a normal one. Of the shipped Kingmaker maps these are Arena of Kings, Middlewood,
  Shipwrecked and Volcano.
- The minimap does not show the hill.

---

## Choosing the hill

Picked on the first scoring step after the rules line has run, from all villages and the keeps
of the players in the match:

```text
cost = 2 * (distance to the furthest keep) - (distance to the nearest keep)
```

The lowest cost wins; a tie goes to the lower estate number. The furthest distance alone would
accept a village on somebody's doorstep, and the difference alone one in a far corner. Run over
the castle and village markers of every shipped Kingmaker map, it picks a central village on
each map that has one (the exact centre on the Grasslands and Battle Arena maps). In a match
only occupied castles count, so the hill can differ from match to match on one map.

---

## How it works

The world update calls the victory check `0x4372a0` when `tick % 50 == 0`:

| VA (RVA) | Before | After |
| --- | --- | --- |
| `0x42096c` (`0x2096c`) | `e8 2f 69 01 00` (call `0x4372a0`) | `e8 <rel32>` to `checkVictory` in `koth.cpp` |

`checkVictory` runs the stock check, then the scoring step if the rule is on and the game mode
is Kingmaker (dword `0x11b8454 == 0` and byte `0x11b846a != 0`, the stock check's own test).
The call is in the simulation, so every client runs the step on the same tick. The other call
of `0x4372a0` (`0x42c2c4`, on load) is left alone.

Install checks the call's target and the first bytes of every function used, and writes
nothing unless all are stock.

### What the step reads

| Thing | Where |
| --- | --- |
| Players | `S2Game` `0x11781d0`, `S2Player*` vector at `+0x8`; slots 1 to 10 |
| A player's castle estate | `S2Player+0xd0`; `+0xd8 >= -1` as in the stock check |
| A player's team | dword table `0x11b8260`, by player slot |
| Estates | pointer table `0xae8bd8`, 1 to 31 |
| Still in the match | `0x419c40` (lord fallen) false, a keep from `0x46af60` on `estate+0x20`, no flag pole: the stock check's own tests |
| A village's flag pole | building type `0x52`, so the vector at `estate+0x544`; castles have none |
| A player's units | 113 vectors, one per unit type, from `estate+0x678`, 16 bytes apart |
| Position | s16 tile x and y at `+0x34`, `+0x36`, of buildings and actors alike |
| Counts at the hill | `actor+0x178 != 0` and type (`class+0x34`) not `0x1d` (ladderman), or type `0x20` (lord); alive |

Unit lists are used rather than the actors linked to the tiles around the flag: after a load, a
standing unit is missing from its tile until it moves.

`VillageFlagPole`'s own update (`0x4849f0`) could not be used for this. It does the same count,
but skips a village nobody owns.

`0x419c40` and `0x46af60` clear handles that no longer resolve. That is harmless on the tick
the stock check does the same, but not at a moment of one client's choosing, so the panel only
shows what the last step found and never looks for itself.

### The area

A unit is on the hill when the middle of its tile is within `KOTH_RADIUS` (6349 units, 1024 to a
tile) of the middle of the flag's tile. That is 121 tiles, as many as the 11x11 square the game
uses for capturing a village, which the first build used too. The square was dropped because a
ring cannot show it: at its corners, units outside the ring would have scored. The capture itself
still uses the square, so the two areas differ by a few tiles at the edges.

### The ring

`kothRing.cpp`, display only. The engine already lays pictures on the ground, for the siege target's
red circle: `GlowWorm::GroundMarkers` (object `0x1152200`), draw function `0x764560`,

```text
thiscall (IDirect3DTexture9 *, float x, float z, float halfSize, float degrees, float u, float v)
```

It drapes a 16x16 grid over the terrain, skips it when out of view, and takes the colour from the
texture alone (`GroundShadows.fx`). `u = v = 0.5` puts the middle of the texture at (x, z), and the
middle of a tile is `tile * 1024 + 512`. The village flag pole covers one tile.

| VA (RVA) | Before | After |
| --- | --- | --- |
| `0x60050c` (`0x20050c`) | `e8 1f e3 12 00` (call `0x72e830`) | `e8 <rel32>` to `clearTexture` in `kothRing.cpp` |

The site is in the world draw, straight after the siege circle. `0x72e830` only unbinds texture 0, so
the ring is drawn first and the stock call follows, as it does for the siege circle. The siege
circle's own call (`0x600502`) is skipped when nothing is targeted, so it could not be used.

The texture is painted in memory when a match has a hill and released when it has none (1.3 MB with
its smaller copies). The ring has its own install check: if it fails, the match rule works without
it. Both read `KOTH_RADIUS`, so the ring cannot drift from the area that scores.

### Winning

The local player's team decides which stock function runs on this client: win `0x435960` or
lose `0x435920`, both thiscall on the scenario manager `0x124570c`. They are what the stock
check does inline, so the end screen comes up as after a normal victory. Neither runs if the
match has already ended for this player (`+0x3a` won, `+0x3b` lost, `+0x3c` ending). Scoring
itself never looks at those three: they differ between clients.

### The score

`KothState` in `kothPlan.h`: target, hill status, the hill's estate and tile, and points per
castle estate. Points belong to players, and every player of the holding team gets the point.
A team's score is the highest among its players still in the match, so it survives one of them
falling.

### The value

It travels beside its bit, like the [rank cap](rank-cap.md#the-value): lobby data `sh2up_koth`
(decimal, display only), and a last field `:k<points>` in the rules line's tag. A line with the
bit and no valid target, or the reverse, is refused.

### Replays and recovery

Replays record and restore it. The rules word holds the bit, and the sidecar section `KOTH`
holds the `KothState` at the checkpoint. Replay keyframes carry it in memory with the other
rules, and a [recovery map](recovery-saves.md) in its header, so a recovered match goes on from
the same score. A stored state that could not have come from the rule is refused, and the rule
is then off.

---

## Multiplayer Compatibility

**Requires all clients, self-enforced.** The option changes no unit or building, but it ends
the match, so a player without it would play on alone. It is only on when the host picks a
target, every lobby member advertises bit `0x10000`, and the rules line commits it on the same
lockstep tick everywhere ([match-rules.md](match-rules.md)). It is off in single player.

---

## Testing

A debug build writes a line per step to `koth_debug.txt` in the game folder: tick, hill, holder
and every castle's points. **Two players' files of the same match must have the same lines.**

1. Two players, 100 points: the panel appears a few seconds into the match, and `I` moves the
   camera to a village near the middle. It takes about 2 minutes of holding to win; one
   player sees the victory screen, the other the defeat screen.
2. The green ring lies on the ground around the flag from the first seconds, at every zoom, also on
   sloping ground, and is gone in the next match without the rule. One unit walked slowly across
   it starts to score as it crosses the line, from any side. Alt-tab and back: still there.
3. Both have troops at the flag: `contested`, and nobody's points move.
4. Peasants or laddermen alone at the flag: no points. A lord: points.
5. 2 against 2: either team-mate scores for both, and both standing there is not contested.
6. Kill the enemy lord before the target: the normal victory.
7. A map without a village (Volcano): the panel says so, goes away, and the match is normal.
8. Somebody without this version in the lobby: the rule reads `unavailable`.
9. Record a match and play it back at 1x and 5x, and skip back and forth: the points at any
   moment are the same as in the match, and it ends the same way.
10. Save a recovery map mid-match and continue it: same hill, same points.
11. The panel does not cover anything of the stock interface at the top left, and does not
    collide with peace time or the replay panel.

### Playtest of 2026-12-28

From `koth_debug.txt` and `lag_probe.txt` of one match, target 300, two teams of one, no other
human player connected:

- The hill was the village at 128,128 (estate 10), and stayed so for all 361 steps.
- Steps ran exactly 50 ticks apart. Nobody held the hill for the first 58; then one team scored
  on every step to 300. The match ended 3 steps later, the stock victory countdown.
- 361 steps took 396 seconds, 1.1 seconds each: with nobody to wait for, the game ran about 46
  updates a second. Matches between several players measure about 37
  ([peace-time.md](peace-time.md)), which makes 1.35.

That build still scored in the square and had no ring. Not covered by this match: two clients
agreeing, the defeat screen, a contested hill, team-mates, and the hill in replays and recovery maps.
