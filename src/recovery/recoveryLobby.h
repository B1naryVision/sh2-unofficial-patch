#pragma once

// The lobby's side of a recovery map. When one is picked, a panel shows the
// castles still standing in the saved match with their colour, place on the map
// and original player, and who in the lobby plays each now. The host changes that
// on the lobby's own map. Castles nobody takes stay as they are, idle. Start does
// nothing until everyone runs this version of the patch. See
// docs/features/recovery-saves.md.
//
// Install after the lobby panel and the match rules.
void installRecoveryLobby();
