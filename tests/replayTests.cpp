// Host-side tests for the pure replay code: the retimer (replayRetime.cpp) and
// every sidecar parser (replayFormat.cpp). Built natively with AddressSanitizer
// and UBSan by `make test`, so an out-of-bounds read in a parser fails the run
// even when it would not crash.

#include "patches/kothPlan.h"
#include "patches/rulesTag.h"
#include "patches/turnBufferPlan.h"
#include "patches/waitNoticeText.h"
#include "recovery/recoveryFile.h"
#include "replay/checksumVote.h"
#include "replay/replayFormat.h"
#include "replay/replayRetime.h"
#include "replay/replayTitle.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <random>
#include <utility>
#include <vector>

static int s_failures = 0;
static int s_checks = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++s_checks;                                                                                \
                                                                                                   \
        if (!(cond)) {                                                                             \
            ++s_failures;                                                                          \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                   \
        }                                                                                          \
    } while (0)

// ── Retimer fixtures ────────────────────────────────────────────────────────

static const uint32_t VT_HUMAN = 0x5c6fb4; // any vtable RVA; only equality matters
static const uint32_t VT_AI = 0x5c69b8;
static const uint8_t ORIGIN_UI = 1, ORIGIN_AI = 2, ORIGIN_REMOTE = 4;

struct Fixture {
    std::vector<uint8_t> log;
    std::vector<ReplayBoundaryEntry> witness;

    void admit(uint32_t tick, uint16_t order, uint32_t vtable, uint32_t token, uint8_t origin) {
        ReplayEventRecord e = {};
        e.simulationTick = tick;
        e.order = order;
        e.classIndex = 1;
        e.payloadLength = 4;
        e.vtableRva = vtable;
        e.originHint = origin;
        e.flags = REPLAY_FLAG_PAYLOAD;
        const uint8_t *p = (const uint8_t *)&e;
        log.insert(log.end(), p, p + sizeof(e));
        const uint8_t payload[4] = {1, 2, 3, 4};
        log.insert(log.end(), payload, payload + 4);
        boundary(1, tick, order, vtable, token);
    }

    void execute(uint32_t tick, uint16_t order, uint32_t vtable, uint32_t token) {
        boundary(2, tick, order, vtable, token);
    }

    void boundary(uint8_t phase, uint32_t tick, uint16_t order, uint32_t vtable, uint32_t token) {
        ReplayBoundaryEntry b = {};
        b.trace.phase = phase;
        b.trace.simulationTick = tick;
        b.trace.order = order;
        b.trace.vtableRva = vtable;
        b.eventToken = token;
        witness.push_back(b);
    }

    ReplayRetimeResult
    run(uint32_t epoch, uint32_t dropped = 0, uint32_t hooks = 0xf, uint32_t limit = 0) {
        ReplayRetimeResult r;
        replayRetime(
            log.data(), (uint32_t)log.size(), epoch, witness.data(), (uint32_t)witness.size(),
            dropped, hooks, limit, &r
        );
        return r;
    }
};

static void testRetimeDelays() {
    Fixture f;
    f.admit(10, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE); // remote, same job (delay 0)
    f.execute(10, 0, VT_HUMAN, 0x100);
    f.admit(20, 0, VT_HUMAN, 0x200, ORIGIN_UI); // the default delay of one job
    f.execute(21, 0, VT_HUMAN, 0x200);
    f.admit(30, 0, VT_HUMAN, 0x300, ORIGIN_REMOTE); // a late burst, two jobs
    f.execute(32, 0, VT_HUMAN, 0x300);
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.failReason == 0);
    CHECK(r.events == 3);
    CHECK(r.injected == 3);
    CHECK(r.retimed == 2);
    CHECK(r.unretimed == 0);
    CHECK(replayRetimeRefs()[0].newTick == 9);
    CHECK(replayRetimeRefs()[1].newTick == 20);
    CHECK(replayRetimeRefs()[2].newTick == 31);
}

static void testRetimeAutonomousUntouched() {
    Fixture f;
    f.admit(10, 0, VT_AI, 0x100, ORIGIN_AI);
    f.execute(13, 0, VT_AI, 0x100);
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.events == 1);
    CHECK(r.injected == 0);
    CHECK(replayRetimeRefs()[0].newTick == 10);
}

static void testRetimeNeverExecuted() {
    Fixture f;
    f.admit(10, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE); // dropped live on every peer
    f.admit(200, 0, VT_HUMAN, 0x200, ORIGIN_UI);
    f.execute(201, 0, VT_HUMAN, 0x200);
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.failReason == 0);
    CHECK(r.unretimed == 1);
    CHECK(r.events == 1);
    CHECK(replayRetimeRefs()[0].newTick == 200);
}

static void testRetimeExecutedBeforeEpoch() {
    Fixture f;
    f.admit(5, 0, VT_HUMAN, 0x100, ORIGIN_UI);
    f.execute(5, 0, VT_HUMAN, 0x100); // job 4 would precede the checkpoint
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.unretimed == 1);
    CHECK(r.events == 0);
}

// The case that disabled retiming for the rest of a match: more than 4096
// commands that never execute. They expire after IN_FLIGHT_JOBS instead.
static bool epochJobLost(const Fixture &f, uint32_t epoch) {
    return replayEpochJobLostCommand(
        f.log.data(), (uint32_t)f.log.size(), epoch, f.witness.data(), (uint32_t)f.witness.size()
    );
}

static void testEpochJobLostCommand() {
    Fixture none;
    CHECK(!epochJobLost(none, 5));

    // A peer's command that arrived after the save and ran in the save's own job.
    // The retimer leaves the same command out.
    Fixture late;
    late.admit(5, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE);
    late.execute(5, 0, VT_HUMAN, 0x100);
    CHECK(epochJobLost(late, 5));
    CHECK(late.run(5).unretimed == 1);

    // Arrived in the save's job, ran in the next: playback can place it.
    Fixture next;
    next.admit(5, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE);
    next.execute(6, 0, VT_HUMAN, 0x100);
    CHECK(!epochJobLost(next, 5));
    CHECK(next.run(5).unretimed == 0);

    // The simulation makes its own again, also with a peer's beside them.
    Fixture own;
    own.admit(5, 0, VT_AI, 0x100, ORIGIN_AI);
    own.execute(5, 0, VT_AI, 0x100);
    CHECK(!epochJobLost(own, 5));
    own.admit(5, 1, VT_HUMAN, 0x200, ORIGIN_REMOTE);
    own.execute(5, 1, VT_HUMAN, 0x200);
    CHECK(epochJobLost(own, 5));

    // Queued before the log started: in neither the save nor the log.
    Fixture queued;
    queued.execute(5, 0, VT_HUMAN, 0x100);
    CHECK(epochJobLost(queued, 5));

    // The address used again by a command of another class is another command.
    Fixture reused;
    reused.admit(5, 0, VT_AI, 0x100, ORIGIN_AI);
    reused.execute(5, 0, VT_HUMAN, 0x100);
    CHECK(epochJobLost(reused, 5));
}

static void testRetimeManyNeverExecuted() {
    Fixture f;

    for (uint32_t i = 0; i < 5000; ++i) {
        f.admit(10 + i, 0, VT_HUMAN, 0x1000 + i * 16, ORIGIN_REMOTE);
    }

    f.admit(6000, 0, VT_HUMAN, 0x900000, ORIGIN_UI);
    f.execute(6002, 0, VT_HUMAN, 0x900000);
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.failReason == 0);
    CHECK(r.unretimed == 5000);
    CHECK(r.events == 1);
    CHECK(r.retimed == 1);
    CHECK(replayRetimeRefs()[0].newTick == 6001);
}

// A dropped command's address is reused by a later command once it is freed.
static void testRetimeTokenReuse() {
    Fixture expired;
    expired.admit(10, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE);
    expired.admit(100, 0, VT_HUMAN, 0x100, ORIGIN_UI);
    expired.execute(101, 0, VT_HUMAN, 0x100);
    const ReplayRetimeResult a = expired.run(5);
    CHECK(a.failReason == 0);
    CHECK(a.unretimed == 1);
    CHECK(a.events == 1);
    CHECK(replayRetimeRefs()[0].newTick == 100);

    // Within the in-flight window the reuse is genuinely ambiguous.
    Fixture ambiguous;
    ambiguous.admit(10, 0, VT_HUMAN, 0x100, ORIGIN_REMOTE);
    ambiguous.admit(20, 0, VT_HUMAN, 0x100, ORIGIN_UI);
    ambiguous.execute(21, 0, VT_HUMAN, 0x100);
    const ReplayRetimeResult b = ambiguous.run(5);
    CHECK(b.failReason == 3);
    CHECK(b.events == 2);
    CHECK(b.planWords == 0);
}

static void testRetimeHooksMissing() {
    Fixture f;
    f.admit(10, 0, VT_HUMAN, 0x100, ORIGIN_UI);
    f.execute(12, 0, VT_HUMAN, 0x100);
    const ReplayRetimeResult r = f.run(5, 0, 0x7);
    CHECK(r.failReason == 1);
    CHECK(r.events == 1);
    CHECK(r.retimed == 0);
    CHECK(replayRetimeRefs()[0].newTick == 10);
}

static void testRetimeWitnessOverflow() {
    Fixture f;

    for (uint32_t t = 10; t <= 20; ++t) {
        f.admit(t, 0, VT_HUMAN, 0x100 + t * 16, ORIGIN_UI);
        f.execute(t + 1, 0, VT_HUMAN, 0x100 + t * 16);
    }

    // The witness stopped at its last entry (job 21): jobs up to 20 are known.
    const ReplayRetimeResult r = f.run(5, 1);
    CHECK(r.failReason == 2);
    CHECK(r.endTick == 20);
    CHECK(r.events == 10);
    CHECK(r.cutEvents == 1);
}

static void testRetimeLimit() {
    Fixture f;

    for (uint32_t t = 10; t < 20; ++t) {
        f.admit(t, 0, VT_AI, 0x100 + t * 16, ORIGIN_AI);
    }

    const ReplayRetimeResult r = f.run(5, 0, 0xf, 15);
    CHECK(r.events == 5);
    CHECK(r.cutEvents == 5);
    CHECK(r.endTick == 15);
}

static void testRetimeExecutionPlan() {
    Fixture f;
    f.admit(29, 0, VT_AI, 0x100, ORIGIN_AI);
    f.admit(29, 1, VT_HUMAN, 0x200, ORIGIN_UI);
    f.execute(30, 0, VT_HUMAN, 0x200); // the injected command ran first
    f.execute(30, 1, VT_AI, 0x100);
    const ReplayRetimeResult r = f.run(5);
    CHECK(r.failReason == 0);
    CHECK(r.planJobs == 1);
    CHECK(r.planWords == 7);
    const uint32_t *w = replayRetimePlanWords();
    CHECK(w[0] == REPLAY_EXOR_MAGIC && w[1] == 1 && w[2] == 1);
    CHECK(w[3] == 25 && w[4] == 2);
    CHECK(w[5] == (0x80000000u | VT_HUMAN));
    CHECK(w[6] == VT_AI);

    // The plan must survive its own validator.
    std::vector<uint8_t> image((const uint8_t *)w, (const uint8_t *)(w + r.planWords));
    uint32_t jobs = 0;
    CHECK(replayValidateExecOrder(image.data(), (uint32_t)image.size(), &jobs) == 4);
    CHECK(jobs == 1);
}

static void testRetimeEventCap() {
    Fixture f;

    for (uint32_t i = 0; i <= REPLAY_MAX_EVENTS; ++i) {
        ReplayEventRecord e = {};
        e.simulationTick = 10 + i / 100;
        e.order = (uint16_t)(i % 100);
        e.originHint = ORIGIN_AI;
        const uint8_t *p = (const uint8_t *)&e;
        f.log.insert(f.log.end(), p, p + sizeof(e));
    }

    const ReplayRetimeResult r = f.run(5, 0, 0);
    CHECK(r.failReason == 5);
    CHECK(r.endTick == 10 + REPLAY_MAX_EVENTS / 100 - 1);
    CHECK(r.events + r.cutEvents == REPLAY_MAX_EVENTS);
    CHECK(replayRetimeRefs()[r.events - 1].newTick < r.endTick);
}

// ── Parser fixtures ─────────────────────────────────────────────────────────

template <typename T> static void put(std::vector<uint8_t> &v, const T &value) {
    const uint8_t *p = (const uint8_t *)&value;
    v.insert(v.end(), p, p + sizeof(T));
}

static void putWord(std::vector<uint8_t> &v, uint32_t w) { put(v, w); }

static std::vector<uint8_t> commandLog(uint32_t epoch, uint32_t classCount) {
    std::vector<uint8_t> body;

    for (uint32_t i = 0; i < 3; ++i) {
        ReplayEventRecord e = {};
        e.simulationTick = epoch + i;
        e.classIndex = (uint16_t)(i < 2 ? i : 0xffff);
        e.payloadLength = (uint16_t)(i == 1 ? 0 : 3);
        put(body, e);
        body.insert(body.end(), e.payloadLength, 0x5a);
    }

    ReplayLogFileHeader h = {};
    memcpy(h.magic, "SH2RCMD1", 8);
    h.version = 2;
    h.recordSize = sizeof(ReplayEventRecord);
    h.eventCount = 3;
    h.byteCount = (uint32_t)body.size();
    h.classCount = classCount;
    h.epochTick = epoch;
    std::vector<uint8_t> image;
    put(image, h);
    image.insert(image.end(), body.begin(), body.end());
    return image;
}

static bool cmdsOk(const std::vector<uint8_t> &image, uint32_t classCount = 40) {
    ReplayLogFileHeader out;
    return replayValidateCommandLog(
        image.data(), (uint32_t)image.size(), classCount, REPLAY_LOG_CAPACITY, &out
    );
}

static void patchRecord(
    std::vector<uint8_t> &image, uint32_t index, uint32_t field, uint32_t value, uint32_t size
) {
    // Records 0 and 2 carry 3 payload bytes, record 1 none.
    uint32_t at = sizeof(ReplayLogFileHeader);

    for (uint32_t i = 0; i < index; ++i) {
        uint16_t length = 0;
        memcpy(&length, &image[at + offsetof(ReplayEventRecord, payloadLength)], 2);
        at += sizeof(ReplayEventRecord) + length;
    }

    memcpy(&image[at + field], &value, size);
}

static void testCommandLog() {
    const std::vector<uint8_t> good = commandLog(100, 40);
    CHECK(cmdsOk(good));
    CHECK(!cmdsOk(good, 41)); // another class table

    std::vector<uint8_t> v = good;
    v[0] = 'X';
    CHECK(!cmdsOk(v));

    v = good;
    v.resize(v.size() - 1); // payload runs past the section
    CHECK(!cmdsOk(v));

    v = good;
    patchRecord(v, 2, offsetof(ReplayEventRecord, payloadLength), 0x7fff, 2);
    CHECK(!cmdsOk(v));

    v = good;
    patchRecord(v, 1, offsetof(ReplayEventRecord, simulationTick), 99, 4); // before the epoch
    CHECK(!cmdsOk(v));

    v = good;
    patchRecord(v, 2, offsetof(ReplayEventRecord, simulationTick), 100, 4); // goes backwards
    CHECK(!cmdsOk(v));

    v = good;
    patchRecord(v, 0, offsetof(ReplayEventRecord, classIndex), 40, 2);
    CHECK(!cmdsOk(v));

    v = good;
    ReplayLogFileHeader h;
    memcpy(&h, v.data(), sizeof(h));
    h.eventCount = 4;
    memcpy(v.data(), &h, sizeof(h));
    CHECK(!cmdsOk(v));

    v = good;
    memcpy(&h, v.data(), sizeof(h));
    h.droppedEvents = 1;
    memcpy(v.data(), &h, sizeof(h));
    CHECK(!cmdsOk(v));

    v = good;
    memcpy(&h, v.data(), sizeof(h));
    h.byteCount = REPLAY_LOG_CAPACITY + 1;
    memcpy(v.data(), &h, sizeof(h));
    CHECK(!cmdsOk(v));

    CHECK(!cmdsOk(std::vector<uint8_t>(10, 0)));
}

static std::vector<uint8_t>
bundle(const std::vector<std::vector<uint8_t>> &sections, const char *const *tags) {
    std::vector<uint8_t> body;

    for (size_t i = 0; i < sections.size(); ++i) {
        const ReplayBundleSection s = {replayTag(tags[i]), (uint32_t)sections[i].size()};
        put(body, s);
        body.insert(body.end(), sections[i].begin(), sections[i].end());
    }

    ReplayBundleHeader h = {};
    memcpy(h.magic, "S2REPLAY", 8);
    h.version = 1;
    h.headerSize = sizeof(h);
    h.sectionCount = (uint32_t)sections.size();
    h.bodyBytes = (uint32_t)body.size();
    h.bodyHash = replayFnv32(REPLAY_FNV32_SEED, body.data(), (uint32_t)body.size());
    std::vector<uint8_t> file;
    put(file, h);
    file.insert(file.end(), body.begin(), body.end());
    return file;
}

static void testBundleAndSections() {
    static const char *const TAGS[] = {"CMDS", "TILE"};
    const std::vector<uint8_t> file = bundle({commandLog(5, 40), {1, 2, 3, 4}}, TAGS);
    ReplayBundleHeader h;
    CHECK(replayValidateBundle(file.data(), (uint32_t)file.size(), &h));
    const uint8_t *body = file.data() + sizeof(h);
    const uint8_t *data = nullptr;
    uint32_t size = 0;
    CHECK(replayFindSection(body, h.bodyBytes, h.sectionCount, replayTag("TILE"), &data, &size));
    CHECK(size == 4 && data[0] == 1);
    CHECK(!replayFindSection(body, h.bodyBytes, h.sectionCount, replayTag("PRNG"), &data, &size));
    // A section table that claims more sections than the body holds.
    CHECK(!replayFindSection(body, h.bodyBytes, 3, replayTag("PRNG"), &data, &size));

    std::vector<uint8_t> v = file;
    v.back() ^= 1; // body hash
    CHECK(!replayValidateBundle(v.data(), (uint32_t)v.size(), &h));
    v = file;
    v.push_back(0); // trailing bytes
    CHECK(!replayValidateBundle(v.data(), (uint32_t)v.size(), &h));
    CHECK(!replayValidateBundle(file.data(), 100, &h));

    // A section whose length runs past the body.
    v = file;
    uint32_t huge = 0x7fffffff;
    memcpy(&v[sizeof(ReplayBundleHeader) + 4], &huge, 4);
    memcpy(&h, v.data(), sizeof(h));
    CHECK(!replayFindSection(
        v.data() + sizeof(h), h.bodyBytes, h.sectionCount, replayTag("TILE"), &data, &size
    ));
}

static std::vector<uint8_t> tileOrder(std::vector<std::vector<uint32_t>> lists) {
    std::vector<uint8_t> v;
    putWord(v, REPLAY_TILE_MAGIC);
    putWord(v, 1);
    putWord(v, (uint32_t)lists.size());

    for (const auto &l : lists) {
        for (uint32_t w : l) {
            putWord(v, w);
        }
    }

    return v;
}

static void testTileOrder() {
    uint32_t lists = 0;
    std::vector<uint8_t> good = tileOrder({{0, 2, 7, 9}, {1, 3, 1, 2, 3}});
    CHECK(replayValidateTileOrder(good.data(), (uint32_t)good.size(), &lists) == 9);
    CHECK(lists == 2);
    std::vector<uint8_t> v = tileOrder({{2, 2, 7, 9}});
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
    v = tileOrder({{0, 1, 7}});
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
    v = tileOrder({{0, 65, 7}});
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
    v = tileOrder({{0, 4, 7, 9}}); // claims more members than follow
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
    v = good;
    v.resize(v.size() - 2);
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
    v = good;
    v[0] = 0;
    CHECK(replayValidateTileOrder(v.data(), (uint32_t)v.size(), &lists) == REPLAY_FORMAT_REFUSED);
}

static void testExecOrder() {
    uint32_t jobs = 0;
    std::vector<uint8_t> v;
    putWord(v, REPLAY_EXOR_MAGIC);
    putWord(v, 1);
    putWord(v, 1);
    putWord(v, 25);
    putWord(v, 0); // an empty plan
    CHECK(replayValidateExecOrder(v.data(), (uint32_t)v.size(), &jobs) == REPLAY_FORMAT_REFUSED);
    v.resize(16);
    putWord(v, 300); // more items than a drain holds
    CHECK(replayValidateExecOrder(v.data(), (uint32_t)v.size(), &jobs) == REPLAY_FORMAT_REFUSED);
    v.resize(16);
    putWord(v, 2);
    putWord(v, 0x80000001u); // one item of two
    CHECK(replayValidateExecOrder(v.data(), (uint32_t)v.size(), &jobs) == REPLAY_FORMAT_REFUSED);
    putWord(v, 2);
    CHECK(replayValidateExecOrder(v.data(), (uint32_t)v.size(), &jobs) == 4);
}

static std::vector<uint8_t> flyState(uint32_t count, uint32_t vtable, uint32_t offset) {
    std::vector<uint8_t> v;
    putWord(v, REPLAY_FLY_MAGIC);
    putWord(v, 1);
    putWord(v, count);

    for (uint32_t i = 0; i < count; ++i) {
        ReplayFlyField f = {(uint16_t)i, 7, vtable, offset, 0x453b8000u};
        put(v, f);
    }

    return v;
}

static void testFlyState() {
    std::vector<uint8_t> v = flyState(3, 0x5a882c, 0xd4); // Arrow damage
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == 3);
    v = flyState(1, 0x5a882c, 0xcc); // a field the recorder never captures
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = flyState(1, 0x123456, 0xd4);
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = flyState(2, 0x5a8ff4, 0xd0);
    v.pop_back();
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = flyState(0, 0, 0);
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == 0);
    memcpy(&v[8], &REPLAY_FLY_MAX, 4);
    v[8] += 1;
    CHECK(replayValidateFlyState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
}

static uint32_t floatBits(float f) {
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
}

static std::vector<uint8_t> pathState(std::vector<uint32_t> values) {
    std::vector<uint8_t> v;
    putWord(v, REPLAY_PATH_MAGIC);
    putWord(v, 1);
    putWord(v, (uint32_t)values.size());

    for (uint32_t value : values) {
        ReplayPathEntry e = {0x00070002u, value};
        put(v, e);
    }

    return v;
}

static void testPathState() {
    uint32_t saved = 0;

    // Against the stock round trip itself: truncate, store, read back.
    for (uint32_t bits = 0; bits < 0x4f800000u; bits += 977) {
        float f = 0;
        memcpy(&f, &bits, sizeof(f));
        const uint32_t stock = floatBits((float)(uint32_t)f);
        saved = bits;
        const bool rounded = replayPathRounded(bits, &saved);

        if (rounded != (stock != bits) || saved != stock) {
            CHECK(!"replayPathRounded differs from the stock round trip");
            break;
        }
    }

    CHECK(replayPathRounded(floatBits(6.55f), &saved) && saved == floatBits(6.0f));
    CHECK(replayPathRounded(floatBits(0.9f), &saved) && saved == 0);
    CHECK(!replayPathRounded(floatBits(4.0f), &saved));
    CHECK(!replayPathRounded(0, &saved));
    CHECK(!replayPathRounded(floatBits(-1.5f), &saved));
    CHECK(!replayPathRounded(0x7fc00000u, &saved)); // NaN
    CHECK(!replayPathRounded(0x7f800000u, &saved)); // infinity
    CHECK(!replayPathRounded(0x4f800000u, &saved)); // 2^32

    std::vector<uint8_t> v = pathState({floatBits(6.55f), floatBits(0.9f)});
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == 2);
    v.pop_back();
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = pathState({floatBits(6.55f), floatBits(3.0f)}); // nothing to restore
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = pathState({0x7fc00000u});
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
    v = pathState({});
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == 0);
    v = pathState(std::vector<uint32_t>(REPLAY_PATH_MAX + 1, floatBits(0.5f)));
    CHECK(replayValidatePathState(v.data(), (uint32_t)v.size()) == REPLAY_FORMAT_REFUSED);
}

static std::vector<uint8_t> prngImage(uint32_t version, uint32_t entries, uint32_t clocks) {
    ReplayPrngFileHeader h = {};
    memcpy(h.magic, "SH2RPRN", 8);
    h.version = version;
    h.entrySize = sizeof(ReplayPrngEntry);
    h.entryCount = entries;
    std::vector<uint8_t> v;
    put(v, h);

    for (uint32_t i = 0; i < entries; ++i) {
        ReplayPrngEntry e = {i * 2, (uint16_t)i, (uint16_t)(i + 1), 0, 0};
        put(v, e);
    }

    if (version >= 3) {
        v.insert(v.end(), entries, 1);
    }

    if (version >= 5) {
        for (uint32_t i = 0; i < entries; ++i) {
            ReplayPrngUpdates u = {5, {(uint16_t)(i + 10), (uint16_t)(i + 20), 0, 0, 0, 0, 0}};
            put(v, u);
        }
    }

    if (version >= 4) {
        putWord(v, REPLAY_CLOCK_MAGIC);
        putWord(v, clocks);

        for (uint32_t i = 0; i < clocks; ++i) {
            ReplayMonasteryClock c = {(uint16_t)(i * 3), 1, 77};
            put(v, c);
        }
    }

    return v;
}

static void testPrng() {
    ReplayPrngLayout layout;
    std::vector<uint8_t> v = prngImage(4, 10, 2);
    CHECK(replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
    CHECK(layout.header.entryCount == 10 && layout.gates && layout.clockCount == 2);
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), 9, &layout)); // over capacity

    v = prngImage(2, 4, 0);
    CHECK(replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
    CHECK(!layout.gates && layout.clockCount == 0);
    v.push_back(0); // v2 has nothing after the entries
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    v = prngImage(4, 10, 2);
    const uint32_t entryAt = sizeof(ReplayPrngFileHeader) + 3 * sizeof(ReplayPrngEntry);
    uint32_t tick = 2; // entry 3 back to entry 1's tick
    memcpy(&v[entryAt], &tick, 4);
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    v = prngImage(4, 10, 2);
    const uint32_t clockAt = (uint32_t)v.size() - 2 * sizeof(ReplayMonasteryClock);
    v[clockAt + sizeof(ReplayMonasteryClock)] = 0; // second clock's slot below the first
    v[clockAt + sizeof(ReplayMonasteryClock) + 1] = 0;
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    v = prngImage(4, 10, 2);
    v.pop_back();
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    v = prngImage(REPLAY_PRNG_VERSION + 1, 10, 0);
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    // v4 has no later-update cursors: playback restores once per job.
    v = prngImage(4, 10, 2);
    CHECK(replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
    CHECK(!layout.updates);

    // v5: one ReplayPrngUpdates per entry between the gates and the clocks.
    v = prngImage(5, 10, 2);
    CHECK(replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
    CHECK(layout.updates && layout.clockCount == 2 && layout.gates);
    CHECK(layout.updates[3].updates == 5 && layout.updates[3].startCursor[0] == 13);
    CHECK(layout.updates[3].startCursor[1] == 23);
    CHECK(layout.clocks[1].slot == 3);

    const uint32_t updatesAt = sizeof(ReplayPrngFileHeader) + 10 * (sizeof(ReplayPrngEntry) + 1);
    const uint16_t badCounts[] = {0, REPLAY_PRNG_UPDATES_MAX + 1};

    for (uint16_t bad : badCounts) {
        v = prngImage(5, 10, 2);
        memcpy(&v[updatesAt + 4 * sizeof(ReplayPrngUpdates)], &bad, 2);
        CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
    }

    v = prngImage(5, 10, 0);
    v.resize(updatesAt + 9 * sizeof(ReplayPrngUpdates)); // the updates block cut short
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));

    v = prngImage(4, 10, 0);
    ReplayPrngFileHeader h;
    memcpy(&h, v.data(), sizeof(h));
    h.droppedTicks = 1;
    memcpy(v.data(), &h, sizeof(h));
    CHECK(!replayValidatePrng(v.data(), (uint32_t)v.size(), REPLAY_PRNG_CAPACITY, &layout));
}

// Every validator over mutations and truncations of a valid image. Under
// AddressSanitizer an out-of-bounds read aborts; otherwise this only proves
// nothing crashes or hangs. Each image is copied to an exact-size heap block so
// a read one byte past the end is caught.
static void fuzzValidators() {
    static const char *const TAGS[] = {"CMDS", "TILE", "EXOR", "FLYS", "PATH", "PRNG", "PRNG"};
    std::vector<uint8_t> exor;
    putWord(exor, REPLAY_EXOR_MAGIC);
    putWord(exor, 1);
    putWord(exor, 1);
    putWord(exor, 3);
    putWord(exor, 1);
    putWord(exor, 9);
    const std::vector<std::vector<uint8_t>> seeds = {commandLog(5, 40),
                                                     tileOrder({{0, 2, 7, 9}, {1, 2, 1, 2}}),
                                                     exor,
                                                     flyState(2, 0x5a8f34, 0xcc),
                                                     pathState({floatBits(6.55f), floatBits(0.9f)}),
                                                     prngImage(4, 6, 3),
                                                     prngImage(5, 6, 3)};
    const std::vector<uint8_t> file = bundle(seeds, TAGS);
    uint32_t rng = 12345;

    for (int round = 0; round < 20000; ++round) {
        const size_t which = (size_t)round % (seeds.size() + 1);
        std::vector<uint8_t> v = which < seeds.size() ? seeds[which] : file;
        rng = rng * 1664525u + 1013904223u;
        const int edits = 1 + (int)(rng >> 28);

        for (int e = 0; e < edits && !v.empty(); ++e) {
            rng = rng * 1664525u + 1013904223u;
            v[(rng >> 8) % v.size()] = (uint8_t)(rng >> 3);
        }

        rng = rng * 1664525u + 1013904223u;

        if ((rng & 7) == 0 && !v.empty()) {
            v.resize((rng >> 8) % v.size());
        }

        const uint32_t n = (uint32_t)v.size();
        uint8_t *exact = (uint8_t *)malloc(n ? n : 1);
        memcpy(exact, v.data(), n);
        ReplayLogFileHeader lh;
        ReplayPrngLayout pl;
        ReplayBundleHeader bh;
        uint32_t count = 0;
        replayValidateCommandLog(exact, n, 40, REPLAY_LOG_CAPACITY, &lh);
        replayValidateTileOrder(exact, n, &count);
        replayValidateExecOrder(exact, n, &count);
        replayValidateFlyState(exact, n);
        replayValidatePathState(exact, n);
        replayValidatePrng(exact, n, REPLAY_PRNG_CAPACITY, &pl);

        if (n >= sizeof(ReplayBundleHeader)) {
            replayValidateBundle(exact, n, &bh);
            memcpy(&bh, exact, sizeof(bh));
            const uint8_t *data = nullptr;
            uint32_t size = 0;
            replayFindSection(
                exact + sizeof(bh), n - (uint32_t)sizeof(bh), bh.sectionCount & 0xff,
                replayTag("PRNG"), &data, &size
            );
        }

        free(exact);
    }
}

// ── Replay file name ────────────────────────────────────────────────────────

static bool
titleIs(const ReplayTitlePlayer *players, int count, size_t budget, const wchar_t *expected) {
    wchar_t out[256];
    wmemset(out, L'#', 256);
    const size_t n = replayFormatTitle(players, count, out, budget);
    return n == wcslen(expected) && !wcscmp(out, expected) && n <= budget;
}

static void testTitle() {
    const ReplayTitlePlayer twoVsTwo[] = {
        {L"Alice", L"Red", 0}, {L"Carol", L"Blue", 1}, {L"Bob", L"Green", 0}, {L"Dave", L"Pink", 1}
    };
    CHECK(titleIs(twoVsTwo, 4, 96, L"Alice+Bob vs Carol+Dave"));

    const ReplayTitlePlayer ffa[] = {
        {L"Alice", L"Red", 0}, {L"Bob", L"Blue", 1}, {L"Carol", L"Green", 2}
    };
    CHECK(titleIs(ffa, 3, 96, L"Alice vs Bob vs Carol"));
    CHECK(titleIs(ffa, 1, 96, L"Alice"));

    // Empty or shared names fall back to the colour; unusable characters become `_`.
    const ReplayTitlePlayer odd[] = {
        {L"", L"Red", 0},        {L"Lord Grey", L"Blue", 1}, {L"Lord Grey", L"Green", 2},
        {L"a/b:c?", L"Pink", 3}, {L"  pad  ", L"Gray", 4},   {nullptr, nullptr, 5},
        {L"   ", L"Cyan", 6}
    };
    CHECK(titleIs(odd, 7, 96, L"Red vs Blue vs Green vs a_b_c_ vs pad vs Player vs Cyan"));

    const ReplayTitlePlayer ctl[] = {{L"x\ty\x7f", L"Red", 0}};
    CHECK(titleIs(ctl, 1, 96, L"x_y_"));

    // Long names are cut, shorter each time, until the title fits.
    const ReplayTitlePlayer longNames[] = {
        {L"Abcdefghijklmnopqrstuvw", L"Red", 0}, {L"Zyxwvutsrqponmlkjihgfed", L"Blue", 1}
    };
    CHECK(titleIs(longNames, 2, 96, L"Abcdefghij vs Zyxwvutsrq"));
    CHECK(titleIs(longNames, 2, 24, L"Abcdefghij vs Zyxwvutsrq"));
    CHECK(titleIs(longNames, 2, 23, L"Abcdef vs Zyxwvu"));
    CHECK(titleIs(longNames, 2, 16, L"Abcdef vs Zyxwvu"));
    CHECK(titleIs(longNames, 2, 10, L"Abc vs Zyx"));
    CHECK(titleIs(longNames, 2, 9, L""));
    CHECK(titleIs(longNames, 2, 0, L""));
    CHECK(titleIs(longNames, 0, 96, L""));

    // A cut never leaves trailing spaces.
    const ReplayTitlePlayer spaced[] = {{L"Sir Lance of the Lake", L"Red", 0}};
    CHECK(titleIs(spaced, 1, 96, L"Sir Lance"));

    // Eight full-length names in a free-for-all fit in the session's 108.
    static const wchar_t *const NAMES[8] = {
        L"Aaaaaaaaaaaaa", L"Bbbbbbbbbbbbb", L"Ccccccccccccc", L"Ddddddddddddd",
        L"Eeeeeeeeeeeee", L"Fffffffffffff", L"Ggggggggggggg", L"Hhhhhhhhhhhhh",
    };
    ReplayTitlePlayer ffa8[8];

    for (int i = 0; i < 8; ++i) {
        ffa8[i] = {NAMES[i], L"Red", i};
    }

    wchar_t full[256];
    CHECK(replayFormatTitle(ffa8, 8, full, 108) == 108);

    // Eight players, every name at full length, still respects the budget.
    ReplayTitlePlayer eight[8];

    for (int i = 0; i < 8; ++i) {
        eight[i] = {L"Abcdefghijklmnopqrstuvw", L"Red", i % 2};
    }

    for (size_t budget = 0; budget <= 200; ++budget) {
        wchar_t out[256];
        const size_t n = replayFormatTitle(eight, 8, out, budget);
        CHECK(n <= budget && n == wcslen(out));
    }
}

// ── Waiting notice wording ──────────────────────────────────────────────────

static bool noticeIs(
    const std::vector<WaitPeer> &peers, uint32_t waitMs, uint32_t dropMs, const wchar_t *expected,
    bool expectSilent
) {
    wchar_t text[96];
    bool silent = !expectSilent;
    const WaitView view = {peers.data(), (int)peers.size(), waitMs, dropMs};
    const int len = waitNoticeFormat(view, text, 96, &silent);

    return len == (int)std::wcslen(expected) && std::wcscmp(text, expected) == 0 &&
           silent == expectSilent;
}

static void testWaitNotice() {
    // Still sending keepalives: how long the match has stood still, no drop.
    CHECK(noticeIs(
        {{L"Ann", 1900, true}, {L"Bob", 100, false}}, 5400, 25000, L"Waiting for Ann, 5s", false
    ));
    // Gone quiet: counts the silence the game itself drops on.
    CHECK(noticeIs(
        {{L"Ann", 12999, true}, {L"Bob", 2000, false}}, 12100, 25000,
        L"Waiting for Ann, 12s (dropped at 25s)", true
    ));
    // The drop is switched off.
    CHECK(noticeIs(
        {{L"Ann", 40000, true}, {L"Bob", 0, false}}, 39000, 0, L"Waiting for Ann, 40s", true
    ));
    // Two missing: the quietest one is named.
    CHECK(noticeIs(
        {{L"Ann", 500, true}, {L"Bob", 4000, true}, {L"Cat", 10, false}}, 4100, 25000,
        L"Waiting for Bob and 1 more, 4s (dropped at 25s)", true
    ));
    // Every player quiet at once, whoever the engine is stuck on.
    CHECK(noticeIs(
        {{L"Ann", 8000, true}, {L"Bob", 7000, false}}, 7500, 25000,
        L"No player is answering, 8s (check your connection)", true
    ));
    // With one opponent that cannot be told apart, so they are named.
    CHECK(
        noticeIs({{L"Ann", 8000, true}}, 7500, 25000, L"Waiting for Ann, 8s (dropped at 25s)", true)
    );
    CHECK(noticeIs({{L"", 0, true}}, 1000, 25000, L"Waiting for a player, 1s", false));
    // Nobody missing, nobody there: nothing to show.
    CHECK(noticeIs({{L"Ann", 9000, false}}, 9000, 25000, L"", false));
    CHECK(noticeIs({}, 9000, 25000, L"", false));

    // A longest name in a buffer too small for it stays terminated.
    wchar_t small[16];
    bool silent = false;
    const WaitPeer peer = {L"ABCDEFGHIJKLMNOPQRSTUVW", 4294967295u, true};
    const WaitView view = {&peer, 1, 0, 25000};
    CHECK(waitNoticeFormat(view, small, 16, &silent) == 15 && small[15] == 0);

    // The longest real line fits the buffer the panel uses.
    wchar_t text[96];
    const WaitPeer many[] = {{L"ABCDEFGHIJKLMNOPQRSTUVW", 4294967295u, true}, {L"B", 0, true}};
    const WaitView wide = {many, 2, 0, 25000};
    CHECK(waitNoticeFormat(wide, text, 96, &silent) < 95);
}

static void testChecksumVote() {
    const uint32_t oneApart[] = {7, 7, 9, 7, 7, 7};
    ChecksumVote v = checksumVote(oneApart, 6);
    CHECK(v.decided && v.value == 7 && v.agree == 5);

    // The odd one out first: it is the one the engine compares the rest with.
    const uint32_t firstApart[] = {9, 7, 7};
    v = checksumVote(firstApart, 3);
    CHECK(v.decided && v.value == 7 && v.agree == 2);

    const uint32_t two[] = {7, 9};
    CHECK(!checksumVote(two, 2).decided);

    const uint32_t split[] = {7, 7, 9, 9};
    CHECK(!checksumVote(split, 4).decided);

    const uint32_t scattered[] = {7, 7, 8, 9};
    CHECK(!checksumVote(scattered, 4).decided);

    const uint32_t same[] = {5, 5, 5};
    v = checksumVote(same, 3);
    CHECK(v.decided && v.agree == 3);
    CHECK(!checksumVote(same, 0).decided);
}

static bool lagLineIs(const wchar_t *text, int turns) {
    int parsed = -1;

    if (!turnBufferParseLine(text, (int)wcslen(text), &parsed)) {
        return turns < 0;
    }

    return parsed == turns;
}

static void testTurnBufferParsing() {
    CHECK(lagLineIs(L"Lag buffer: 1 turn [sh2up-tb:1]", 1));
    CHECK(lagLineIs(L"[sh2up-tb:0]", 0));
    CHECK(lagLineIs(L"[sh2up-tb:3]", 3));
    CHECK(lagLineIs(L"[sh2up-tb:4]", -1));
    CHECK(lagLineIs(L"[sh2up-tb:]", -1));
    CHECK(lagLineIs(L"[sh2up-tb:11]", -1));
    CHECK(lagLineIs(L"[sh2up-tb:1] ", -1));
    CHECK(lagLineIs(L"[sh2up-tb:1", -1));
    CHECK(lagLineIs(L"[sh2up-pt:1]", -1));
    CHECK(lagLineIs(L"[sh2up:1:1]", -1));
    CHECK(lagLineIs(L"1]", -1));
    CHECK(lagLineIs(L"", -1));

    CHECK(turnBufferParseValue("0") == 0);
    CHECK(turnBufferParseValue("3") == 3);
    CHECK(turnBufferParseValue("4") == 0);
    CHECK(turnBufferParseValue("21") == 0);
    CHECK(turnBufferParseValue("") == 0);
    CHECK(turnBufferParseValue("None") == 0);

    CHECK(turnBufferOwed(11, 10, 0) == 0);
    CHECK(turnBufferOwed(11, 10, 3) == 3);
    CHECK(turnBufferOwed(14, 10, 3) == 0);
    CHECK(turnBufferOwed(14, 10, 1) == 0); // lowered: already ahead
    CHECK(turnBufferOwed(65535, 65534, 2) == 2); // the 16-bit count wraps
    CHECK(turnBufferOwed(0, 65535, 1) == 1);
    CHECK(turnBufferOwed(200, 10, 3) == 0); // nonsense never floods the network
}

// The engine's lockstep queues as traced from NetGameMgr::tick (VA 0x767950) and
// the queue add (0x766c00): commands join the queue's open entry, a record closes
// it only when it carries the next expected number, and a job runs once every
// queue's front entry is closed.
namespace lockstepModel {

struct Entry {
    std::vector<int> commands;
    uint32_t checksum = 0;
    uint16_t number = 0;
    bool closed = false;
};

struct Queue {
    std::deque<Entry> entries;
    uint16_t expected = 0;

    void command(int value) {
        if (entries.empty() || entries.back().closed) {
            entries.emplace_back();
        }

        entries.back().commands.push_back(value);
    }

    void record(uint16_t number, uint32_t checksum) {
        if (number != expected) {
            return;
        }

        ++expected;

        if (entries.empty() || entries.back().closed) {
            entries.emplace_back();
        }

        entries.back().number = number;
        entries.back().checksum = checksum;
        entries.back().closed = true;
    }
};

struct Message {
    int due;
    bool isRecord;
    int command;
    uint16_t number;
    uint32_t checksum;
};

static const int PLAYERS = 4;

struct Client {
    uint16_t tick = 0;
    uint32_t checksum = 1;
    int lead = 0;
    bool waiting = false;
    Queue queues[PLAYERS];
    std::deque<Message> inbox[PLAYERS];
    std::vector<int> executed;
    int waits = 0;
};

struct Result {
    bool desync;
    bool stuck;
    int waits;
};

// Command values 1000 + n set the lead to n; every other value is an order.
// `late` applies the lead one job late on one client: what must never happen.
static Result
run(uint32_t seed, const std::vector<std::pair<int, int>> &leads, int jobs, bool late) {
    static const uint16_t START = 65000; // crosses the 16-bit wrap
    std::mt19937 rng(seed);
    Client clients[PLAYERS];
    Result result = {false, false, 0};
    int lateLead = -1;

    for (Client &c : clients) {
        c.tick = START;

        for (Queue &q : c.queues) {
            q.expected = START;
            q.record(START, 0);
        }
    }

    const auto send = [&](int from, Message m, int now) {
        for (int to = 0; to < PLAYERS; ++to) {
            if (to == from) {
                if (m.isRecord) {
                    clients[to].queues[from].record(m.number, m.checksum);
                } else {
                    clients[to].queues[from].command(m.command);
                }

                continue;
            }

            // Reliable and ordered: a message never overtakes the one before it.
            std::deque<Message> &inbox = clients[to].inbox[from];
            m.due = now + 1 + (int)(rng() % 14);

            if (!inbox.empty() && inbox.back().due > m.due) {
                m.due = inbox.back().due;
            }

            inbox.push_back(m);
        }
    };

    size_t nextLead = 0;

    for (int now = 0; now < jobs * 60; ++now) {
        bool done = true;

        for (int p = 0; p < PLAYERS; ++p) {
            Client &c = clients[p];
            const int job = (uint16_t)(c.tick - START);

            if (job >= jobs) {
                continue;
            }

            done = false;

            for (int from = 0; from < PLAYERS; ++from) {
                while (!c.inbox[from].empty() && c.inbox[from].front().due <= now) {
                    const Message m = c.inbox[from].front();
                    c.inbox[from].pop_front();

                    if (m.isRecord) {
                        c.queues[from].record(m.number, m.checksum);
                    } else {
                        c.queues[from].command(m.command);
                    }
                }
            }

            if (rng() % 5 == 0) {
                send(p, {0, false, (int)(rng() % 1000), 0, 0}, now);
            }

            if (p == 0 && nextLead < leads.size() && job >= leads[nextLead].first) {
                send(p, {0, false, 1000 + leads[nextLead].second, 0, 0}, now);
                ++nextLead;
            }

            // A job is due every 5 steps; a refused one is tried at every step.
            if (!c.waiting && now % 5 != 0) {
                continue;
            }

            if (!c.waiting) {
                const uint16_t expected = c.queues[p].expected;
                const int owed = turnBufferOwed(expected, c.tick, c.lead);

                for (int i = 0; i < owed; ++i) {
                    send(p, {0, true, 0, (uint16_t)(expected + i), c.checksum}, now);
                }

                send(p, {0, true, 0, (uint16_t)(c.tick + 1 + c.lead), c.checksum}, now);
            }

            bool ready = true;

            for (const Queue &q : c.queues) {
                ready = ready && !q.entries.empty() && q.entries.front().closed;
            }

            c.waiting = !ready;

            if (!ready) {
                ++result.waits;
                continue;
            }

            if (late && p == 1 && lateLead >= 0) {
                c.lead = lateLead;
                lateLead = -1;
            }

            for (Queue &q : c.queues) {
                const Entry &e = q.entries.front();

                if (e.number != c.tick || e.checksum != c.queues[0].entries.front().checksum) {
                    result.desync = true;
                }
            }

            for (Queue &q : c.queues) {
                for (int value : q.entries.front().commands) {
                    c.executed.push_back(value);

                    if (value < 1000) {
                        c.checksum = c.checksum * 31 + (uint32_t)value;
                    } else if (late && p == 1) {
                        lateLead = value - 1000;
                    } else {
                        c.lead = value - 1000;
                    }
                }
            }

            for (Queue &q : c.queues) {
                q.entries.pop_front();
            }

            c.checksum = c.checksum * 31 + c.tick;
            ++c.tick;
        }

        if (done) {
            break;
        }
    }

    for (const Client &c : clients) {
        result.stuck = result.stuck || (uint16_t)(c.tick - START) < jobs;
        result.desync =
            result.desync || c.executed != clients[0].executed || c.checksum != clients[0].checksum;
    }

    return result;
}

} // namespace lockstepModel

static void testTurnBufferLockstep() {
    using lockstepModel::run;

    for (uint32_t seed = 1; seed <= 25; ++seed) {
        const auto stock = run(seed, {}, 1200, false);
        const auto one = run(seed, {{5, 1}}, 1200, false);
        const auto three = run(seed, {{5, 3}}, 1200, false);
        // Up, down, off and up again, across the wrap at job 536.
        const auto steps =
            run(seed, {{5, 1}, {100, 3}, {300, 1}, {530, 2}, {700, 0}, {800, 3}}, 1200, false);

        CHECK(!stock.desync && !stock.stuck);
        CHECK(!one.desync && !one.stuck);
        CHECK(!three.desync && !three.stuck);
        CHECK(!steps.desync && !steps.stuck);
        CHECK(one.waits < stock.waits);
        CHECK(three.waits < one.waits);

        // The model does see the desync when one client changes a job late.
        CHECK(run(seed, {{5, 1}}, 1200, true).desync);
    }
}

static bool parseTag(const wchar_t *text, RulesTag *out) {
    return rulesTagParse(text, (int)std::wcslen(text), out);
}

static void testRulesTag() {
    RulesTag t = {};
    CHECK(parseTag(L"Match rules: Ballista auto-fire [sh2up:1:1]", &t));
    CHECK(t.protocol == 1 && t.rules == 1 && t.rankCap == RULES_TAG_NO_CAP && !t.kothTarget);
    CHECK(parseTag(L"[sh2up:1:1aF:0]", &t) && t.rules == 0x1af && t.rankCap == 0);
    CHECK(parseTag(L"[sh2up:1:10100:7:k500]", &t) && t.rankCap == 7 && t.kothTarget == 500);
    CHECK(parseTag(L"[sh2up:1:10000:k2000]", &t));
    CHECK(t.rankCap == RULES_TAG_NO_CAP && t.kothTarget == 2000);
    // The last tag on the line counts.
    CHECK(parseTag(L"[sh2up:1:2] [sh2up:1:4]", &t) && t.rules == 4);

    static const wchar_t *BAD[] = {
        L"",
        L"[sh2up:",
        L"[sh2up:1:1",
        L"[sh2up:1:1] ",
        L"[sh2up::1]",
        L"[sh2up:1:]",
        L"[sh2up:11111:1]",
        L"[sh2up:1:123456789]",
        L"[sh2up:1:1:]",
        L"[sh2up:1:1:777]",
        L"[sh2up:1:1:7:]",
        L"[sh2up:1:1:7:500]",
        L"[sh2up:1:1:k]",
        L"[sh2up:1:1:k0]",
        L"[sh2up:1:1:k100000]",
        L"[sh2up:1:1:k500:7]",
        L"[sh2up:1:1:k-5]",
        L"[sh2up-pt:20]",
    };

    for (const wchar_t *text : BAD) {
        t.rules = 77;
        CHECK(!parseTag(text, &t) && t.rules == 77);
    }

    const RulesTag tags[] = {
        {1, 0x1, RULES_TAG_NO_CAP, 0},
        {1, 0x1ffff, 8, 0},
        {1, 0x10000, RULES_TAG_NO_CAP, 100},
        {1, 0xffffffff, 0, KOTH_TARGET_MAX},
    };

    for (const RulesTag &tag : tags) {
        wchar_t text[RULES_TAG_MAX];
        const int length = rulesTagFormat(tag, text);
        CHECK(length == (int)std::wcslen(text) && rulesTagParse(text, length, &t));
        CHECK(
            t.protocol == tag.protocol && t.rules == tag.rules && t.rankCap == tag.rankCap &&
            t.kothTarget == tag.kothTarget
        );
    }

    wchar_t text[RULES_TAG_MAX];
    rulesTagFormat(tags[2], text);
    CHECK(std::wcscmp(text, L"[sh2up:1:10000:k100]") == 0);
}

static KothState kothState(uint32_t target) {
    KothState s = {};
    s.target = target;
    s.hill = KOTH_HILL_PICKED;
    s.estate = 9;
    s.tile = 128 | 100 << 16;
    return s;
}

static void testKothHill() {
    const KothPlace castles[] = {{1, 20, 20}, {2, 230, 230}};
    const KothPlace villages[] = {{5, 25, 25}, {6, 128, 120}, {7, 20, 230}, {8, 240, 20}};

    CHECK(kothPickHill(villages, 4, castles, 2) == 1);
    // The far corners are as fair as the middle but a long way for both.
    CHECK(kothPickHill(villages + 2, 2, castles, 2) >= 0);
    CHECK(kothPickHill(villages, 0, castles, 2) == -1);
    CHECK(kothPickHill(villages, 4, castles, 0) == -1);
    CHECK(kothPickHill(villages, 4, castles, 1) == 0);

    // A tie goes to the lower estate, whatever order the lists are in.
    const KothPlace tie[] = {{9, 128, 100}, {4, 128, 156}};
    const KothPlace ends[] = {{1, 28, 128}, {2, 228, 128}};
    const KothPlace tieBack[] = {tie[1], tie[0]};
    const KothPlace endsBack[] = {ends[1], ends[0]};
    CHECK(tie[kothPickHill(tie, 2, ends, 2)].estate == 4);
    CHECK(tieBack[kothPickHill(tieBack, 2, endsBack, 2)].estate == 4);

    const KothState s = kothState(100);
    CHECK(kothAtHill(s, 128, 100) && kothAtHill(s, 134, 100) && kothAtHill(s, 128, 94));
    CHECK(kothAtHill(s, 134, 101) && kothAtHill(s, 124, 104) && !kothAtHill(s, 134, 102));
    CHECK(!kothAtHill(s, 135, 100) && !kothAtHill(s, 123, 105) && !kothAtHill(s, -1, -1));
    CHECK(!kothAtHill(s, 65535, 65535) && !kothAtHill(s, -32768, -32768));

    int tiles = 0;

    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 256; ++x) {
            tiles += kothAtHill(s, x, y);
        }
    }

    CHECK(tiles == 121);
    CHECK(!kothAtHill(KothState{}, 0, 0));
}

static void testKothScore() {
    KothState s = kothState(3);
    KothSeat seats[KOTH_ESTATES] = {};
    seats[1] = {true, 1, false};
    seats[2] = {true, 1, false};
    seats[3] = {true, 2, false};
    CHECK(kothHolder(seats) == KOTH_NOBODY);
    kothScore(&s, seats, KOTH_NOBODY);
    kothScore(&s, seats, KOTH_CONTESTED);
    CHECK(s.points[1] == 0 && s.points[3] == 0);

    seats[1].atHill = true;
    CHECK(kothHolder(seats) == 1);
    kothScore(&s, seats, 1);
    CHECK(s.points[1] == 1 && s.points[2] == 1 && s.points[3] == 0);
    seats[2].atHill = true;
    CHECK(kothHolder(seats) == 1); // team-mates do not contest each other
    seats[3].atHill = true;
    CHECK(kothHolder(seats) == KOTH_CONTESTED);

    // A fallen player neither holds nor contests, and their team keeps its points.
    seats[1].playing = false;
    seats[2].atHill = false;
    CHECK(kothHolder(seats) == 2 && kothTeamPoints(s, seats, 1) == 1);
    CHECK(kothWinner(s, seats) == KOTH_NOBODY);

    for (int i = 0; i < 5; ++i) {
        kothScore(&s, seats, 2);
    }

    CHECK(s.points[3] == 3 && s.points[1] == 1 && kothWinner(s, seats) == 2);
    CHECK(kothStateValid(s) && kothWinner(KothState{}, seats) == KOTH_NOBODY);
}

static void testKothTargets() {
    uint32_t target = 0;
    int steps = 0;

    do {
        const uint32_t next = kothStepTarget(target, false);
        CHECK(kothStepTarget(next, true) == target);
        target = next;
        ++steps;
        CHECK(!target || (kothTargetValid(target) && kothTargetLabel(target)));
    } while (target && steps < 50);

    CHECK(steps == 10 && !kothTargetLabel(0) && !kothTargetLabel(123));
    CHECK(kothParseTarget("500") == 500 && kothParseTarget("2000") == 2000);

    for (const char *text : {"None", "", "0", "123", "500 ", "-500", "50000", "4294967796"}) {
        CHECK(kothParseTarget(text) == 0);
    }
}

static void testKothStored() {
    KothState s = kothState(500);
    s.points[2] = 499;
    s.points[31] = 500;
    std::vector<uint8_t> v;
    putWord(v, REPLAY_KOTH_MAGIC);
    putWord(v, 1);
    put(v, s);
    KothState out = {};
    CHECK(replayValidateKoth(v.data(), (uint32_t)v.size(), &out));
    CHECK(std::memcmp(&out, &s, sizeof(s)) == 0);
    CHECK(!replayValidateKoth(v.data(), (uint32_t)v.size() - 1, &out));
    CHECK(!replayValidateKoth(nullptr, 0, &out));
    v[4] = 2;
    CHECK(!replayValidateKoth(v.data(), (uint32_t)v.size(), &out));

    KothState bad = s;
    bad.points[4] = 501;
    CHECK(!kothStateValid(bad));
    bad = s;
    bad.estate = 32;
    CHECK(!kothStateValid(bad));
    bad = s;
    bad.hill = KOTH_HILL_NONE;
    CHECK(!kothStateValid(bad));
    bad = KothState{};
    CHECK(!kothStateValid(bad));
    bad.target = 100;
    CHECK(kothStateValid(bad));
    bad.target = KOTH_TARGET_MAX + 1;
    CHECK(!kothStateValid(bad));

    // Through a recovery map's header, which the rule being off leaves alone.
    std::vector<uint8_t> save, map, plain;
    putWord(save, 0);
    putWord(save, 0);
    putWord(save, 0x9c78);
    RecoveryInfo info, read;
    CHECK(recoveryAddHeader(save, info, &plain));
    CHECK(recoveryReadHeader(plain.data(), plain.size(), &read) && !read.koth.target);
    info.koth = s;
    CHECK(recoveryAddHeader(save, info, &map) && map.size() > plain.size());
    CHECK(recoveryReadHeader(map.data(), map.size(), &read));
    CHECK(std::memcmp(&read.koth, &s, sizeof(s)) == 0);
    info.koth.points[2] = 501;
    CHECK(recoveryAddHeader(save, info, &map));
    CHECK(recoveryReadHeader(map.data(), map.size(), &read) && !read.koth.target);
}

int main() {
    if (!replayRetimeAcquire()) {
        std::printf("retime storage unavailable\n");
        return 2;
    }

    testRetimeDelays();
    testRetimeAutonomousUntouched();
    testRetimeNeverExecuted();
    testRetimeExecutedBeforeEpoch();
    testEpochJobLostCommand();
    testRetimeManyNeverExecuted();
    testRetimeTokenReuse();
    testRetimeHooksMissing();
    testRetimeWitnessOverflow();
    testRetimeLimit();
    testRetimeExecutionPlan();
    testRetimeEventCap();
    testCommandLog();
    testBundleAndSections();
    testTileOrder();
    testExecOrder();
    testFlyState();
    testPathState();
    testPrng();
    fuzzValidators();
    testTitle();
    testWaitNotice();
    testChecksumVote();
    testTurnBufferParsing();
    testTurnBufferLockstep();
    testRulesTag();
    testKothHill();
    testKothScore();
    testKothTargets();
    testKothStored();
    replayRetimeRelease();
    std::printf("%d checks, %d failed\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
