# Multiplayer Browser Hides Hosts in Distant Regions

**Status**: Fixed (unreleased). Not yet confirmed by a playtest between regions.
**Severity**: Players in different parts of the world cannot find each other's games
**Game version**: Steam build v1.5.0, `ffonlinelib.dll` timestamp `0x5e9e199e`

---

## Symptom

A host's lobby is missing from the multiplayer browser for some players, typically across
regions (a US player not seeing a German host). It is hit or miss, and the same player can
still join through a Steam invite.

---

## Root Cause

Before each search the game tells Steam how far away to look, and it always asks for the
default range. The request is in the function at VA `0x7e0720`, the only place in the exe
that asks for a lobby list:

```asm
7e07b5  mov  ecx, [esi+4]        ; OnlineLobbyLister
7e07b8  test ecx, ecx
7e07ba  je   0x7e07cd
7e07bc  push 1                   ; range
7e07be  call [0x9009a8]          ; SetLobbyListingRange
7e07c4  mov  ecx, [esi+4]
7e07c7  call [0x9009ac]          ; RequestLobbyList
```

`SetLobbyListingRange` (`ffonlinelib.dll` VA `0x10008770`) only stores the value at
`lister+0x18`. `RequestLobbyList` (`0x10008780`) passes it unchanged to `ISteamMatchmaking`
v009 slot 9 (`+0x24`), `AddRequestLobbyListDistanceFilter`, and then calls slot 4 (`+0x10`),
`RequestLobbyList`. It sets no other filter.

| Value | Steam's `ELobbyDistanceFilter` |
| --- | --- |
| 0 | Close: same region |
| 1 | Default: same region and nearby ones (**stock**) |
| 2 | Far: about halfway around the world |
| 3 | Worldwide: no distance limit (**patched**) |

Steam works out distance on its servers from the player's IP address. That probably explains
the hit-or-miss part, but it cannot be checked from the game.

An invite carries the lobby's id, so the game joins it without searching.

---

## Fix

`src/patches/lobbySearchRange.cpp`. One byte, always on, no setting:

| Site | Before | After |
| --- | --- | --- |
| VA `0x7e07bd` (RVA `0x3e07bd`) | `01` | `03` |

The install checks the 11 stock bytes from RVA `0x3e07b5` and the call's base-relocated
operand against a rebuilt address, and does nothing if either differs.

---

## Multiplayer Compatibility

Safe for version mismatch. Only the player who is searching needs the patch; the host can be
unpatched. It changes which lobbies are listed and no simulation state, so it is not a match
rule and replays are unaffected.

---

## Known Limits

- Distant hosts are now listed, and matches with them can lag more. The browser does not show
  how far away a host is.
- An unpatched player still cannot see distant hosts. Patching the host does not help them;
  they need the patch themselves, or an invite.
- Steam sorts results nearest first and limits how many it returns, so if the list is ever
  full it is the most distant lobbies that are left out.

---

## Verification

Still to do. While a lobby is open that a player in another region cannot see, have that
player install the patch and search again. The lobby should appear, and nearby lobbies should
still be listed.
