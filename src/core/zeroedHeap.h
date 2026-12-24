#pragma once

// A clean heap while the game loads a save.
//
// The engine leaves many object fields unset when it builds an object, and a save
// does not store them either. A freshly started game reads zeros there; one that
// has already played a match reads what its last match left behind, and the loaded
// match then runs a little differently, a minute or two in. Between Begin and End
// every block the engine allocates starts out zeroed, so a save loads into the same
// world in any process.
//
// Game thread. Begin when already begun, and End when not, do nothing.
void zeroedHeapBegin();
void zeroedHeapEnd();
