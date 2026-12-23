#pragma once
#include <cstdint>

// Read-only view of the lockstep layer's per-player job queues (NetGameMgr, VA
// 0x1be6a30). Integer reads only; game thread only, between update loops.
// See docs/features/wait-notice.md.

// Calls `visit` for every remote player's queue; return false from it to stop.
// Returns false when the queue map could not be read.
typedef bool (*LockstepQueueFn)(uint32_t peerId, uintptr_t queue, void *ctx);
bool lockstepRemoteQueues(LockstepQueueFn visit, void *ctx);

// The engine's own "waiting for inputs" flag: an update was refused and no job
// has run since.
bool lockstepWaiting();

// The job the simulation is on. Wraps; compare for equality only.
uint16_t lockstepJobTick();

// The remote players whose input for this job is missing, by the test the engine
// itself gates the job on (VA 0x7652d0). Returns how many were written.
int lockstepMissingPeers(uint32_t *out, int max);
