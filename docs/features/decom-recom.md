# Decom/Recom — Match Option

**Status:** Added in v0.10.0. Built 2026-11-29 as a host [match option](match-rules.md);
playtested before the release. No replay test result (test 7 below) is recorded.
**Config**: the host clicks *Decom/Recom* in the [lobby panel](lobby-panel.md)
(`[matchrules] DecomRecom`). Rule bit `0x200`. Only active together with the
[disband peasant fix](../bugs/disband-peasant-duplication.md) (bit `0x2`).
**Affects:** Stronghold 2 Steam v1.5.0 (32-bit, `Stronghold2.exe`)

All addresses below are VAs at ImageBase `0x400000`; the code uses the RVAs.

---

## What it brings back

Before Firefly's patch 1.4.1, a disbanded troop turned into a peasant on the spot and walked
back to the castle. 1.4.1 replaced that: *"Disbanded troops now appear from the player's
hovels. If no hovels are placed, peasants will appear outside the keep."* With this option on,
a disbanded troop again leaves its peasant where it stood, and the peasant walks to the keep.

What changes in play is only *where* the peasant is. A peasant can be recruited the moment
it exists, whether it is at a hovel or still walking home (confirmed by a player,
2026-11-29), so recruiting again ("recom") is as fast as with the stock behaviour. The
difference is that the peasant stands on the battlefield, where the enemy can kill it before
it is recruited again or reaches the keep.

AI players disband through the same function, so the option applies to them as well.

---

## The stock refund (v1.5)

`Soldier::disband` (`0x4f6410`, vtable slot `0x15c` of all 20 troop classes; see the
[disband doc](../bugs/disband-peasant-duplication.md) for the command chain) marks the unit
for removal and then refunds the peasant:

```text
Soldier::disband (0x4f6410)
  state = 3
  player = playerTable[soldier+0x58]                       (0xae8bd8)
  keepRef = 0x46af60(player+0x20, &out)                    first keep in the per-type building lists
  keep = resolveBuilding(0xae5f40, 0x12a3c20, keepRef)     (0x768550, ret 0xc)
  0x48fa20(keep)                                           "a peasant arrives"
    door = 0x48f370(keep)                                  the keep's door, an 8-byte location
    peasant = ActorMgr::create(0xae8728, out, keep+0x58, 0x12, &door)   (0x769dd0, ret 0x10)
    peasant = resolveActor(0xae8728, 0x12b4610, handle)    (0x769360, ret 0xc)
    loop head 0x48fa76: for each of the player's hovels (building type 0x12), picked by 0x46b3a0:
        if reachable(0x2101788, peasant+0x60, &door, hovel->vt[+0x50]())   (0x783f70, ret 0xc)
            0x51f7b0(peasant, hovel, handle)               home hovel, scripts, move into it; done
    no reachable hovel: the peasant stays at the door
```

- **`0x48fa20` is not a disband function.** It is the population-growth spawner. Its other
  callers are the 2000-tick growth timer (`0x41dcc7`, writes `0x7d0` to `player+0x1038`)
  and the routine that tops the campfire up to 24 (`0x445916`). Since 1.4.1 a disband simply
  triggers one more normal peasant arrival. It must therefore never be patched itself.
- **The pre-1.4.1 code is gone, not disabled.** The type-`0x12` spawn at `0x48fa47` is the
  only one in the exe. Nothing spawns a peasant at another actor's position, and no dead
  branch or stub call is left over.
- **Peasant is actor type `0x12`, hovel is building type `0x12`.** Unit and building types
  are separate id spaces (see the CLAUDE.md note on type ids), which is why both pushes read
  `6a 12`.
- **Locations are 8 bytes**, the same form as the "no tile" sentinel at `0x10794d0`. An
  actor's own location is at **`+0x30`**. Buildings use `+0x30` the same way (`0x48f370`
  starts from it), and the stock code already creates actors at another actor's `+0x30` at
  `0x50438e`, `0x510c96` and `0x523242`, all in the shape
  `create(out, this+0x58, type, &this+0x30)`.
- **Building vtable `+0x50` is the entrance**: `0x468870`, `lea eax,[ecx+0x68]; ret 8`,
  shared by `Hovel` and `Keep`, `Keep1`..`Keep4` (resolved by RTTI).
- **The reachability test** `0x783f70(mover, &from, &to)` maps both locations to region ids
  through the word table at `0x2101c6c` (index `(lo >> 8) + ((lo & 0xff) << 16)`) and
  returns 1 at once when they match, otherwise it searches the region graph. `mover` is
  `&peasant+0x60`.

---

## The patch

**Site:** VA `0x4f6423` (RVA `0xf6423`) in `Soldier::disband`, right after the state write.
`ecx` is still the soldier there; it is overwritten at `0x4f6436`, which is why the hook
cannot sit on the `call 0x48fa20` at `0x4f6463`, where only the keep is left.

| | Bytes | Instructions |
| --- | --- | --- |
| Before | `8b 41 58 83 f8 20` | `mov eax,[ecx+0x58]` / `cmp eax,0x20` |
| After | `e9 <rel32> 90` | `jmp decomDisbandHook` / `nop` |

The stub pushes `ecx`, calls `decomDisband(soldier)` (cdecl) and jumps to the stock
epilogue `0x4f6468` (`mov esp,ebp / pop ebp / ret`). `Soldier::disband` saves no
callee-saved register, so the C call preserving `ebx`/`esi`/`edi` is all the epilogue needs.

`decomDisband` repeats the stock lookup of the keep (the same two calls and globals), then:

1. Copies the soldier's location `+0x30`. If it is the "no tile" sentinel, it calls the stock
   `0x48fa20(keep)` and stops: the sentinel would index past the region table in step 4.
2. Gets the keep's door from `0x48f370`, exactly as the stock arrival does.
3. Creates a peasant (type `0x12`, owner `keep+0x58`) at the soldier's location and resolves
   it, returning when either fails, as the stock code does.
4. **Reachable from there to the keep's door?** (`0x783f70` with the new peasant's own
   `+0x60`.) Then it is done: the peasant walks home on its own (confirmed by a player).
5. **Otherwise the stock hovel loop takes over.** `decomHovelLoop` builds the frame
   `0x48fa20` has at its loop head (`push ebp / mov ebp,esp / sub esp,0x30`, then
   `ebx`/`esi`/`edi`; `esi` = keep, `[ebp-0x20]` = the peasant, `[ebp-0x18]` = the door) and
   jumps to `0x48fa76`. The loop tests each hovel for reachability **from the keep's door**,
   as stock does, and `0x51f7b0` moves the peasant into the first one that passes. The loop
   returns through the stock epilogue (a plain `ret`), so the caller pops the arguments.

The peasant is created at the soldier's location before the test, rather than tested first,
because the test needs the peasant's own `+0x60`: a soldier's might describe different
movement rules.

### Install checks

`installDecomRecom` checks 23 anchors and writes nothing unless all hold: the site and
epilogue bytes; the eight calls of the stock refund and the hovel loop (by rebuilt `rel32`
target); five frame and argument spans (`55 8b ec 83 ec 30 53 56 57` at `0x48fa20`,
the loop head, the `[ebp-0x20]`/`[ebp-0x18]` argument setup at `0x48fb28` and `0x48fb58`,
the epilogue at `0x48fb62`); `push 0x12`; and every absolute operand the hook uses (player
table, the building and actor managers, both class ids, the region map, the no-tile
sentinel), each compared with the **rebuilt** address at the stock instruction that uses it,
never with disk bytes. No branch targets `0x4f6424`–`0x4f6428`.

### With the disband peasant fix

The fix rewrites `0x4f6419`–`0x4f641b` so that a unit already at state 3 or 4 jumps to the
epilogue at `0x4f6468`. That jump skips this site, so a repeated disband still yields one
peasant. The sites do not overlap. `matchRules.cpp` clears bit `0x200` in `setActive` when
bit `0x2` is not in the committed word: without the guard, a rapid-clicked disband would
leave one peasant on the field per click. Every build that has bit `0x200` also has the fix,
so in practice this never bites. The clearing runs on the committed word, so it is the same
on every client and in replays.

### x87 state

`ActorGroup::disbandAll` leaves the x87 stack empty at the virtual call (`fstp st(0)` on one
path at `0x598ca7`, `fucompp` on the other). The hook's own code is integer-only. The engine
calls it makes are the ones the stock refund makes from the same point, so their float use is
no different from stock.

---

## Multiplayer Compatibility

**Requires all clients, self-enforced.** Where the peasant appears, which hovel it fills and
whether it survives the walk are simulation state. A client with the option on would place it
on the field while an unpatched client puts it in a hovel, and the two desync. The rule is a
host option, so it is only on when:

- the host switches it on,
- every lobby member advertises bit `0x200` (and the disband fix's `0x2`), and
- the rules chat line commits it on the same lockstep tick everywhere
  ([match-rules.md](match-rules.md)).

It is off in single player, like every option. Every input is simulation state (the
soldier's location, the keep, the region map), so all clients compute the same result.
Replays record and restore it with the other rule bits: it has no value, so the bit is all
the sidecar needs.

---

## Known limits

- **Cut off from the keep, and no hovel reachable from the keep's door:** the peasant stays
  where it was created. The stock code leaves it at the keep's door in that case, but there is
  no engine primitive to move a peasant to a location (`0x51f7b0` only moves it into a hovel).
  The peasant still counts and can be recruited. It needs both a soldier on an island, a
  cut-off wall section or the like, *and* no reachable hovel at all.
- **The region map is rebuilt by a load** (the known replay keyframe gap,
  [replay-seeking.md](replay-seeking.md)). The stock arrival already reads it, so this option
  adds no new dependency on it, only more reads.

---

## Testing

The host can run tests 1–4 alone: a Steam lobby with only the host, with
[MP AI](mp-ai-enable.md) players as opponents.

1. **Rule on, field disband.** Disband a group of 10 troops in the middle of the map: 10
   peasants appear where they stood and walk to the keep. They can be recruited again at
   once.
2. **Rapid clicks.** Select a group and click Disband repeatedly: exactly one peasant per unit
   (the disband fix still holds).
3. **No path.** Disband troops on a wall section with no stairs, or on ground cut off from the
   keep: each peasant appears in a hovel (stock behaviour). With no hovels, it stays where it
   was.
4. **Rule off.** Repeat test 1: peasants appear at the hovels (stock behaviour). In a dump, the
   byte at base+`0xf6423` is `0xe9` while the rule is on and `0x8b` when it is off.
5. **Two patched clients, rule on.** Mass disbands on both sides during a fight, once as host
   and once joining: no "Out of sync".
6. **Unpatched player in the lobby.** The rule shows as unavailable and no rules line includes
   it.
7. **Replay** (test 6 in [match-rules.md](match-rules.md)). Record a match with the rule on and
   one with it off, each with field disbands. Play each back at 1x and at 5x: the outcome
   matches, and the peasants appear where they did in the match.
