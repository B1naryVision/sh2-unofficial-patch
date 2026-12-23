#include "lockstepQueues.h"
#include "exeBase.h"
#include "readableMemory.h"

static const uintptr_t NET_MGR_RVA = 0x17e6a30;
static const uintptr_t MGR_JOB_TICK_OFF = 0x6;
static const uintptr_t MGR_WAITING_OFF = 0x8;
static const uintptr_t MGR_LOCAL_QUEUE_OFF = 0x10;
static const uintptr_t MGR_MAP_HEAD_OFF = 0x50; // std::map<peer id, JobQueue *>

// VC10 tree node: left +0, parent +4, right +8, key, value, isnil.
static const uintptr_t NODE_KEY_OFF = 0xc;
static const uintptr_t NODE_QUEUE_OFF = 0x10;
static const uintptr_t NODE_ISNIL_OFF = 0x15;
static const uint32_t NODES_MAX = 64;

static const uintptr_t QUEUE_FRONT_OFF = 0x8; // the next job's 0x18-byte entry
static const uintptr_t QUEUE_COUNT_OFF = 0x10;
static const uintptr_t QUEUE_JOIN_TICK_OFF = 0x34;
static const uintptr_t QUEUE_STATE_OFF = 0x38;
static const uintptr_t QUEUE_SIZE = 0x39;
static const uintptr_t JOB_CLOSED_OFF = 0x16; // every command of the job has arrived

// Queue states the engine's test skips, or skips conditionally.
static const uint8_t QUEUE_UNUSED = 0;
static const uint8_t QUEUE_JOINING = 1; // counts only once the job tick reaches +0x34
static const uint8_t QUEUE_LEFT = 3;

static uint32_t load32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static uint16_t load16(uintptr_t address) { return *(const volatile uint16_t *)address; }

static uint8_t load8(uintptr_t address) { return *(const volatile uint8_t *)address; }

static bool nodeIsNil(uintptr_t node) {
    return !observerReadable(node, NODE_ISNIL_OFF + 1) || load8(node + NODE_ISNIL_OFF);
}

// In-order successor, as the stock iterator increment (VA 0x75b0c0) computes it.
static uintptr_t nextNode(uintptr_t node) {
    uintptr_t right = load32(node + 8);

    if (!nodeIsNil(right)) {
        uintptr_t left = load32(right);

        while (!nodeIsNil(left)) {
            right = left;
            left = load32(right);
        }

        return right;
    }

    uintptr_t parent = load32(node + 4);

    while (!nodeIsNil(parent) && node == load32(parent + 8)) {
        node = parent;
        parent = load32(parent + 4);
    }

    return parent;
}

bool lockstepRemoteQueues(LockstepQueueFn visit, void *ctx) {
    const uintptr_t mgr = exeBase() + NET_MGR_RVA;
    const uintptr_t head = load32(mgr + MGR_MAP_HEAD_OFF);

    if (!observerReadable(head, NODE_ISNIL_OFF + 1)) {
        return false;
    }

    uint32_t nodes = 0;

    for (uintptr_t node = load32(head); node != head; node = nextNode(node)) {
        if (++nodes > NODES_MAX || nodeIsNil(node)) {
            return false;
        }

        const uintptr_t queue = load32(node + NODE_QUEUE_OFF);

        if (!queue || queue == mgr + MGR_LOCAL_QUEUE_OFF) {
            continue;
        }

        if (!visit(load32(node + NODE_KEY_OFF), queue, ctx)) {
            break;
        }
    }

    return true;
}

bool lockstepWaiting() { return load8(exeBase() + NET_MGR_RVA + MGR_WAITING_OFF) != 0; }

uint16_t lockstepJobTick() { return load16(exeBase() + NET_MGR_RVA + MGR_JOB_TICK_OFF); }

static bool queueMissing(uintptr_t queue) {
    if (!observerReadable(queue, QUEUE_SIZE)) {
        return false;
    }

    const uint8_t state = load8(queue + QUEUE_STATE_OFF);

    if (state == QUEUE_UNUSED || state == QUEUE_LEFT) {
        return false;
    }

    if (state == QUEUE_JOINING && load16(queue + QUEUE_JOIN_TICK_OFF) != lockstepJobTick()) {
        return false;
    }

    if (load32(queue + QUEUE_COUNT_OFF) == 0) {
        return true;
    }

    const uintptr_t job = load32(queue + QUEUE_FRONT_OFF);

    return observerReadable(job, JOB_CLOSED_OFF + 1) && load8(job + JOB_CLOSED_OFF) == 0;
}

struct MissingList {
    uint32_t *out;
    int max;
    int count;
};

static bool addIfMissing(uint32_t peerId, uintptr_t queue, void *ctx) {
    MissingList *list = (MissingList *)ctx;

    if (queueMissing(queue)) {
        list->out[list->count] = peerId;
        ++list->count;
    }

    return list->count < list->max;
}

int lockstepMissingPeers(uint32_t *out, int max) {
    MissingList list = {out, max, 0};

    if (max > 0) {
        lockstepRemoteQueues(addIfMissing, &list);
    }

    return list.count;
}
