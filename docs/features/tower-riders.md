# Troops Ride Siege Towers (match rule)

**Status:** Added in v0.10.0. Rule bit `RULE_TOWER_RIDERS` (`0x400`), host option, also available
in single player from the player's own `[matchrules] TowerRiders` choice. The rider fix (thrown
riders fly off, riders never attack buildings) was added in v0.11.0, an automatic match fix with its own
bit `RULE_TOWER_RIDER_FIX` (`0x4000`); see [The rider fix](#the-rider-fix). Playtested by 2026-12-26.

Foot soldiers can board their own player's siege tower, ride on its deck while it moves,
fight from there, stay on when it docks, and come down only when told to. The investigation
that led here, including the dead end of building a deck without a wall and the Stronghold
Legends comparison, is in [siege-tower-riders.md](siege-tower-riders.md).

Addresses are VAs at ImageBase `0x400000` unless marked as RVAs.

## How it plays

- **Board:** select foot soldiers (the tower may be in the selection too) and right-click one
  of your own siege towers. They walk over and, on arrival, take one of 25 seats on top.
  Too many for the seats: the rest stop beside the tower.
- **Ride:** riders move and turn with the tower, shoot from it, and ignore move orders, so a
  move order to a selection holding the tower and its riders moves only the tower.
- **Dock:** riders stay on when the tower docks against a wall.
- **Dismount:** press the Dismount key (`[hotkeys] DismountTower`, default `U`). With the
  tower selected, all of its riders are set down on the ground behind it, the side away from
  the bridge; with only some of its riders selected, just those.
- **Tower destroyed:** riders fall off where they sat and take damage, by the stock code
  (see "What SH2 already does").
- **Hit by a ballista or a catapult:** a rider the hit throws flies off the tower like any
  thrown unit, lands, and gets up or dies (the rider fix).
- **Buildings:** riders never attack a building; they cannot reach one from the deck (the
  rider fix).

Who can board: every `Soldier` class that walks. That is Archer, ArmedPeasant, Assassin,
AxeThrower, Berserker, BoatWarrior, Crossbowman, Engineer, Knight (only on foot), Ladderman,
Maceman, Monk, Outlaw, Pikeman, Spearman, Swordsman, Thief and WarriorMonk. HorseArcher and
LightCavalry are always mounted and cannot. This follows Stronghold Legends, whose boarding
predicate (vtable `+0x1c8`) returns true for all its foot soldiers and checks a knight's
horse.

## What SH2 already does

S2Actor carries a dormant "rider" mechanism: flag `+0x24b`, an offset in the carrier's
frame `+0x24c..+0x254`, a yaw relative to the carrier `+0x258`, and the carrier handle
`+0x25c/+0x260`. Slot 17 (`0x4e5c70`) moves a rider to carrier position + offset rotated
by the carrier's yaw every tick, slot 22 (`0x4e5db0`) does the same for the render copy,
slot 2 (`0x4e84a0`) saves and loads all of it, and slot 19 (`0x4ec740`) clears the flag
when the carrier stops resolving (which is how a destroyed tower drops its riders). Nothing
in SH2 ever sets the flag; this rule is the missing active half.

## The command: `AttackActorChore` aimed at your own unit

Boarding and dismounting must reach every client on the same tick, so they travel as a stock
lockstep command. `AttackActorChore` (vtable `0x9c6674`, 0x20 bytes, ctor `0x5e33d0`)
serializes the selection clan handle (`+0x8/+0xc`), the selection serial (`+0x10`), the
player byte (`+0x14`) and the target actor handle (`+0x18/+0x1c`). The stock interface never
orders an attack on the player's own unit, so two otherwise impossible commands are free to
carry a new meaning:

| Target | Meaning |
| --- | --- |
| a siege tower owned by the chore's player | board it: every foot soldier in the clan walks to it |
| a seated rider owned by the chore's player | dismount riders of that rider's tower: all of them if the order's selection holds the tower, else the selected ones |

Anything else runs the stock executor unchanged.

### Hook 1: the executor (vtable slot)

`AttackActorChore` slot 2 at VA `0x9c667c` (RVA `0x5c667c`) holds `0x5e3400`. While the rule
is on it holds `attackActorExecute`, which recognises the two targets above and otherwise
calls `0x5e3400`.

**Board** resolves the selection clan the way the stock executor does: by handle
(`0x774e20` on `0x107937c`, class `0x1d41184`), or rebuilt from the serial (`0x774ee0`),
writing `+0x8/+0xc` back, then as a `TroopClan` (class `0x12bee58`). Each eligible member gets
the tower's handle in `+0x260` with the rider flag clear ("pending"), and the member's own
`moveTo` (vtable `+0x98`, `Soldier::moveTo` `0x4f7270`, `(x, z, layer)`, `ret 0xc`) to the
tower's position. If any member was ordered and the chore is the local player's, the clan's
march sound plays (`0x5993d0(clan, true)`, the stock move sound, silenced in replays by
`replayOrderSounds`).

**Dismount** reads the order's selection clan the same way (it is the selection at the moment
the key was pressed, sent with the order). If the clan holds the tower, every rider of the
tower (from the player's unit list) gets off; otherwise only clan members riding that tower;
if no clan resolves, just the target rider. Each is set down with its rider fields cleared,
position 2304 behind the tower in its frame (`setPosition` `0x789080`), and the action stack
reset to a base script with the default flags. The riders are gathered before any is set down.

Pending is stored in `+0x260` with the flag clear because only code that first tests the flag
reads that field (slots 17, 19, 22), and slot 2 saves it, so it survives a save and a replay
keyframe. The save's handle serializer zeroes it if the tower no longer resolves.

### Hook 2: the tower's per-tick update (vtable slots)

Siege engine slot 19 is the per-tick think. For both towers it is `0x586870` (a wrapper
around `SiegeEngine::think` `0x576840`, shared with the ram, catapult and trebuchet), at VA
`0x9c18f0` (small, RVA `0x5c18f0`) and `0x9c1c98` (large, RVA `0x5c1c98`). While the rule is
on both hold `towerThink`, which calls `0x586870` and then seats arrivals.

Seating runs inside the world update on every client, in the tower's own order, and reads
only saved state. It walks the owner's unit list (`player + 0x674`: one vector per unit type,
`0x71` types, 8-byte `{Actor*, handle}` entries, the same container the getter `0x4ed770`
reads; player table `0xae8bd8`, owner `actor+0x58`). Seats taken are the riders of this
tower, by their offset. For each pending unit of this tower:

- dead: pending cleared;
- more than 1792 from the tower on the ground plane: pending kept only while some
  `GotoLocation` (vtable `0x9f4738`, target `+0x24/+0x28`) on its action stack still heads
  within 3072 of the tower, so a unit given another order on the way drops out instead of
  boarding later by chance;
- within 1792: seated in the lowest free seat, or pending cleared when all 25 are taken.

**Seating** clears the action stack (`0x789f70`) and pushes `ScriptAction(0, 0)` (`0x790440`,
allocated with the game's `operator new`, IAT `0x900240`) with the unit's default flags
(vtable `+0x228`) minus `0x80`, "accepts a move". `Soldier::moveTo` tests that bit first and
returns, so riders refuse every move order without any further hook. Then speed 0, the
at-rest byte `+0x137`, the rider fields and the position, as Legends' attach routine
(`0x5024b0`) does.

Seats are a 5 x 5 grid, x and z in [-768, 768] in the tower's frame. Deck heights and seat
shifts were tuned by eye in the debug probe:

| Tower | Height | Seat shift toward the front (`+z`) |
| --- | --- | --- |
| `SiegeTowerSmall` | 3328 (the docked deck height, `0x99e83c`) | 0 |
| `SiegeTowerLarge` | 7000 (the top deck) | 384 |

The tower's front, the bridge side, is `+z` in its frame: the dock code sets the yaw from the
facing, and facing 0 docks onto the wall at `+z`.

### Hook 3: the right-click (call site)

The troop-order dispatcher (`0x631320`, `SubPanelTroops`) asks the actor handler whether the
selection can attack the clicked actor: `call 0x4f0a20` at VA `0x63151e` (RVA `0x23151e`),
preceded by `mov ecx, <S2ActorHandler>`. That predicate has exactly this one caller. With 1
the dispatcher takes its attack path and posts `AttackActorChore` through the poster
`0x4f38a0`; with 0 it moves to the clicked unit. While the rule is on the call goes to
`canAttack`, which returns the stock answer, except 1 when the clicked actor is the local
player's built, standing siege tower and the selection holds at least one unit that can
board. The site is interface only and changes nothing on other clients.

The attack poster's call site (`0x6316a1`) belongs to `attackVoices.cpp`. It still calls the
stock poster; for a target owned by the ordering player it now plays the unit's move line
instead of an attack line.

### Hook 5: the target picker must return your own tower (call site)

Hooks 3 and 4 only see what the dispatcher's target picker (`0x4f19f0`, one caller: the
dispatcher at `0x6313f2`) returns, and the picker never returns the player's own units. It
walks the candidate list on the actor handler (`+0x1268`) and drops any candidate for which
`0x421a30(owner, localSlot)` on `S2Game` is false. That test returns false at once when the
two players are the same (`0x421a3d`). So in the first build, clicks and hovers on an own
tower were plain clicks on the ground: no ladder, no boarding. The test is called at VA
`0x4f1b4b` (RVA `0xf1b4b`), after `mov ecx, <S2Game>`, with the candidate in `esi`. While
the rule is on it goes to the naked `towerRidersPickRelation`, which answers true for the
local player's boardable siege tower (the same test as hooks 3 and 4) and otherwise jumps to
`0x421a30` with the stack untouched. Everything after it in the picker is stock: the
visible byte `+0x28`, the "can be targeted" virtual `+0x134` (`0x4e3e30`: alive, mask bit
`0x01`) and the ray hit `+0xf0`.

### Hook 4: the ladder cursor while hovering (call site)

The dispatcher also runs every frame for the mouse position (its caller at `0x63251f` passes
0 as the third argument): it sets the cursor index and posts nothing. On its attack branch it
writes 1 (attack) to `MouseCursors+4` (VA `0xa892ac`, the cursor drawn; `MouseCursors` at
`0xa892a8`) and then calls `0x4f0af0` at VA `0x6316d9` (RVA `0x2316d9`), whose one job is to
flag selected units that cannot engage the target (`+0x2a9`). That is its only caller. While
the rule is on the call goes to `hoverTarget`: for a tower the selection can board, it writes
4 (the ladder, `texture/ui/cursor_ladder`, the cursor laddermen use over walls) and skips the
flagging; otherwise it tail-calls `0x4f0af0`. The cursor indices follow the loader at
`0x40c390`: 0 normal, 1 attack, 2 delete, 3 fill moat, 4 ladder, 5 light pitch, 6 loading.

### The Dismount hotkey

A frame-tick poll (`[hotkeys] DismountTower`, default `U`). The first default was `D`, which
`GameScreen::onKeyDown` does not use, but the camera polls W/A/S/D for panning, so panning
right set the riders down. The stock keys in a match are the digits, B, C, G, J to P, R, T, V, X
and Z (key switches at `0x5f2510`), W/A/S/D (pan, `0x5fef1b`) and Q/E (rotate, `0x5f846b`);
`H` and `F` are the patch's own. That leaves I, U and Y.
The key is ignored while the chat box is open (`chatOpen`, `src/core/chatCommand.cpp`). For each own tower in the selection, and each tower carrying a selected rider, it
posts one `AttackActorChore` through the stock poster `0x4f38a0`, aimed at a selected rider
of that tower when there is one and otherwise at any of its riders. The poster sends the
selection first, so the executor sees exactly what was selected. It does nothing while the
rule is off.

## The rider fix

Two bugs of the first build, both fixed under one automatic match fix, `RULE_TOWER_RIDER_FIX`
(`0x4000`, `installTowerRiderFix` / `towerRiderFixSetEnabled` in `towerRiders.cpp`). It is a bit of
its own because it changes how riders simulate: a 0.10.0 player still advertises `0x400` alone,
so a mixed lobby agrees on `0x400` without `0x4000` and both clients run the first build's riders,
and old replays replay without it. It acts on riders only (rider flag `+0x24b` set), so with the
option off it changes nothing.

### A thrown rider stayed on the deck, lying down

A lethal ballista or catapult hit throws the unit: script `0xbc4` launches it from where it
stands and flies it each tick until it lands (see [stuck-in-air.md](../bugs/stuck-in-air.md) for
the script). For a rider, slot 17 (`0x4e5c70`) puts it back on its seat every tick, so the flight
never got anywhere and the unit stayed on the deck in the thrown pose.

The launch `0x4e3670` has one caller, `call` at VA `0x4eb28a` (RVA `0xeb28a`) in step 0. While the
fix is on that call goes to the naked `towerRidersLaunchHook`, which calls `towerRidersThrown`
with the unit and then jumps to `0x4e3670` with the stack untouched (8 arguments, `ret 0x20`).
For a rider, `towerRidersThrown` clears the rider flag and the carrier handle (`+0x25c/+0x260`),
so the flight, landing and fall damage are all stock. The launch's own arguments were taken from
the unit's position, its seat, so it flies off from the deck height.

A thrown unit can survive the landing (`0x4ce3e0`). Seating took the "accepts a move" bit off the
rider's base script, which would leave a survivor refusing every order, so every
`ScriptAction` id 0 on the unit's stack whose flags are the default (vtable `+0x228`) minus `0x80`
gets the default back, and the cached mask `+0x16c` is reset to `-1`.

### Melee riders struck buildings they could not reach

vtable `+0x170` answers "can this unit attack this building?" (thiscall `(allowed, building,
handle)`, `ret 0xc`). For most classes it is `0x4e5230`, which returns `allowed` unchanged: no
range, no height. It is asked by the clan's building attack (`0x59a330`, before calling
`attackBuilding`), by the order and cursor code on `S2ActorHandler`, and first of all by
`Soldier::attackBuilding` (`0x4f5b70`, slot `+0x1a0`), which then tests only whether the building
can be reached over the ground from the unit's tile. A rider's tile is the ground under the
tower, so melee riders attacked any building beside it. `attackBuilding` also clears the action
stack and pushes a base script with the default flags, so a rider ordered to attack a building
lost its order refusal as well.

While the fix is on, `+0x170` in the vtable of every boardable class holds `riderCanAttackBuilding`,
which answers no for a rider and otherwise calls the class's stock function with the same
arguments. Stock values at install, by census of the 18 classes:

| Value | Classes |
| --- | --- |
| `0x4e5230` (returns `allowed`) | ArmedPeasant, Assassin, Berserker, BoatWarrior, Knight, Ladderman, Maceman, Monk, Pikeman, Spearman, Swordsman, WarriorMonk |
| `0x575ba0` (always yes) | Outlaw |
| `0x511a80` (only a building of class type `0x10`) | Thief |
| `0x4fda80` (always no) | Archer, AxeThrower, Crossbowman, Engineer: left alone |

Install refuses the fix if any slot holds anything else.

Melee riders still take attack orders on units: the stock walk to the target is held on the seat
by slot 17, so they do not reach a unit on the ground. Not changed.

## Install and switching

`installTowerRiders` writes nothing. It verifies all six sites and the prologue of every
engine function the rule calls, all or nothing, and the rule is then offered. The three slot
values are rebuilt from the base (vtables hold relocated pointers); the call site's
`mov ecx` operand is rebuilt too. `towerRidersSetEnabled`, called by `matchRules.cpp` on the
game thread, writes or restores all six.

| Site (RVA) | Stock | While on |
| --- | --- | --- |
| `0x5c667c` | `base+0x1e3400` | `attackActorExecute` |
| `0x5c18f0` | `base+0x186870` | `towerThink` |
| `0x5c1c98` | `base+0x186870` | `towerThink` |
| `0x23151e` | `e8` to `base+0xf0a20` | `e8` to `canAttack` |
| `0x2316d9` | `e8` to `base+0xf0af0` | `e8` to `hoverTarget` |
| `0xf1b4b` | `e8` to `base+0x21a30` | `e8` to `towerRidersPickRelation` |

The rider fix switches separately, through `towerRiderFixSetEnabled`:

| Site (RVA) | Stock | While on |
| --- | --- | --- |
| `0xeb28a` | `e8` to `base+0xe3670` | `e8` to `towerRidersLaunchHook` |
| vtable `+0x170` of the 14 classes above | as in the census | `riderCanAttackBuilding` |

## Multiplayer compatibility

**Requires all clients, self-enforced (host option).** It changes where units stand, what
they do and which orders they accept. It is only offered when every lobby member advertises
`0x400` and is committed by the rules line like every match rule. Each decision is made in a
lockstep command's executor or a tower's per-tick update from saved state only, so every
client makes it identically. The right-click hook and the hotkey only decide which stock
command to post.

**Replays record and restore it**: the rules word is in the replay header, the board and
dismount orders are ordinary recorded commands, and all rider and pending state is in the
save. The replay test (test 6 in [match-rules.md](match-rules.md)) passed on 2026-11-30.

The rider fix requires all clients too, self-enforced, as an automatic match fix: on whenever
every player advertises `0x4000`, always on in single player. Both of its decisions read only the
unit's own saved state, inside the unit's own script or an order's execution. Replays record and
restore it with the other rules; its replay test worked as expected (by 2026-12-26).

## Range from height

Ranged reach is ballistic, so riders on a higher deck outrange the ground. `canEngage`
(vtable `+0x180`, `0x4e59f0`) asks the class's range virtual (`+0x154`: Archer `0x5129c0`,
Crossbowman `0x4fd9b0`, HorseArcher `0x50c830`), then line of sight (`0x5ced70`, from eye to
eye). The range virtual builds the shooter's point (its position, `+0x3c` raised by 768 for
archers, 896 for crossbowmen) and the target's (its position raised by class `+0x1d0`, or
half of `+0xb4`) and calls `0x4ce540`. That calls the launch-angle solver `0x78f320` with a
fixed speed (450, or 360 for flag `0x80000002`, the crossbowman) and gravity 9.812, and the
target counts as in range when `v^4/(g^2 d^2) - 2 v^2 dy/(g d^2) - 1 >= 0` (d horizontal,
dy target minus shooter). The axe thrower uses another routine (flag `0x8000000f`), not
followed. A rider's `+0x3c` is its deck height, so the bonus applies to riders.

Maximum reach `(v/g) sqrt(v^2 + 2 g h)` for a shooter `h` above the target (eye offsets
ignored; a tile is 1024 units; wall walk taken as 3328, the docked deck height):

| Shooter | Archer | Crossbowman |
| --- | --- | --- |
| level with the target | 20.2 tiles | 12.9 tiles |
| small tower deck (3328) | 23.2 (+15%) | 15.8 (+23%) |
| large tower deck (7000) | 26.1 (+30%) | 18.5 (+44%) |
| vs a wall walk, from the ground | 16.6 (-18%) | 9.1 (-30%) |
| vs a wall walk, from the small deck | 20.2 (+0%) | 12.9 (+0%) |
| vs a wall walk, from the large deck | 23.5 (+16%) | 16.1 (+25%) |

Both towers have 10,000 health; the small one costs 150 gold, moves at 1.5x (class `+0x3c`)
and needs rank 5, the large one 250 gold, 1.0x and rank 6 (build check `0x418940`: rank in
class `+0xbc`, gold in the table at `0xa8d9d8`, halved for AI players).

## Known limits

- Riders keep trying to walk back to their formation spot (Soldier script `0x7d2`, a
  `GotoLocation` under an `InterruptAction`); slot 17 holds them on their seat, so nothing is
  visible. Legends' `Soldier::moveTo` (`0x512710`) consults the rider flag; reading it may
  show how Firefly stopped it.
- Units walk to the tower's position at the time of the order. If the tower drives away
  before they arrive, they drop out of boarding when their walk ends.
- A unit that cannot take a move order at that moment (mid-climb, mid-attack animation) is
  left pending without a walk and drops out at the next tower tick.
- AI players never board.

## Test plan

1. Single player, `[matchrules] TowerRiders=1`: hovering your tower with archers selected
   shows the ladder cursor (a cavalry-only selection does not); right-click it.
   They walk over and climb on; the 26th archer onward stops beside it.
2. Riders shoot from both tower sizes; a move order with tower and riders selected moves only
   the tower.
3. `U` with the tower selected: all of its riders come down behind it and take orders again.
   `U` with only some riders selected: just those come down. Another tower's riders stay on.
4. Give a boarding unit another order on the way: it must not board later.
5. Destroy a loaded tower; dock a loaded tower; save and reload with riders and with units
   still walking to board.
6. A multiplayer match with the rule on: both players board and dismount; no desync.
7. The replay test (test 6 in [match-rules.md](match-rules.md)) with riders on and off.

All seven passed on 2026-11-30: 1 to 5 in single player, 6 in a two-player match on
the release build with no desync, 7 in playback of that match.

For the rider fix (playtested by 2026-12-26; results were not recorded step by step):

8. Put riders on a tower and fire ballistae or catapults at them. A thrown rider flies off and
   lands beside the tower; a survivor gets up and takes move orders.
9. Board melee units onto a tower next to an enemy building. They do not attack it, by order
   or on their own, and the cursor over the building shows no attack with only riders selected.
   After an attack order on the building, `U` still sets them down and a move order on the
   tower still moves only the tower.
10. A multiplayer match with a 0.10.0 player and the option on: the panel shows the rider fix
    unavailable, riders behave as in 0.10.0, no desync.
11. The replay test with the fix on.
