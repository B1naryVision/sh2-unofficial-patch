# Troops on Siege Towers (investigation)

**Status:** investigation, done. The feature built from it is
[tower-riders.md](tower-riders.md) (match rule `RULE_TOWER_RIDERS`). The debug-build probe
below is kept for diagnosing rider behaviour.

Roadmap request: let units stand on top of a siege tower without it being
docked against a wall, e.g. archers shooting from the top.

Addresses are VAs at ImageBase `0x400000`.

## Why units cannot stand on a tower today

An undocked tower has no walkable top. Elevated ground is a two-layer tile map
(type words at `0x1ce107c`, indexed `(layer << 16) + tile`; elevated corner
heights at `0x1d81330`), and the tower deck only exists after docking. Script 3
in the tower's `handleMessage` (small `0x585fa0`, large `0x588360`) creates it:

- the 3x3 footprint's ground type becomes 1 and its elevated type 5, at ground
  height + 3328 (`0x99e83c`);
- three bridge tiles ahead are laid the same way;
- a `GlowWorm::Teleport` at `tower+0x360` links the back-centre ground tile to
  the deck (the tower's stairs);
- `+0x341` (docked) is set, after which the tower's `moveTo` refuses.

Three places require a wall: the clan helper `0x598470` (the click must be on a
wall top), the dock order (slot 105) and the arrival check, all through the probe
in slot 140, which the AI's siege planning (`0x5a8ef0`, `0x5b7db0`) also calls.

Building a deck without a wall is possible, but it leaves the bridge hanging in
the air, the tower can never move again, and a destroyed tower's deck becomes an
island (the stock destroy `0x585e90` resets only the ground-layer types).

## How Stronghold Legends does it: riders

Legends (same engine) does not use the deck at all. Troops ride the tower:

- `EnterSiegeTowerChore` (vtable `0x9f500c`, execute `0x609620`) → clan
  `0x5a67b0` → unit `0x5147d0`, which stores the tower handle and pushes Soldier
  script `0x7e2`.
- Script `0x7e2` walks to the tower, then calls the attach routine `0x5024b0`:
  rider flag, carrier handle, an offset on the deck in the tower's own frame
  (x in [-768, 768], z in [-512, 1024], y 5090, drawn from the game's random
  iterator), and the yaw relative to the tower.
- S2Actor slot 17 slaves the rider's position to the carrier every tick. A
  tower holds at most 25 riders (`0x564f60`).

## What SH2 already has

The passive half of the rider mechanism is in SH2, at S2Actor offsets 0x14
above Legends':

| Field | SH2 | Legends |
| --- | --- | --- |
| rider flag (byte) | `+0x24b` | `+0x237` |
| offset in carrier frame (3 floats) | `+0x24c` | `+0x238` |
| yaw relative to carrier | `+0x258` | `+0x244` |
| carrier `Actor*` / handle id | `+0x25c` / `+0x260` | `+0x248` / `+0x24c` |

- Slot 17 (`0x4e5c70`): carrier position + offset rotated by the carrier's yaw
  (`Vector3D::roty`), then `setPosition` (`0x789080`).
- Slot 22 (`0x4e5db0`): the render copy, `+0x13c..+0x144`, and render yaw
  `+0x148` = carrier yaw + `+0x258`, mod 360.
- Slot 2 (`0x4e84a0`): the serializer saves all of these fields.
- Slot 19 (`0x4ec740`): clears the flag when the carrier no longer resolves.

Nothing in SH2 sets the flag: every other write of these fields is a
constructor zeroing them. The attach, the command and the walk-to-tower script
are what Legends added.

## The probe (debug builds only)

The probe was removed once the feature shipped; restore `src/patches/riderProbe.cpp`
and `.h` from commit `1196e8f` (plus their `Makefile` and `registry.cpp` lines) to use
it again. It was active only in `make debug`, single player, in a match. It reproduces the Legends attach and nothing else, so it shows whether
SH2's dormant follow code carries a unit, before any work on a command or
multiplayer.

| Key | Action |
| --- | --- |
| `Ctrl+Shift+F5` | Attach the selected units to the siege tower in the selection. With no tower selected, the last tower used. Each tower has its own 25 seats; riders on other towers are untouched. |
| `Ctrl+Shift+F6` | Detach the riders of every tower in the selection and every selected rider; with neither selected, every probe rider. Each is set down beside its tower (outside the footprint, on the side of its seat) with a fresh base script. Also gives a base script to any selected unit whose action stack is empty. |
| `Ctrl+Shift+F7` | Log the selection (with each unit's top action), the riders and their towers now. |

The selection is read from `S2ActorHandler+0xc`/`+0x10` (see CLAUDE.md); the
selection clan at `+0x1248` stays zero until a command is posted, which is why
the first build saw "0 actors".

Riders take seats on a 5x5 grid, x and z in [-768, 768] in the tower's frame,
at a height from `sh2-unofficial-patch.ini`:

```ini
[riderProbe]
DeckHeightSmall = 3328
DeckHeightLarge = 7000
SeatShiftSmall = 0
SeatShiftLarge = 384
```

3328 is the docked deck height, which puts riders on the bridge platform of
either tower. 7000 puts them on the large tower's top deck (round 2 tuning).
`SeatShift` moves the seat grid toward the tower's front, the bridge side,
which is `+z` in the tower frame: the dock code sets the tower's yaw from its
facing, and facing 0 docks onto the wall at `+z`. Legends biases its seats the
same way (z in [-512, 1024]). The values are read on every attach,
so they can be tuned without restarting: detach, edit, attach again.

The attach runs `clearActions`, then pushes `ScriptAction(0, 0)` with the
unit's default flags (vtable `+0x228`, `0x800000c3` for soldiers), allocated
with the game's own `operator new` (IAT `0x900240`). Then it sets speed 0, the
at-rest byte `+0x137` (Legends does the same), the rider fields and the
position. It does not draw from the game's random iterators.

`rider_probe.txt` next to the exe gets a line per rider every 500 ms, and an
immediate "event:" line whenever a rider's flag, lifecycle state or top action
changes, or it stops resolving. "off-seat" is the rider's position minus where
slot 17 should put it: zero while the tower moves means the follow code runs
every tick.

The probe changes the simulation on one client only, which is why it refuses
anything but single player.

## Test plan

1. Build a siege tower in a Kingmaker match. Select it together with a few
   archers (or select the tower, attach nothing, then select archers). Press
   `Ctrl+Shift+F5`. A beep confirms the attach; a low beep means refused (see
   the log).
2. Do the archers appear on top? If they float or sink into the model, adjust
   the deck height (detach, edit, attach).
3. Move the tower. Do they move with it, and does "off-seat" stay near zero?
4. Bring enemies in range. Do archers shoot from the tower? Do enemies shoot
   back at them, and do the hits land?
5. Give a rider a move order. What happens?
6. Kill a rider, then destroy the tower with riders on it. Note what happens to
   the units and the log's "event:" lines.
7. Dock the tower at a wall with riders on it.
8. Save and reload with riders attached.

Send `rider_probe.txt` and a screenshot of the riders on the tower.

## Results

### Round 1 (2026-11-29), first build

- **Riding works.** Archers attached to a small and a large tower stay on them
  while the towers move; "off-seat" was exactly 0 in about 8,500 samples, so
  slot 17 re-seats riders every tick. Rotation by the tower's yaw is right.
- **At 3328 riders stand on the bridge platform** of both towers. For the large
  tower the tester would rather have them on the top deck: higher means more
  range for archers.
- **Riders were inert.** Every sample showed an empty action stack. The first
  build's `clearActions` left nothing to run, so riders could not shoot or take
  orders. An idle archer's stack (from a dump) is `Script(0, step 0)` flags
  `0x800000c3` with `Script(0xbbb, step 1)` flags `0x80000000` on top.
- **Attaching to a second tower kicked the first tower's riders off** (the first
  build tracked one tower and detached on a switch), and those men could not be
  moved: with an empty action stack the input mask has no `0x80` bit, so
  Soldier `moveTo` drops every order.

Fixed in round 2: base script pushed on attach and detach, per-tower seats,
separate deck heights, dismount beside the tower, a repair for stranded units.

### Round 2 (2026-11-29)

- **Riders shoot from the towers.** With `Script(0, 0)` under them, archers
  cycle between idle (`0xbbb`) and Archer script 1 steps 1-3 (the shot), and
  "off-seat" stayed exactly 0 in over 40,000 samples while they fought.
- **Riders keep trying to walk away.** About 900 times: Soldier script `0x7d2`,
  then a `GotoLocation` under an `InterruptAction`, most likely the walk back to
  their formation spot. Slot 17 holds them on their seat, so nothing visible
  happens, but a feature must stop it (Legends' Soldier `moveTo` `0x512710`
  checks the rider flag; read that before porting).
- **Large tower at 6400:** riders are on the top deck but sunk to the waist,
  and the back row hangs past the rear edge with room for a row at the front.
  Round 3 raises it to 7000 and shifts the large tower's seats one row forward.
- **Detach detached every tower's riders**, by design at the time. Round 3
  scopes it to the selection.

### Round 3 (2026-11-29)

- **Large tower placement is right** at `DeckHeightLarge = 7000`,
  `SeatShiftLarge = 384`: riders stand on the top deck, none hang off the back.
  So `+z` in the tower frame is indeed the front.
- **Tower destroyed with riders on it:** the stock code handles it. Within
  ~20 ms of the tower ceasing to resolve, slot 19 (`0x4ec740`) cleared every
  rider's flag; the units landed at ground level under their seats, alive and on
  their idle script (`0xbbb`). The tester saw them thrown off, take damage, with
  a good-looking animation. The log alone cannot say whether the damage came
  from the fall or from the fight around the tower.
- **Docking at a wall with riders on it** looks right to the tester.
- **Scoped detach** works: detaching one tower left the other's riders seated.

Still to test then: a move order given to a rider, a rider killed while seated,
and a save and reload with riders on board (all covered in round 4).

### Round 4 (2026-11-30)

- **A move order to a seated rider does nothing visible**: the rider stays on
  its seat. The tester wants it that way: getting off must be an explicit
  command, never a side effect of moving a selection that holds both the tower
  and its riders.
- **A rider killed on the tower disappears** after the usual short interval,
  like any dead unit.
- **Save and reload with riders on board works**: they stay seated and keep
  shooting. The stock serializer (slot 2) carries the rider fields, as expected.

The probe has answered what it was built for; next is the real feature.

### Multiplayer and replays (2026-11-30)

The finished feature (`patches/towerRiders.cpp`, [tower-riders.md](tower-riders.md))
was played in a two-player match on the release build with the rule on: boarding,
dismounting and fighting from both tower sizes, with no desync. Playback of that
match reproduced it, which is the replay test.

### Ballista hits and melee riders (2026-12-26)

Two bugs a player found in the shipped feature, both fixed by the rider fix
(`RULE_TOWER_RIDER_FIX`, [tower-riders.md](tower-riders.md#the-rider-fix)):

- **A rider hit by a ballista did not fly off.** It stayed on its seat, lying down. A lethal
  hit throws a unit (script `0xbc4`), but the rider branch of slot 17 re-seats the rider every
  tick, so the flight never moved.
- **Melee riders attacked buildings beside the tower.** The building-attack test ignores
  height. The same gap lets a unit left hanging in the air by a Stop order strike buildings,
  a stock bug fixed separately ([stuck-in-air.md](../bugs/stuck-in-air.md)).
