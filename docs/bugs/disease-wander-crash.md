# Diseased Units Near the Top of the Map Crash the Game

**Status:** Fixed in v0.10.0, as an automatic match fix (`src/patches/diseaseWanderGuard.cpp`).
Root cause established by static analysis of the WER report's fault offset. The crash
is very hard to reproduce, so the fix has not been tested against it directly; it has caused no
problems in play. The replay test (test 6 in [match-rules.md](../features/match-rules.md)) has not
been run.
**Affected version:** Stronghold 2 Steam v1.5.0 (exe timestamp `0x5ea311c0`)
**Patch type:** 6-byte detour into a 32-byte cave, switched per match by
`patches/matchRules.cpp`.

---

## Symptom

The game closes to the desktop with no message. Reported by a player (2026-11-29), with
no description of what was happening at the time. Event log:

```
Faulting application name: Stronghold2.exe, version: 1.5.0.0, time stamp: 0x5ea311c0
Faulting module name: Stronghold2.exe, version: 1.5.0.0, time stamp: 0x5ea311c0
Exception code: 0xc0000005
Fault offset: 0x000eaf1a
```

---

## Root cause

Fault offset `0xeaf1a` is VA `0x4eaf1a`, in `S2Actor::handleMessage` (`0x4e92c0`, jump
table `0x4ec4b0`), step 0 of script `0xbc1`:

```
4eaf1a: cmp byte [ecx*2 + 0x1ce107c], 0     ; per-(layer, tile) ground type   <-- fault
```

`0x1ce107c` is the word table indexed `(layer << 16) + tile` that the elevated-terrain
code also uses (see `CLAUDE.md`, "Elevated Terrain").

**Who runs script `0xbc1`:** its only creator is `Disease` vtable slot 9 (`0x4d1d70`,
the plague cloud's per-tick think), at VA `0x4d20f4`. For every actor in range of the
cloud it sets `+0x1d8 = 200` and picks one of ten reactions from the game's random
iterator; one of them pushes `0xbc1` as an interrupt. The script turns the unit into a
cough (sound `0x1d7` or `0xdf`) and a stagger to a random spot nearby.

**Step 0** (`0x4eadea`):

1. If the unit's own tile has a non-zero ground type, it skips the search and plays the
   fallback animation (`0x1c0`, `0x4eae3c`).
2. Otherwise it searches: starting each time from the unit's tile (`[ebp-0x60]`), it draws
   `rand % 11 - 5` for x and y (iterator 0, `0xae8bcc+0x40078`) and applies them with
   `0x411670`. That helper is thiscall on an 8-byte tile `{packed, x word, y word}`
   (`[ebp-0x54]`, x at `[ebp-0x50]`, y at `[ebp-0x4e]`). It adds to the words and repacks
   `((y << 8) + x) << 8 | layer` from the signed values, with no range check.
3. After more than five draws (`[ebp-0x6c]`, `0x4eaf01`) it gives up and plays the
   fallback. Otherwise it indexes the table with `packed >> 8` (a logical shift,
   `0x4eaf12`) plus the layer, and draws again if the ground type is non-zero.
4. On a zero it sends the unit walking to world `(x << 10, y << 10)` (`0x790ae0`, pushed
   at `0x4eafa1`).

**The bug:** a unit within five tiles of the top edge (`y < 5`) can draw a negative y.
Then `(y << 8) + x` is negative and the logical shift makes the index about `0xfffb00`
to `0xffffff`. The read lands near exe base + `0x38e0000`, about 17 MB past the end of
the image (`SizeOfImage` `0x27e0000`). Where nothing is mapped there, it is this crash.
Where something is, the garbage decides whether the unit walks off the map.

The other edges do not fault but are still wrong:

- **Left and right:** x outside 0–255 wraps into the neighbouring row, so the test reads
  the wrong tile. On a zero the unit walks to a negative or beyond-the-edge world x,
  because step 4 uses the raw words.
- **Bottom:** y above 255 indexes the elevated layer's half of the table.

### Why it is rare

It needs a disease cloud within five tiles of the map's top edge, a unit in it standing
on ground type 0, the 1-in-10 roll for this reaction, and a negative y draw that lands
where nothing is mapped (which changes with ASLR every launch, as with the
[outlaw moat crash](outlaw-moat-crash.md)).

---

## The fix

Before the table index is built, a candidate whose x or y word is outside 0–255 goes
down the stock "tile taken" path, so it is drawn again and counts towards the five-try
limit. A unit at the edge therefore staggers to a spot on the map, or plays the stock
fallback when every draw falls off it.

| Address (VA) | RVA | Before | After |
| --- | --- | --- | --- |
| `0x4eaf0a` | `0xeaf0a` | `8b 45 ac 0f b6 d0` (`mov eax,[ebp-0x54]` / `movzx edx,al`) | `e9 <cave> 90` |

The cave (`VirtualAlloc`, 32 bytes):

```
cmp  word [ebp-0x50], 0x100    ; x, unsigned: negative is out too
jae  off_map
cmp  word [ebp-0x4e], 0x100    ; y
jae  off_map
mov  eax, [ebp-0x54]           ; the two instructions the jump replaced
movzx edx, al
jmp  base+0xeaf10              ; stock: build the index, read the table
off_map:
jmp  base+0xeae80              ; stock: reload the unit's tile, draw again
```

Both replaced instructions only read memory and write `eax`/`edx`, which the retry target
reloads (`mov eax,[ebp-0x60]` / `mov ecx,[ebp-0x5c]`, then `edx` from the iterator). The
flags are dead at the site and recomputed on both paths. No x87 work is touched. Install
verifies the site (`8b 45 ac 0f b6 d0`), the resume (`8b c8 c1 e9 08`), the retry target
(`8b 45 a0 8b 4d a4`) and the lookup opcode at `0x4eaf1a` (`80 3c 4d`, operand skipped as
it is base-relocated) before anything is written. No branch in `handleMessage`
(`0x4e92c0`–`0x4ec4b0`) lands inside the six bytes, and none of the 20 jump-table targets
do either.

Checking the words rather than the combined index also catches the left, right and
bottom cases, which a `< 0x20000` index test would let through.

---

## Multiplayer Compatibility

**Requires all clients, self-enforced: an automatic match fix.** The script draws from
the game's random iterator, so every client runs the same draws. In the stock game a
non-crashing run at the top edge reads garbage that differs per client, and at the
other edges walks the unit off the map. The fix replaces both with a new draw, which is
a change to simulation state, so a patched and an unpatched client would diverge.
It is rule bit `0x800` (`RULE_DISEASE_WANDER_FIX`). It is offered only when every lobby
member advertises it, committed by the host's rules line on the same lockstep tick
everywhere, and always on in single player. In a lobby where someone lacks it, the match
keeps the stock behaviour and the crash. Replays record and restore it with the other
rules.

It is not unconditional, because the stock game does not always crash here (and at three
of the four edges never does), so a recording without the fix can exist.

---

## Investigation notes

- A second WER report from the same week (`MSVCR100.dll`, fault offset `0x7d0ac`, on
  v0.9.0 or older) is unrelated. That offset is in `_output_l`, the `printf` core, in the
  narrow `%s` case's length scan: some caller passed a bad string pointer. The patch DLL
  imports `msvcrt.dll`, not `msvcr100`, so the caller is the game or its middleware. A
  fault offset alone cannot say which, so it needs a minidump (WER `LocalDumps`).
- The first table read in step 0 (`0x4eae32`, the unit's own tile) is not guarded: a
  unit on the map has an on-map tile.
- `Disease::think` finds actors through the per-tile list `0xae8eec`. The other nine
  reactions were not checked for the same pattern.
