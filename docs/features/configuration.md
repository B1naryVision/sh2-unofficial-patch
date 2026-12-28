# Patch Configuration (`sh2-unofficial-patch.ini`)

**Status:** Added in v0.5.0; extended in v0.6.0 (key combinations, siege camp, recruitment and auto-market settings), v0.6.1 (overlay scale), v0.7.0 (every setting editable in game), v0.8.0 (match rules, replays) and v0.9.0 (attack voices, replay skip keys)
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** No game-code change — a config layer (`src/core/config.cpp`) read by the individual patches at install time

---

## Motivation

Some quality-of-life features are a matter of taste: the hotkeys may collide
with a player's habits, and the faster camera zoom is too fast for some
players (requested by BinaryVision). This adds an optional `.ini` file so
players can rebind or disable those features without a custom build.

---

Every setting below can also be changed **in game** with `Ctrl+Shift+O`, which
applies it to the running game and writes it back into this file — see
[settings-overlay.md](settings-overlay.md). Editing the file by hand still
works and is still the only way to define auto-market `[preset:NAME]`
sections.

## File location and lifecycle

The file is `sh2-unofficial-patch.ini`, placed **next to `d3d9.dll`** in the
game directory. The path is derived from the patch DLL's own module path
(`GetModuleFileNameA(g_patchModule)`), not the working directory, so it works
regardless of how the game is launched.

The file is entirely optional:

- No file → all defaults apply.
- Missing key → that key's default applies.
- Unparseable value → that key's default applies (a typo never disables a
  feature the user tried to configure; `None` must be explicit).

Everything is read once, in `DllMain` before the game's entry point runs
(`loadConfig()` is the first call in `applyUnofficialPatches()`). Only
kernel32 calls are used (`GetModuleFileNameA`, `GetPrivateProfileStringA`),
which are safe under the loader lock like every other install step. There is
no runtime re-read: edits made to the file while the game is running take
effect on the next launch. (The settings overlay is the one writer — it changes
the live value and the file together, so it needs no re-read.)

**A setting switched on from the overlay installs its patch on the frame tick**,
not at the moment of the click: the config layer's "off means nothing is
installed" rule leaves those features with no hooks in the game, and writing
live code from the overlay's thread could tear an instruction the game thread is
executing. Switching one back off never un-patches — the hooks stay in and are
gated on a flag. See [settings-overlay.md](settings-overlay.md).

`[ui] Scale` is the one exception to the timing, not to the lifecycle: it is
read on first use rather than in `DllMain`, because nothing can be sized until
the game has created a device to read a backbuffer size from
([ui-scale.md](ui-scale.md)). It is still read once and never re-read.

## Settings

| Section | Key | Default | Meaning |
| --- | --- | --- | --- |
| `[hotkeys]` | `SettingsPanel` | `Ctrl+Shift+O` | Open the in-game settings panel, which rebinds the keys below and writes them back here ([settings-overlay.md](settings-overlay.md)); `None` removes the panel |
| `[hotkeys]` | `ReplayPanel` | `RBracket` | Show or hide the replay panel while watching a replay ([multiplayer-replays.md](multiplayer-replays.md)) |
| `[hotkeys]` | `ReplayPause` | `P` | Pause and resume a replay ([multiplayer-replays.md](multiplayer-replays.md)) |
| `[hotkeys]` | `ReplaySkip` | `Period` | Skip a minute ahead while a replay plays; presses add up ([replay-seeking.md](replay-seeking.md)) |
| `[hotkeys]` | `ReplaySkipBack` | `Comma` | Jump a minute back while a replay plays; presses add up ([replay-seeking.md](replay-seeking.md)) |
| `[hotkeys]` | `ReplayFreeView` | `F` | Free view while watching a replay: hides the HUD, the middle mouse button turns and tilts the camera ([multiplayer-replays.md](multiplayer-replays.md)) |
| `[hotkeys]` | `StopTroops` | `H` | Stop selected troops ([stop-troops-hotkey.md](stop-troops-hotkey.md)) |
| `[hotkeys]` | `AttackToggle` | `Mouse4` | Toggle attack-move stance ([attack-move-hotkey.md](attack-move-hotkey.md)) |
| `[hotkeys]` | `FormationLine` | `Numpad1` | Put the selected troops into Line formation ([formation-hotkeys.md](formation-hotkeys.md)) |
| `[hotkeys]` | `FormationColumn` | `Numpad2` | Put the selected troops into Column formation ([formation-hotkeys.md](formation-hotkeys.md)) |
| `[hotkeys]` | `FormationKnot` | `Numpad3` | Put the selected troops into Defensive Knot ([formation-hotkeys.md](formation-hotkeys.md)) |
| `[hotkeys]` | `FormationOpen` | `Numpad4` | Put the selected troops into Open Order formation ([formation-hotkeys.md](formation-hotkeys.md)) |
| `[hotkeys]` | `DismountTower` | `U` | Set troops riding a siege tower down behind it ([tower-riders.md](tower-riders.md)) |
| `[hotkeys]` | `ShowHill` | `I` | Move the camera to the hill in a King of the Hill match ([king-of-the-hill.md](king-of-the-hill.md)) |
| `[gamekeys]` | 40 names | stock keys | The game's own shortcuts; only changed ones are written ([game-keys.md](game-keys.md)) |
| `[hotkeys]` | `LobbyPanel` | `Ctrl+Shift+L` | Show or hide the lobby patch panel ([lobby-panel.md](lobby-panel.md)); it appears by itself in the multiplayer lobby |
| `[hotkeys]` | `AutoMarketPanel` | `` ` `` | Toggle the auto-market editor overlay ([auto-market.md](auto-market.md)); `None` disables the whole feature |
| `[camera]` | `ZoomSpeedMultiplier` | `1.0` | Camera zoom speed factor ([zoom-speed.md](zoom-speed.md)); `1.0` leaves the game code untouched |
| `[camera]` | `ZoomOutLimit` | `Vanilla` | `Auto` zooms out to the furthest usable distance for the map and camera angle ([zoom-limit.md](zoom-limit.md)); `Vanilla` leaves the game code untouched |
| `[camera]` | `PanSpeedMultiplier` | `1.0` | Camera pan speed factor for the keyboard pan keys and mouse edge panning ([pan-speed.md](pan-speed.md)); `1.0` leaves the game code untouched |
| `[interface]` | `SiegeCampJumpOnSecondPress` | `1` | The siege camp hotkey (`J`) opens its panel on the first press and only moves the camera on a second press ([siege-camp-hotkey.md](siege-camp-hotkey.md)); `0` restores the stock one-press behaviour (no hooks installed) |
| `[sound]` | `AttackVoices` | `1` | Troops say one of their attack lines when you order an attack, as they already do for a move ([attack-voices.md](attack-voices.md)); `0` leaves the game code untouched |
| `[ui]` | `Scale` | `Auto` | Size of the patch's overlay panels in percent ([ui-scale.md](ui-scale.md)); `Auto` derives it from the game's resolution, `50`–`300` sets it by hand, anything else falls back to `Auto` |
| `[multiplayer]` | `HideInProgressLobbies` | `1` | Leave games that have already started out of the multiplayer game list ([in-progress-lobbies.md](../bugs/in-progress-lobbies.md)); `0` restores the stock list (no hooks installed) |
| `[multiplayer]` | `WaitingNotice` | `1` | Name the player a frozen multiplayer match is waiting for ([wait-notice.md](wait-notice.md)); `0` hides it |
| `[matchrules]` | `BallistaAutoFire` | `0` | As host, switch on field ballista auto-fire for multiplayer matches where every player supports it ([match-rules.md](match-rules.md)); set by clicking the rule in the lobby panel, not in the settings panel; ignored when not hosting |
| `[matchrules]` | `NoMarket` | `0` | As host, no Market building or market trading for anyone in the match ([no-market.md](no-market.md)); set from the lobby panel like every rule |
| `[matchrules]` | `UnitCap550` | `0` | As host, a 550-unit cap for every player whatever the lobby size ([unit-cap-raise.md](unit-cap-raise.md)) |
| `[matchrules]` | `DeadShieldPassThrough` | `0` | As host, a destroyed Mantlet or Cat stops catching shots at once ([dead-shield-pass-through.md](dead-shield-pass-through.md)) |
| `[matchrules]` | `DecomRecom` | `0` | As host, a disbanded troop turns into a peasant where it stood and walks back to the keep ([decom-recom.md](decom-recom.md)) |
| `[matchrules]` | `KingOfTheHill` | `None` | As host, the points a team needs to win by holding one village (`100`–`2000`) ([king-of-the-hill.md](king-of-the-hill.md)) |
| `[matchrules]` | `LagBuffer` | `0` | As host, the number of extra turns (`1`–`3`) every player sends orders ahead, so late messages stop the match less; orders respond about 0.1 s later for each ([turn-buffer.md](turn-buffer.md)) |
| `[replay]` | `RecordMultiplayer` | `0` | Record every multiplayer match as a replay ([multiplayer-replays.md](multiplayer-replays.md)); experimental, off by default |
| `[replay]` | `RecordSinglePlayer` | `0` | Also record single-player sessions |
| `[replay]` | `MaxReplays` | `10` | Replays kept in the Saves folder, `1`–`99`; the oldest replays this install recorded are deleted to make room, ordinary saves never |
| `[replay]` | `MaxRecoverySaves` | `5` | [Recovery maps](recovery-saves.md) made on this PC that are kept in the Maps folder, `1`–`99`; the oldest are deleted to make room; maps from other hosts and renamed ones do not count |
| `[replay]` | `RecoverySeconds` | `30` | How long before the end of a replay **Skip to end, save** saves, `0`–`120`; set by the slider in the replay panel |
| `[replay]` | `AllyVision` | `1` | While a replay plays, see every player's buildings and units as their allies would (interiors, hidden units, unsprung traps); `0` turns it off |
| `[replay]` | `RecorderId` | generated | Written by the patch on first use; marks the replays this install recorded, so retention never deletes someone else's. Not meant to be edited |
| `[recruitment]` | `RecruitmentShiftMultiplier` | `20` | Units queued per shift-click in barracks/mercenary post/monastery/engineers guild/siege camp ([shift-click-recruitment.md](shift-click-recruitment.md)); `0` or `1` disables (no hooks installed) |

### Hotkey value format

Parsed case-insensitively by `hotkeyParse()` in `src/core/hotkey.cpp`, which
also ignores whitespace (`Ctrl + Shift + F5` = `ctrl+shift+f5`). Full list and
rules in [keybinding.md](keybinding.md):

- Optional `Ctrl` / `Shift` / `Alt` prefixes, joined with `+`
  (`Ctrl+Shift+F5`, `Alt+Mouse4`). The match is **exact**: a plain `H` does not
  fire while Ctrl is held
- Single letter or digit (`H`, `K`, `5`) — the VK code is the ASCII uppercase
  character
- `F1`–`F24`, `Numpad0`–`Numpad9`
- Named keys: `Space`, `Tab`, `Enter`, `Backspace`, `Insert`, `Delete`,
  `Home`, `End`, `PageUp`, `PageDown`, `Escape`, the arrow keys,
  `Backtick` (`Grave`/`Tilde`, the `` ` `` / `~` key), the punctuation and
  numpad-operator keys, and the lock keys
- Extra mouse buttons: `Mouse3` (middle), `Mouse4` (`VK_XBUTTON1`), `Mouse5`
  (`VK_XBUTTON2`)
- Raw hex virtual-key code (`0x48`) for anything not named above
- `None` / `Off` / `Disabled` — leaves the hotkey unbound and the patch skips
  its install entirely (no frame-tick registration, no hooks)

A value the parser does not understand falls back to the default, per the rule
above — `Ctrl+` and a bare `Ctrl` are both rejected as incomplete.

There is deliberately **no validation against the game's own key bindings** —
the stock game reads its bindings from its own config, and the patch cannot
reliably enumerate them. The template file documents that responsibility.

### ZoomSpeedMultiplier

Accepted range `0.1`–`10.0`. Out-of-range values, `NaN`, and the default
`1.0` all leave the zoom code untouched — the feature is strictly opt-in.
See [zoom-speed.md](zoom-speed.md) for how the multiplier reaches the game
code (an `fmul` against a float in the DLL's data section).

### PanSpeedMultiplier

Accepted range `0.1`–`10.0`. Out-of-range values, `NaN`, and the default
`1.0` all leave the pan code untouched — the feature is strictly opt-in. It
covers both the keyboard pan keys and pushing the mouse against a screen
edge, and scales the acceleration ramp along with the top speed. See
[pan-speed.md](pan-speed.md).

### ZoomOutLimit

Accepts `Vanilla` (default, game code untouched) or `Auto`. Any other value,
and a missing key, leave the feature off. There is no number to tune: `Auto`
derives the limit from the map's extent, the viewport aspect and the camera's
current pitch, against a calibration measured from two process dumps, and never
reduces the limit below the game's own. See [zoom-limit.md](zoom-limit.md).

### RecruitmentShiftMultiplier

Accepted range `2`–`100`. `0` and `1` disable the feature (vanilla single
recruit, no code patched); a missing or invalid value falls back to the
default `20`, following the "a typo never disables a configured feature"
rule above. See
[shift-click-recruitment.md](shift-click-recruitment.md).

### SiegeCampJumpOnSecondPress

`1` (default) splits the stock siege camp hotkey (`J`) into two steps: the first
press opens the siege camp panel on your first siege camp without moving the
camera, and a press while the panel is up travels there. `0` leaves the game
code untouched (no hooks installed). Any other value is treated as `1`, per the
"a typo never disables a configured feature" rule above. See
[siege-camp-hotkey.md](siege-camp-hotkey.md).

### Auto-market editor

Auto-market keeps each good's stock inside a `[min, max]` band using real Market
buy/sell commands at the good's true market price. It has **no per-good ini
config** — thresholds are set at runtime in the in-game editor (see below) and
reset every game, because what needs buying/selling changes during a match. Its
only setting is the toggle hotkey `[hotkeys] AutoMarketPanel` (default `` ` ``);
set that to `None` to disable the whole feature (no D3D render hook, no engine).

Open the editor with the hotkey, then per good set **Min** (auto-buy below it)
and/or **Max** (auto-sell above it); `0` in a field ignores that direction.
Select a cell with the mouse or arrow keys and type a value; Backspace/Delete
edit, Esc closes. Trades use the good's real price and go through the game's own
networked command layer, so it is multiplayer-safe and behaves exactly like
clicking Buy/Sell by hand. See [auto-market.md](auto-market.md).

**Presets.** Named threshold sets can be defined as `[preset:NAME]` sections and
loaded from the editor's picklist (PageUp/PageDown to choose, Enter or the Apply
button to load). Each line is `Good = min:X, max:Y` (either part optional) using
the same good names the editor shows; applying a preset is **replace-all** (goods
not listed are cleared to `0`). Example:

```ini
[preset:War]
Bread = max:10
Ale   = min:5
Swords = min:5
Armour = min:5
Wood  = min:200
```

The template ships with one example preset (Fast Estate); add, edit or remove
sections freely.

## Distribution

A commented template `sh2-unofficial-patch.ini` lives in the repo root and is
included in the release zip by the GitHub release workflow. The DLL never
writes the file itself.
