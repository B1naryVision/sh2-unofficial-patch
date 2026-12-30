# Stronghold 2 Unofficial Patch

An unofficial community patch for **Stronghold 2** (Firefly Studios, 2005) fixing crashes, restoring missing functionality, and improving quality of life — all while remaining fully compatible with vanilla saves and stock installs.

[![License: Unlicense](https://img.shields.io/badge/license-Unlicense-blue.svg)](https://unlicense.org)

**Playing rather than building?** The player site has install instructions and a
plain-English list of everything the patch fixes:
**<https://b1naryvision.github.io/sh2-unofficial-patch/>**

---

## Overview

The patch is delivered as a `d3d9.dll` that sits in the game directory. Windows loads it automatically via DLL search order before the system `d3d9.dll`. It forwards all legitimate `d3d9.dll` API calls to the real system library, then installs targeted detour hooks to fix specific bugs in the game binary.

No game files are modified. Removing the DLL restores the original behavior completely.

- Target: Stronghold 2, Steam build v1.5.0
- Architecture: 32-bit x86 Windows PE  
- Development environment: Linux/WSL with MinGW cross-compiler

---

## Goals and Non-Goals

### Goals

- Fix crashes and memory corruption bugs
- Restore suppressed or broken functionality to its intended state
- Improve quality of life
- Remain compatible with vanilla Steam installs and existing saves
- Remain unobtrusive — zero overhead in release builds
- Balance changes or rebalancing of existing mechanics

### Non-Goals (for now)

- Content additions (new units, buildings, missions)

---

## Current Fixes and Features

### v0.12.0

| Description | Offset | Status |
| --- | --- | --- |
| [Knight/catapult mount crash](docs/bugs/knight-catapult-crash.md) | `base+0x1048BB` | Fixed in v0.1.0 |
| [AI opponents in multiplayer lobbies](docs/features/mp-ai-enable.md) | `base+0x2A0F69` | Added in v0.2.0 |
| [Skip the intro videos on launch](docs/features/intro-skip.md) | `base+0x4DA9F8`, `base+0x27BB0D` | Added in v0.2.0; stutter fix in v0.8.0 |
| [MP connect-complete crash](docs/bugs/mp-connect-complete-crash.md) | `base+0x3d85c6` | Added in v0.3.0 |
| [End-of-game statistics overlay](docs/features/endgame-stats.md) | `base+0x297fa0`, `base+0x297700` | Added in v0.3.0; gold and honour totals in v0.10.0 |
| [Stop selected troops hotkey (`H`)](docs/features/stop-troops-hotkey.md) | `base+0xf3140` | Added in v0.4.0; ignored while typing in chat in v0.10.0 |
| [Barracks UI crash on Lord death](docs/bugs/barracks-lord-death-crash.md) | `base+0x2207c6` | Fixed in v0.4.0 |
| [Attack-move toggle hotkey (`Mouse4`)](docs/features/attack-move-hotkey.md) | `base+0x22e7d0`, `base+0x300e1` | Added in v0.5.0 |
| [Configurable camera zoom speed (opt-in)](docs/features/zoom-speed.md) | `base+0x3623D8` | Added in v0.5.0 |
| [Out-of-bounds troop formation crash](docs/bugs/map-edge-formation-crash.md) | `base+0x37dd6b` | Fixed in v0.5.0 |
| [Configuration file (`sh2-unofficial-patch.ini`)](docs/features/configuration.md) | — | Added in v0.5.0 |
| [Shift-click batch recruitment](docs/features/shift-click-recruitment.md) | `base+0x22083a`, `base+0x223ca9`, `base+0x223dc9`, `base+0x225622`, `base+0x228539`, `base+0x5ccba4` | Added in v0.6.0 |
| [Auto-market with in-game editor (`` ` ``)](docs/features/auto-market.md) | `base+0x21da50`, `base+0x1e1160`, `base+0x37efb0`, `base+0x6bcfd8` | Added in v0.6.0 |
| [Siege camp hotkey (`J`) opens the panel before moving the camera](docs/features/siege-camp-hotkey.md) | `base+0x1f2c65`, `base+0x1f2c99` | Added in v0.6.0 |
| [Key combinations (`Ctrl`/`Shift`/`Alt`) for the patch hotkeys, plus the in-game rebind widget](docs/features/keybinding.md) | — | Added in v0.6.0 |
| [In-game settings menu for keys and every patch setting (`Ctrl+Shift+O`)](docs/features/settings-overlay.md) | — | Added in v0.6.0, extended in v0.7.0; pages by topic in v0.12.0 |
| [Rebind the game's own keys](docs/features/game-keys.md) | — | Added in v0.12.0 |
| [Overlay panels scale to the game's resolution instead of the desktop DPI](docs/features/ui-scale.md) | — | Added in v0.6.1 |
| [Zoom out to the furthest usable distance (opt-in)](docs/features/zoom-limit.md) | `base+0x362480` | Added in v0.7.0 |
| [In-progress games hidden from the multiplayer browser](docs/bugs/in-progress-lobbies.md) | `base+0x3e065b`, `base+0x3e06bf` | Fixed in v0.7.0 |
| [`!ping` chat command showing per-player latency](docs/features/ping-command.md) | `base+0x24d8e0`, `base+0x3d88c0` | Added in v0.7.0 |
| [Configurable camera pan speed (opt-in)](docs/features/pan-speed.md) | `base+0x1f9d86` | Added in v0.7.0 |
| [Patch handshake and `!ver` chat command showing everyone's patch version](docs/features/patch-handshake.md) | `base+0x26cd918` | Added in v0.8.0 |
| [Lobby panel listing every player's patch version (`Ctrl+Shift+L`)](docs/features/lobby-panel.md) | `base+0x5e2c64` | Added in v0.8.0 |
| [Disband peasant duplication fix, on automatically when every player has it](docs/bugs/disband-peasant-duplication.md) | `base+0xf6419` | Fixed in v0.8.0 |
| [Host-chosen match rules, starting with field ballista auto-fire](docs/features/match-rules.md) | `base+0x5c7134`, `base+0x180c48`, `base+0x180c71`, `base+0x180c92`, `base+0x180ef9` | Added in v0.8.0; ballista save-load crash fix in v0.9.0 |
| [Chain-load a D3D9 wrapper (DXVK, ReShade, dgVoodoo) as `d3d9_chain.dll`](docs/features/dll-chaining.md) | — | Added in v0.8.0 |
| [Multiplayer replays with a spectator panel and kill counts (opt-in)](docs/features/multiplayer-replays.md) | `base+0x2ac60`, `base+0x2a2e0`, `base+0x37efb0`, `base+0x367a03`, `base+0x36aca0` | Added in v0.8.0; named after the teams in v0.9.0; busy match starts fixed in v0.9.1 |
| [No Market match rule: no market building or trading for anyone](docs/features/no-market.md) | `base+0x5c5abc`, `base+0x5c6198` | Added in v0.8.0 |
| [Unit cap 550 match rule: the two-player cap in every lobby size](docs/features/unit-cap-raise.md) | `base+0x16827`, `base+0x18768`, `base+0x189fb`; warning `base+0x2207fd`, `base+0x2255f2` | Added in v0.8.0; warning fix in v0.8.1 |
| [Wheat farmers and candle makers no longer turn to crime inside their buildings, on automatically when every player has it](docs/bugs/stuck-worker-crime.md) | `base+0x68d528`, `base+0x68d5a0` | Fixed in v0.8.0 |
| [Archers, crossbowmen and axe throwers no longer ignore move orders in a fight, on automatically when every player has it](docs/bugs/ranged-move-orders.md) | `base+0x113eb0`, `base+0xfe4e7`, `base+0x10a367` | Fixed in v0.8.0 |
| [Dead shields match rule: a destroyed Mantlet or Cat stops catching shots at once](docs/features/dead-shield-pass-through.md) | `base+0x21fdb` | Added in v0.8.0 |
| [Crash when the game closes during startup](docs/bugs/startup-quit-crash.md) | `base+0x30331` | Fixed in v0.8.1 |
| [Skip ahead and jump back in replays: timeline, buttons, `.` and `,`](docs/features/replay-seeking.md) | `base+0x21ea2`, `base+0x367a03`, `base+0x2ac60` | Added in v0.9.0 |
| [Replays no longer play the recording player's order sounds](docs/features/multiplayer-replays.md) | `base+0x1993d0` | Fixed in v0.9.0 |
| [Crash when outlaws filling a moat stop to attack, on automatically when every player has it](docs/bugs/outlaw-moat-crash.md) | `base+0xfa229` | Fixed in v0.9.0 |
| [Troops answer attack orders with their attack lines](docs/features/attack-voices.md) | `base+0x2316a1`, `base+0x2319ac` | Added in v0.9.0 |
| [Automatic match fixes always on in single player, Kingmaker and the campaign included](docs/features/match-rules.md#options-and-fixes) | — | Fixed in v0.9.0 |
| [Max rank match rule: nobody, AI included, is promoted past the host's chosen rank](docs/features/rank-cap.md) | `base+0x5c5c68`, `base+0x2673b7`, `base+0x267a42`, `base+0x267d7f` | Added in v0.10.0 |
| [Decom/Recom match rule: a disbanded troop turns into a peasant on the spot and walks home](docs/features/decom-recom.md) | `base+0xf6423`, `base+0x8fa76` | Added in v0.10.0 |
| [Crash when diseased units near the top of the map stagger off it, on automatically when every player has it](docs/bugs/disease-wander-crash.md) | `base+0xeaf0a` | Fixed in v0.10.0 |
| [Possible crash when Steam sends the game a warning message](docs/bugs/steam-warning-crash.md) | `ffonlinelib.dll+0x14c0` | Fixed in v0.10.0 |
| [Troops ride siege towers match rule: right-click your tower to board, `U` to dismount](docs/features/tower-riders.md) | `base+0x5c667c`, `base+0x5c18f0`, `base+0x5c1c98`, `base+0x23151e`, `base+0x2316d9`, `base+0xf1b4b` | Added in v0.10.0 |
| [Patch panels drawn in the game's own style: its leather, gold frames, buttons and font](docs/features/ui-skin.md) | — | Added in v0.10.0 |
| [Peace time: the host sets minutes in the lobby, everyone sees a countdown, the host's game posts `PT Over`](docs/features/peace-time.md) | — | Added in v0.10.0 |
| [Waiting notice: names the player a frozen multiplayer match is waiting for](docs/features/wait-notice.md) | — | Added in v0.11.0 |
| [Lag buffer: the host gives every turn 1 to 3 extra turns to arrive, so late messages stop the match less](docs/features/turn-buffer.md) | `base+0x367a08` | Added in v0.11.0 |
| [Multiplayer browser lists hosts from every region, not just nearby ones](docs/bugs/lobby-search-range.md) | `base+0x3e07bd` | Fixed in v0.11.0 |
| [Troops riding a siege tower fly off when a hit throws them, and never attack buildings from the deck, on automatically when every player has it](docs/features/tower-riders.md#the-rider-fix) | `base+0xeb28a`, vtable `+0x170` of 14 troop classes | Fixed in v0.11.0 |
| [Troops thrown by a hit no longer hang in the air for good after a Stop order, on automatically when every player has it](docs/bugs/stuck-in-air.md) | `base+0xe5c8d` | Fixed in v0.11.0 |
| [Recovery saves: continue a multiplayer match after a desync or crash, from its replay](docs/features/recovery-saves.md) | `base+0x2b370`, `base+0x508484`, `base+0x5e2c54`, `base+0x5e2c48` | Added in v0.11.0 |
| [Replays recorded by the host no longer drift when a computer-run estate builds](docs/features/multiplayer-replays.md#computer-run-estates) | `base+0x599ccc` | Fixed in v0.11.0 |
| [Replays no longer miss an order given just as the recording starts](docs/features/multiplayer-replays.md#commands-in-the-checkpoints-own-job) | — | Fixed in v0.12.0 |
| [King of the Hill match rule: hold one village's flag to score, first team to the host's target wins, with a green ring on the ground around the hill](docs/features/king-of-the-hill.md) | `base+0x2096c`, `base+0x20050c` | Added in v0.12.0 |
| [Formation hotkeys: `Numpad1` Line, `Numpad2` Column, `Numpad3` Defensive Knot, `Numpad4` Open Order](docs/features/formation-hotkeys.md) | `base+0xf3360` | Added in v0.11.0 |

---

## Roadmap

Items under active investigation or queued for a future release.

Potential match rules, features and reported bugs:

| Type | Description | Notes |
| --- | --- | --- |
| Bug (visual) | **Troops on walls and towers turn to a fixed direction when they stop**: instead of keeping the direction they walked in, so they can end up facing away from the battlements. Ground troops are not affected. Reported by a player | Looks engine-side, in how a unit settles on a wall or tower tile. Facing may be simulation state (line of sight, targeting), so list its readers first: if the simulation reads it, the fix must be a match fix |

Deprioritised, on hold and excluded from the build until the items above are done:

| Description | Notes |
| --- | --- |
| [Multiplayer recovery saves](docs/features/mp-save-recovery.md) | Save engine works, but calling it live kicks a networked match to the lobby; to be redesigned to save at session-end (graceful drops only). See the doc's verification log |

---

## Prerequisites

### Linux / WSL (recommended)

```bash
sudo apt install gcc-mingw-w64-i686 g++-mingw-w64-i686
```

### Windows (native MinGW)

Install [MinGW-w64](https://www.mingw-w64.org/) with i686 (32-bit) target support and ensure `i686-w64-mingw32-g++` is on your PATH.

---

## Building

```bash
make          # release build → d3d9.dll
make debug    # debug build   → d3d9.dll (with file logging enabled)
make clean    # remove build artifacts
```

---

## Installation

1. Build `d3d9.dll` (see above)
2. Copy it into the Stronghold 2 game directory.
3. Launch the game normally through Steam. The patch loads automatically.

**To uninstall**: delete `d3d9.dll` from the game directory.

**Using DXVK, ReShade or another D3D9 wrapper?** Rename the wrapper's
`d3d9.dll` to `d3d9_chain.dll` and put it next to the patch's `d3d9.dll`; the
patch loads it in place of the system library. See
[docs/features/dll-chaining.md](docs/features/dll-chaining.md).

---

## Configuration (optional)

Copy [sh2-unofficial-patch.ini](sh2-unofficial-patch.ini) next to `d3d9.dll`
in the game directory to rebind or disable the hotkeys and to opt into a
faster camera zoom, a faster camera pan or a higher zoom-out limit. Every
setting is documented inside the file; without it the defaults apply (Stop
troops: `H`, attack-move toggle: `Mouse4`, stock camera speeds and zoom-out
limit).

Every one of those settings can also be changed in game with `Ctrl+Shift+O`,
which applies it to the running game and writes it back to the ini — see
[docs/features/settings-overlay.md](docs/features/settings-overlay.md).
See [docs/features/configuration.md](docs/features/configuration.md)
for details.

The ini also remembers the host's [match rules](docs/features/match-rules.md),
which are picked in the multiplayer lobby panel (`Ctrl+Shift+L`) rather than
in the settings panel, and whether
[multiplayer replays](docs/features/multiplayer-replays.md) are recorded
(off by default).

---

## Troubleshooting

**Game running slowly on a laptop?** Many laptops have two graphics chips, and
Windows may be running the game on the slower built-in one. To switch it:

1. Open Windows **Settings → System → Display → Graphics**.
2. Add `Stronghold2.exe` from the game directory, if it isn't listed.
3. Open its options, choose **High performance**, and save.
4. Restart the game.

**Game doesn't start, and no error appears?** Try the game after each step:

1. Open Task Manager → **Details**. If `Stronghold2.exe` is still listed, end it.
2. Check that `d3d9.dll` is still in the game directory. If it is gone, your
   antivirus may have removed it: look in **Windows Security → Virus & threat
   protection → Protection history**, or in your own antivirus.
3. If you downloaded the patch from its release page, right-click `d3d9.dll` →
   **Properties**. If there is an **Unblock** box, tick it and click OK.
4. On Windows 11, look in **Windows Security → App & browser control → Smart App
   Control settings**. If it is **On**, Windows may be blocking the patch: see
   [below](#smart-app-control).
5. Right-click `Stronghold2.exe` → **Properties → Compatibility**. Untick
   compatibility mode, **Disable fullscreen optimizations** and **Run this
   program as an administrator**.
6. Close overlay programs such as RivaTuner, MSI Afterburner or Discord.
7. Move `d3d9.dll` out of the game directory. If the game still doesn't start,
   the patch isn't the cause.

If it only starts without the patch, please [report it](#reporting-bugs). Include
your Windows version, graphics card and antivirus, and these from Event Viewer:

- **Windows Logs → Application**: any error that mentions `Stronghold2.exe`.
- **Applications and Services Logs → Microsoft → Windows → CodeIntegrity →
  Operational**: any event 3077 or 3033 that mentions `d3d9.dll`. These mean
  Windows blocked the file or did not accept its signature.

<a id="smart-app-control"></a>
**Blocked by Smart App Control?** This Windows 11 feature can block `d3d9.dll`
because the patch is not signed with a paid certificate. The game then closes
without a message. Windows has no way to allow just one file, so you can either:

- leave it on and play without the patch, by taking `d3d9.dll` out of the game
  directory, or
- turn it off on the settings page above. This removes that protection from your
  **whole PC**, not just this game. Your antivirus keeps running. Install all
  Windows updates first: older versions of Windows 11 cannot turn it back on
  without a reset.

Leaving it on is a perfectly reasonable choice.

---

## Debug Logging

Debug builds (`make debug`) write a `patch_debug.txt` log to the working directory when the game runs. This records the register context at each hooked call site. Release builds produce no log output and have zero logging overhead.

Log location: `<Stronghold 2 game directory>\patch_debug.txt`

---

## Reporting Bugs

If you've found a crash or other bug, please report it so it can be investigated and fixed.

### How to open a report

**Option 1 — GitHub** (preferred, keeps everything public and trackable):

1. Go to the [Issues page](https://github.com/B1naryVision/sh2-unofficial-patch/issues) on GitHub. (GitHub is a free website — you'll need to create an account if you don't have one.)
2. Click the green **New issue** button.
3. Give your issue a short title, e.g. *"Game crashes when catapult fires at a wall"*.
4. Fill in the description using the information below, then click **Submit new issue**.

**Option 2 — Discord** (if you'd rather not sign up for GitHub):

Send a direct message to BinaryVision (`196165954042986496`) on Discord with the same details listed below.

### What to include

**Required — describe what happened:**

- What were you doing when the crash or bug occurred? For example: Multiplayer, Kingmaker or a mission? Which units were involved, and roughly how far into the game it happened.
- What steps would someone else need to take to make it happen again? The more specific the better — "it crashed randomly" is hard to investigate; "it always crashes when I fire the catapult at knights in the process of mounting" can be fixed.

**Required — attach the Windows error log:**

Windows automatically records crash details. Here's how to find them:

1. Press **Win + R**, type `eventvwr`, and press Enter. This opens Event Viewer.
2. In the left panel, expand **Windows Logs** and click **Application**.
3. Look through the list for a red **Error** entry that appeared around the time of the crash. The source will usually be `Application Error`.
4. Double-click that entry to open it.
5. Copy the full text from the **General** tab and paste it into your report. The lines that start with *Faulting application name* and *Fault offset* are the most important.

If there is also a `patch_debug.txt` file in your Stronghold 2 game folder, please attach that too. (See [Debug Logging](#debug-logging) above for where to find it.)

**Optional but very helpful:**

- A short video or screen recording of the crash happening — even 10–15 seconds showing what you were doing just before the crash can make a big difference.

The more detail you can provide, the faster a fix can be found and verified.

---

## Contributing

This is an open reverse-engineering project. Contributions are welcome.

**Before submitting a fix:**

1. Document the bug in `docs/bugs/` — symptom, disassembly, root cause, game version/offset
2. Confirm the offset against a clean Steam install
3. Test the fix by reproducing the original crash scenario and verifying it no longer occurs
4. Add an entry to `CHANGELOG.md` and the fix table in this README

See [docs/architecture.md](docs/architecture.md) for technical background on the hook infrastructure, naming conventions, and safe patching patterns.

If an antivirus product flags a release, see [docs/antivirus-false-positive.md](docs/antivirus-false-positive.md) for why it happens and the report template to send the vendor.

---

## Acknowledgements

**Seth** — Contributor, creating the **Watch Your Multiplayer Matches Again** feature.

**TheSettler** — Primary multiplayer co-tester, invaluable in verifying that each release stays fully compatible with vanilla Stronghold 2 installs. Also a key source of ideas for improvements to the game.

**Ignite** — Ongoing assistance debugging patch loading issues on Windows 10, and a steady stream of ideas for features and fixes that have shaped the project's direction.

**SD7804** — Instrumental in finding the relevant memory locations for the end-of-game statistics feature.

---

## License

This project is released into the public domain under the [Unlicense](LICENSE).
