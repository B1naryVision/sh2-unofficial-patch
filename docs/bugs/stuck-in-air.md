# Units Thrown by a Hit Stay in the Air After a Stop Order

**Status:** Fixed in v0.11.0, as an automatic match fix (`src/patches/thrownFlightGuard.cpp`, rule
bit `0x8000`). Built from static analysis of a player's report; playtested by
2026-12-26, and the replay test (test 6 in [match-rules.md](../features/match-rules.md)) worked as
expected.
**Affected version:** Stronghold 2 Steam v1.5.0 (exe timestamp `0x5ea311c0`)
**Patch type:** 13-byte site replaced by a `jmp` to a naked stub, switched per match by
`patches/matchRules.cpp`.

Addresses are VAs at ImageBase `0x400000` unless marked as RVAs.

---

## Symptom

A unit thrown through the air by a ballista bolt or a catapult stone, given a Stop
(Halt) order before it lands, stays in the air for good. It can still attack any
building it can walk to through the air, as long as no wall or other obstacle is in the
way (reported by a player, 2026-12-26).

---

## Root cause

**The throw.** A hit that throws a unit calls `0x4e3fe0` (thiscall `(dirX, dirZ, force)`,
`ret 0xc`, seven callers, among them the projectile code at `0x4d1005`). It requires the
death-pending byte `+0x136`, so only a lethal hit throws: the unit is at health 0 or
below. It stores the direction and force (`+0x218`, `+0x21c`, `+0x220`) and pushes
`ScriptAction(0xbc4, 0)` through `pushInterrupt` (`0x78a0c0`) with flags `0x80000000`.

**The flight.** Script `0xbc4` is the S2Actor thrown script (`handleMessage` `0x4e92c0`,
jump table `0x4ec4b0`; step table `0x4ec6ec`/`0x4ec6d4`):

| Step | Code | What it does |
| --- | --- | --- |
| 0 | `0x4eafd7` | clears `+0x136`, plays animation `0x1d9`, picks a launch from `+0x220` and calls the launch `0x4e3670` (its only caller, at `0x4eb28a`) |
| 1 | `0x4eb29e` | each tick, `0x4e9140` moves the unit along its arc (velocity `+0x230`/`+0x234`, direction `+0x224`/`+0x22c`, time `+0x244`, last position `+0x238`), and `0x4e8aa0` tests the landing; on landing, sounds, fall damage (`0x786a40`), then survive (`0x4ce3e0`, health set to 1) or die |
| 2, 3, 10 | `0x4e98aa`, `0x4eb8c5`, `0x4eb8ec` | getting up, or the death: step 10 sets `+0x136` again |

The launch (`0x4e3670`, `ret 0x20`) sets the flight state `+0x214 = 1`. The landing test
sets it to 2. Script `0xbc4` is the only code that moves a flying unit and the only code
that ends a flight.

**Who keeps it in the air.** S2Actor slot 17 (`0x4e5c70`, the per-tick height update
called for every actor by the actor manager's loop at `0x769ceb`) snaps a unit to the
ground, except when `+0x214 == 1` (the test at `0x4e5c8d`), so that it does not snap a
flying unit down.

**The bug.** Nothing locks the action stack during a flight. The death script does lock
it: `+0x139` is "actions enabled", tested by `clearActions` (`0x789f70`), `pushAction`
(`0x78a020`) and `pushInterrupt`, and the death path clears it after pushing its script
(`0x4e3ef0`). A Stop order clears the stack mid-air and removes script `0xbc4`, so no code
moves the unit or ends its flight, and slot 17 never snaps it down again. Step 0 had
already cleared `+0x136`, so the unit hangs there at health 0 or below with no death
pending. The damage sink (`0x786a40`) treats a unit at health 0 as already dead and
ignores every further hit on it, so it cannot be killed. Its tile still follows its
ground position, and a melee unit's building attack (`Soldier::attackBuilding`,
`0x4f5b70`) asks only whether the building can be reached over the ground from that
tile, never how high the unit is, so it still strikes.

---

## The fix

At `0x4e5c8d` (RVA `0xe5c8d`) the 13 bytes `83 be 14 02 00 00 01 0f 84 05 01 00 00`
(`cmp dword [esi+0x214], 1 / je 0x4e5d9f`) become `e9 <rel32>` plus 8 `nop`s, a jump to
the naked `thrownFlightHook`:

```
cmp  dword [esi+0x214], 1
jne  continue                ; stock: 0x4e5c9a, the remaining snap tests
push esi
call thrownFlightResume
add  esp, 4
jmp  0x4e5d9f                ; stock: return without snapping, as before
continue:
jmp  0x4e5c9a
```

`thrownFlightResume` returns at once unless the unit is active (`+0x20 == 2`), its actions
are enabled (`+0x139`), and no `ScriptAction` (vtable `0x9f47b0`) with id `0xbc4` is
anywhere on its action stack. A unit in that state has lost its flight. It gets
`ScriptAction(0xbc4, 1)` (ctor `0x790440`, allocated with the game's `operator new`, IAT
`0x900240`) pushed through `pushInterrupt` with the throw's own flags `0x80000000`. The
flight then carries on from the state the unit still holds, and lands it the stock way:
fall damage, then it gets up or dies. The Stop order's base script stays underneath, so a
survivor is idle after it gets up.

The site's registers: `esi` is the actor; `eax`, `ecx` and `edx` are dead on both paths
(the continue path loads them before reading them, the skip path returns); the x87 stack
is empty (the function's opening `fldz / fst / fst / fstp` is balanced before the site).
No branch in `0x4e5c70` lands inside the 13 bytes. Install verifies the site, both
targets (`83 be b4 00 00 00 00` and `5e 8b e5 5d c3`) and the prologues of
`pushInterrupt` and the `ScriptAction` ctor before anything is written. The callback is
float-free.

The check runs only while a unit flies (`+0x214 == 1`), and scans one action stack.

Slot 17 is `0x4e5c70` in 103 vtables (every S2Actor class that can be thrown, animals
included). BoatWarrior's own slot 17 (`0x50e4a0`) calls it outside two animation states.
The siege towers use `0x583b10`, which has the same test and is not changed: towers are
never thrown.

---

## Multiplayer Compatibility

**Requires all clients, self-enforced: an automatic match fix.** It changes where a unit
is and whether it dies, so a patched and an unpatched client would diverge. It is rule bit
`0x8000` (`RULE_THROWN_FLIGHT_FIX`). It is offered only when every lobby member advertises
it, committed by the host's rules line on the same lockstep tick everywhere, and always on
in single player. The decision reads only the unit's own saved state. Replays record and
restore it with the other rules.

A unit already stuck in the air in a saved game resumes its flight when the save is loaded
with the fix on.

---

## Investigation notes

- A thrown unit whose script is cleared before step 0 runs (the same tick as the hit)
  never launches: `+0x214` stays 0, and `+0x136` is still set, so the stock death goes
  ahead. Not changed.
- Orders other than Stop may clear a flying unit's stack as well. The fix does not depend
  on which order did it.
- The same mechanism kept tower riders on their seat when a hit threw them; that is the
  rider fix in [tower-riders.md](../features/tower-riders.md).
