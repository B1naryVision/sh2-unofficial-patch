#include "turnBuffer.h"
#include "../core/chatCommand.h"
#include "../core/cleanFpu.h"
#include "../core/config.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/screens.h"
#include "../core/steamLobby.h"
#include "../replay/spectatorGuard.h"
#include "handshake.h"
#include "turnBufferPlan.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>

// See docs/features/turn-buffer.md.

// NetGameMgr::tick (VA 0x767950), where it numbers the record it is about to
// post: movzx eax, word [esi+6] / mov ebx, eax / inc eax / and eax, [mask].
// The replay pump's hook on the call before it returns to this address.
static const uintptr_t SITE_RVA = 0x367a08;
static const uint8_t SITE_STOCK[] = {0x0f, 0xb7, 0x46, 0x06, 0x8b, 0xd8, 0x40};
static const uint8_t MASK_STOCK[] = {0x23, 0x05}; // and eax, [abs32]
static const uintptr_t MASK_RVA = 0x6e5d00;
static const uint32_t MASK_VALUE = 0xffff;

// The stock post of that record: call 0x767050, thiscall(chore by value), ret 4.
static const uintptr_t POST_CALL_RVA = 0x367a95;
static const uintptr_t POST_RVA = 0x367050;

// The record chore, as the stock code builds it at VA 0x767a38.
static const uintptr_t ALLOC_CONTEXT_IAT_RVA = 0x50097c;
static const uintptr_t ALLOC_IAT_RVA = 0x500980;
static const uintptr_t RECORD_VTABLE_RVA = 0x5f32b0;
static const uintptr_t RECORD_VTABLE2_RVA = 0x5f32a4;
static const uint32_t RECORD_SIZE = 0x10;

// NetGameMgr (VA 0x1be6a30); the local queue is at +0x10.
static const uintptr_t MGR_JOB_TICK_OFF = 0x6;
static const uintptr_t MGR_WAITING_OFF = 0x8;
static const uintptr_t MGR_EXPECTED_OFF = 0x46; // next record number the local queue takes
static const uintptr_t MGR_LOCAL_STATE_OFF = 0x48;
static const uintptr_t MGR_CHECKSUM_OFF = 0xd8;
static const uint8_t QUEUE_ACTIVE = 2;

static const uintptr_t NETWORK_RVA = 0x26cd7d8; // GameSpy::Network
static const uintptr_t NET_MODE_OFF = 0x18;
static const uintptr_t NET_HOST_PEER_OFF = 0x50;
static const uint32_t NET_MODE_SESSION = 2;

static const char *INI_SECTION = "matchrules";
static const char *INI_KEY = "LagBuffer";
static const char *LOBBY_KEY = "sh2up_tb"; // "0" to "3"

static const char *LABELS[TURN_BUFFER_MAX + 1] = {nullptr, "1 turn", "2 turns", "3 turns"};
static const wchar_t *LINES[TURN_BUFFER_MAX + 1] = {
    L"Lag buffer: off [sh2up-tb:0]",
    L"Lag buffer: 1 turn [sh2up-tb:1]",
    L"Lag buffer: 2 turns [sh2up-tb:2]",
    L"Lag buffer: 3 turns [sh2up-tb:3]",
};

static const uint32_t REFRESH_MS = 1000;
static const uint32_t POST_DELAY_MS = 2500; // rules post at 2 s, peace time at 3 s
static const uint32_t DRAFT_WAIT_MS = 10000; // longest the post waits for a typed line

typedef void *(__cdecl *AllocFn)(uint32_t size, void *context);
typedef void(__attribute__((thiscall)) * PostFn)(void *mgr, void *chore);

extern "C" {
uintptr_t g_turnBufferReturn = 0;
uint32_t turnBufferOnTurn(uintptr_t mgr);
void turnBufferHook();
}

static uintptr_t s_base = 0;
static bool s_installed = false;

// Simulation thread only. Changes when the host's line executes, on the same job
// for everyone, and falls to 0 when the session is reset.
static int s_lead = 0;

static int s_chosen = 0; // the host's pick (ini)
static int s_lobbyTurns = 0; // another host's pick, for the panel
static int s_publishedTurns = -1;
static uint64_t s_publishedLobby = 0;
static bool s_inLobby = false;
static bool s_isOwner = false;
static uint32_t s_lastRefreshMs = 0;

static bool s_wasInGame = false;
static bool s_posted = false;
static uint32_t s_gameSeenMs = 0;
static int s_offer = 0; // latched as the match starts

static uint32_t load32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static uint16_t load16(uintptr_t address) { return *(const volatile uint16_t *)address; }

static uint8_t load8(uintptr_t address) { return *(const volatile uint8_t *)address; }

// One turn record, built and posted as the stock code does. The post takes the
// reference.
static void postRecord(uintptr_t mgr, uint16_t number) {
    const AllocFn alloc = (AllocFn)load32(s_base + ALLOC_IAT_RVA);
    const PostFn post = (PostFn)(s_base + POST_RVA);
    uint8_t *record = (uint8_t *)alloc(RECORD_SIZE, (void *)load32(s_base + ALLOC_CONTEXT_IAT_RVA));

    if (!record) {
        return;
    }

    *(uint32_t *)(record + 0x0) = (uint32_t)(s_base + RECORD_VTABLE_RVA);
    *(uint32_t *)(record + 0x4) = (uint32_t)(s_base + RECORD_VTABLE2_RVA);
    *(uint32_t *)(record + 0x8) = load32(mgr + MGR_CHECKSUM_OFF);
    *(uint16_t *)(record + 0xc) = number;
    InterlockedIncrement((volatile LONG *)(record - 8));
    post((void *)mgr, record);
}

// Every attempt at a job, before the stock code posts this client's record.
// Returns how much further ahead than usual that record is numbered. A record
// carries this client's checksum as it stands here, so every client has to be
// the same number of turns ahead or the engine sees a difference and ends the
// match: the lead only ever changes on a lockstep command.
uint32_t turnBufferOnTurn(uintptr_t mgr) {
    // A session reset empties the queue and restarts the count, and the local
    // queue is then joining until its first job has run.
    if (load8(mgr + MGR_LOCAL_STATE_OFF) != QUEUE_ACTIVE) {
        s_lead = 0;
        return 0;
    }

    // The same job again, still waiting: the stock code posts nothing either.
    if (s_lead == 0 || load8(mgr + MGR_WAITING_OFF)) {
        return (uint32_t)s_lead;
    }

    const uint16_t expected = load16(mgr + MGR_EXPECTED_OFF);
    const int owed = turnBufferOwed(expected, load16(mgr + MGR_JOB_TICK_OFF), s_lead);

    for (int i = 0; i < owed; ++i) {
        postRecord(mgr, (uint16_t)(expected + i));
    }

    return (uint32_t)s_lead;
}

// eax, ecx and edx are free here: a call has just returned. ebx keeps the job
// number and eax leaves as the record's, before the stock mask.
__declspec(naked) void turnBufferHook() {
    __asm__ volatile("movzwl 6(%esi), %eax\n\t"
                     "movl %eax, %ebx\n\t"
                     "pushl %esi\n\t"
                     "call _turnBufferOnTurn\n\t"
                     "addl $4, %esp\n\t"
                     "leal 1(%ebx,%eax), %eax\n\t"
                     "jmp *_g_turnBufferReturn\n\t");
}

// Simulation thread, at the job the line executes. Everything tested is the same
// on every client, and both raising and lowering are safe when all do it on the
// same job, so a later line simply applies.
static void onChatExecuted(uint32_t senderPeer, const wchar_t *text, int length) {
    int turns = 0;

    // A replay runs each command on the job it ran on live, so it needs no lead.
    if (spectatorGuardActive() || !turnBufferParseLine(text, length, &turns)) {
        return;
    }

    if (load32(s_base + NETWORK_RVA + NET_MODE_OFF) != NET_MODE_SESSION ||
        senderPeer != load32(s_base + NETWORK_RVA + NET_HOST_PEER_OFF)) {
        return;
    }

    s_lead = turns;
}

// The lobby view, once a second. Steam calls, so inside cleanFpu.
static void refreshLobby() {
    char value[LOBBY_MAX_VALUE];

    s_inLobby = lobbyActive();
    s_isOwner = s_inLobby && lobbyIsLocalOwner();
    s_lobbyTurns = 0;

    if (!s_inLobby) {
        s_publishedTurns = -1;
        s_publishedLobby = 0;
        return;
    }

    if (!s_isOwner) {
        if (lobbyData(LOBBY_KEY, value, sizeof(value))) {
            s_lobbyTurns = turnBufferParseValue(value);
        }

        return;
    }

    const uint64_t lobby = lobbyId();

    // A new lobby starts with no key, so publish into each one once, off included.
    if (s_chosen != s_publishedTurns || lobby != s_publishedLobby) {
        snprintf(value, sizeof(value), "%d", s_chosen);
        lobbySetData(LOBBY_KEY, value);
        s_publishedTurns = s_chosen;
        s_publishedLobby = lobby;
    }
}

static int offeredTurns() {
    if (!s_inLobby || !s_isOwner || !turnBufferAvailable()) {
        return 0;
    }

    return s_chosen;
}

static void turnBufferTick() {
    const uint32_t now = GetTickCount();

    if (spectatorGuardActive()) {
        s_wasInGame = false;
        return;
    }

    if (now - s_lastRefreshMs >= REFRESH_MS || s_lastRefreshMs == 0) {
        s_lastRefreshMs = now;
        cleanFpu(refreshLobby);
    }

    if (!gameScreenUp()) {
        s_wasInGame = false;
        return;
    }

    if (!s_wasInGame) {
        s_wasInGame = true;
        s_posted = false;
        s_gameSeenMs = now;
        cleanFpu(refreshLobby);
        s_offer = offeredTurns();
    }

    const uint32_t sinceStart = now - s_gameSeenMs;

    if (s_posted || sinceStart < POST_DELAY_MS) {
        return;
    }

    // The post would replace a line the host is typing.
    if (chatDraftPending() && sinceStart < POST_DELAY_MS + DRAFT_WAIT_MS) {
        return;
    }

    s_posted = true;

    // Someone who cannot run it has turned up since the match started.
    if (!s_isOwner || (s_offer && offeredTurns() != s_offer)) {
        return;
    }

    if (s_offer != s_lead) {
        chatPost(LINES[s_offer], (int)wcslen(LINES[s_offer]));
    }
}

bool turnBufferInstalled() { return s_installed; }

int turnBufferLead() { return s_lead; }

bool turnBufferAvailable() { return (handshakeCommonRules() & CAP_TURN_BUFFER) != 0; }

const char *turnBufferLobbyValue() {
    if (!turnBufferAvailable()) {
        return nullptr;
    }

    if (s_isOwner) {
        return LABELS[s_chosen];
    }

    return LABELS[s_lobbyTurns];
}

const char *turnBufferWidestValue() { return LABELS[TURN_BUFFER_MAX]; }

void turnBufferStep(bool back) {
    char value[4];

    if (back) {
        --s_chosen;
    } else {
        ++s_chosen;
    }

    if (s_chosen < 0) {
        s_chosen = TURN_BUFFER_MAX;
    } else if (s_chosen > TURN_BUFFER_MAX) {
        s_chosen = 0;
    }

    snprintf(value, sizeof(value), "%d", s_chosen);
    configSetString(INI_SECTION, INI_KEY, value);
}

// Both absolute operands are relocated, so they are rebuilt, never compared with
// the bytes on disk.
static bool siteMatches(const uint8_t *site) {
    uint32_t operand = 0;
    int32_t displacement = 0;
    const uint8_t *call = (const uint8_t *)(s_base + POST_CALL_RVA);
    const uint8_t *mask = site + sizeof(SITE_STOCK);

    if (memcmp(site, SITE_STOCK, sizeof(SITE_STOCK)) != 0 ||
        memcmp(mask, MASK_STOCK, sizeof(MASK_STOCK)) != 0 || call[0] != 0xe8) {
        return false;
    }

    memcpy(&operand, mask + sizeof(MASK_STOCK), sizeof(operand));
    memcpy(&displacement, call + 1, sizeof(displacement));

    return operand == (uint32_t)(s_base + MASK_RVA) && load32(s_base + MASK_RVA) == MASK_VALUE &&
           (uintptr_t)call + 5 + (intptr_t)displacement == s_base + POST_RVA;
}

static bool installSite() {
    uint8_t *site = (uint8_t *)(s_base + SITE_RVA);
    DWORD oldProtect = 0;

    if (!siteMatches(site) ||
        !VirtualProtect(site, sizeof(SITE_STOCK), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }

    const int32_t displacement = (int32_t)((uintptr_t)&turnBufferHook - (uintptr_t)site - 5);

    g_turnBufferReturn = (uintptr_t)site + sizeof(SITE_STOCK);
    site[0] = 0xe9;
    memcpy(site + 1, &displacement, sizeof(displacement));
    memset(site + 5, 0x90, sizeof(SITE_STOCK) - 5);
    VirtualProtect(site, sizeof(SITE_STOCK), oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), site, sizeof(SITE_STOCK));

    return true;
}

void installTurnBuffer() {
    char value[16];

    s_base = exeBase();

    if (!installSite()) {
        return;
    }

    if (configString(INI_SECTION, INI_KEY, value, sizeof(value))) {
        s_chosen = turnBufferParseValue(value);
    }

    handshakeAddCapability(CAP_TURN_BUFFER);
    registerChatObserver(onChatExecuted);
    registerFrameTick(turnBufferTick);
    s_installed = true;
}
