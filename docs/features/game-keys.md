# Rebindable Game Keys

**Status:** Added in v0.12.0
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** No game-code change: a window procedure that translates keys
(`src/patches/gameKeys.cpp`) over a pure key table (`src/core/keyMap.cpp`)

---

## What it does

Forty of the game's own shortcuts can be moved to another key or switched off, on
the pages of the [settings menu](settings-overlay.md). Everything starts on its
stock key. Changes are stored in `[gamekeys]`, one line per *changed* key.

A shortcut that takes a key has it to itself. Before this, a patch hotkey on a key
the game used did both: a formation on `R` also zoomed the camera, because the
polled hotkeys never hid their key from the game.

## Why one place is enough

Every key reaches the game through dxrenderer.dll's window procedure (VA
`0x1000940e`), which posts it to `Dragonfly::EventMgr::postEvent`. That call feeds
both the screens' key handlers and `ms_keyStateSet`, the held-key set the camera
samples. Replacing the key at the window therefore covers all of them:

| Handler (VA) | Keys |
| --- | --- |
| `GameScreen::onKeyDown` `0x5f2510` | digits, B, C, G, J to P, R, T, V, X, Z, Esc, F1 to F10, numpad `+` `-` `.`, Tab |
| camera pane `0x5f8310` | Q, E, `R` = zoom in, `F` = zoom out, Space = view from above |
| camera sampler `0x5fef1b`, `0x5ff161` | W A S D and the arrows, Q, E (held) |
| Alt+key `0x5f3540` | bookmarks, Alt+Enter |

`R` is two shortcuts. `onKeyDown` rotates the building in hand while the byte at
`GameScreen+0x101fe5` is set; otherwise the camera pane zooms. The table carries
both, told apart by context. The arrow keys always pan and are not listed.

## How a press is handled

`gameKeysWndProc` is the innermost of the patch's window procedures
(`installGameKeys` comes first in `registry.cpp`), so the panels, the rebind
prompt and the replay viewer all still see the key the player pressed.

1. Unless the match has the keyboard, everything passes through untouched. That
   means `GameScreen` is up, chat is closed, the UI-blocked byte `0x1246306` is 0
   and no in-match popup is open. With nothing rebound, every message passes too.
2. `keyMapResolve` answers *pass*, *swallow* or *send*. An exact combination wins;
   otherwise a plain key still works with Shift or Ctrl held, as in the stock game.
3. A *send* posts the stock key's event through `postEvent`, found by its export
   name, instead of faking a window message: the modifiers in an event come from
   `GetAsyncKeyState`, so a message could not produce `Shift+L` from another key.

The event is the plain 0x20-byte struct dxrenderer fills (`0x1000957a` onwards):

| Offset | Value |
| --- | --- |
| `+0x0` | `0x14` key down, `0x15` key up (`0x17`/`0x18` are the Alt+key pair) |
| `+0x2` | `-1` |
| `+0x8` | 1 when the key was already down |
| `+0xc` | modifiers: 1 Shift, 2 Ctrl, 4 Alt |
| `+0xe` | key code ([formation-hotkeys.md](formation-hotkeys.md) has the table) |
| `+0x18`, `+0x1c` | window width and height |

**Releases.** `HeldKeys` remembers what each key that is down was turned into, and
its release undoes exactly that, even if the binding or the context changed
meanwhile. Focus loss releases everything. Without this a rebound pan key held
while chat opened would pan for ever.

## Who gets a key

A patch shortcut beats a key the player chose, which beats a stock key, among
shortcuts that listen at the same time (`KeyContext`). The loss is worked out in
`keyMapEffective` and never stored, so a stock key comes back when it is free.

`settingsFeedPatchKeys` tells the map which keys the patch holds: at startup, even
with the settings menu disabled, and after every change.

Not rebindable (`keyMapIsFixed`): Esc, Enter, the digits plain, with Ctrl and with
Alt, Shift+Tab, Alt+Q, Alt+F4.

## Replays

The spectator guard lets only camera keys through. It asks `gameKeysStockVk` what
a press means now, so moved camera keys work in a replay and a camera key given to
something else is blocked. Zooming by key is not on the guard's list, moved or
not; the wheel works.

## Multiplayer compatibility

**Safe for version mismatch.** It changes which key produces a stock input, never
what the input does. No command, no game state, and nothing for replays to record.

## Checks

- `make test` runs `tests/keyMapTests.cpp`: displacement and its undo, the two
  meanings of `R`, contexts, modifiers, fixed keys and releases.
- Playtested by one player on 2026-12-28 with rebound formation keys and cleared
  taunt and wall keys; no problems reported.
- Not yet confirmed in game: that `Shift+R` is the minimap zoom (read from code
  that cycles `0x124650c`), and which way `Q` and `E` turn, which is why the rows
  say "one way" and "the other way".
