# Formation Hotkeys (`Numpad1`–`Numpad4`)

**Status:** Added in v0.11.0. Confirmed in game (playtest 2026-12-26), the lit panel button included
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** No game-code change. A frame-tick callback (`registerFrameTick`) polls four
keys and calls the game's own formation poster through `thiscall`, as the Stop hotkey does

---

## Motivation

The troop command panel has four formation buttons: **Line**, **Column**, **Defensive Knot**
and **Open Order**. None has a keyboard shortcut, so changing formation in a fight means
finding the button every time. This binds one key to each:

| Formation | Ini key | Default |
| --- | --- | --- |
| Line | `[hotkeys] FormationLine` | `Numpad1` |
| Column | `[hotkeys] FormationColumn` | `Numpad2` |
| Defensive Knot | `[hotkeys] FormationKnot` | `Numpad3` |
| Open Order | `[hotkeys] FormationOpen` | `Numpad4` |

Each can be rebound in the settings panel or set to `None`. With all four `None`, nothing is
registered. Rebinding one from `None` at runtime applies after a restart, like the other
polled hotkeys.

**Why the number pad.** `GameScreen::onKeyDown` handles the digits (control groups) and most
letters, the camera polls W/A/S/D and Q/E, the camera pane zooms on `R` and `F`, and the patch
uses `H`, `I` and `U`, which leaves only `Y` among the letters. Four keys are needed. A formation
put on a key the game uses takes it over: see [game-keys.md](game-keys.md).

The F-keys are **not** free, although no handler compares a Win32 VK against them: they are
the taunts. The game's key events do not carry Win32 VKs. dxrenderer.dll's window procedure
translates them (VA `0x1000940e`: `VK - 8` into byte table `0x10009b34` and jump table
`0x10009aa8`), with digits and letters passed through unchanged and everything else mapped to
Dragonfly codes above `0xff`:

| Key | Code | Key | Code |
| --- | --- | --- | --- |
| Backspace | `0x103` | Left/Up/Right/Down | `0x10f`/`0x110`/`0x111`/`0x112` |
| Tab | `0x104` | Insert / Delete | `0x115` / `0x116` |
| Enter | `0x105` | Page Up / Page Down | `0x148` / `0x149` |
| Shift / Ctrl / Alt | `0x106` / `0x107` / `0x108` | Numpad `+` / `-` / `.` | `0x125` / `0x127` / `0x128` |
| Esc | `0x10b` | F1 … F12 | `0x12a` … `0x135` |
| Space | `0x10c` | `,` | `0x14a` |
| End / Home | `0x10d` / `0x10e` | | |

`GameScreen::onKeyDown`'s second switch (`sub eax, 0x56`, tables `0x5f3460`/`0x5f3430`) sends
`0x12a`..`0x133` (F1–F10) to one case at VA `0x5f332f`, which posts an `InsultChore` (vtable
`0x9c7110`) with taunt number `code - 0x12a`. It tests no modifier, so Ctrl+F5 taunts too.
F11 and F12 are free in the game, but Steam takes F12 for screenshots.

The numpad digits have **no entry** in that table: the translation drops them, so the game
never sees `Numpad0`–`Numpad9` (with Num Lock off they arrive as End, Down and so on, which
`onKeyDown` does not handle either). `hotkeyHeld` reads them with `GetAsyncKeyState`, which
reports them only while Num Lock is on. Players without a number pad rebind.

---

## The troop panel's formation buttons (VAs)

`SubPanelTroops::handleCommand` (VA `0x62e7d0`) switches on the button subid
(`movsx eax, word [edi+2]`, `lea ecx, [eax-0x1dab]`, index table `0x62ee78`, jump table
`0x62ee34`, subids `0x1dab`..`0x1dcb`). The 0x68 (toggle set-state) cases `0x1dc1`..`0x1dc4`
all have this shape:

```asm
push 0x12c1c8c ; call [0x900780]     ; SoundUtil::playSound (the click)
push <formation class>               ; or `push ebx` (0) for open order
mov  ecx, 0x11781d0 ; call 0x40dbd0  ; local player slot (reads 0xae8c5c)
push eax
mov  ecx, 0x11b8cb8 ; call 0x4f3360  ; S2ActorHandler::FormateTroops(slot, class)
lea  ecx, [ebp-8] ; push ecx
mov  ecx, 0x11b8cb8 ; call 0x4efac0  ; pick a speaker from the selection
lea  ecx, [ebp-8] ; call 0x40dc70    ; handle still resolves?
mov  ecx, [ebp-8] ; call [vtable + <voice slot>]
```

| Subid | Button | Class pushed | Class name (from its static ctor) | Voice slot | Voice handle | Speech row |
| --- | --- | --- | --- | --- | --- | --- |
| `0x1dc1` | Open Order | `0` | — | `+0x1f8` | class `+0x160` | `FXT_*_FORMATION_OPEN` |
| `0x1dc2` | Defensive Knot | `0x20c142c` | `KnotFormation` | `+0x1fc` | class `+0x15c` | `FXT_*_FORMATION_CIRCLE` |
| `0x1dc3` | Column | `0x20c13f8` | `BoxFormation` | `+0x1f4` | class `+0x158` | `FXT_*_FORMATION_COLUMN` |
| `0x1dc4` | Line | `0x20c135c` | `LineFormation` | `+0x1f0` | class `+0x154` | `FXT_*_FORMATION_LINE` |

How each column was established:

- **Class names**: the static initializers at VA `0x8ec420`..`0x8ec4c1` build each object with
  `mov ecx, <object>` and push its name string (`LineFormation` `0x9f3cfc`, `BoxFormation`
  `0x9f3d0c`, `KnotFormation` `0x9f3d2c`). `ColumnFormation` (`0x20c1460`) also exists, but no
  button passes it: the button players know as *Column* is `BoxFormation`.
- **Button names**: from the voice. Soldier's four voice virtuals read class `+0x154`..`+0x160`,
  and the Archer class ctor fills those from `FXT_ARCHER_FORMATION_LINE` (`+0x154`), `_COLUMN`,
  `_CIRCLE` (`+0x15c`) and `_OPEN` in that order (VA `0x514f92`..`0x514fdc`). The tooltip
  names in `i18n/en-us.xml` are "Line Formation", "Column Formation", "Defensive Knot" and
  "Open Order Formation".
- The stance buttons beside them (`0x1dc5`..`0x1dc7`) post `SetTroopStanceChore` through
  `0x4f3490(slot, 0/1/2)` and are not part of this feature.

### The poster and the chore

`0x4f3360` (thiscall `(slot, Class *formation)`, `ret 8`, SEH prologue) builds the selection
clan with `0x4f30b0(slot)` (the same step `StopSelectedTroops` takes), allocates a 0x18-byte
`FormateTroopsChore` (ctor `0x5e5fa0`, vtable `0x9c6c10`), copies the clan handle and the
formation into it (`+0x14`), and posts it through `S2Game::post`. Its four callers are the four
buttons above, nothing else.

The executor (vtable slot 2, `0x5e5e80`) resolves the clan and calls
`Clan::setFormation` (`0x77bb20`, `(formation, 1)`). That clan method has 14 callers, AI code
and other chore executors among them (the AI's own `BoxFormation` at VA `0x5b2cc1`), so
setting a formation on any clan is ordinary engine work. Like the Stop hotkey, the key posts
whatever is selected; an empty selection resolves no clan and the executor returns.

---

## What the hotkey does

On a rising edge of a bound key (frame tick, game thread), with no rebind prompt listening,
chat closed and the game window focused:

1. `FormateTroops(&S2ActorHandler, *(int *)(base + 0x6e8c5c), class)`, with
   `class = base + RVA` of the formation object, or `0` for open order.
2. Light the matching button: `ButtonGroup::select(id)` on the panel's formation group (below).
3. The voice line, as the button plays it: `pickSpeaker` (`0x4efac0`), then the speaker's
   voice virtual, **but only if that vtable slot holds the stock soldier implementation**
   (`0x4f51e0`, `0x4f5210`, `0x4f5240`, `0x4f5270`). An RTTI census of every class whose move
   voice (`+0x1dc`) is Soldier's or Knight's shows all 21 voiced soldier classes, Knight
   included, share these four. The stock button never needs the check because the troop
   panel is only up with troops selected; a key can be pressed with anything selected.

### Lighting the button

The four buttons are `Dragonfly::ToggleButton`s in a `Dragonfly::ButtonGroup` at
`SubPanelTroops+0x65cc` (vtable `0x9f99f4`). On a click the *button* clears its group, sets its
own lit byte (`+0xfc`, VA `0x7fdb3c`) and only then sends `0x68` to the panel, so calling the
poster directly leaves the old button lit. The panel re-reads the real formation only in its
refresh (`0x62f490`, called from `GameScreen`'s `Pane` slot 16 when the panel is opened): a
majority vote over the selected units' clans (`0x4ee8c0`), then `ButtonGroup::select`.

The hotkey calls that same `select` (`0x7fde10`, thiscall `(button id)`, `ret 4`). It writes the
lit bytes of the old and new button and nothing else: the group's notify flag (`+0x18`) is only
ever written as 0, so no message is sent and no second order posted. The whole refresh is not
used because it also switches the attack-move toggles off, and because the order has not
executed yet at that moment, so it would read the old formation.

The panel is an inline member, `GameScreen+0x9ec08` (`gameScreenAddress()` in
`core/screens.cpp`). Both vtables are checked before the call. The map editor's own troop panel
(`EditorScreen+0x78134`) is left alone.

The button's click sound is not played, matching the Stop hotkey.

### Install-time verification

All or nothing, and nothing is registered on a mismatch:

- `0x4f3360` starts with the SEH prologue `55 8b ec 6a ff`; `0x4efac0` with its stock bytes
  (the same check `attackVoices.cpp` makes); `0x7fde10` with its first 12 bytes.
- Each button's `call` is an `e8` to `0x4f3360`, and 21 bytes earlier is
  `push <formation class>` whose operand equals `base + RVA` (rebuilt, since the operand is
  base-relocated), or `push ebx` 17 bytes earlier for open order. That proves the
  button-to-class mapping in the running exe, not only on disk.

| Item | RVA |
| --- | --- |
| `S2ActorHandler` global | `0xdb8cb8` |
| Local player slot | `0x6e8c5c` |
| `FormateTroops` poster | `0xf3360` |
| Speaker pick | `0xefac0` |
| `ButtonGroup::select` | `0x3fde10` |
| Button call sites (Line, Column, Knot, Open) | `0x22eb7f`, `0x22eb1b`, `0x22eab7`, `0x22ea53` |
| Formation objects (Line, Column/Box, Knot) | `0x1cc135c`, `0x1cc13f8`, `0x1cc142c` |
| Voice virtuals (Line, Column, Knot, Open) | `0xf51e0`, `0xf5210`, `0xf5270`, `0xf5240` |

The callback is float-free (checked in `objdump`: no x87 or SSE instructions), as frame-tick
callbacks must be. It is the 30th of 32 frame-tick registrations.

---

## Multiplayer Compatibility

**Safe for version mismatch.** The key posts the exact `FormateTroopsChore` the stock button
posts, through the same poster and the networked command layer, so every client executes it
on the same job whether or not it has the patch. A key replaces a mouse click and nothing
else. The voice is client-local and draws from no game iterator (see CLAUDE.md, "Sounds do not
touch the game's random iterators").

Not a match rule: the simulation code is untouched, and the command is one the stock game
already sends. Replays record it like any other player command. While a replay plays, the
hotkey suppressor (`hotkeySetSuppressor`) keeps the keys from posting live commands into it.

---

## Notes

- First playtest (2026-12-26): the keys change the formation, but the panel kept the old button
  lit. Fixed by step 2 above and confirmed in a second playtest.
- Dispatching the button's `0x68` message to the panel, which an earlier version of this note
  suggested, would not have fixed it: the handler posts the order and never touches the button.
