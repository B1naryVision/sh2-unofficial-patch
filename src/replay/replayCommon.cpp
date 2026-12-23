#include "replayCommon.h"

#include "../core/exeBase.h"
#include "../core/gameWString.h"
#include "../core/readableMemory.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <windows.h>

// Ghidra VAs use ImageBase 0x400000; everything below is an RVA.
static const uintptr_t WORLD_RVA = 0xd781d0;
static const uintptr_t IAT_SCREEN_INSTANCE = 0x500930; // static Screen&
static const uintptr_t IAT_SCREEN_IS_POPUP_ON = 0x500730; // bool()
static const uintptr_t ACTOR_MGR_RVA = 0x6e8728;

static inline uint32_t load32(uintptr_t address) {
    return *reinterpret_cast<const volatile uint32_t *>(address);
}

// Read every frame; the exe's own .data is always mapped.
bool replayInGame() { return load32(exeBase() + WORLD_RVA + 4) != 0; }

// ── Screen popup ────────────────────────────────────────────────────────────

static uintptr_t importedCode(uintptr_t iatRva) {
    const uintptr_t slot = exeBase() + iatRva;

    if (!observerReadable(slot, 4)) {
        return 0;
    }

    const uintptr_t fn = load32(slot);
    MEMORY_BASIC_INFORMATION mbi;

    if (!fn || VirtualQuery(reinterpret_cast<const void *>(fn), &mbi, sizeof(mbi)) != sizeof(mbi) ||
        mbi.State != MEM_COMMIT ||
        !(mbi.Protect &
          (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
        return 0;
    }

    return fn;
}

bool replayScreenPopupOn() {
    typedef void *(__cdecl * ScreenInstanceFn)();
    typedef bool(__attribute__((thiscall)) * ScreenPredicateFn)(void *self);
    const uintptr_t instance = importedCode(IAT_SCREEN_INSTANCE);
    const uintptr_t isPopupOn = importedCode(IAT_SCREEN_IS_POPUP_ON);

    if (!instance || !isPopupOn) {
        return false;
    }

    void *screen = reinterpret_cast<ScreenInstanceFn>(instance)();
    return screen && reinterpret_cast<ScreenPredicateFn>(isPopupOn)(screen);
}

// ── Tile order ──────────────────────────────────────────────────────────────

static const uint32_t TILE_ORDER_WORDS = REPLAY_TILE_MAX_WORDS;
static const uint32_t TILE_ORDER_ACTORS = 8192;
static uint32_t s_tileOrder[TILE_ORDER_WORDS];
static uint32_t s_tileOrderWords = 0; // 0 = not captured
static uint32_t s_tileOrderLists = 0;

// One actor's list node for the kind being captured: its address and the node
// its `next` points at. Sorted by address so membership is a binary search.
struct TileNode {
    uintptr_t node;
    uintptr_t next;
    uint32_t slot;
};

static int compareNodes(const void *a, const void *b) {
    const uintptr_t x = ((const TileNode *)a)->node, y = ((const TileNode *)b)->node;
    return x < y ? -1 : x > y ? 1 : 0;
}

static int compareWords(const void *a, const void *b) {
    const uintptr_t x = *(const uintptr_t *)a, y = *(const uintptr_t *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static const TileNode *findNode(const TileNode *nodes, uint32_t n, uintptr_t node) {
    uint32_t lo = 0, hi = n;

    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;

        if (nodes[mid].node < node) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    return lo < n && nodes[lo].node == node ? &nodes[lo] : nullptr;
}

static bool pointedAt(const uintptr_t *targets, uint32_t n, uintptr_t node) {
    uint32_t lo = 0, hi = n;

    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;

        if (targets[mid] < node) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    return lo < n && targets[lo] == node;
}

void replayCaptureTileOrder() {
    s_tileOrderWords = 0;
    s_tileOrderLists = 0;
    const uintptr_t header = exeBase() + ACTOR_MGR_RVA + 8;

    if (!observerReadable(header, 8)) {
        return;
    }

    const uintptr_t begin = load32(header), end = load32(header + 4);

    if (end < begin || ((end - begin) & 3u) != 0) {
        return;
    }

    const uint32_t count = static_cast<uint32_t>((end - begin) / 4);

    if (count > TILE_ORDER_ACTORS || (count && !observerReadable(begin, count * 4u))) {
        return;
    }

    static uintptr_t objects[TILE_ORDER_ACTORS];
    static uint32_t slotOf[TILE_ORDER_ACTORS];
    static TileNode nodes[TILE_ORDER_ACTORS];
    static uintptr_t targets[TILE_ORDER_ACTORS];
    uint32_t n = 0;

    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t object = load32(begin + 4 * i);

        if (object && observerReadable(object, 0x90)) {
            objects[n] = object;
            slotOf[n] = i;
            ++n;
        }
    }

    uint32_t at = 0;
    static const uint32_t offsets[2] = {0x74, 0x80};

    for (uint32_t kind = 0; kind < 2; ++kind) {
        const uint32_t off = offsets[kind];

        for (uint32_t j = 0; j < n; ++j) {
            nodes[j] = {objects[j] + off, load32(objects[j] + off + 4), slotOf[j]};
            targets[j] = nodes[j].next;
        }

        qsort(nodes, n, sizeof(TileNode), compareNodes);
        qsort(targets, n, sizeof(uintptr_t), compareWords);

        // In actor order, so the table matches the order the lists were found
        // in before: a chain head is a node no other actor's `next` points at.
        for (uint32_t h = 0; h < n; ++h) {
            const uintptr_t headNode = objects[h] + off;

            if (pointedAt(targets, n, headNode) || load32(headNode) == 0) {
                continue;
            }

            uint32_t chain[REPLAY_TILE_MAX_MEMBERS];
            uint32_t length = 0;

            for (uintptr_t node = headNode; node && length < REPLAY_TILE_MAX_MEMBERS;) {
                const TileNode *member = findNode(nodes, n, node);

                if (!member) {
                    break;
                }

                chain[length++] = member->slot;
                node = member->next;
            }

            if (length < 2) {
                continue;
            }

            if (at + 2 + length > TILE_ORDER_WORDS) {
                return; // leave uncaptured rather than write a partial table
            }

            s_tileOrder[at++] = kind;
            s_tileOrder[at++] = length;
            memcpy(s_tileOrder + at, chain, length * 4u);
            at += length;
            ++s_tileOrderLists;
        }
    }

    s_tileOrderWords = at ? at : 1; // captured, possibly zero lists
}

bool replayTileOrderView(const uint32_t **words, uint32_t *wordCount, uint32_t *lists) {
    if (!s_tileOrderWords) {
        return false;
    }

    *words = s_tileOrder;
    *wordCount = s_tileOrderLists ? s_tileOrderWords : 0;
    *lists = s_tileOrderLists;
    return true;
}

// ── Projectile damage ────────────────────────────────────────────────────────

static const uintptr_t FLY_MGR_RVA = 0x6e8800; // tick phase 3: mov ecx,0xae8800; call 0x76a140
static const uint32_t MANAGER_SLOTS_MAX = 65536; // a handle's slot is 16 bits
static ReplayFlyField s_fly[REPLAY_FLY_MAX];
static uint32_t s_flyCount = 0;
static bool s_flyCaptured = false;

static bool managerSlots(uintptr_t managerRva, const uintptr_t **slots, uint32_t *count) {
    const uintptr_t header = exeBase() + managerRva + 8;

    if (!observerReadable(header, 8)) {
        return false;
    }

    const uintptr_t begin = load32(header), end = load32(header + 4);

    if (end < begin || ((end - begin) & 3u) != 0 || (end - begin) / 4 > MANAGER_SLOTS_MAX) {
        return false;
    }

    const uint32_t n = static_cast<uint32_t>((end - begin) / 4);

    if (n && !observerReadable(begin, n * 4u)) {
        return false;
    }

    *slots = reinterpret_cast<const uintptr_t *>(begin);
    *count = n;
    return true;
}

bool replayFlySlots(const uintptr_t **slots, uint32_t *count) {
    return managerSlots(FLY_MGR_RVA, slots, count);
}

bool replayActorSlots(const uintptr_t **slots, uint32_t *count) {
    return managerSlots(ACTOR_MGR_RVA, slots, count);
}

void replayCaptureFlyState() {
    s_flyCount = 0;
    s_flyCaptured = false;
    const uintptr_t *slots = nullptr;
    uint32_t count = 0;

    if (!replayFlySlots(&slots, &count)) {
        return;
    }

    const uintptr_t base = exeBase();

    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t fly = slots[i];

        if (!fly || !observerReadable(fly, 0xe0)) {
            continue;
        }

        const uint32_t vt = load32(fly) - static_cast<uint32_t>(base);

        const uint32_t offset = replayFlyFieldOffset(vt);

        if (!offset) {
            continue;
        }

        if (s_flyCount == REPLAY_FLY_MAX) {
            s_flyCount = 0;
            return; // leave uncaptured rather than keep a partial set
        }

        ReplayFlyField &e = s_fly[s_flyCount++];
        e.slot = static_cast<uint16_t>(i);
        e.serial = *reinterpret_cast<const volatile uint16_t *>(fly + 0x7a);
        e.vtableRva = vt;
        e.offset = offset;
        e.value = load32(fly + offset);
    }

    s_flyCaptured = true;
}

bool replayFlyStateView(const ReplayFlyField **entries, uint32_t *count) {
    if (!s_flyCaptured) {
        return false;
    }

    *entries = s_fly;
    *count = s_flyCount;
    return true;
}

// ── Path progress ───────────────────────────────────────────────────────────

static ReplayPathEntry s_path[REPLAY_PATH_MAX];
static uint32_t s_pathCount = 0;
static bool s_pathCaptured = false;

void replayCapturePathState() {
    s_pathCount = 0;
    s_pathCaptured = false;
    const uintptr_t *slots = nullptr;
    uint32_t count = 0;

    if (!replayActorSlots(&slots, &count)) {
        return;
    }

    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t actor = slots[i];

        if (!actor || !observerReadable(actor, ACTOR_ID_OFF + 4)) {
            continue;
        }

        const uint32_t value = load32(actor + ACTOR_PATH_OFF);
        uint32_t saved = 0;

        if (!replayPathRounded(value, &saved)) {
            continue;
        }

        if (s_pathCount == REPLAY_PATH_MAX) {
            s_pathCount = 0;
            return; // leave uncaptured rather than keep a partial set
        }

        s_path[s_pathCount++] = {load32(actor + ACTOR_ID_OFF), value};
    }

    s_pathCaptured = true;
}

bool replayPathStateView(const ReplayPathEntry **entries, uint32_t *count) {
    if (!s_pathCaptured) {
        return false;
    }

    *entries = s_path;
    *count = s_pathCount;
    return true;
}

// ── Pending lockstep commands ────────────────────────────────────────────────

static const uintptr_t NET_MGR_RVA = 0x17e6a30;
static const uint32_t END_JOB_VTABLE_RVA = 0x5f32b0;
static const uint32_t QUEUE_JOB_ITEMS_MAX = 4096;
static const uint32_t QUEUE_UNKNOWN = 0xffffffffu;
// The per-peer job queues: a std::map<peer id, JobQueue *> at NetGameMgr+0x4c,
// head node at +0x50. VC10 tree node: left +0, parent +4, right +8, key +0xc,
// queue +0x10, isnil byte +0x15 (the iterator increment at VA 0x75b0c0). The
// local queue (NetGameMgr+0x10) is one of its values.
static const uint32_t PEER_MAP_HEAD_OFF = 0x50;
static const uint32_t NODE_QUEUE_OFF = 0x10;
static const uint32_t NODE_ISNIL_OFF = 0x15;
static const uint32_t PEER_NODES_MAX = 64;

// Non-EndJob commands in one job queue: a ring of 0x18-byte job entries
// {vector begin, end, ..}, storage +0x0..+0x4, cursor +0x8, count +0x10.
static uint32_t queueCommands(uintptr_t base, uintptr_t queue) {
    if (!observerReadable(queue, 0x14)) {
        return QUEUE_UNKNOWN;
    }

    const uintptr_t storageBegin = load32(queue), storageEnd = load32(queue + 4);
    uintptr_t cursor = load32(queue + 8);
    const uint32_t count = load32(queue + 0x10);

    if (!count) {
        return 0;
    }

    if (storageEnd <= storageBegin || (storageEnd - storageBegin) % 0x18 != 0 ||
        count > (storageEnd - storageBegin) / 0x18 || cursor < storageBegin ||
        cursor >= storageEnd || (cursor - storageBegin) % 0x18 != 0 ||
        !observerReadable(storageBegin, storageEnd - storageBegin)) {
        return QUEUE_UNKNOWN;
    }

    uint32_t pending = 0;

    for (uint32_t j = 0; j < count; ++j, cursor += 0x18) {
        if (cursor == storageEnd) {
            cursor = storageBegin;
        }

        const uintptr_t b = load32(cursor), e = load32(cursor + 4);

        if (e < b || ((e - b) & 3u) != 0 || (e - b) / 4 > QUEUE_JOB_ITEMS_MAX ||
            (e > b && !observerReadable(b, e - b))) {
            return QUEUE_UNKNOWN;
        }

        for (uintptr_t p = b; p < e; p += 4) {
            const uintptr_t chore = load32(p);

            if (!chore || !observerReadable(chore, 4)) {
                return QUEUE_UNKNOWN;
            }

            if (load32(chore) != base + END_JOB_VTABLE_RVA) {
                ++pending;
            }
        }
    }

    return pending;
}

static bool nodeIsNil(uintptr_t node) {
    return !observerReadable(node, NODE_ISNIL_OFF + 1) || *(const uint8_t *)(node + NODE_ISNIL_OFF);
}

// In-order successor, as the stock iterator increment computes it.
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

// Commands in every remote peer's queue, QUEUE_UNKNOWN if the map is unreadable.
static uint32_t peerQueuedCommands(uintptr_t base, uintptr_t mgr) {
    if (!observerReadable(mgr + PEER_MAP_HEAD_OFF, 4)) {
        return QUEUE_UNKNOWN;
    }

    const uintptr_t head = load32(mgr + PEER_MAP_HEAD_OFF);

    if (!observerReadable(head, NODE_ISNIL_OFF + 1)) {
        return QUEUE_UNKNOWN;
    }

    uint32_t pending = 0, nodes = 0;

    for (uintptr_t node = load32(head); node != head; node = nextNode(node)) {
        if (++nodes > PEER_NODES_MAX || nodeIsNil(node) ||
            !observerReadable(node + NODE_QUEUE_OFF, 4)) {
            return QUEUE_UNKNOWN;
        }

        const uintptr_t queue = load32(node + NODE_QUEUE_OFF);

        if (!queue || queue == mgr + 0x10) {
            continue;
        }

        const uint32_t n = queueCommands(base, queue);

        if (n == QUEUE_UNKNOWN) {
            return QUEUE_UNKNOWN;
        }

        pending += n;
    }

    return pending;
}

uint32_t replayNetQueuedCommands() {
    const uintptr_t base = exeBase();
    const uintptr_t mgr = base + NET_MGR_RVA;
    const uint32_t local = queueCommands(base, mgr + 0x10);

    if (local == QUEUE_UNKNOWN) {
        return QUEUE_UNKNOWN;
    }

    // A remote command already in its peer's queue is neither in a save taken
    // now nor in a log started now, and it executes in the first job after it.
    // An unreadable map keeps the local count, the check this had before.
    const uint32_t remote = peerQueuedCommands(base, mgr);

    if (remote == QUEUE_UNKNOWN) {
        return local;
    }

    return local + remote;
}

static const uintptr_t BUILDING_PLACER_RVA = 0xdb8c10;
static const uint32_t PLACEMENT_RECORD_SIZE = 0x10;

uint32_t replayPendingPlacements() {
    const uintptr_t placer = exeBase() + BUILDING_PLACER_RVA;

    if (!observerReadable(placer + 0x60, 8)) {
        return 0xffffffffu;
    }

    const uintptr_t begin = load32(placer + 0x60), end = load32(placer + 0x64);

    if (end < begin || (end - begin) % PLACEMENT_RECORD_SIZE != 0) {
        return 0xffffffffu;
    }

    return (uint32_t)((end - begin) / PLACEMENT_RECORD_SIZE);
}

// ── Checkpoint save ─────────────────────────────────────────────────────────
//
// SaveGame, 158 bytes in and before any serialization, announces "saving" to
// the game-state machine:
//
//   0042a37d  push eax                        ; eax = 6
//   0042a37e  mov  ecx, 0xa892a8              ; state-machine object
//   0042a383  mov  [0xa892b0], eax
//   0042a388  mov  [0xa892ac], eax
//   0042a38d  call 0x40c2a0                   ; SetState(6), ends in `ret 4`
//
// Its virtual dispatch tears a networked session down to the lobby while the
// save itself completes. The push and the call are removed together (callee
// cleans 4 bytes). Signature is opcodes only: the three imm32 are relocated.

static const uintptr_t SAVE_GAME_RVA = 0x2a2e0; // thiscall, ret 0x1c, bool in al
static const uintptr_t WSTRING_COPY_CTOR_RVA = 0x1d120; // thiscall(dest), 1 stack arg
static const uintptr_t SAVE_KIND_FLAG_RVA = 0xe46594; // stock handler clears it first
static const uintptr_t STATE_BLOCK_RVA = 0x2a37d;
static const size_t STATE_BLOCK_LEN = 21;

struct SigByte {
    size_t off;
    uint8_t val;
};
static const SigByte STATE_SIG[] = {
    {0, 0x50},  {1, 0xb9},  {6, 0xa3},  {11, 0xa3}, {16, 0xe8},
    {17, 0x0e}, {18, 0x1f}, {19, 0xfe}, {20, 0xff},
};
static uint8_t s_origBytes[STATE_BLOCK_LEN];
static bool s_origCaptured = false;

static bool captureOriginal(uintptr_t base) {
    if (s_origCaptured) {
        return true;
    }

    const uint8_t *p = reinterpret_cast<const uint8_t *>(base + STATE_BLOCK_RVA);

    for (size_t i = 0; i < sizeof(STATE_SIG) / sizeof(STATE_SIG[0]); ++i) {
        if (p[STATE_SIG[i].off] != STATE_SIG[i].val) {
            return false;
        }
    }

    memcpy(s_origBytes, p, STATE_BLOCK_LEN);
    s_origCaptured = true;
    return true;
}

static bool setStateSuppression(uintptr_t base, int mode, bool on) {
    if (mode == 0) {
        return true;
    }

    if (!captureOriginal(base)) {
        return false;
    }

    uint8_t *p = reinterpret_cast<uint8_t *>(base + STATE_BLOCK_RVA);
    DWORD old = 0;

    if (!VirtualProtect(p, STATE_BLOCK_LEN, PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }

    if (!on) {
        memcpy(p, s_origBytes, STATE_BLOCK_LEN);
    } else if (mode == 2) {
        memset(p, 0x90, STATE_BLOCK_LEN);
    } else {
        p[0] = 0x90; // push eax
        memset(p + 16, 0x90, 5); // call 0x40c2a0
    }

    FlushInstructionCache(GetCurrentProcess(), p, STATE_BLOCK_LEN);
    VirtualProtect(p, STATE_BLOCK_LEN, old, &old);
    return true;
}

// The ESC-menu handler's sequence (VA 0x683e99..0x683ebb): build the by-value
// wstring in place with the game's copy-ctor (its allocator owns the buffer
// SaveGame destroys), then call SaveGame, which pops its 0x1c-byte argument.
static bool callSaveGame(uintptr_t base, const wchar_t *path) {
    GameWString src;
    src.heap = const_cast<wchar_t *>(path);
    src.size = static_cast<uint32_t>(wcslen(path));
    src.res = src.size + 1;

    if (src.res < 8) {
        src.res = 8; // force the heap-pointer read path
    }

    *reinterpret_cast<volatile uint8_t *>(base + SAVE_KIND_FLAG_RVA) = 0;
    void *srcPtr = &src;
    const uintptr_t manager = base + WORLD_RVA;
    const uintptr_t ctor = base + WSTRING_COPY_CTOR_RVA;
    const uintptr_t saveFn = base + SAVE_GAME_RVA;
    uint8_t ok = 0;
    __asm__ volatile("subl $0x1c, %%esp\n\t"
                     "movl %%esp, %%ecx\n\t"
                     "pushl %[src]\n\t"
                     "call *%[ctor]\n\t"
                     "movl %[mgr], %%ecx\n\t"
                     "call *%[save]\n\t"
                     : "=a"(ok), [src] "+d"(srcPtr)
                     : [ctor] "S"(ctor), [mgr] "b"(manager), [save] "D"(saveFn)
                     : "ecx", "cc", "memory");
    return ok != 0;
}

bool replayCheckpointSave(const wchar_t *path, int suppressState) {
    if (!path || !path[0]) {
        return false;
    }

    const uintptr_t base = exeBase();

    if (suppressState != 0 && !setStateSuppression(base, suppressState, true)) {
        return false; // wrong build: refuse rather than patch blindly
    }

    const bool ok = callSaveGame(base, path);

    if (suppressState != 0) {
        setStateSuppression(base, suppressState, false);
    }

    return ok;
}

// ── Load ────────────────────────────────────────────────────────────────────
//
// The pause menu's load (VA 0x65ec3c..0x65ec90), and the main menu's at
// 0x67d4a5, which matches it:
//   push 0 ; sub esp,0x1c ; wstring copy-ctor ; mov ecx,World ; call LoadGame
//   mov byte [0x1246306], 0
//   Screen::instance().hidePopup(menu pane)
//   Screen::instance().setWindow(std::string("in game interface"), false, true)
// LoadGame does not switch screens itself. hidePopup is left out: this is only
// called with no popup up. setWindow is the string overload (dragonfly RVA
// 0x296b0, ret 0x24: a 0x1c-byte VC10 std::string and two bools).

static const uintptr_t LOAD_GAME_RVA = 0x2ac60; // thiscall(wstring, int), ret 0x20
static const uintptr_t STRING_CTOR_RVA = 0x76e0; // std::string(const char *), thiscall, ret 4
static const uintptr_t LOAD_PENDING_BYTE_RVA = 0xe46306;
static const uintptr_t IAT_SCREEN_SET_WINDOW = 0x50092c;
static const char IN_GAME_WINDOW[] = "in game interface";

bool replayLoadSave(const wchar_t *path) {
    if (!path || !path[0] || replayScreenPopupOn()) {
        return false;
    }

    typedef void *(__cdecl * ScreenInstanceFn)();
    const uintptr_t instance = importedCode(IAT_SCREEN_INSTANCE);
    const uintptr_t setWindow = importedCode(IAT_SCREEN_SET_WINDOW);

    if (!instance || !setWindow) {
        return false;
    }

    const uintptr_t base = exeBase();
    GameWString src;
    src.heap = const_cast<wchar_t *>(path);
    src.size = static_cast<uint32_t>(wcslen(path));
    src.res = src.size + 1;

    if (src.res < 8) {
        src.res = 8; // force the heap-pointer read path
    }

    void *srcPtr = &src;
    const uintptr_t world = base + WORLD_RVA;
    const uintptr_t wctor = base + WSTRING_COPY_CTOR_RVA;
    const uintptr_t loadFn = base + LOAD_GAME_RVA;
    __asm__ volatile("pushl $0\n\t"
                     "subl $0x1c, %%esp\n\t"
                     "movl %%esp, %%ecx\n\t"
                     "pushl %[src]\n\t"
                     "call *%[ctor]\n\t"
                     "movl %[world], %%ecx\n\t"
                     "call *%[load]\n\t"
                     : [src] "+d"(srcPtr)
                     : [ctor] "S"(wctor), [world] "b"(world), [load] "D"(loadFn)
                     : "eax", "ecx", "cc", "memory");

    *reinterpret_cast<volatile uint8_t *>(base + LOAD_PENDING_BYTE_RVA) = 0;
    void *screen = reinterpret_cast<ScreenInstanceFn>(instance)();

    if (!screen) {
        return false;
    }

    const char *text = IN_GAME_WINDOW;
    const uintptr_t sctor = base + STRING_CTOR_RVA;
    __asm__ volatile("pushl $1\n\t"
                     "pushl $0\n\t"
                     "subl $0x1c, %%esp\n\t"
                     "movl %%esp, %%ecx\n\t"
                     "pushl %[text]\n\t"
                     "call *%[ctor]\n\t"
                     "movl %[screen], %%ecx\n\t"
                     "call *%[set]\n\t"
                     : [text] "+d"(text)
                     : [ctor] "S"(sctor), [screen] "b"(screen), [set] "D"(setWindow)
                     : "eax", "ecx", "cc", "memory");
    return true;
}
