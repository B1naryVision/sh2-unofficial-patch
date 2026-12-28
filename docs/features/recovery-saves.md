# Multiplayer Recovery Saves

**Status:** Added in v0.11.0. Played on two PCs: after a desync, after a hard
crash, and from a match with about 2850 units.
**Affected version:** Stronghold 2 Steam v1.5.0
**Config**: `[replay] MaxRecoverySaves` and `[replay] RecoverySeconds`. Needs
`[replay] RecordMultiplayer=1` on at least one PC in the match.

---

## What it does

A multiplayer match that ended in a desync or a crash can be continued. The match is saved
from its [replay](multiplayer-replays.md) as a **recovery map**, which the host picks in a
normal multiplayer lobby. Nothing is saved during the match itself, so there is no extra
stutter.

1. After the crash, load the replay and open the replay panel (`]`).
2. **Skip to end, save** saves the match a chosen number of seconds before the recording ends
   (slider, 0 to 120). **Save here** saves the moment being watched.
3. Host a multiplayer lobby and pick the map `Recovery_<date>_<players>`. The other players
   receive it from the host like any map.
4. Give out the castles on the lobby's map (click one castle, then another, to swap them), then
   start.

The match goes on where it was saved: date, treasuries, buildings, troops, popularity, honour
and match rules. Not everyone has to be there. A castle nobody takes stays as it is, idle, the
same as when a player leaves a match.

## In the lobby

With a recovery map picked, a panel covers the starting-gold and rank settings, which a running
match does not use. It shows the saved match's map with each player's land in their colour, who
played each castle, and who plays it now. It has no controls.

- A player with the same name as in the saved match is given their old castle, once. After that
  the host's choice stands, and any player can be given any castle.
- The [match rules](match-rules.md) are the ones the match was played with and cannot be changed.
- **Start does nothing** until every player has a patch that can continue a recovered match,
  supports those rules and holds a castle, and there are no computer players. A player who is
  connected but not in the Steam lobby also blocks it, since their patch cannot be read. The
  panel says what is missing.
- If the replay had stopped matching the real match before the save, the replay panel and the
  lobby both say from when.

## Making the map

`recoverySave.cpp` calls the game's own `SaveGame` on the replay, between `keyframeSaveBegin`
and `keyframeSaveEnd`, so the replay can play on afterwards. It waits for a moment with no
command or building in flight, since a save would lose those.

The file is an ordinary save with the map extension (`.s2m`). A save starts with two lists of
named fields, and the patch adds its own there; the game ignores names it does not know:

| Field | Contents |
| --- | --- |
| `recovery` | Format version, 1 |
| `recoveryRules`, `recoveryRankCap` | Match rules in force |
| `recoveryKothTarget`, `recoveryKothHill`, `recoveryKothEstate`, `recoveryKothTile`, `recoveryKothPoints<castle>` | The hill and score of a [King of the Hill](king-of-the-hill.md#replays-and-recovery) match; absent without the rule, points only when above 0 |
| `recoveryMaker` | Recorder id of the install that made it |
| `recoveryLocal` | Player slot of whoever recorded the match |
| `recoveryDiffersAt` | Second at which the replay stopped matching the match; absent if it never did |
| `recoveryPlayer<slot>` | `alive castle colour team name` |
| `recoverySettings<slot>` | That player's own settings, below |

When a new map would go past `MaxRecoverySaves`, the oldest are deleted: only maps this install
made and that still have a `Recovery_` name.

The game refuses a map from the host if a file with that name exists, even with other contents,
and the guest could then never start. When the host offers a recovery map under such a name, an
outdated recovery map from another host is deleted, and one made on this PC is renamed.

## Starting the match

The stock start (`S2Game::startSession`) loads the map and then builds a new match on it:
calendar, treasuries, starting troops and castles are reset. For a recovery map the patch
replaces it on every client (`recoveryStart.cpp`):

1. Load the save with the Load menu's own function. The heap is zeroed while it loads
   (`zeroedHeap.cpp`): the engine leaves fields unset that a save does not store, and a process
   that has already played a match would otherwise start from different values.
2. Repair two building fields a load gets wrong: the Monastery's clock and the siege tunnel's
   "first engineer" flag ([replay-seeking.md](replay-seeking.md)).
3. Clear the selection and control groups, which are those of the replay's viewer, and count
   selections on from the highest number in use. Otherwise orders reach groups of the old match.
4. Attach the lobby's players to the castles they were given.
5. Switch the saved match rules on before the first update. No rules line is posted.

A recovered match is recorded like any other. Its replay starts from a copy of the recovery map
rather than a new save, because a save loses the order of units on their tiles.

## Auto-market values and control groups

The game never sends these to the other players. During a match every patched client shares its
own through Steam lobby member data (`sh2own0` to `sh2own10`), at most once a second and only
when they change. A recording logs everyone's in the sidecar section `PLYR`, a recovery map
carries what each castle had, and whoever takes the castle gets them back. A control group is
cut at roughly 975 units. Replays from before v0.11.0 have none.

## Patch offsets

| Site | RVA | Use |
| --- | --- | --- |
| `S2Game::startSession` | `0x2b370` | Start of a recovered match |
| `S2Game` vtable, "match runs" | `0x508484` (stock `0x27520`) | Rules on, recording starts |
| Lobby screen message handler | `0x5e2c54` (stock `0x2a25c0`) | Refuse Start |
| Lobby listener, map offered | `0x5e2c48` (stock `0x29f040`) | Replace an outdated map |
| `operator new` imports | exe `0x500240`, `dragonfly.dll` `0x3c0ec` | Zeroed heap, only during a load |

## Known limits

- The replay file is written every 10 to 60 seconds. If the recording PC itself crashes hard, up
  to the last interval is missing.
- Units start within a few percent of a tile of where they stood.
- Computer players are not supported.
- Peace time is not carried over.
- v0.10.0 can watch the replay of a recovered match, but shows the original players' names and
  may drift if a siege tunnel was being dug at the save.

## Multiplayer Compatibility

**Requires all clients**, and enforces it: Start is refused unless every player in the lobby
and the network session advertises the recovery capability (`CAP_RECOVERY`, `0x2000`, see
[patch handshake](patch-handshake.md)). The version string is not compared. A later change to
how a recovered match starts or what it restores must take a new bit. All other matches are
unaffected; players without the patch never read the shared settings.
