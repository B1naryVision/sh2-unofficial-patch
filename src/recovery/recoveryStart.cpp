#include "recoveryStart.h"

#include "../core/exeBase.h"
#include "../core/gameWString.h"
#include "../core/hook.h"
#include "../core/readableMemory.h"
#include "../core/zeroedHeap.h"
#include "../patches/handshake.h"
#include "../patches/matchRules.h"
#include "../replay/replaySession.h"
#include "recoverySave.h"
#include "recoverySettings.h"

#include <cstring>
#include <cwchar>
#include <windows.h>

// Ghidra VAs use ImageBase 0x400000; everything below is an RVA.
// bool __thiscall S2Game::startSession(const GameDescription &), called by
// StartGameChore::execute on every machine at the same job.
static const uintptr_t START_SESSION_RVA = 0x2b370;
static const uint8_t START_SESSION_STOCK[] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
// bool __thiscall S2Game::load(std::wstring, bool): what the Load menu calls.
static const uintptr_t LOAD_GAME_RVA = 0x2ac60;
static const uintptr_t WSTRING_COPY_CTOR_RVA = 0x1d120;
static const uintptr_t WSTRING_ASSIGN_RVA = 0x73e0; // (const wstring &, offset, count)
static const uintptr_t REFRESH_LOCAL_ESTATE_RVA = 0x36af20;
static const uintptr_t POSITION_CAMERA_RVA = 0x23f60;

static const uintptr_t WORLD_RVA = 0xd781d0; // S2Game
// S2Game's virtual at +0x2c marks a match as running. GameReadyChore::execute calls
// it once everyone has loaded, ahead of the first update.
static const uintptr_t RUN_SLOT_RVA = 0x508484;
static const uintptr_t RUN_RVA = 0x27520;
static const uintptr_t SIMULATION_RVA = 0x6e8bc8;
static const uintptr_t ESTATE_TABLE_RVA = 0x6e8bd8;
static const uintptr_t LOCAL_PEER_RVA = 0x26cd8b4;
static const uintptr_t PRIMARY_PEER_RVA = 0x26cd828;
static const uintptr_t BUILDING_MGR_RVA = 0x6e5f40;
static const uintptr_t CLAN_MGR_RVA = 0xc7937c;
static const uintptr_t ACTOR_HANDLER_RVA = 0xdb8cb8; // S2ActorHandler: this machine's selections
static const uintptr_t CLEAR_SELECTIONS_RVA = 0xf4340;
static const int ESTATES = 31;

// S2Game.
static const uint32_t WORLD_PLAYERS_OFF = 0x8; // vector<S2Player *> begin, end
static const uint32_t WORLD_DESCRIPTION_OFF = 0x402d0;
static const uint32_t WORLD_UI_FLAGS_OFF = 0xce136; // three bytes the stock start clears
static const uint32_t WORLD_COLOURS_OFF = 0xce358; // u32[11]

// GameDescription: the lobby's setup, carried by the start command.
static const uint32_t DESC_CASTLE_PEER_OFF = 0x60; // u32[31]
static const uint32_t DESC_PLAYER_KIND_OFF = 0x4ca; // s8[11], -1 = human
static const uint32_t DESC_PLAYER_PEER_OFF = 0x4d8; // u32[11]
static const uint32_t DESC_PLAYER_NAME_OFF = 0x504; // std::wstring[11]
static const uint32_t DESC_PLAYER_NAME_STRIDE = 0x1c;
// s8[11], the castle each lobby slot was given (recoveryLobby.h). It names the
// saved player the slot takes over.
static const uint32_t DESC_PLAYER_CASTLE_OFF = 0x4bf;

// S2Player.
static const uint32_t PLAYER_NAME_OFF = 0x4;
static const uint32_t PLAYER_LOCAL_OFF = 0x20;
static const uint32_t PLAYER_HUMAN_OFF = 0x21; // stays set for a player who has left
static const uint32_t PLAYER_CASTLE_OFF = 0xd0;
static const uint32_t PLAYER_TEAM_OFF = 0xd4;
static const uint32_t PLAYER_BYTES = 0xf8;

// S2Estate and its governors. The castle this machine plays is the one whose last
// governor has both flags set; everyone else's human castle has neither, whether
// its player is connected or gone.
static const uint32_t ESTATE_OWNER_OFF = 0x4;
static const uint32_t ESTATE_GOVERNORS_OFF = 0xc; // vector begin, end
static const uint32_t GOVERNOR_ENABLED_OFF = 0x4;
static const uint32_t GOVERNOR_LOCAL_OFF = 0x5;
static const uint32_t GOVERNOR_CHARACTER_OFF = 0x458; // -1 = human

static const uint32_t NO_PEER = 0xffffffff;

typedef void(__attribute__((thiscall)) * ThisOnlyFn)(uintptr_t);

// Every selection becomes a clan, named by the owner's slot in the top byte and a
// number from the selecting machine's counter below it.
static const uint32_t CLAN_NAME_OFF = 0x8;
static const uint32_t CLAN_NUMBER_MASK = 0xffffff;
static const uint32_t HANDLER_LAST_NUMBER_OFF = 0x1264;

// Two fields a save does not store, so each machine would keep what its heap held.
static const uintptr_t MONASTERY_VTABLE_RVA = 0x59e904;
static const uint32_t MONASTERY_CLOCK_OFF = 0x164;
static const uint32_t MONASTERY_BYTES = 0x168;
// A loaded tunnel forgets that its first engineer has arrived, asks for one too
// many, and writes past its five engineers (docs/features/replay-seeking.md).
static const uintptr_t TUNNEL_VTABLE_RVA = 0x5a847c;
static const uint32_t TUNNEL_FIRST_ENGINEER_OFF = 0x114;
static const uint32_t TUNNEL_ENGINEERS_OFF = 0x118;
static const uint32_t TUNNEL_BYTES = 0x160;

static inline uint32_t load32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static inline void store32(uintptr_t address, uint32_t value) {
    *(volatile uint32_t *)address = value;
}

static inline uint8_t *byteAt(uintptr_t address) { return (uint8_t *)address; }

// ── The map file ────────────────────────────────────────────────────────────

bool recoveryReadMap(const wchar_t *path, RecoveryInfo *out) {
    const HANDLE file = CreateFileW(
        path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL
    );

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    std::vector<uint8_t> start;
    bool found = false;

    // A header that is cut off is refused, and then read with more of the file.
    for (size_t size : {RECOVERY_HEADER_USUAL, RECOVERY_HEADER_MAX}) {
        const size_t had = start.size();
        DWORD got = 0;
        start.resize(size);
        found = found || (ReadFile(file, &start[had], (DWORD)(size - had), &got, NULL) &&
                          recoveryReadHeader(start.data(), had + got, out));

        if (found || had + got < size) {
            break;
        }
    }

    CloseHandle(file);
    return found;
}

// ── The world ───────────────────────────────────────────────────────────────

static uintptr_t playerAt(uintptr_t world, int slot) {
    const uintptr_t begin = load32(world + WORLD_PLAYERS_OFF);
    const uintptr_t end = load32(world + WORLD_PLAYERS_OFF + 4);

    if (end < begin || (uintptr_t)slot >= (end - begin) / 4) {
        return 0;
    }

    const uintptr_t player = load32(begin + (uintptr_t)slot * 4);
    return player && observerReadable(player, PLAYER_BYTES) ? player : 0;
}

static uintptr_t estateAt(int estate) {
    if (estate < 0 || estate >= ESTATES) {
        return 0;
    }

    return load32(exeBase() + ESTATE_TABLE_RVA + (uintptr_t)estate * 4);
}

static uintptr_t lastGovernor(uintptr_t estate) {
    const uintptr_t begin = load32(estate + ESTATE_GOVERNORS_OFF);
    const uintptr_t end = load32(estate + ESTATE_GOVERNORS_OFF + 4);
    return end > begin ? load32(end - 4) : 0;
}

void recoveryCapturePlayers(RecoveryInfo *out) {
    const uintptr_t world = exeBase() + WORLD_RVA;

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const uintptr_t player = playerAt(world, slot);
        RecoveryPlayer &info = out->players[slot];
        info = RecoveryPlayer();

        if (!player || !*byteAt(player + PLAYER_HUMAN_OFF)) {
            continue;
        }

        info.used = true;
        out->local = *byteAt(player + PLAYER_LOCAL_OFF) ? (uint32_t)slot : out->local;
        info.castle = (int)load32(player + PLAYER_CASTLE_OFF);
        info.team = (int)load32(player + PLAYER_TEAM_OFF);
        info.colour = (int)load32(world + WORLD_COLOURS_OFF + (uintptr_t)slot * 4);
        const uintptr_t estate = estateAt(info.castle);
        info.alive = estate && load32(estate + ESTATE_OWNER_OFF) == (uint32_t)slot;
        const GameWString *name = (const GameWString *)(player + PLAYER_NAME_OFF);
        const wchar_t *text = gameWStringText(name);

        if (text && name->size < 256) {
            info.name.assign((const char16_t *)text, name->size);
        }
    }
}

// Which lobby slot plays each saved player: 0 for nobody. Every machine works this
// out from the same start command, so all of them agree. The lobby panel only lets
// a match start with everyone on a living castle; should one slip through without,
// it gets the first free one rather than an instant defeat.
static void
readAssignment(uintptr_t setup, const RecoveryInfo &info, int slotOf[RECOVERY_PLAYERS]) {
    bool placed[RECOVERY_PLAYERS] = {};

    for (int player = 0; player < RECOVERY_PLAYERS; ++player) {
        slotOf[player] = 0;
    }

    const auto inLobby = [setup](int slot) {
        return *(const int8_t *)(setup + DESC_PLAYER_KIND_OFF + slot) == -1 &&
               load32(setup + DESC_PLAYER_PEER_OFF + (uintptr_t)slot * 4) != NO_PEER;
    };

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const int castle = *(const int8_t *)(setup + DESC_PLAYER_CASTLE_OFF + slot);

        for (int player = 1; player < RECOVERY_PLAYERS && inLobby(slot) && !placed[slot];
             ++player) {
            const RecoveryPlayer &saved = info.players[player];

            if (saved.used && saved.alive && saved.castle == castle && !slotOf[player]) {
                slotOf[player] = slot;
                placed[slot] = true;
            }
        }
    }

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        for (int player = 1; player < RECOVERY_PLAYERS && inLobby(slot) && !placed[slot];
             ++player) {
            if (info.players[player].used && info.players[player].alive && !slotOf[player]) {
                slotOf[player] = slot;
                placed[slot] = true;
            }
        }
    }
}

static void copyName(uintptr_t to, uintptr_t from) {
    typedef void *(__attribute__((thiscall)) * AssignFn)(void *, const void *, uint32_t, uint32_t);
    ((AssignFn)(exeBase() + WSTRING_ASSIGN_RVA))((void *)to, (const void *)from, 0, 0xffffffff);
}

static void namePlayer(int slot, uintptr_t name) {
    const uintptr_t world = exeBase() + WORLD_RVA;
    const uintptr_t player = playerAt(world, slot);
    copyName(
        world + WORLD_DESCRIPTION_OFF + DESC_PLAYER_NAME_OFF +
            (uint32_t)slot * DESC_PLAYER_NAME_STRIDE,
        name
    );

    if (player) {
        copyName(player + PLAYER_NAME_OFF, name);
    }
}

// Slot 0: nobody plays here.
static void setLocalPlayer(uint32_t local) {
    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const uintptr_t player = playerAt(exeBase() + WORLD_RVA, slot);

        if (!player || !*byteAt(player + PLAYER_HUMAN_OFF)) {
            continue;
        }

        const uint8_t here = (uint32_t)slot == local ? 1 : 0;
        const uintptr_t estate = estateAt((int)load32(player + PLAYER_CASTLE_OFF));
        const uintptr_t governor = estate ? lastGovernor(estate) : 0;
        *byteAt(player + PLAYER_LOCAL_OFF) = here;

        if (governor && load32(estate + ESTATE_OWNER_OFF) == (uint32_t)slot) {
            *byteAt(governor + GOVERNOR_ENABLED_OFF) = here;
            *byteAt(governor + GOVERNOR_LOCAL_OFF) = here;
        }
    }

    ((ThisOnlyFn)(exeBase() + REFRESH_LOCAL_ESTATE_RVA))(exeBase() + SIMULATION_RVA);
}

void recoveryRestorePlayers(const wchar_t *path) {
    RecoveryInfo info;

    if (!path || !recoveryReadMap(path, &info)) {
        return;
    }

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        std::u16string &text = info.players[slot].name;

        if (info.players[slot].used && !text.empty()) {
            GameWString name;
            name.heap = (wchar_t *)&text[0];
            name.size = (uint32_t)text.size();
            name.res = name.size + 8; // 8 and up: the text is on the heap
            namePlayer(slot, (uintptr_t)&name);
        }
    }

    setLocalPlayer(info.local);
}

static void clearLocalCastles() {
    const bool host = load32(exeBase() + PRIMARY_PEER_RVA) == load32(exeBase() + LOCAL_PEER_RVA);

    for (int i = 0; i < ESTATES; ++i) {
        const uintptr_t estate = estateAt(i);
        const uintptr_t governor = estate ? lastGovernor(estate) : 0;

        if (!governor) {
            continue;
        }

        // A computer lord is run by the host alone, as the stock start sets it up.
        const bool human = (int32_t)load32(governor + GOVERNOR_CHARACTER_OFF) == -1;
        *byteAt(governor + GOVERNOR_ENABLED_OFF) = !human && host ? 1 : 0;
        *byteAt(governor + GOVERNOR_LOCAL_OFF) = 0;
    }
}

static void attachPlayers(uintptr_t setup, const RecoveryInfo &info) {
    const uintptr_t world = exeBase() + WORLD_RVA;
    const uintptr_t description = world + WORLD_DESCRIPTION_OFF;
    const uint32_t localPeer = load32(exeBase() + LOCAL_PEER_RVA);
    int slotOf[RECOVERY_PLAYERS];
    readAssignment(setup, info, slotOf);
    clearLocalCastles();

    // Estates no player holds belong to the host, as in a stock start.
    for (int i = 0; i < ESTATES; ++i) {
        store32(
            description + DESC_CASTLE_PEER_OFF + (uintptr_t)i * 4,
            load32(exeBase() + PRIMARY_PEER_RVA)
        );
    }

    for (int slot = 0; slot < RECOVERY_PLAYERS; ++slot) {
        const uintptr_t player = playerAt(world, slot);
        const int from = slotOf[slot];
        uint32_t peer = NO_PEER;

        if (from) {
            peer = load32(setup + DESC_PLAYER_PEER_OFF + (uintptr_t)from * 4);
        }

        store32(description + DESC_PLAYER_PEER_OFF + (uintptr_t)slot * 4, peer);

        if (!player) {
            continue;
        }

        const bool local = from && peer == localPeer;
        *byteAt(player + PLAYER_LOCAL_OFF) = local ? 1 : 0;
        const int castle = (int)load32(player + PLAYER_CASTLE_OFF);
        const uintptr_t estate = estateAt(castle);

        if (estate && info.players[slot].used) {
            store32(description + DESC_CASTLE_PEER_OFF + (uintptr_t)castle * 4, peer);
        }

        if (!from) {
            continue;
        }

        namePlayer(slot, setup + DESC_PLAYER_NAME_OFF + (uint32_t)from * DESC_PLAYER_NAME_STRIDE);
        const uintptr_t governor = estate ? lastGovernor(estate) : 0;

        if (local && governor) {
            *byteAt(governor + GOVERNOR_ENABLED_OFF) = 1;
            *byteAt(governor + GOVERNOR_LOCAL_OFF) = 1;
        }
    }

    ((ThisOnlyFn)(exeBase() + REFRESH_LOCAL_ESTATE_RVA))(exeBase() + SIMULATION_RVA);
    ((ThisOnlyFn)(exeBase() + POSITION_CAMERA_RVA))(world);
}

void recoverySettleBuildings() {
    const uintptr_t base = exeBase();
    const uintptr_t begin = load32(base + BUILDING_MGR_RVA + 8);
    const uintptr_t end = load32(base + BUILDING_MGR_RVA + 12);

    if (end <= begin || !observerReadable(begin, end - begin)) {
        return;
    }

    for (uintptr_t slot = begin; slot < end; slot += 4) {
        const uintptr_t building = load32(slot);

        if (!building || !observerReadable(building, 4)) {
            continue;
        }

        const uint32_t vtable = load32(building) - (uint32_t)base;

        if (vtable == MONASTERY_VTABLE_RVA && observerReadable(building, MONASTERY_BYTES)) {
            store32(building + MONASTERY_CLOCK_OFF, 0);
        } else if (
            vtable == TUNNEL_VTABLE_RVA && observerReadable(building, TUNNEL_BYTES) &&
            (int32_t)load32(building + TUNNEL_ENGINEERS_OFF) > 0
        ) {
            *byteAt(building + TUNNEL_FIRST_ENGINEER_OFF) = 0;
        }
    }
}

// The save's selection, control groups and clan counter are those of whoever was
// watching the replay. The players had counted further, and an order goes to the
// first clan with the selection's number: counting on from the viewer's number would
// send orders to units selected in the original match. So count on from the highest.
static void resetSelections() {
    const uintptr_t base = exeBase();
    const uintptr_t begin = load32(base + CLAN_MGR_RVA + 8);
    const uintptr_t end = load32(base + CLAN_MGR_RVA + 12);
    uint32_t last = 1;

    if (end > begin && observerReadable(begin, end - begin)) {
        for (uintptr_t slot = begin; slot < end; slot += 4) {
            const uintptr_t clan = load32(slot);

            if (clan && observerReadable(clan + CLAN_NAME_OFF, 4)) {
                const uint32_t number = load32(clan + CLAN_NAME_OFF) & CLAN_NUMBER_MASK;
                last = number > last ? number : last;
            }
        }
    }

    const uintptr_t handler = base + ACTOR_HANDLER_RVA;
    ((ThisOnlyFn)(base + CLEAR_SELECTIONS_RVA))(handler);
    store32(handler + HANDLER_LAST_NUMBER_OFF, last);
}

// ── The load ─────────────────────────────────────────────────────────────────

// LoadGame destroys its by-value string argument itself, so the copy is built in
// the argument slot with the game's own constructor, as the stock callers do.
static bool loadGame(uintptr_t path) {
    uint8_t loaded = 0;
    const uintptr_t base = exeBase();
    const uintptr_t world = base + WORLD_RVA;
    const uintptr_t copy = base + WSTRING_COPY_CTOR_RVA;
    const uintptr_t load = base + LOAD_GAME_RVA;
    __asm__ volatile("pushl $0\n\t"
                     "subl $0x1c, %%esp\n\t"
                     "movl %%esp, %%ecx\n\t"
                     "pushl %[path]\n\t"
                     "call *%[copy]\n\t"
                     "movl %[world], %%ecx\n\t"
                     "call *%[load]\n\t"
                     : "=a"(loaded), [path] "+d"(path)
                     : [copy] "S"(copy), [world] "b"(world), [load] "D"(load)
                     : "ecx", "cc", "memory");
    return loaded != 0;
}

// A recovered match is loaded and waits for everyone else; then its rules go on.
static bool s_recoveredStart = false;
static std::wstring s_startedFrom;
static uint32_t s_rules = 0;
static uint32_t s_rankCap = 0;
static KothState s_koth = {};

enum StartResult { START_STOCK = 0, START_FAILED = 1, START_DONE = 2 };

// Called at the top of startSession, an ordinary call boundary. For a recovery map
// this replaces the whole function: the Load menu's own load, which restores the
// match as saved, then the players.
extern "C" int recoveryOnStartSession(uintptr_t setup) {
    const GameWString *path = (const GameWString *)setup; // GameDescription::mapPath
    const wchar_t *text = gameWStringText(path);
    RecoveryInfo info;
    s_recoveredStart = false;

    if (!text || !path->size || !recoveryReadMap(text, &info)) {
        return START_STOCK;
    }

    // Every machine must build the same world, whatever it has played before.
    zeroedHeapBegin();
    const bool loaded = loadGame(setup);
    zeroedHeapEnd();

    if (!loaded) {
        return START_FAILED;
    }

    recoverySettleBuildings();
    resetSelections();
    attachPlayers(setup, info);
    recoverySettingsRestore(info);
    memset(byteAt(exeBase() + WORLD_RVA + WORLD_UI_FLAGS_OFF), 0, 3);
    s_startedFrom.assign(text, path->size);
    s_rules = info.rules;
    s_rankCap = info.rankCap;
    s_koth = info.koth;
    s_recoveredStart = true;
    return START_DONE;
}

void recoveryForgetStart() { s_recoveredStart = false; }

typedef void(__attribute__((thiscall)) * RunFn)(uintptr_t);

static bool saveForRecording(const wchar_t *path) {
    return recoveryCopyMap(s_startedFrom.c_str(), path);
}

static void __attribute__((thiscall)) runHook(uintptr_t world) {
    ((RunFn)(exeBase() + RUN_RVA))(world);

    if (s_recoveredStart) {
        s_recoveredStart = false;
        matchRulesRecover(s_rules, s_rankCap, s_koth);
        replaySessionOnRecoveredStart(saveForRecording);
    }
}

uintptr_t g_recoveryStartReturn = 0;

__declspec(naked) static void startSessionHook() {
    __asm__ volatile("pushl %ecx\n\t"
                     "pushl 8(%esp)\n\t"
                     "call _recoveryOnStartSession\n\t"
                     "addl $4, %esp\n\t"
                     "popl %ecx\n\t"
                     "testl %eax, %eax\n\t"
                     "jnz 1f\n\t"
                     "pushl %ebp\n\t"
                     "movl %esp, %ebp\n\t"
                     "pushl $-1\n\t"
                     "jmp *_g_recoveryStartReturn\n\t"
                     "1:\n\t"
                     "shrl $1, %eax\n\t" // START_DONE -> true, START_FAILED -> false
                     "ret $4\n\t");
}

// Both or neither: a recovered start without the run hook would play without its
// recorded rules and go unrecorded.
void installRecoveryStart() {
    uint8_t *site = (uint8_t *)(exeBase() + START_SESSION_RVA);
    const uintptr_t run = exeBase() + RUN_SLOT_RVA;
    DWORD protection;

    if (memcmp(site, START_SESSION_STOCK, sizeof(START_SESSION_STOCK)) != 0 ||
        load32(run) != exeBase() + RUN_RVA) {
        return;
    }

    if (!VirtualProtect((void *)run, 4, PAGE_READWRITE, &protection)) {
        return;
    }

    store32(run, (uint32_t)(uintptr_t)&runHook);
    VirtualProtect((void *)run, 4, protection, &protection);
    g_recoveryStartReturn = (uintptr_t)site + sizeof(START_SESSION_STOCK);
    installHook(site, (void *)startSessionHook, sizeof(START_SESSION_STOCK));
    handshakeAddCapability(CAP_RECOVERY);
}
