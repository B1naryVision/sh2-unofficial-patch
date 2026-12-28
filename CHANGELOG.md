# Stronghold 2 Unofficial Patch — Player Changelog

---

## [Unreleased]

### [Feature] - Change the Game's Own Keys

- **What the issue was:** The game's keys could not be changed, even the ones you never use or that sit in an awkward place.
- **What we changed:** Open the settings menu (`Ctrl+Shift+O`), click a shortcut and press the key you want. This works for panning, rotating and zooming, opening the barracks, market and other buildings, wall types, pause, game speed and the ten taunts, as well as for the patch's own shortcuts. If the key was already used for something else, the new shortcut takes it and the menu tells you what lost it. Everything starts on the normal keys, each page has a button that puts it back, and group numbers, `Enter` and `Esc` stay as they are. Only you need the patch.

### [Feature] - Settings Menu With Pages

- **What the issue was:** The settings panel had grown into one long list, with small text on smaller screens.
- **What we changed:** It is now a menu with six pages: Camera, Troops, Castle, Interface, Multiplayer and Replays. Each page has its keys and its options together. You can also change the key that pauses a replay, and switch single-player recording and ally vision on or off there.

### [Fix] - Formation Keys No Longer Move the Camera

- **What the issue was:** If you put one of the patch's shortcuts on a key the game already used, such as a formation on `R`, pressing it did both things at once. The attack-move key also worked while you were typing in chat.
- **What we changed:** A shortcut now has its key to itself, and the attack-move key is ignored while you type.

### [Feature] - King of the Hill

- **What the issue was:** Stronghold Legends has a King of the Hill mode, but in Stronghold 2 the only way to win a multiplayer match was to destroy every enemy lord.
- **What we changed:** The host can click King of the Hill in the lobby panel and choose how many points win. One village near the middle of the map becomes the hill, and a team scores while it alone has troops at the flag. A green ring on the ground marks where troops count, a panel shows everyone's points, and `I` moves the camera to the hill. Destroying every enemy lord still wins too. Computer players do not try to take the hill, a few maps have no village to use as one, and everyone in the match needs this version of the patch.

### [Fix] - Replays No Longer Miss an Order From the First Moments

- **What the issue was:** An order given at the very moment a multiplayer recording started could be missing from the replay. A player might never get their first market, for example, and the rest of the replay then went wrong from there.
- **What we changed:** The patch now checks that the start of the recording has every order, and starts the recording again if one is missing. That can add another very short pause in the first seconds of a match. Replays recorded before this fix cannot be repaired, but another player's replay of the same match may be fine.

---

## [0.11.0]

### [Fix] - Troops on Siege Towers Fly Off When Hit

- **What the issue was:** With troops riding a siege tower, a soldier knocked over by a ballista bolt or a catapult stone stayed on top of the tower, lying down, instead of flying off. Swordsmen and other close-combat troops on a tower could also hit enemy buildings next to it, which they could never reach from up there.
- **What we changed:** A soldier knocked off the tower now flies off and lands beside it, and if he survives the fall he gets up and takes orders again. Troops riding a tower no longer attack buildings. It is always on in single player, and on in any multiplayer match where every player has this version of the patch; with someone on an older version, towers work as before.

### [Fix] - Troops Thrown by a Hit No Longer Hang in the Air

- **What the issue was:** A soldier thrown through the air by a ballista or catapult hit, and told to stop before he landed, stayed floating in the air for the rest of the match. Nothing could kill him, and he could still attack buildings below him.
- **What we changed:** A thrown soldier now always comes down, whatever order he is given in the air, and the fall decides whether he lives as usual. A soldier already stuck in the air in a saved game comes down when the game is loaded. It is always on in single player, and on in any multiplayer match where every player has the patch.

### [Feature] - Continue a Multiplayer Match After a Crash

- **What the issue was:** When a multiplayer match went out of sync or crashed, it was over, however long you had been playing.
- **What we changed:** If someone in the match was recording replays, you can save the match from the replay and carry on. Load the replay, open the replay panel (`]`) and click "Skip to end, save". Then host a multiplayer lobby, pick the map called "Recovery" with the date and the players' names, give out the castles and start. Buildings, troops, gold, date and match rules are as they were, and so are each player's auto-market settings and control groups. Not everyone has to be there: a castle nobody takes simply stands idle. Everyone in the lobby needs a patch version that can continue a recovered match, and computer players are not supported. The patch keeps your 5 newest recovery saves, which you can change in the settings panel.

### [Fix] - Players Outside the Steam Lobby Are No Longer Overlooked

- **What the issue was:** A player can be connected to a multiplayer game without being in its Steam lobby, and the patch could not see their version, so the host could switch on match rules they might not have.
- **What we changed:** Such a player now shows in the lobby panel as "not in the Steam lobby", and the match is played with the normal rules until they rejoin the lobby.

### [Fix] - The Host's Replays No Longer Go Wrong

- **What the issue was:** On maps with estates nobody plays, a replay recorded by the host could put one of their buildings in a different place than in the real match, and slowly drift away from it.
- **What we changed:** New replays play those buildings exactly as they were placed. Replays the host has already recorded can still go wrong, but another player's replay of the same match is fine.

### [Feature] - Keys for Troop Formations

- **What the issue was:** Changing the formation of your troops meant finding and clicking the Line, Column, Defensive Knot or Open Order button on the troop panel every time.
- **What we changed:** Number pad 1 puts your selected troops into Line, 2 into Column, 3 into Defensive Knot and 4 into Open Order, exactly as the buttons do: the matching button lights up and your troops answer with the same line. You can change the keys, or switch them off, in the settings panel. Only you need the patch.

### [Feature] - See Who a Multiplayer Match Is Waiting For

- **What the issue was:** When one player's connection dropped out, the match froze for everyone for up to 25 seconds, and the game only said "Waiting for players..." without saying who.
- **What we changed:** If the match stands still for more than a second, a small panel at the top of the screen names the player it is waiting for and how long it has been, and says when the game will drop them if nothing is arriving from them. If nobody at all is answering, it tells you to check your own connection. It does not make the wait shorter. Only you need the patch, and you can switch it off in the settings panel.

### [Feature] - Lag Buffer for Multiplayer Matches

- **What the issue was:** In matches with many players, especially across long distances, the game kept stopping for everyone whenever a single message arrived a moment late.
- **What we changed:** The host can set a lag buffer of 1 to 3 turns in the lobby panel. Everyone's game then sends its orders a little earlier, so a late message has time to arrive. In return, your troops respond about a tenth of a second later for each turn. It is off unless the host picks it, and everyone in the match needs this version of the patch. It cannot help when a player's computer is too slow, or when a connection drops out for longer than that.

### [Fix] - Recording a Match No Longer Disturbs It

- **What the issue was:** With multiplayer replays switched on, saving the start of the replay could shift moving troops very slightly on your computer but not on anyone else's, which could put the match out of sync and send everyone back to the main menu.
- **What we changed:** Recording now leaves the running match exactly as it was. We have not confirmed that this caused any particular match to go out of sync, so please keep reporting it if it happens. Your older replays still play.

### [Feature] - Ping in the Lobby Panel

- **What the issue was:** You could only check the connection to other players once the match had started, by typing !ping in chat.
- **What we changed:** The lobby panel now shows your ping to each player before the match starts, updated every couple of seconds. Players without the patch show "n/a", because their game cannot answer.

### [Fix] - Hosts in Other Parts of the World Now Show Up

- **What the issue was:** The multiplayer list only showed games hosted in or near your own part of the world, so a player in the US might not see a host in Germany and could only join through a Steam invite.
- **What we changed:** The list now asks for games from everywhere. Only the player looking for a game needs the patch, not the host. Matches with someone far away can lag more. If a host is still missing from your list, please tell us.

---

## [0.10.0]

### [Feature] - Total Gold and Honour Earned in the Statistics

- **What the issue was:** The end-of-game statistics and the replay panel listed gold and honour by source, but you had to add them up yourself to see who had earned the most.
- **What we changed:** Both lists now end with a total for each player. The end-of-game row that was labelled "Honour (total)" only ever showed the honour a player had left to spend, so it now says "Honour (unspent)".

### [Fix] - Typing in Chat No Longer Stops Your Troops

- **What the issue was:** Typing the letter H in the in-game chat also pressed the Stop troops shortcut, so your selected troops stopped in the middle of what they were doing.
- **What we changed:** The Stop troops shortcut is now ignored while you are typing in chat.

### [Feature] - Peace Time Countdown

- **What the issue was:** Players who agreed on a few minutes of peace at the start of a match had to keep time themselves, and nobody could be sure when it was over.
- **What we changed:** The host can set a peace time in the lobby panel, from 5 to 60 minutes. When the match starts the host's game announces it in chat, every player with the patch sees a countdown at the top of the screen, and when it runs out the host's game posts "PT Over". It counts real minutes, so a slow or laggy match does not stretch it, and pausing does not stop it. Only the host needs the patch; it does not stop anyone attacking.

### [Feature] - The Patch's Panels Now Look Like the Game's Own Menus

- **What the issue was:** The patch's panels (settings, lobby, auto-market, end-of-game statistics and the replay viewer) were plain grey boxes that looked out of place in Stronghold 2.
- **What we changed:** They now use the game's own leather backgrounds, gold frames, buttons, switches and lettering, taken from your own copy of the game. The settings and lobby panels wear the ornate frame from the game's settings screen, and the panels shown over the battlefield get a lighter gold edge so they hide less of the map. Nothing about how they work has changed.

### [Fix] - Disease Near the Top of the Map No Longer Crashes the Game

- **What the issue was:** When disease spread near the top edge of the map, a sick unit staggering away could pick a spot off the map, and the game could close to the desktop. Whether it crashed depended on the computer, and in multiplayer the players' games could disagree about where the unit went.
- **What we changed:** A sick unit near any edge of the map now only staggers to a spot on the map, or stays where it is if it cannot find one. It is always on in single player, and on in any multiplayer match where every player has the patch.

### [Fix] - Steam Messages Can No Longer Crash the Game

- **What the issue was:** Steam sometimes sends the game short warning messages, and a message containing certain characters could close the game to the desktop.
- **What we changed:** The game now ignores those messages, which players never saw anyway. We have not confirmed that this was behind any particular crash, so if the game still closes on you, please keep reporting it.

### [Feature] - Troops Can Ride Siege Towers, as a Match Rule

- **What the issue was:** Troops could only get on a siege tower once it was pushed against a wall, so archers could not ride one into battle and shoot from the top while it rolled forward.
- **What we changed:** With "Troops ride siege towers" switched on, select foot soldiers and right-click one of your own siege towers (the cursor turns into a ladder over a tower they can board): they walk over and take their places on top, up to 25 per tower, then move with it and fight from there. They stay on when you move the tower or dock it against a wall, and the Dismount key (U) sets them down behind it: all of them with the tower selected, or just the riders you select. If the tower is destroyed they fall off. In multiplayer the host switches it on in the lobby panel and it only takes effect when every player has the patch; in single player your own choice in the settings file decides it.

### [Feature] - Disbanded Troops Can Walk Home Again, as a Match Rule

- **What the issue was:** Since Firefly's patch 1.4.1, a disbanded troop's peasant appears safely at one of your hovels, and there was no way to play with the older rule where it turns into a peasant on the spot and has to walk back to the castle.
- **What we changed:** The host can switch on Decom/Recom in the lobby panel. A disbanded troop then turns into a peasant where it stood and walks back to the keep. It can be recruited again straight away, but until then it is out on the field where the enemy can catch it. If there is no way home from where it stood, it appears at a hovel as usual. It only takes effect when every player has the patch, and it applies to AI players too.

### [Feature] - Cap Everyone's Rank, as a Match Rule

- **What the issue was:** There was no way to hold a match to a lower rank, so every lord, the AI included, could climb all the way to Duke and unlock everything that comes with it.
- **What we changed:** The host can pick a highest rank for the match in the lobby panel, from Freeman to Earl (Freeman means nobody is promoted at all). Nobody, AI lords included, can be promoted past it, and the promotion screen shows that rank as the highest. Anyone who starts the match above it keeps their rank but cannot go higher. It only takes effect when every player has the patch, and a chat message at the start tells everyone the cap.

## [0.9.1]

### [Fix] - Replays of Busy Match Starts No Longer Go Wrong

- **What the issue was:** If someone placed a building or gave an order in the first moments of a match, especially over a laggy connection, that order could be left out of the replay, so the replay slowly drifted away from the real match and later deletes of stockpiles and other buildings did nothing.
- **What we changed:** The replay now waits until no player's order is still on its way before it starts recording, so every order from the first moment on is in it. Replays recorded before this fix that already drifted still do; new ones play the match as it went.

## [0.9.0]

### [Fix] - Loading a Save No Longer Crashes With Ballista Auto-Fire On

- **What the issue was:** With field ballistae firing by themselves, loading a save in which a ballista was aiming at a target crashed the game as soon as it started.
- **What we changed:** A ballista now checks its target properly after a load, so the save loads and the ballista carries on shooting at the same target.

### [Fix] - Replays No Longer Play the Recording Player's Orders

- **What the issue was:** While watching a replay you heard the marching, hooves and siege engines of every order the recording player gave, wherever you were looking on the map.
- **What we changed:** Those order sounds stay silent while a replay plays, so you only hear what is happening where you are watching. Everything else sounds as it did, and nothing changes in your own games.

### [Fix] - Bug Fixes Now Work in Kingmaker and the Campaign

- **What the issue was:** The bug fixes that switch themselves on in multiplayer were meant to be always on in single player, but in Kingmaker and almost every campaign mission they stayed off, so disbanding could still hand back extra peasants, ranged troops could still ignore move orders, and outlaws filling a moat could still crash the game.
- **What we changed:** Every one of those fixes is now on in any single-player game, including Kingmaker, campaign missions and loaded saves. The patch panel on the Kingmaker setup screen now says so, instead of waiting for a Steam lobby and listing every rule as unavailable. Multiplayer is unchanged.

### [Feature] - Troops Answer Attack Orders

- **What the issue was:** Troops always said something when you ordered them to move, but stayed silent when you ordered an attack, even though the game ships with recordings of them doing just that.
- **What we changed:** One of your selected troops now answers an attack order with its own attack line, a different one depending on whether the enemy is stronger or weaker than it is. Only you hear it, so it works in any multiplayer match, whether or not the other players have the patch. You can turn it off in the settings panel (Ctrl+Shift+O).

### [Fix] - Outlaws No Longer Crash the Game While Filling a Moat

- **What the issue was:** When outlaws were sent to fill in a moat and stopped on the way to throw javelins at defenders on the walls, the game could close to the desktop. Whether it crashed depended on the computer, which is why some players never saw it and others found it went away in Windows 7 compatibility mode.
- **What we changed:** An outlaw that gets distracted on its way to the moat now simply picks another nearby patch of moat to fill, or goes back, instead of crashing the game. In multiplayer the fix switches itself on for any match where every player has a patch version that supports it, with nothing for the host to set, and the lobby panel shows it; with anyone missing it, the match keeps the old behaviour so it stays in sync. In single player it is always on.

### [Feature] - Skip Ahead and Jump Back in Replays

- **What the issue was:** A replay could only be watched from the start and straight through, so getting to the fighting meant sitting through the whole peace time first, and a moment you missed was gone.
- **What we changed:** The replay panel (`]`) now shows the match time on a timeline. Click a point on it, use the skip-ahead and jump-back buttons, or press `.` and `,` to go a minute either way, and the replay races to that point with sound effects muted, then plays on exactly as the match went. Press `P` or Stop to end it early. While you watch, the replay keeps a resume point for every minute of the match (saving one can cause a very short pause about once a minute), so jumping back takes a moment wherever you are; if a resume point ever fails to match the recording, the replay notices and starts again from an earlier one, so what you see is always the match as it was played.

### [Feature] - Replays Are Named After the Teams

- **What the issue was:** Every replay in the Load menu was named only by the date and time, so it was hard to tell which match was which.
- **What we changed:** A new replay is now named after the players and their teams, for example `Alice+Bob vs Carol+Dave` followed by the date. Each player's name is cut to 10 characters so the list stays readable, and replays you already have keep their old names and still play.

---

## [0.8.1]

### [Fix] - Crash When the Game Closes While Starting Up

- **What the issue was:** If the game closed while it was still opening, whether you closed the window or something else made it quit, it crashed on the way out and Windows reported a crash in Stronghold 2.
- **What we changed:** The game now closes cleanly at any point during startup.

### [Fix] - Army Size Warning Matches the 550 Unit Cap

- **What the issue was:** With **Unit cap 550** switched on, the advisor still warned that your army was nearly full at the normal cap for the lobby size (from 342 units with eight players), long before you were anywhere near 550.
- **What we changed:** With the match rule on, the warning now comes at 530 units, 20 short of the raised cap, just as it does 20 short of the normal cap in every other match.

---

## [0.8.0]

### [Feature] - Destroyed Mantlets and Cats Stop Blocking Shots

- **What the issue was:** A destroyed Mantlet or Cat kept catching every arrow, bolt and stone until it had finished collapsing, so a stack of shields went on protecting the troops behind it for several seconds after the front one was gone.
- **What we changed:** The host can switch on **Dead shields let shots through** in the lobby panel. A shield then stops catching shots the moment it is destroyed, so the next shield in the stack, or the troops behind it, are hit straight away. Like every match rule, it only takes effect when every player has a patch version that supports it; otherwise shields behave as before.

### [Feature] - Full-Size Armies in Every Lobby Size

- **What the issue was:** The more players in a match, the smaller everyone's army had to be: 550 units each in a two-player game, but only 425 with four players and 362 with eight.
- **What we changed:** The host can switch on **Unit cap 550** in the lobby panel, and every player can then field 550 units however many are in the match. Like every match rule, it only takes effect when every player has a patch version that supports it; otherwise the normal cap applies.

### [Fix] - Archers and Crossbowmen Now Follow Move Orders in a Fight

- **What the issue was:** When archers, crossbowmen or axe throwers were in a fight, some of them often ignored a move order and kept shooting, even when you ordered them away from the enemy, so you had to click again and again to get them all moving.
- **What we changed:** Ranged troops now keep to a move order until they get there, then pick targets as before. They no longer drop it to shoot at whatever is in range in the moment before they start walking. In multiplayer the fix switches itself on for any match where every player has a patch version that supports it, with nothing for the host to set, and the lobby panel shows it; with anyone missing it, the match keeps the old behaviour so it stays in sync. In single player it is always on.

### [Fix] - Wheat Farmers and Candle Makers No Longer Turn to Crime

- **What the issue was:** Wheat farmers and candle makers often get stuck inside their buildings, and when one of them turned to crime there the guards could not reach them, so the only way out was to tear the building down.
- **What we changed:** Wheat farms and candle makers' workshops are now left out of crime, the same way the game already leaves out the gong pit and the falconer's post, so crime comes from other workers instead. In multiplayer the fix switches itself on for any match where every player has a patch version that supports it, with nothing for the host to set, and the lobby panel shows it; with anyone missing it, the match keeps the old behaviour so it stays in sync. In single player it is always on.

### [Feature] - No Market Matches

- **What the issue was:** Players agreed on "no market" games among themselves, but nothing stopped anyone from building one, so the rule only held as long as everyone kept their word.
- **What we changed:** The host can switch on **No market** in the lobby panel. For that match nobody, including AI players, can build a Market or buy and sell at one, even at a Market that comes with the map, and the auto-market stays idle. The Carter's Post still works as normal. The Market is still listed in the build menu, but placing one does nothing. Like every match rule, it only takes effect when every player has a patch version that supports it.

### [Feature] - Watch Your Multiplayer Matches Again

- **What the issue was:** Stronghold 2 has no replays, so once a multiplayer match ended the only record of it was what the players remembered.
- **What we changed:** Switch on **Multiplayer replays** in the settings panel (`Ctrl+Shift+O`) and every multiplayer match you play is saved as a replay you can watch from the Load menu, with live stats for every player, a game speed slider, pause and a free camera. A replay plays under the same match rules the match had, so ballistae that fired by themselves in the match fire in the replay too. It is off by default while it is still experimental, because recording saves the game a moment after the match starts, which can cause a short pause for everyone.

### [Fix] - Rapid-Clicking Disband No Longer Hands Back Extra Peasants

- **What the issue was:** Clicking Disband quickly on a group of soldiers gave back more peasants than there were soldiers, a free-peasant exploit, and fixing it for only some players in a match would have thrown the game out of sync.
- **What we changed:** Each disbanded soldier now returns exactly one peasant. In multiplayer the fix switches itself on for any match where every player has a patch version that supports it, with nothing for the host to set, and the lobby panel shows it; with anyone missing it, the match keeps the old behaviour so it stays in sync. In single player it is always on.

### [Feature] - Host-Chosen Match Rules, Starting With Ballista Auto-Fire

- **What the issue was:** Field ballistae stopped aiming and firing by themselves in an official update, and there was no way to bring that back for multiplayer without everyone in the match needing the same change.
- **What we changed:** The host can now switch on extra match rules by clicking them in the lobby panel, starting with field ballistae that aim and fire by themselves like tower ballistae. A rule only takes effect when every player in the lobby has a patch version that supports it — everyone's lobby panel shows which rules are on, and a rule someone cannot use is marked unavailable and cannot be switched on. When the match starts, a chat message tells everyone which rules are in play. With anyone missing the patch, the match is played with the normal rules.

### [Feature] - See Who Has the Patch Before the Match Starts

- **What the issue was:** The only way to check other players' patch versions was `!ver`, and chat only works once a match has started, so you could not tell before pressing Start whether everyone had it.
- **What we changed:** A small panel in the corner of the multiplayer lobby now lists every player, their patch version and who is hosting, and says whether everyone has the patch. It appears by itself in the lobby; press **`Ctrl+Shift+L`** to hide or show it (the key can be changed in the settings panel). It only shows on your own screen, so it stays compatible with players who do not have the patch.

### [Feature] - See Which Patch Version Everyone Has With `!ver`

- **What the issue was:** There was no way to tell whether the other players in a multiplayer game had the patch, or which version, so there was no safe way to ever offer optional game rules that need everyone to have it.
- **What we changed:** The patch now quietly tells the other players in a Steam lobby which version you have. Type `!ver` in chat during a multiplayer game and everyone sees each player's version and who is hosting; players on version 0.7 or older, or without the patch, show as "0.7 or older". This is the groundwork for letting the host switch on optional rules in future. It changes nothing in the game itself, so it stays compatible with players who do not have the patch.

### [Fix] - Occasional Stuttering With the Intro Skip

- **What the issue was:** Skipping the intro videos could make the game stutter now and then during play, because watching those videos had been quietly keeping the game's timing precise for the rest of the session.
- **What we changed:** The patch now keeps the game's timing exactly as precise as it is after watching the intro, so play is as smooth as before, and the intro is still skipped.

### [Feature] - Use the Patch Together With DXVK, ReShade and Other Graphics Add-ons

- **What the issue was:** Graphics add-ons such as DXVK, ReShade and dgVoodoo need the same file name in the game folder as the patch, so you had to choose between them.
- **What we changed:** Rename the add-on's `d3d9.dll` to `d3d9_chain.dll` and put it next to the patch's `d3d9.dll`; the patch loads it for you and both work together. Without that file nothing changes. Only your own machine is affected, so it stays compatible with players who do not have the patch.

---

## [0.7.0]

### [Improvement] - Change Every Patch Setting From Inside the Game

- **What the issue was:** Only the patch's keyboard shortcuts could be changed in game. Everything else — camera zoom speed, how far you can zoom out, camera pan speed, how many units a Shift-click recruits, the size of the patch's own panels — lived in a text file you had to edit with the game closed. Worse, these are settings you can only judge by feel, so finding a camera speed you liked meant guessing a number, starting the game, deciding it was wrong, quitting, and guessing again.
- **What we changed:** The settings panel (**`Ctrl+Shift+O`**) now has a control for every setting the patch has: a slider for the numbers, a switch for the on/off choices, alongside the shortcuts that were already there. Changes take effect as you make them — drag the camera speed slider and the very next nudge of the camera moves at the new speed — and are saved for next time. You can still push the mouse to the edge of the screen or roll the wheel while the panel is open, so you can feel a camera setting without closing anything. Settings that were off when the game started can now be switched on without a restart.

### [Fix] - Antivirus and Browser Warnings on Download

- **What the issue was:** Downloading the patch could bring up a browser warning, and more recently an antivirus alert calling the file a virus. It is a false alarm — the patch loads into the game and edits its behaviour in memory, which is normal for a mod but looks like the kind of thing scanners are built to catch — but there was nothing in the file to say who made it, which made the guess worse.
- **What we changed:** The patch file now carries proper details of what it is, who made it and where the source code lives, so its file properties name the project and link to the source instead of sitting blank, and it is built with the modern safety settings Windows expects. Every release also comes with checksums and a build record on GitHub so anyone can confirm the file was built from the public source. If your antivirus still objects, please report it to us with the exact name it gives the detection.

### [Feature] - Move the Camera Around the Map Faster

- **What the issue was:** Moving the view across the map was slow, and slower than it looked because the camera took over a second to get up to full speed, so crossing a large map meant holding a key down and waiting.
- **What we changed:** Set `PanSpeedMultiplier` under `[camera]` in `sh2-unofficial-patch.ini` to move the camera faster — 2.0 is twice the normal speed. It applies both to the keyboard keys and to pushing the mouse against the edge of the screen, and the camera gets up to speed proportionally quicker too. As in the stock game, it stays faster the further you are zoomed out. Off by default, and only your own view changes, so it stays compatible with players who do not have the patch.

### [Feature] - See Who Is Lagging With `!ping`

- **What the issue was:** When a multiplayer game turned choppy there was no way to tell who was struggling, so it came down to guesswork and finger-pointing, and the game's own "Latency" column in the game list has never shown anything.
- **What we changed:** Type `!ping` in chat during a multiplayer game and everyone sees a message listing the round-trip time to each player, so the lobby can decide together what to do about it. Players without the patch still see the results, though their own time shows as "n/a" until they install it.

### [Fix] - Games Already in Progress Clutter the Multiplayer Browser

- **What the issue was:** The multiplayer game list showed games that had already started alongside ones you could actually join, and clicking one did nothing at all — no message, no explanation — so finding a joinable game meant working through them by trial and error.
- **What we changed:** Games that have already started are now left out of the list, so everything you can see is something you can join. Only you need the patch for this to work: the list is filtered on your own machine, and games hosted by players without the patch are filtered out just the same.

### [Fix] - Statistics Panel Stayed on Screen in the Campaign

- **What the issue was:** After finishing a campaign mission, clicking on to the next mission left the end-of-game statistics panel drawn over the new mission, and nothing would clear it short of going back to the main menu.
- **What we changed:** The panel now disappears as soon as you leave the victory or defeat screen, whichever way you leave it — on to the next mission, restarting, or back to the main menu.

### [Feature] - Zoom Out Much Further

- **What the issue was:** The camera stopped zooming out very early, so on a wide monitor you could only ever see a small part of your castle at once and had to move the view constantly to follow a battle.
- **What we changed:** Set `ZoomOutLimit=Auto` under `[camera]` in `sh2-unofficial-patch.ini` and you can pull back much further, stopping at the point where the view stops holding up. There is nothing to tune: the stopping point is worked out from the size of the map you are playing and the angle of your camera, so it suits small and large maps alike, and looking straight down reaches further than a tilted view does. Off by default, and only your own view changes, so it stays compatible with players who do not have the patch.

---

## [0.6.1]

### [Fix] - Patch Panels Were Unreadable on Some Screens

- **What the issue was:** The auto-market panel, the settings panel and the end-of-game statistics looked right for some players and badly wrong for others — text spilling out of the input boxes, labels running into the controls next to them, and lines pushed off the edge of the panel. The cause was Windows' display scaling (the 125% or 150% setting many laptops): the patch grew the text with it, but not the boxes around the text. That is why two players on the same 1920x1080 could see completely different results. Separately, at 1280x720 and 1024x768 the bottom of the auto-market panel ran off the screen entirely, and on very large screens the panels were uncomfortably small.
- **What we changed:** The panels are now sized from the text they actually contain and scaled to the game's resolution instead of your Windows display scaling, so they look the same everywhere and nothing clips. A panel too large for the screen shrinks itself to fit rather than losing its bottom rows. If you would like them larger or smaller than the automatic size, set `Scale` under `[ui]` in `sh2-unofficial-patch.ini` to a percentage between 50 and 300.

---

## [0.6.0]

### [Improvement] - End-of-Game Statistics Draw More Reliably

- **What the issue was:** The statistics panel was a separate window floating over the game, which could sit behind it in full screen, flicker when switching windows, and never showed up in screenshots.
- **What we changed:** The statistics are now drawn as part of the game's own picture, so they appear reliably in both full screen and windowed play, come back cleanly after alt-tabbing, and are included when you take a screenshot.

### [Feature] - In-Game Settings Panel for Shortcuts

- **What the issue was:** Changing any of the patch's shortcuts meant quitting the game, opening `sh2-unofficial-patch.ini` in a text editor and typing the right key name — awkward for anyone who would rather not edit config files.
- **What we changed:** Press **`Ctrl+Shift+O`** in game to open a settings panel listing every patch shortcut. Click one, press the key (or key combination) you want, and it is changed straight away and saved for next time. `[x]` clears a shortcut, `Esc` closes the panel, and shortcuts set to the same key are highlighted so you can spot a clash.

### [Improvement] - Key Combinations and More Keys for the Patch Shortcuts

- **What the issue was:** The patch's shortcuts could only be set to a single key, chosen from a short list of names, so there was no way to put one on something like `Ctrl+Shift+H` and keep the plain key free for the game.
- **What we changed:** Shortcut settings in `sh2-unofficial-patch.ini` now accept `Ctrl`, `Shift` and `Alt` combinations (for example `StopTroops=Ctrl+Shift+H`), along with many more key names including the arrow keys, the numpad and the punctuation keys. Combinations match exactly: a shortcut set to plain `H` no longer fires while you are holding `Ctrl`. Existing settings keep working unchanged.

### [Improvement] - Siege Camp Shortcut No Longer Yanks the Camera Away

- **What the issue was:** Pressing the siege camp shortcut (`J`) opened the siege camp panel and immediately threw the camera across the map to your siege camp, so you lost sight of whatever you were watching just to queue up some equipment.
- **What we changed:** The first press now only opens the siege camp panel and leaves your view where it is; press it again while the panel is open to travel to the siege camp. This matches how the barracks and granary shortcuts already work. Set `SiegeCampJumpOnSecondPress=0` in `sh2-unofficial-patch.ini` to go back to the old one-press behaviour.

### [Feature] - Auto-Market (Automatic Buying and Selling)

- **What the issue was:** Keeping your stockpile stocked meant constantly opening the market to buy what was running low and sell off surpluses by hand, all match long.
- **What we changed:** A new in-game panel (open it with the **`` ` ``** key, next to the `1` key) lets you set a **Min** and **Max** for each good — grouped into categories, editable with mouse or keyboard. The game then automatically buys a good up to its Min and sells it down to its Max, at the normal market price, only when you can afford it. You can also define named **presets** (e.g. Start Game, War) in `sh2-unofficial-patch.ini` and load them from the panel's picklist. It behaves exactly like clicking Buy/Sell yourself, works in multiplayer, and your settings reset at the start of each game. Set the hotkey to `None` in `sh2-unofficial-patch.ini` to turn the feature off entirely.

### [Feature] - Shift-Click to Recruit Several Units at Once

- **What the issue was:** Recruiting an army meant clicking the same unit icon over and over — once per unit — in the barracks, mercenary post, monastery, engineers guild and siege camp.
- **What we changed:** Holding **Shift** while clicking a unit icon now queues up to 20 units in one click (configurable in `sh2-unofficial-patch.ini` via `RecruitmentShiftMultiplier`, or set it to `0` to turn the feature off). This covers regular troops, monks, mercenaries, engineers, laddermen and all siege equipment. The game still checks gold, weapons and peasants for every single unit, so the batch simply stops when you run out — you can never be overcharged. Works in multiplayer and behaves exactly like clicking quickly by hand, so it stays compatible with unpatched players.

---

## [0.5.0]

### [Improvement] - More Reliable End-of-Game Statistics

- **What the issue was:** The end-of-game statistics could occasionally show wrong names or numbers for some players, because information kept being gathered even while you were in the menus between games and leftovers from a finished match could bleed into the next one.
- **What we changed:** Statistics are now only gathered while a match is actually being played, and everything is fully cleared as soon as you return to the main menu — including when you quit a match early. Each match starts with a completely clean slate.

### [Fix] - Short Player Names Shown as Chinese Characters

- **What the issue was:** Players with short names (7 characters or fewer) could show up on the end-of-game statistics as a jumble of Chinese-looking characters instead of their actual name.
- **What we changed:** Short names are now read correctly, so every player's real name appears regardless of its length.

### [Fix] - End-of-Game Statistics Panel Now Goes Away

- **What the issue was:** The statistics panel stayed on screen after leaving the victory or defeat screen, with no way to dismiss it.
- **What we changed:** The panel now disappears automatically when you return to the main menu.

### [Improvement] - End-of-Game Statistics Screen Polish

- **What the issue was:** Switching to another window (for example alt-tabbing to chat) while the stats were showing made them disappear for good, numbers were hard to compare because they weren't lined up, and the panel used a dated system font.
- **What we changed:** The stats now hide while you're in another window and come right back when you return to the game. Numbers are neatly right-aligned in their columns, a popularity row was added, the text uses a cleaner font, and the panel sizes itself to fit its contents and your game window.

### [Fix] - Crash When Troops Are Moved Off the Edge of the Map

- **What the issue was:** Pushing a selected group of troops out of bounds — most easily by dragging their formation into a corner or off any edge of the map — could crash the game to desktop.
- **What we changed:** Troops and their formations are now handled safely at and beyond the map edges, so this no longer crashes the game.

### [Feature] - Optional Configuration File

- **What the issue was:** The patch's hotkeys were fixed (`H` to stop troops, `Mouse4` for attack-move), with no way to change them if they clashed with your habits or your mouse had no extra buttons, and no way to turn individual conveniences off.
- **What we changed:** You can now place an optional `sh2-unofficial-patch.ini` file (included in the download) next to `d3d9.dll` to pick your own keys for both shortcuts — or disable them — and to speed up the camera zoom. Every option is explained inside the file. Without the file, everything behaves exactly as before.

### [Improvement] - Faster Camera Zoom (Opt-In)

- **What the issue was:** Zooming the camera in and out with the mouse wheel was very slow, especially on high-resolution monitors, taking many turns of the wheel to move between close and far views.
- **What we changed:** You can now make the zoom faster (or slower) by setting a zoom speed multiplier in the configuration file — for example `2.5` for two-and-a-half times the speed. The zoom is unchanged unless you set it. The closest and farthest zoom limits always stay the same.

### [Feature] - Mouse Button Shortcut for Attack-Move

- **What the issue was:** Turning on the "Attack" stance for selected troops — so a move order makes them engage enemies along the way — could only be done by clicking the Attack button on the command panel, with no shortcut.
- **What we changed:** Pressing the fourth mouse button (`Mouse4`) now toggles the Attack stance on your selected troops, just like clicking the Attack button. Turn it on, then move your troops.

---

## [0.4.0]

### [Feature] - Keyboard Shortcut to Stop Selected Troops

- **What the issue was:** Stopping a selected group of troops could only be done by clicking the Stop button on the command panel, with no keyboard shortcut.
- **What we changed:** Pressing the `H` key now stops whatever troops you currently have selected, the same as clicking Stop.

### [Fix] - Crash When Your Lord Dies in the Barracks Menu

- **What the issue was:** If you had the barracks or recruitment screen open at the moment your Lord died, the game crashed to the desktop instead of showing the defeat screen.
- **What we changed:** The game now handles the Lord's death gracefully while the recruitment menu is open, so the defeat screen appears as intended.

### [Fix] - End-of-Game Stats Missing Most Players in Multiplayer

- **What the issue was:** The end-of-game statistics screen only showed a small fraction of the players from a multiplayer match.
- **What we changed:** All active players now appear in the final stats summary.

### [Improvement] - Player Names on End-of-Game Stats Screen

- **What the issue was:** The stats screen showed generic placeholders instead of real player names, and when you were not the host the names that did appear were often attached to the wrong player — sometimes shown as unreadable characters.
- **What we changed:** Each player's real name is now matched to their own column reliably, whether or not you are the host. Players who left the match before it ended show a colour label instead of a name.

### [Improvement] - Readability of End-of-Game Stats

- **What the issue was:** Stat values and player names were hard to read because they blended into the dark overlay background.
- **What we changed:** Player names and all stat values are now shown in white for much easier reading.

---

## [0.3.0]

### [Fix] - Multiplayer Crash During Player Connection

- **What the issue was:** The game could crash to desktop during a multiplayer session when a stray connection message arrived with no matching player entry.
- **What we changed:** The game now safely ignores these edge-case messages so the session continues without crashing.

### [Improvement] - End-of-Game Statistics Screen

- **What the issue was:** When a match ended there was no summary of how each player performed — gold, honour, army size, and recruitment numbers were not shown anywhere.
- **What we changed:** A stats overlay now appears on the victory and defeat screens showing gold, honour, army size, income sources, and unit recruitment counts for every player in the match.

---

## [0.2.0]

### [Improvement] - Skip Intro Video on Launch

- **What the issue was:** Every time you launched the game you were forced to watch the Firefly Studios logo video before the main menu appeared.
- **What we changed:** The game now loads directly to the main menu on startup, skipping the intro video entirely.

### [Improvement] - AI Opponents in Multiplayer Lobbies

- **What the issue was:** The option to add AI opponents to a multiplayer game existed in the lobby but was silently disabled and never worked.
- **What we changed:** AI opponents can now be configured and added to multiplayer matches. The host must have the patch installed; AI behaviour is the same as in single-player.

---

## [0.1.0]

### [Fix] - Crash When a Knight Is Hit by a Catapult While Mounting

- **What the issue was:** If a catapult projectile hit a knight at the exact moment they were getting on a horse, the game crashed to desktop instantly.
- **What we changed:** Knights can now be hit by projectiles while mounting without causing a crash; the unit is defeated normally instead.
