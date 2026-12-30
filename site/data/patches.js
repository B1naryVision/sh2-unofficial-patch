/* ==================================================================
   SITE DATA — this is the only file you need to edit.
   ------------------------------------------------------------------
   Nothing here is compiled or built. Edit it, save it, push it.
   Open site/index.html in a browser to check your change.

   HOW TO ADD A PICTURE OR A VIDEO TO A FEATURE
   --------------------------------------------
   Every entry in PATCHES accepts an optional `media` object. Leave it
   out and the card shows a tasteful "picture coming" panel, so the
   site never looks broken while you are still capturing footage.

     media:{ type:"youtube", id:"dQw4w9WgXcQ", cap:"Watch it in action" }
     media:{ type:"image",   src:"assets/media/auto-market.jpg",
                             cap:"The auto-market panel" }
     media:{ type:"ba",      before:"assets/media/zoom-before.jpg",
                             after:"assets/media/zoom-after.jpg",
                             beforeLabel:"Before", afterLabel:"After",
                             cap:"Drag the handle to compare" }

   `type:"ba"` is the before/after slider. Use it only where the two
   pictures are taken from the same spot and differ in one visible way
   (zoom distance, panel size, a list with and without its filter). For
   a crash fix or an
   animation, a short YouTube clip says far more than two stills.

   The YouTube `id` is the part after `v=` in the address bar:
   https://www.youtube.com/watch?v=dQw4w9WgXcQ  ->  id:"dQw4w9WgXcQ"

   Giving a fix its own video is the single biggest upgrade you can make
   to a card: the reader watches the problem happen and then watches it
   not happen. When you record one, add it to the playlist AND put its id
   on that fix's entry here -- the card then shows the video thumbnail in
   the grid and plays it in the panel, instead of the "screenshot on the
   way" strip.

   FIELD REFERENCE
   ---------------
   id        short slug, used for deep links (#fix-knight-catapult)
   cat       crashes | multiplayer | camera | controls | interface
   kind      fix | feature | improvement       (drives the colour tag)
   version   "0.7.0" etc, or "next" for something not yet released
   title     short, plain English, no jargon
   was       the problem, from the player's chair. One sentence.
   now       what happens instead. One or two sentences.
   how       optional: how to actually use it. Keys, settings, clicks.
   mp        solo | partial | host | all   -> the multiplayer badge
               solo    works even if nobody else has the patch
               partial works either way, but is better if both have it
               host    only the person hosting needs it
               all     everyone in the game needs the same version
   optIn     true if it does nothing until switched on in the ini file
   ================================================================== */

const SITE = {
  repo:        "B1naryVision/sh2-unofficial-patch",
  releases:    "https://github.com/B1naryVision/sh2-unofficial-patch/releases/latest",
  issues:      "https://github.com/B1naryVision/sh2-unofficial-patch/issues",
  discord:     "BinaryVision",
  fallbackVer: "v0.12.0",  /* shown if GitHub cannot be reached */

  /* The video playlist: release walkthroughs, embedded in its own
     section. Clear playlistId to hide that section entirely. */
  playlist:   "https://www.youtube.com/playlist?list=PLfgvJ-29Gb70",
  playlistId: "PLfgvJ-29Gb70",

  /* Optional: a short install walkthrough video. Paste a YouTube id
     here and it appears at the top of the Install section. Leave ""
     to hide it. */
  installVideo: "cxfQfq5oW1E",

  /* Optional: a hero picture — a wide, good-looking in-game shot.
     Drop the file in assets/media/ and put its path here. */
  heroImage: "",
  heroCaption: "Stronghold 2 · Steam v1.5.0"
};

const CATEGORIES = [
  { id:"all",         label:"Everything" },
  { id:"crashes",     label:"Crash fixes" },
  { id:"multiplayer", label:"Multiplayer" },
  { id:"controls",    label:"Controls" },
  { id:"camera",      label:"Camera" },
  { id:"interface",   label:"Interface" }
];

const PATCHES = [

  /* ---------- CRASH FIXES ---------------------------------------- */
  {
    id:"knight-catapult", cat:"crashes", kind:"fix", version:"0.1.0", mp:"solo",
    title:"Crash when a catapult hits a knight getting on a horse",
    was:"If a catapult stone struck a knight at the exact moment he was mounting up, the game closed instantly to the desktop.",
    now:"The knight is simply thrown as normal (usually) and the game carries on. Nothing else about knights or catapults changes."
  },
  {
    id:"mp-connect-crash", cat:"crashes", kind:"fix", version:"0.3.0", mp:"solo",
    title:"Crash while a player was connecting",
    was:"A multiplayer game could drop to the desktop while somebody was joining or re-connecting, taking everyone's match down with it.",
    now:"The stray message that caused it is ignored and the match keeps going."
  },
  {
    id:"barracks-lord-death", cat:"crashes", kind:"fix", version:"0.4.0", mp:"solo",
    title:"Crash when your Lord dies with the barracks open",
    was:"Having the barracks or a recruitment screen open at the moment your Lord was killed crashed the game instead of showing the defeat screen.",
    now:"You get the defeat screen as intended, whatever menu you happen to have open."
  },
  {
    id:"map-edge-crash", cat:"crashes", kind:"fix", version:"0.5.0", mp:"solo",
    title:"Crash when troops are pushed off the edge of the map",
    was:"Dragging a formation into a map corner or over the edge could close the game to the desktop.",
    now:"Troops and formations are handled safely at the map edge, so it no longer crashes."
  },
  {
    id:"startup-quit-crash", cat:"crashes", kind:"fix", version:"0.8.1", mp:"solo",
    title:"Crash when the game closes while starting up",
    was:"If the game closed while it was still opening, whether you closed the window or something else made it quit, it crashed on the way out.",
    now:"The game closes cleanly at any point during startup."
  },
  {
    id:"outlaw-moat-crash", cat:"crashes", kind:"fix", version:"0.9.0", mp:"all",
    title:"Crash when outlaws fill in a moat",
    was:"Outlaws sent to fill in a moat could crash the game to the desktop if they stopped on the way to throw javelins at defenders on the walls. It only happened on some computers.",
    now:"A distracted outlaw picks another nearby patch of moat to fill, or goes back, and the game carries on. It is always on in single player, and on in any multiplayer match where every player has the patch."
  },
  {
    id:"disease-wander-crash", cat:"crashes", kind:"fix", version:"0.10.0", mp:"all",
    title:"Crash when disease spreads near the edge of the map",
    was:"A sick unit near the top edge of the map could stagger towards a spot off the map and crash the game to the desktop. It only happened on some computers.",
    now:"Sick units only stagger to spots on the map, or stay where they are, and the game carries on. It is always on in single player, and on in any multiplayer match where every player has the patch."
  },

  /* ---------- MULTIPLAYER ---------------------------------------- */
  {
    id:"mp-ai-enable", cat:"multiplayer", kind:"feature", version:"0.2.0", mp:"host",
    title:"AI opponents in multiplayer lobbies",
    was:"The lobby had an option to add AI opponents, but it was switched off and never did anything.",
    now:"You can add AI lords to a multiplayer match.",
    how:"Only the person hosting the game needs the patch. Everyone else can join as normal."
  },
  {
    id:"in-progress-lobbies", cat:"multiplayer", kind:"fix", version:"0.7.0", mp:"solo",
    title:"Games already under way clogging the game list",
    was:"The multiplayer list mixed games you could join with games that had already started, and clicking a started one did nothing at all — no message, no explanation.",
    now:"Games in progress are left out, so everything you can see is something you can actually join.",
    how:"Only you need the patch. The list is tidied on your own machine, so games hosted by players without the patch are filtered out too."
  },
  {
    id:"lobby-search-range", cat:"multiplayer", kind:"fix", version:"0.11.0", mp:"solo",
    title:"Hosts missing from the game list",
    was:"The multiplayer list only showed games hosted in or near your own part of the world, so a player in the US might not see a host in Germany and could only join through a Steam invite.",
    now:"The list asks for games from everywhere, so distant hosts can show up too. Matches with someone far away can lag more.",
    how:"Automatic. Only the player looking for a game needs the patch, not the host."
  },
  {
    id:"ping-command", cat:"multiplayer", kind:"feature", version:"0.7.0", mp:"partial",
    title:"See who is lagging, with !ping",
    was:"When a game turned choppy there was no way to tell who was struggling, so it came down to guesswork and finger-pointing. The game's own Latency column has never shown anything.",
    now:"Everyone sees a chat message listing the round-trip time to each player, so the lobby can decide together what to do about it.",
    how:"Type !ping into the in-game chat during a multiplayer match. Players without the patch still see the results — their own time shows as n/a until they install it."
  },
  {
    id:"patch-handshake", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"partial",
    title:"See who has the patch, with !ver",
    was:"There was no way to tell whether the other players had the patch, or which version, short of asking each of them.",
    now:"Everyone sees a chat message listing each player's patch version and who is hosting. It is also the groundwork for optional game rules the host can switch on when everyone has the patch.",
    how:"Type !ver into the in-game chat during a multiplayer match. Players without the patch, or with version 0.7 or older, show as \"0.7 or older\"."
  },
  {
    id:"match-rules", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"all", optIn:true,
    title:"Ballista auto-fire, as a match rule",
    was:"Field ballistae stopped aiming and firing by themselves in an official update, which left knight rushes very hard to stop.",
    now:"The host can switch it back on for a match. It only takes effect when every player has the patch, and a chat message at the start tells everyone it is on.",
    how:"As host, click Ballista auto-fire in the lobby panel to switch it on. Everyone's lobby panel shows whether it is on, or unavailable because someone does not have the patch."
  },
  {
    id:"no-market", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"all", optIn:true,
    title:"No market, as a match rule",
    was:"\"No market\" games relied on everyone keeping their word, since nothing stopped a player from building one.",
    now:"For that match nobody, AI players included, can build a Market or trade at one, and the auto-market stays idle. The Carter's Post still works.",
    how:"As host, click No market in the lobby panel to switch it on. The Market still shows in the build menu, but placing one does nothing."
  },
  {
    id:"unit-cap", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"all", optIn:true,
    title:"550-unit armies in every lobby size",
    was:"The more players in a match, the smaller everyone's army had to be: 550 units each with two players, but only 362 with eight.",
    now:"The host can give every player the two-player cap of 550 units, whatever the number of players.",
    how:"As host, click Unit cap 550 in the lobby panel to switch it on. It only takes effect when every player has the patch."
  },
  {
    id:"dead-shields", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"all", optIn:true,
    title:"Destroyed Mantlets and Cats stop blocking shots",
    was:"A destroyed Mantlet or Cat kept catching every arrow, bolt and stone until it had finished collapsing, so a stack of shields kept protecting the troops behind it long after the front one was gone.",
    now:"The host can make a shield stop catching shots the moment it is destroyed, so the next shield or the troops behind it are hit straight away.",
    how:"As host, click Dead shields let shots through in the lobby panel to switch it on. It only takes effect when every player has the patch."
  },
  {
    id:"rank-cap", cat:"multiplayer", kind:"feature", version:"0.10.0", mp:"all", optIn:true,
    title:"Cap everyone's rank",
    was:"Every lord, the AI included, could climb all the way to Duke, so there was no way to play a match where nobody gets the top ranks.",
    now:"The host can choose the highest rank anyone may reach in the match, from Freeman to Earl (Freeman means nobody is promoted at all). Nobody is promoted past it, and the promotion screen shows it as the top rank. Anyone who starts above it keeps their rank but cannot go higher.",
    how:"As host, click Max rank in the lobby panel to step through the ranks; right-click steps back. It only takes effect when every player has the patch."
  },
  {
    id:"decom-recom", cat:"multiplayer", kind:"feature", version:"0.10.0", mp:"all", optIn:true,
    title:"Disbanded troops walk home (Decom/Recom)",
    was:"Since Firefly's patch 1.4.1, a disbanded troop's peasant appears safely at one of your hovels, so the older rule, where it turns into a peasant on the spot and walks back to the castle, could not be played.",
    now:"The host can bring back the older rule: a disbanded troop turns into a peasant where it stood and walks back to the keep. It can be recruited again straight away, but until then the enemy can catch it on the way. If there is no way home from where it stood, it appears at a hovel as usual. AI players follow the same rule.",
    how:"As host, click Decom/Recom in the lobby panel to switch it on. It only takes effect when every player has the patch."
  },
  {
    id:"tower-riders", cat:"multiplayer", kind:"feature", version:"0.10.0", mp:"all", optIn:true,
    title:"Troops ride siege towers",
    was:"Troops could only get on a siege tower once it was pushed against a wall, so archers could not ride one into battle and shoot from the top while it rolled forward.",
    now:"Foot soldiers can board your own siege towers, up to 25 per tower. They ride on top, move with the tower and fight from there, stay on when it docks against a wall, and come down behind it when you tell them to. If the tower is destroyed, they fall off, and a soldier knocked over by a ballista or catapult flies off it. Troops on a tower never attack buildings, which they could not reach from up there.",
    how:"Switch on Troops ride siege towers (as host in the lobby panel, or with TowerRiders=1 in the settings file for single player). Select foot soldiers and right-click your siege tower to board (the cursor shows a ladder); press U with the tower selected to bring everyone down, or with some riders selected to bring just those down. In multiplayer it only takes effect when every player has the patch."
  },
  {
    id:"king-of-the-hill", cat:"multiplayer", kind:"feature", version:"0.12.0", mp:"all", optIn:true,
    title:"King of the Hill",
    was:"The only way to win a multiplayer match was to destroy every enemy lord. Stronghold Legends has a King of the Hill mode, but Stronghold 2 never got one.",
    now:"The host can make one village near the middle of the map the hill. A team scores while it alone has troops at the village's flag, and the first team to the host's target wins. Destroying every enemy lord still wins too. A green ring on the ground marks where troops count, and a panel shows who holds the hill and everyone's points. Computer players do not try to take the hill, and a few maps have no village to use as one.",
    how:"As host, click King of the Hill in the lobby panel to step through 100 to 2000 points; right-click steps back. 500 points take about 10 minutes of holding the hill. Press I in the match to move the camera to it. It only takes effect when every player has the patch."
  },
  {
    id:"peace-time", cat:"multiplayer", kind:"feature", version:"0.10.0", mp:"host", optIn:true,
    title:"Peace time countdown",
    was:"Players who agreed on a few minutes of peace at the start of a match had to keep time themselves, and nobody could be sure when it was over.",
    now:"The host sets a peace time in the lobby. The host's game announces it in chat when the match starts, every player with the patch sees a countdown at the top of the screen, and when it runs out the host's game posts \"PT Over\". It counts real minutes, so a laggy match does not stretch it. It is only a timer: nothing stops anyone attacking.",
    how:"As host, click Peace time in the lobby panel to step through 5 to 60 minutes; right-click steps back. Only the host needs the patch; players without it still see the chat messages."
  },
  {
    id:"wait-notice", cat:"multiplayer", kind:"feature", version:"0.11.0", mp:"solo",
    title:"See who the match is waiting for",
    was:"When one player's connection dropped out, the match froze for everyone for up to 25 seconds, and the game only said \"Waiting for players...\" without saying who.",
    now:"If the match stands still for more than a second, a small panel at the top of the screen names the player it is waiting for, how long it has been, and when the game will drop them. If nobody at all is answering, it tells you to check your own connection. It does not make the wait shorter.",
    how:"Automatic. To switch it off, use Who the match waits for in the settings panel (Ctrl+Shift+O)."
  },
  {
    id:"lag-buffer", cat:"multiplayer", kind:"feature", version:"0.11.0", mp:"all", optIn:true,
    title:"Lag buffer for big matches",
    was:"In matches with many players, especially across long distances, the game kept stopping for everyone whenever a single message arrived a moment late.",
    now:"The host can set a lag buffer of 1 to 3 turns. Everyone's game then sends its orders a little earlier, so a late message has time to arrive. In return, your troops respond about a tenth of a second later for each turn. It cannot help when a player's computer is too slow, or when a connection drops out for longer than that.",
    how:"As host, click Lag buffer in the lobby panel to step through off, 1, 2 and 3 turns; right-click steps back. As a starting point, leave it off for two or three players with pings under 100. Pick 1 for four or more players, or for pings of 100 to 200. Pick 2 if any ping is above 200, or for six or more players with a ping above 100. Keep 3 for pings above 350. Go by the highest ping between any two players: have everyone type !ping during a match, since the lobby only shows your own. If a match still stutters, go up one next time; if it is smooth but orders feel slow, go down one. It shows as unavailable unless everyone in the lobby has a version of the patch with this option."
  },
  {
    id:"recovery-saves", cat:"multiplayer", kind:"feature", version:"0.11.0", mp:"all", optIn:true,
    title:"Continue a match after a crash",
    was:"When a multiplayer match went out of sync or crashed, it was over, however long you had been playing.",
    now:"If someone in the match was recording replays, you can save the match from the replay and carry on in a new lobby, with buildings, troops, gold and match rules as they were. Not everyone has to be there: a castle nobody takes simply stands idle.",
    how:"Switch on Record multiplayer on the Replays page of the settings menu (Ctrl+Shift+O) before you play. After a crash, load the replay, press ] and click Skip to end, save. Then host a multiplayer lobby, pick the map called Recovery with the date and the players' names, give out the castles and start. Everyone in the lobby needs a patch version that can continue a recovered match, and computer players are not supported."
  },
  {
    id:"stuck-worker-crime", cat:"multiplayer", kind:"fix", version:"0.8.0", mp:"all",
    title:"Criminals stuck inside wheat farms and candle makers",
    was:"Wheat farmers and candle makers often get stuck inside their buildings, and when one turned to crime there the guards could not reach them, so the building had to be torn down.",
    now:"Wheat farms and candle makers' workshops are left out of crime, as the gong pit and falconer's post already are, so crime comes from other workers instead. It is always on in single player, and on in any multiplayer match where every player has the patch."
  },
  {
    id:"lobby-panel", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"partial",
    title:"See who has the patch, in the lobby",
    was:"You could only check other players' patch versions once the match had started, too late to sort it out.",
    now:"A small panel in the corner of the lobby lists every player, their patch version and who is hosting, and says whether everyone has the patch.",
    how:"It appears by itself in the multiplayer lobby. Press Ctrl+Shift+L to hide or show it; the key can be changed in the settings panel (Ctrl+Shift+O)."
  },

  /* ---------- CONTROLS ------------------------------------------- */
  {
    id:"ranged-move-orders", cat:"controls", kind:"fix", version:"0.8.0", mp:"all",
    title:"Archers that ignore move orders in a fight",
    was:"Archers, crossbowmen and axe throwers in a fight often ignored a move order and kept shooting, even when ordered away from the enemy, so it took several clicks to get them all moving.",
    now:"Ranged troops keep to a move order until they arrive, then pick targets as before. It is always on in single player, and on in any multiplayer match where every player has the patch."
  },
  {
    id:"stuck-in-air", cat:"controls", kind:"fix", version:"0.11.0", mp:"all",
    title:"Thrown troops no longer hang in the air",
    was:"A soldier thrown through the air by a ballista or catapult hit, and told to stop before he landed, stayed floating in the air for the rest of the match. Nothing could kill him, and he could still attack buildings below him.",
    now:"A thrown soldier always comes down, whatever order he is given in the air, and the fall decides whether he lives as usual. It is always on in single player, and on in any multiplayer match where every player has the patch."
  },
  {
    id:"attack-voices", cat:"controls", kind:"improvement", version:"0.9.0", mp:"solo",
    title:"Troops answer when you order an attack",
    was:"Troops always answered a move order out loud, but went silent when ordered to attack, so a small group sent into battle sounded no different from one going for a walk.",
    now:"One of your troops now answers an attack order with its own attack line, as the game's recordings intended. Only you hear it.",
    how:"On by default. Turn it off with Attack voices in the settings panel (Ctrl+Shift+O)."
  },
  {
    id:"stop-troops", cat:"controls", kind:"feature", version:"0.4.0", mp:"solo",
    title:"A key to stop your troops",
    was:"Halting a group of troops meant finding and clicking the Stop button on the command panel every single time.",
    now:"One key stops whatever you have selected, exactly as the Stop button does.",
    how:"Press H. You can change it to any key, in game, with Ctrl+Shift+O."
  },
  {
    id:"attack-move", cat:"controls", kind:"feature", version:"0.5.0", mp:"solo",
    title:"A shortcut for attack-move",
    was:"Putting troops into the Attack stance — so they engage enemies on the way to where you send them — could only be done by clicking the Attack button.",
    now:"One button toggles the Attack stance on your selected troops. Turn it on, then give the move order.",
    how:"Press the fourth mouse button (Mouse4). No spare mouse buttons? Change it to any key with Ctrl+Shift+O."
  },
  {
    id:"formation-hotkeys", cat:"controls", kind:"feature", version:"0.11.0", mp:"solo",
    title:"Keys for troop formations",
    was:"Putting troops into Line, Column, Defensive Knot or Open Order meant finding and clicking the right button on the troop panel every time.",
    now:"One key for each formation puts your selected troops into it, exactly as the button does: the button lights up and they answer with the same line.",
    how:"Press 1 on the number pad for Line, 2 for Column, 3 for Defensive Knot and 4 for Open Order (Num Lock on). No number pad? Change them to any keys, in game, with Ctrl+Shift+O."
  },
  {
    id:"shift-recruit", cat:"controls", kind:"feature", version:"0.6.0", mp:"solo",
    title:"Recruit a whole squad in one click",
    was:"Building an army meant clicking the same unit icon over and over — once per soldier — in the barracks, mercenary post, monastery, engineers guild and siege camp.",
    now:"Hold Shift and click a unit to queue up to twenty at once. It covers troops, monks, mercenaries, engineers, laddermen and every piece of siege equipment.",
    how:"Hold Shift, click the unit. The game still checks gold, weapons and peasants for each one, so it simply stops when you run out — you can never be overcharged."
  },
  {
    id:"siege-camp-hotkey", cat:"controls", kind:"improvement", version:"0.6.0", mp:"solo",
    title:"The siege camp key no longer yanks your view away",
    was:"Pressing the siege camp key opened its panel and immediately threw the camera across the map, so you lost sight of the battle just to queue up a catapult.",
    now:"The first press opens the panel and leaves your view where it is. Press it again to travel there — the same way the barracks and granary keys already work.",
    how:"Press J. Prefer the old behaviour? Set SiegeCampJumpOnSecondPress to 0 in the settings file."
  },
  {
    id:"game-keys", cat:"controls", kind:"feature", version:"0.12.0", mp:"solo",
    title:"Change the game's own keys",
    was:"The game's keys could not be changed, even the ones you never use or that sit in an awkward place.",
    now:"You can move the keys for panning, rotating and zooming, opening buildings, wall types, pause, game speed and the ten taunts, or switch them off. A shortcut that takes a key has it to itself, so nothing happens twice. Everything starts on the normal keys.",
    how:"Press Ctrl+Shift+O in game, pick a page, click a shortcut and press the new key. The menu tells you if another shortcut lost its key. Reset this page puts a page back to normal. Group numbers, Enter and Esc cannot be changed."
  },
  {
    id:"rebind", cat:"controls", kind:"feature", version:"0.6.0", mp:"solo",
    title:"Change any of the patch's keys, in game",
    was:"Changing a shortcut meant quitting, opening a settings file in a text editor and typing the right key name — awkward for anyone who would rather not touch config files.",
    now:"A menu inside the game lists every shortcut. Click one, press the key you want, and it is saved for next time.",
    how:"Press Ctrl+Shift+O in game. [x] clears a shortcut and Esc closes the menu. A new shortcut takes its key from whatever had it, and the menu tells you what that was. Combinations like Ctrl+Shift+H work too."
  },
  {
    id:"settings-panel", cat:"controls", kind:"improvement", version:"0.7.0", mp:"solo",
    title:"Every setting, adjustable while you play",
    was:"Only the shortcuts could be changed in game. Camera speeds, how far you can zoom out, how many units a Shift-click recruits and the size of the patch's panels all lived in a text file — and those are settings you can only judge by feel, so getting one right meant guessing a number, starting the game, deciding it was wrong, quitting, and guessing again.",
    now:"The settings panel now has a control for everything the patch can do: a slider for the numbers, a switch for the on/off choices. Changes take effect as you make them, so you can drag a camera speed slider and feel the difference straight away, and anything that was switched off when you started can be switched on without restarting.",
    how:"Press Ctrl+Shift+O in game. Drag a slider or click a switch — it is applied and saved as you go. The mouse still reaches the game while the panel is open, so roll the wheel or push the cursor to the edge of the screen to judge a camera setting without closing it."
  },

  /* ---------- CAMERA --------------------------------------------- */
  {
    id:"zoom-speed", cat:"camera", kind:"improvement", version:"0.5.0", mp:"solo", optIn:true,
    title:"Faster camera zoom",
    was:"Zooming with the mouse wheel was painfully slow, especially on a big monitor — many turns of the wheel to get from a close view to a wide one.",
    now:"You can make the wheel zoom as fast (or as slow) as you like. The closest and furthest points stay exactly where they were.",
    how:"Set ZoomSpeedMultiplier in the settings file — 2.5 means two and a half times the normal speed."
  },
  {
    id:"zoom-limit", cat:"camera", kind:"feature", version:"0.7.0", mp:"solo", optIn:true,
    title:"Zoom out much further",
    was:"The camera stopped pulling back very early, so on a wide monitor you saw only a corner of your castle and had to pan constantly to follow a battle.",
    now:"You can pull back far enough to take in the whole fight, stopping at the point where the view stops holding up.",
    how:"Set ZoomOutLimit to Auto under [camera] in the settings file. There is nothing to tune — the stopping point is worked out from the size of the map you are playing and the angle of your camera, so it suits small and large maps alike, and looking straight down reaches further than a tilted view does."
  },
  {
    id:"pan-speed", cat:"camera", kind:"improvement", version:"0.7.0", mp:"solo", optIn:true,
    title:"Faster camera panning",
    was:"Moving across the map was slow, and slower than it looked because the camera took over a second to work up to full speed — crossing a large map meant holding a key down and waiting.",
    now:"You can make the camera move as fast (or as slow) as you like, and it gets up to speed proportionally quicker too. It works the same whether you pan with the keyboard or by pushing the mouse against the edge of the screen.",
    how:"Set PanSpeedMultiplier under [camera] in the settings file — 2.0 means twice the normal speed. As in the normal game, panning stays faster the further you are zoomed out."
  },

  /* ---------- INTERFACE ------------------------------------------ */
  {
    id:"intro-skip", cat:"interface", kind:"improvement", version:"0.2.0", mp:"solo",
    title:"Straight to the main menu",
    was:"Every launch made you sit through the Firefly Studios logo before you could touch anything.",
    now:"The game opens directly on the main menu."
  },
  {
    id:"endgame-stats", cat:"interface", kind:"feature", version:"0.3.0", mp:"solo",
    title:"End-of-game statistics",
    was:"When a match ended there was no summary at all — gold, honour, army size and recruitment numbers were shown nowhere.",
    now:"A summary appears on the victory and defeat screens with gold, honour, popularity, army size, income and units recruited for every player in the match.",
    how:"Nothing to switch on. It appears by itself when a match ends, is drawn into the game's own picture so it shows up in screenshots, and clears itself the moment you leave the screen."
  },
  {
    id:"auto-market", cat:"interface", kind:"feature", version:"0.6.0", mp:"solo",
    title:"Automatic buying and selling",
    was:"Keeping a stockpile healthy meant opening the market again and again all match long, buying what was running low and selling off surpluses by hand.",
    now:"Set a minimum and a maximum for each good, and the game keeps you between them by itself — buying up to the minimum, selling down to the maximum, at the normal price, only when you can afford it.",
    how:"Press the ` key (just left of the 1 key) to open the panel. You can save named presets — Start Game, War — and load them from the list. Settings reset at the start of each match."
  },
  {
    id:"ui-scale", cat:"interface", kind:"fix", version:"0.6.1", mp:"solo",
    title:"Patch panels were unreadable on some screens",
    was:"The patch's panels looked right for some players and badly wrong for others — text spilling out of boxes, labels running into each other, rows pushed off the edge. Two players on the same 1920x1080 could see completely different results.",
    now:"Panels size themselves to the text they contain and follow the game's resolution rather than your Windows display scaling, so they look the same everywhere and nothing clips.",
    how:"Automatic. If you want them larger or smaller, set Scale under [ui] to a percentage between 50 and 300."
  },
  {
    id:"ui-skin", cat:"interface", kind:"improvement", version:"0.10.0", mp:"solo",
    title:"Patch panels that look like part of the game",
    was:"The patch's panels were plain grey boxes that looked out of place next to Stronghold 2's own menus.",
    now:"Every patch panel now uses the game's own leather, gold frames, buttons, switches and lettering, taken from your own copy of the game. The panels shown over the battlefield get a lighter frame so they hide less of the map.",
    how:"Automatic."
  },
  {
    id:"dll-chaining", cat:"interface", kind:"feature", version:"0.8.0", mp:"solo",
    title:"Use the patch together with DXVK or ReShade",
    was:"The patch and graphics add-ons such as DXVK, ReShade or dgVoodoo all need the same file name in the game folder, so you could only have one of them.",
    now:"The patch can now load one of those add-ons for you, so you can use both at once.",
    how:"Rename the add-on's d3d9.dll to d3d9_chain.dll and put it in the game folder next to the patch's d3d9.dll. That's all there is to it — take the file away again to go back to normal."
  },
  {
    id:"multiplayer-replays", cat:"multiplayer", kind:"feature", version:"0.8.0", mp:"solo", optIn:true,
    title:"Watch your multiplayer matches again",
    was:"The game has no replays, so once a multiplayer match was over there was no way to see it again.",
    now:"Every multiplayer match you play can be saved as a replay and watched later from a spectator's seat, with live stats for every player, a speed slider and a free camera. It plays under the same match rules the match had, such as ballista auto-fire.",
    how:"Switch on Record multiplayer on the Replays page of the settings menu (Ctrl+Shift+O). After a match, open Load and pick the save named after the match's teams, such as Alice+Bob vs Carol+Dave. Press ] for the stats panel, P to pause and F for free view. To skip ahead or jump back, click the panel's timeline, use its buttons, or press . and , for a minute at a time. To share a replay, send both the save and the .s2replay file next to it. The patch keeps your 10 newest replays and never deletes one someone sent you. It is still experimental: recording saves the game a moment after the match starts, which can cause a short pause."
  }
];

/* ==================================================================
   VERSION HISTORY — the full list, newest first, shown collapsed at
   the bottom of the page. Keep it in step with CHANGELOG.md.
   ================================================================== */
const HISTORY = [
  { v:"0.12.0", date:"", items:[
    "King of the Hill: the host can make one village the hill, and the first team to hold its flag long enough wins",
    "Replays no longer miss an order given at the very moment the recording starts",
    "Change the game's own keys in game: camera, buildings, walls, pause, game speed and taunts",
    "The settings menu has six pages, with keys and options grouped by topic",
    "A shortcut you put on one of the game's keys no longer does both things at once"
  ]},
  { v:"0.11.0", date:"", items:[
    "Continue a multiplayer match after a desync or crash, from its replay",
    "Replays recorded by the host no longer drift on maps with estates nobody plays",
    "A player connected outside the Steam lobby now counts as not having the patch, so match rules stay off for them",
    "Keys for troop formations, on the number pad: 1 Line, 2 Column, 3 Defensive Knot, 4 Open Order",
    "A notice names the player a frozen multiplayer match is waiting for",
    "The host can set a lag buffer, so late messages stop big multiplayer matches less often",
    "Recording a multiplayer match no longer disturbs it, which could have put it out of sync",
    "The lobby panel shows your ping to each player before the match starts",
    "The multiplayer list now shows hosts from all over the world, not just nearby ones",
    "Troops riding a siege tower fly off when a ballista or catapult knocks them over, and no longer attack buildings from the deck",
    "Troops thrown through the air by a hit always come down, even when told to stop in mid-air"
  ]},
  { v:"0.10.0", date:"", items:[
    "Gold and honour by source now end with a total, in the end-of-game statistics and the replay panel",
    "The host can cap the highest rank anyone may reach in a match",
    "The host can let disbanded troops turn into peasants on the spot and walk home, as before Firefly's patch 1.4.1",
    "Troops can ride siege towers into battle and fight from the top",
    "Fixed a crash when disease spreads near the top edge of the map",
    "Typing in chat no longer stops your selected troops",
    "Fixed a possible crash when Steam sends the game a warning message",
    "The patch's panels now look like the game's own menus",
    "The host can set a peace time: everyone with the patch sees it count down, and the host's game posts \"PT Over\" when it ends"
  ]},
  { v:"0.9.1", date:"", items:[
    "Replays no longer drift away from the match when someone gives an order in its first moments"
  ]},
  { v:"0.9.0", date:"", items:[
    "Skip ahead and jump back in replays with a timeline, buttons and the . and , keys",
    "Replays no longer play the marching and hooves of the recording player's orders",
    "Replays are named after the players and their teams",
    "Fixed a crash when outlaws filling a moat stop to attack",
    "Fixed a crash when loading a save while a field ballista with auto-fire is aiming at a target",
    "Troops answer attack orders with their own attack lines",
    "Bug fixes that were meant to be always on in single player now really are, in Kingmaker and the campaign too"
  ]},
  { v:"0.8.1", date:"", items:[
    "Fixed a crash when the game closes while it is still starting up",
    "The army-nearly-full warning now matches the 550 unit cap"
  ]},
  { v:"0.8.0", date:"", items:[
    "Fixed occasional stuttering caused by skipping the intro videos",
    "Works alongside DXVK, ReShade and other graphics add-ons",
    "See which patch version every player has with the !ver chat command",
    "A lobby panel shows who has the patch before the match starts",
    "The host can switch on match rules, starting with ballista auto-fire",
    "Rapid-clicking Disband no longer hands back extra peasants",
    "Record and watch multiplayer replays (opt-in, experimental)",
    "No-market matches, as a match rule the host can switch on",
    "550-unit armies in every lobby size, as a match rule",
    "Wheat farmers and candle makers no longer turn to crime inside their buildings",
    "Archers, crossbowmen and axe throwers no longer ignore move orders in a fight",
    "Destroyed Mantlets and Cats stop blocking shots, as a match rule"
  ]},
  { v:"0.7.0", date:"", items:[
    "Every patch setting is adjustable in game, while you play",
    "Games already in progress no longer clutter the multiplayer browser",
    "The statistics panel no longer stays on screen in the campaign",
    "Zoom out much further (opt-in)",
    "See who is lagging with the !ping chat command",
    "Move the camera around the map faster (opt-in)",
    "Fewer antivirus and browser warnings when downloading the patch"
  ]},
  { v:"0.6.1", date:"", items:[
    "Patch panels are readable on every screen and display-scaling setting"
  ]},
  { v:"0.6.0", date:"", items:[
    "Auto-market: automatic buying and selling",
    "Shift-click to recruit several units at once",
    "In-game settings panel for the patch's shortcuts",
    "Key combinations (Ctrl / Shift / Alt) and many more key names",
    "The siege camp shortcut no longer yanks the camera away",
    "End-of-game statistics draw more reliably, and appear in screenshots"
  ]},
  { v:"0.5.0", date:"", items:[
    "Fixed a crash when troops are moved off the edge of the map",
    "Optional settings file for keys and camera options",
    "Faster camera zoom (opt-in)",
    "Mouse button shortcut for attack-move",
    "Short player names no longer show as Chinese characters",
    "End-of-game statistics: cleaner layout, and they clear properly"
  ]},
  { v:"0.4.0", date:"", items:[
    "Keyboard shortcut to stop selected troops",
    "Fixed a crash when your Lord dies with the barracks open",
    "All players now appear in the multiplayer end-of-game statistics",
    "Real player names on the statistics screen, and easier to read"
  ]},
  { v:"0.3.0", date:"", items:[
    "Fixed a multiplayer crash while a player was connecting",
    "Added the end-of-game statistics screen"
  ]},
  { v:"0.2.0", date:"", items:[
    "Skip the intro video on launch",
    "AI opponents can be added to multiplayer lobbies"
  ]},
  { v:"0.1.0", date:"", items:[
    "Fixed the crash when a knight is hit by a catapult while mounting"
  ]}
];

/* ==================================================================
   SETTINGS FILE — plain-English version of sh2-unofficial-patch.ini.
   ================================================================== */
const SETTINGS = [
  { group:"Shortcuts", rows:[
    ["SettingsPanel","Ctrl+Shift+O","Opens the panel where you can change all of these keys in game."],
    ["StopTroops","H","Stops the troops you have selected."],
    ["AttackToggle","Mouse4","Turns the Attack stance on and off for selected troops."],
    ["FormationLine","Numpad1","Puts the troops you have selected into Line. Num Lock must be on for the number pad keys."],
    ["FormationColumn","Numpad2","Puts the troops you have selected into Column."],
    ["FormationKnot","Numpad3","Puts the troops you have selected into Defensive Knot."],
    ["FormationOpen","Numpad4","Puts the troops you have selected into Open Order."],
    ["DismountTower","U","Brings troops riding a siege tower back down, when that match rule is on."],
    ["ShowHill","I","Moves the camera to the hill in a King of the Hill match."],
    ["AutoMarketPanel","Backtick","Opens the automatic buying and selling panel."],
    ["ReplayPanel","RBracket","Shows or hides the stats panel while you watch a replay."],
    ["ReplayPause","P","Pauses and resumes a replay."],
    ["ReplaySkip","Period","Skips a minute ahead while you watch a replay."],
    ["ReplaySkipBack","Comma","Jumps a minute back while you watch a replay."],
    ["ReplayFreeView","F","Free camera while you watch a replay."]
  ]},
  { group:"Camera", rows:[
    ["ZoomSpeedMultiplier","1.0","How fast the mouse wheel zooms. 2.5 is two and a half times normal."],
    ["PanSpeedMultiplier","1.0","How fast the camera moves across the map, with the keyboard or the screen edge. 2.0 is twice normal."],
    ["ZoomOutLimit","Vanilla","Set to Auto to pull the camera back much further than the game normally allows."]
  ]},
  { group:"Everything else", rows:[
    ["AttackVoices","1","1 lets your troops answer attack orders out loud. 0 keeps them silent, as in the original game."],
    ["SiegeCampJumpOnSecondPress","1","1 opens the panel first and travels on a second press. 0 restores the old jump-at-once behaviour."],
    ["Scale","Auto","Size of the patch's panels, as a percentage between 50 and 300."],
    ["HideInProgressLobbies","1","Hides games that have already started from the multiplayer list."],
    ["WaitingNotice","1","Names the player a frozen multiplayer match is waiting for, at the top of the screen. 0 hides it."],
    ["RecruitmentShiftMultiplier","20","How many units a Shift-click queues. 0 turns the feature off."],
    ["RecordMultiplayer","0","1 records every multiplayer match as a replay you can watch from the Load menu."],
    ["MaxReplays","10","How many of your own replays to keep. The oldest are deleted first; replays someone sent you are never touched."],
    ["MaxRecoverySaves","5","How many matches saved from a replay to keep. The oldest are deleted first; ones from other hosts do not count."]
  ]}
];

/* ==================================================================
   FREQUENTLY ASKED — the questions that actually get asked.
   ================================================================== */
const FAQ = [
  { q:"Is this safe? Will it get me banned or break my game?",
    a:["<p>The patch does not modify a single one of your game's files. It is one extra file that sits next to the game and corrects problems in memory while you play.</p>",
       "<p><strong>To undo it completely, delete that one file.</strong> Your game is then exactly as it was. There is no installer, nothing is written to the registry, and your saved games, campaigns and maps are untouched.</p>",
       "<p>Stronghold 2 has no anti-cheat, and there is no account to ban. This is a community project, not an official Firefly release.</p>"] },
  { q:"Windows or my antivirus warned me about the file. Why?",
    a:["<p>That is expected, and it is not a sign of anything wrong. Windows shows a warning for any small program that has not been signed by a company that paid for a certificate — which no free community project does.</p>",
       "<p>If you would rather check for yourself: every release is built automatically by GitHub from the public source code, and each download is published with a checksum and a build record that proves which code produced it. Both are on the release page.</p>"] },
  { q:"Do my friends need it too, for multiplayer?",
    a:["<p>For nearly everything, <strong>no</strong> — you can install it and play with people who have not. Each feature on this page carries a badge saying exactly which case it falls into, so you never have to guess.</p>",
       "<p>Only two things need more than that: adding AI opponents to a lobby, where just the <strong>host</strong> needs the patch, and anything marked <strong>everyone needs it</strong>, such as the match rules. Those stay off by themselves unless every player has a version of the patch that supports them.</p>"] },
  { q:"Will it work with my existing saved games?",
    a:["<p>Yes. Saves, campaign progress and custom maps all keep working, with or without the patch installed. Nothing about the save format changes.</p>"] },
  { q:"Which version of Stronghold 2 does it need?",
    a:["<p>The Steam version, v1.5.0 — the current one. Disc and other releases of the game are built differently and are not supported.</p>"] },
  { q:"Where exactly do I put the file?",
    a:["<p>In the folder the game itself lives in — the one containing <code>Stronghold2.exe</code>. The Install section above shows how to find it in two clicks from Steam.</p>",
       "<p>Not in a subfolder, not in your documents, not in the saves folder. Next to the game.</p>"] },
  { q:"Do I have to use the settings file?",
    a:["<p>No. Without it everything works with sensible defaults. It is there if you want to change the keys or switch on the optional camera features, and every option is explained inside the file itself.</p>",
       "<p>If it is only the keys you want to change, you never need to open it at all — press <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>O</kbd> in game instead.</p>"] },
  { q:"The game runs slowly on my laptop. What can I do?",
    a:["<p>Many laptops have two graphics chips: a slower one built in to save power, and a faster one for games. Windows may be running Stronghold 2 on the slower one.</p>",
       "<p>To switch it, open Windows <strong>Settings &rarr; System &rarr; Display &rarr; Graphics</strong> and add <code>Stronghold2.exe</code> from the game's folder if it isn't listed. Open its options, choose <strong>High performance</strong>, save, and restart the game.</p>"] },
  { q:"The game does not start with the patch. What can I do?",
    a:["<p>Try these in order, and start the game after each one:</p>",
       "<ol><li>Open Task Manager and choose <strong>Details</strong>. If <code>Stronghold2.exe</code> is still listed, end it.</li>" +
       "<li>Check that <code>d3d9.dll</code> is still in the game's folder. If it is gone, your antivirus may have removed it. Look in <strong>Windows Security &rarr; Virus &amp; threat protection &rarr; Protection history</strong>, or in your own antivirus.</li>" +
       "<li>If you downloaded the patch from our release page, right-click <code>d3d9.dll</code> and choose <strong>Properties</strong>. If there is an <strong>Unblock</strong> box, tick it and click OK.</li>" +
       "<li>On Windows 11, look in <strong>Windows Security &rarr; App &amp; browser control &rarr; Smart App Control settings</strong>. If it is <strong>On</strong>, Windows may be blocking the patch. The next question explains your options.</li>" +
       "<li>Right-click <code>Stronghold2.exe</code>, choose <strong>Properties &rarr; Compatibility</strong>, and untick compatibility mode, <strong>Disable fullscreen optimizations</strong> and <strong>Run this program as an administrator</strong>.</li>" +
       "<li>Close overlay programs such as RivaTuner, MSI Afterburner or Discord.</li>" +
       "<li>Move <code>d3d9.dll</code> out of the game's folder. If the game still does not start, the patch is not the cause.</li></ol>",
       "<p>If it only starts without the patch, please report it, and tell us your Windows version, graphics card and antivirus. The question about reporting a bug, below, shows where Windows keeps its record of errors.</p>"] },
  { q:"Windows Smart App Control is blocking the patch. What can I do?",
    a:["<p>Smart App Control is a Windows 11 feature that can block files which are not signed with a paid certificate, and the patch is not signed. The game then closes without a message. It does not mean that anything is wrong with your game or your PC.</p>",
       "<p>Windows has no way to allow just one file, so there are two options:</p>",
       "<ul><li><strong>Leave it on and play without the patch.</strong> Take <code>d3d9.dll</code> out of the game's folder.</li>" +
       "<li><strong>Turn it off</strong> in <strong>Windows Security &rarr; App &amp; browser control &rarr; Smart App Control settings</strong>. This removes that protection from your whole PC, not just this game. Your antivirus keeps running. Install all Windows updates first: older versions of Windows 11 cannot turn it back on without a reset.</li></ul>",
       "<p>It is your choice, and leaving it on is perfectly reasonable.</p>"] },
  { q:"I found a bug, or the game still crashes. What should I do?",
    a:["<p>Please report it — crash reports are what make these fixes possible in the first place.</p>",
       "<p>Say what you were doing when it happened and, if you can, how somebody else could make it happen again. &ldquo;It crashed when I fired the catapult at knights getting on horses&rdquo; can be fixed; &ldquo;it crashed randomly&rdquo; usually cannot.</p>",
       "<p>Windows also keeps a record of every crash, and it helps enormously. Press <kbd>Win</kbd>+<kbd>R</kbd>, type <code>eventvwr</code>, press Enter, then open <strong>Windows Logs &rarr; Application</strong> and find the red Error entry from around the time it happened. Copy the text and paste it into your report.</p>"] }
];
