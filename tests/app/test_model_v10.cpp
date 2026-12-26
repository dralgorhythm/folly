// The v10 model (app/Model.h, namespace app::v10; cutover X01 #135): sanitize's properties and the lock pool.
// sanitize makes any bytes a valid project, is idempotent, and leaves a valid project byte-identical; the lock pool stays sorted by
// (pos, key) with one lock per key and at most cap::kLocksPerStep a step, against a plain reference model.
#include <stdio.h>
#include <string.h>

#include <map>
#include <utility>

#include "Check.h"
#include "app/Model.h"
#include "core/ParamDef.h"
#include "engines/Colour.h"

using namespace app::v10;
namespace lim = app::lim;

static_assert(engines::colour::kParams <= cap::kColourParams, "a sound holds every COLOUR parameter");
static_assert(sizeof(StepCore) == 8, "design-audit 05 3.2");
static_assert(cap::kGroundSteps <= 65535, "StepLock::pos is 16 bits");

// A fake registry: an engine of three parameters (id 900) and the real COLOUR table. Id 901 is "this build lacks it".
constexpr UnitId kFake = 900, kMissing = 901;
static const core::ParamDef kFakeDefs[] = {
    {"A", 0, 100, 50, core::Display::Plain, 0, nullptr},
    {"B", -10, 10, -3, core::Display::Plain, 0, nullptr},
    {"C", 5, 6, 6, core::Display::Plain, 0, nullptr},
};
static const core::ParamDef* fakeParams(UnitId u, int* n) {
    if (u == kFake) { *n = 3; return kFakeDefs; }
    if (u == core::unit::Colour) { *n = engines::colour::kParams; return engines::colour::kParamDefs; }
    return nullptr;
}

static uint32_t rng = 0x12345678u;
static uint32_t next() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void fill(void* p, size_t n) {
    uint8_t* b = (uint8_t*)p;
    for (size_t i = 0; i < n; ++i) b[i] = (uint8_t)next();
}

static Project a, b;   // ~140 KB each: not on the stack

static bool inRange(int v, int lo, int hi) { return v >= lo && v <= hi; }

// Every field the model promises is valid. Returns false at the first that is not (and prints it).
static bool valid(const Project& pj) {
#define REQ(c) do { if (!(c)) { printf("  invalid: %s\n", #c); return false; } } while (0)
    REQ(memchr(pj.name, 0, sizeof(pj.name)));
    REQ(inRange(pj.bpm, lim::kBpm.lo, lim::kBpm.hi) && inRange(pj.swing, lim::kSwing.lo, lim::kSwing.hi));
    REQ(inRange(pj.key, lim::kKey.lo, lim::kKey.hi) && pj.scale < app::kScaleCount && pj.master <= lim::kLevel.hi);
    for (const Sound& s : pj.sounds) {
        REQ(inRange(s.voices, 1, cap::kLaneVoices) && s.priority <= lim::kPrio.hi && s.mute <= 1 && s.midiCh <= lim::kMidiCh.hi);
        REQ(s.midiNote <= lim::kMidiNote.hi && s.preset >= -1);
        if (s.engine == kFake) {
            for (int i = 0; i < 3; ++i) REQ(inRange(s.params[i], kFakeDefs[i].lo, kFakeDefs[i].hi));
            for (int i = 3; i < cap::kSoundParams; ++i) REQ(s.params[i] == 0);
        }
        for (int i = 0; i < engines::colour::kParams; ++i)
            REQ(inRange(s.colour[i], engines::colour::kParamDefs[i].lo, engines::colour::kParamDefs[i].hi));
        for (int i = engines::colour::kParams; i < cap::kColourParams; ++i) REQ(s.colour[i] == 0);
        for (const app::Mover& m : s.movers)
            REQ(inRange(m.depth, lim::kDepth.lo, lim::kDepth.hi) && inRange(m.rate, -app::kMostCentiHz, app::kSlowestTicks) && inRange(m.skew, -1000, 1000) &&
                m.phase < app::kMoverPhase && m.fade <= app::kMoverFade);
    }
    for (const Ground& g : pj.grounds) {
        REQ(inRange(g.bars, 1, cap::kGroundBars) && g.rampBars <= cap::kGroundBars);
        REQ(g.bpm == kFollowBpm || inRange(g.bpm, lim::kBpm.lo, lim::kBpm.hi));
        REQ(g.swing == kFollowSwing || inRange(g.swing, lim::kSwing.lo, lim::kSwing.hi));
        for (int i = 0; i < cap::kLanes; ++i) {
            const LaneHead& h = g.lanes[i];
            REQ(h.source < kSources && h.source != SRC_WORLD && h.over <= 1 && h.world < cap::kWorldSlots && h.follow < cap::kLanes && h.follow != i);
            REQ(h.channel < cap::kWorldChannels && h.combine < kCombines && h.energy < kEnergyResponses);
            REQ(inRange(h.len, 1, cap::kMaxSteps) && h.euK <= (h.source == SRC_PHRASE ? cap::kMaxSteps : h.len) && h.euR < (h.source == SRC_PHRASE ? cap::kMaxSteps : h.len));
            REQ(inRange(h.root, lim::kRoot.lo, lim::kRoot.hi) && inRange(h.gate, lim::kGate.lo, lim::kGate.hi));
            REQ(h.arp.mode < app::kArpModeCount && h.arp.rate < app::kArpRateCount);
        }
        for (const WorldSetup& w : g.worlds) {
            for (uint8_t k : w.knobs) REQ(k <= lim::kWorldKnob.hi);
            REQ(w.mischief <= lim::kWorldKnob.hi && w.quantize <= lim::kQuantize.hi && w.cycle <= cap::kGroundBars && w.grid < kQGrids);
        }
        for (int s = 0; s < cap::kWorldSlots; ++s) {
            const uint8_t h = g.worlds[s].hear;
            REQ(h == kHearNone || h < cap::kLanes);
        }
        for (const StepCore& s : g.steps) {
            REQ(inRange(s.vel, lim::kVel.lo, lim::kVel.hi));   // (its note is a pitch over ROOT, any byte, and every mark over it says how it was written: both are kept, issue 1935)
            REQ(inRange(s.gate, lim::kGate.lo, lim::kGate.hi) && s.prob <= lim::kProb.hi && inRange(s.micro, lim::kMicro.lo, lim::kMicro.hi));
            REQ(energyLo(s) <= energyHi(s) && energyHi(s) < cap::kRanks && (s.energy & 0x80) == 0);
            REQ(s.cond < kCondBasic || (s.cond >= kCondAofB && s.cond < 0x80 && condB(s.cond) >= 2 && condA(s.cond) <= condB(s.cond)));
        }
        REQ(g.nLocks <= cap::kGroundLocks);
        int onStep = 0;
        for (int i = 0; i < g.nLocks; ++i) {
            const StepLock& l = g.locks[i];
            REQ(l.pos < cap::kGroundSteps && (l.key < kLockStep + kLockSteps || (l.key >= kLockFx && l.key < kLockEnd)) && l.pad == 0);
            if (i > 0) REQ(g.locks[i - 1].pos < l.pos || (g.locks[i - 1].pos == l.pos && g.locks[i - 1].key < l.key));
            onStep = i > 0 && g.locks[i - 1].pos == l.pos ? onStep + 1 : 1;
            REQ(onStep <= cap::kLocksPerStep);
            const Sound& s = pj.sounds[l.pos / cap::kMaxSteps];
            if (s.engine == kFake && l.key < 3) REQ(inRange(l.value, kFakeDefs[l.key].lo, kFakeDefs[l.key].hi));
            if (l.key == kLockStep + LS_SPREAD) REQ(l.value == 0 || l.value == 1);
        }
        for (int i = g.nLocks; i < cap::kGroundLocks; ++i) { static const StepLock z{}; REQ(!memcmp(&g.locks[i], &z, sizeof(z))); }
    }
    return true;
#undef REQ
}

static void testBuilders() {
    makeProject(a, fakeParams);
    ok(valid(a), "a new project is valid");
    memcpy(&b, &a, sizeof(a));
    sanitize(b, fakeParams);
    ok(!memcmp(&a, &b, sizeof(a)), "sanitize leaves a new project byte-identical");
    sanitize(b, nullptr);
    ok(!memcmp(&a, &b, sizeof(a)), "... and without a registry");
    ok(a.sounds[0].colour[engines::colour::ENV_DECAY] == 200 && a.sounds[0].colour[engines::colour::LEVEL] == 0, "COLOUR's defaults");
    Sound s;
    makeSound(s, kFake, fakeParams);
    ok(s.params[0] == 50 && s.params[1] == -3 && s.params[2] == 6 && s.params[3] == 0, "an engine's defaults, zero past its count");
    const Ground& g = a.grounds[0];
    ok(g.bars == 1 && followsProject(g) && g.swing == kFollowSwing && g.rampBars == 0 && g.seed == kDefaultSeed, "a Ground follows the project");
    ok(heardFrom(g.lanes[3]) == SRC_STEPS && g.lanes[3].len == cap::kStepsPerBar && g.worlds[1].type == core::kNoUnit, "step lanes, empty slots");
    ok(!stepOn(stepAt(g, 2, 5)) && ratchet(stepAt(g, 2, 5)) == 1 && energyHi(stepAt(g, 2, 5)) == cap::kRanks - 1, "a fresh step");
    ok(a.sounds[7].midiCh == 10 && a.sounds[7].midiNote == 36, "lane MIDI as today's defaultMidi");
}

// Random bytes: sanitize makes them valid; a second sanitize changes nothing.
static void testRandomBytes() {
    int bad = 0, moved = 0;
    for (int round = 0; round < 40; ++round) {
        fill(&a, sizeof(a));
        if (round % 2) for (Sound& s : a.sounds) s.engine = (UnitId)(round % 4 == 1 ? kFake : kMissing);
        if (round % 3 == 0) for (Ground& g : a.grounds) g.nLocks = (uint16_t)(next() % (cap::kGroundLocks + 1));   // a plausible count
        Sound missing = a.sounds[0];
        sanitize(a, fakeParams);
        if (!valid(a)) ++bad;
        if (a.sounds[0].engine == kMissing && memcmp(a.sounds[0].params, missing.params, sizeof(missing.params))) ++moved;
        memcpy(&b, &a, sizeof(a));
        sanitize(b, fakeParams);
        if (memcmp(&a, &b, sizeof(a))) ++bad;
    }
    ok(bad == 0, "random bytes: valid after sanitize, and sanitize is idempotent");
    ok(moved == 0, "an engine this build lacks keeps its values");
}

// Hand-made edge cases.
static void testEdges() {
    makeProject(a, fakeParams);
    Ground& g = a.grounds[0];
    setSource(g.lanes[2], SRC_FOLLOW); g.lanes[2].follow = 4;
    setSource(g.lanes[4], SRC_FOLLOW); g.lanes[4].follow = 4;   // itself: becomes lane 0, so 2 -> 4 -> 0 is fine
    setSource(g.lanes[5], SRC_FOLLOW); g.lanes[5].follow = 6;
    setSource(g.lanes[6], SRC_FOLLOW); g.lanes[6].follow = 5;   // a pair: silent, and left as it plays
    StepCore& s = stepAt(g, 1, 0);
    s.energy = packEnergy(3, 1, 1);
    s.cond = condAofB(7, 3);
    s.micro = 40;
    // a raw pool: unsorted, a duplicate key, too many on one step, one outside the pool
    Ground& h = a.grounds[1];
    const int pos = stepPos(3, 2);
    h.nLocks = 0;
    for (int k = cap::kLocksPerStep + 3; k >= 0; --k) h.locks[h.nLocks++] = {(uint16_t)pos, (uint8_t)k, 0, (int16_t)k};
    h.locks[h.nLocks++] = {(uint16_t)pos, (uint8_t)(cap::kLocksPerStep + 3), 0, 99};   // the same key again: the first one wins
    h.locks[h.nLocks++] = {(uint16_t)cap::kGroundSteps, 0, 0, 1};           // outside the pool
    h.locks[h.nLocks++] = {(uint16_t)stepPos(0, 0), (uint8_t)(kLockStep + LS_SPREAD), 7, 5};
    g.lanes[7].over = 1; g.lanes[7].world = 1;
    g.lanes[8].over = 1; g.lanes[8].world = 0;
    g.worlds[0].hear = 7;   // lane 7 plays slot 1: slot 0 hears none of its hits, and stays set to it (as it was while the song was made)
    g.worlds[1].hear = 8;   // lane 8 plays slot 0: slot 1 may
    g.worlds[1].grid = 200;
    sanitize(a, fakeParams);
    ok(valid(a), "edge cases are valid after sanitize");
    ok(g.worlds[0].hear == 7 && g.worlds[1].hear == 8, "HEARS is as it was set, whatever plays the lane");
    ok(g.worlds[1].grid == QG_16 && qGridTicks(QG_16T) * 3 == cap::kTicksPerStep * 2, "QUANTIZE's grid");
    ok(findLocks(h, pos, nullptr) == cap::kLocksPerStep && h.nLocks == cap::kLocksPerStep + 1, "a step keeps kLocksPerStep locks");
    ok(h.locks[0].pos == stepPos(0, 0) && h.locks[0].value == 1 && lockValue(h, pos, cap::kLocksPerStep + 3, -1) == cap::kLocksPerStep + 3, "sorted; the first of a key wins");
    ok(lockValue(h, pos, 0, -1) == -1, "over the step's limit, the later locks in the file go");
    ok(g.lanes[4].follow == 0 && heardFrom(g.lanes[2]) == SRC_FOLLOW, "following itself becomes following another lane");
    ok(heardFrom(g.lanes[5]) == SRC_FOLLOW && heardFrom(g.lanes[6]) == SRC_FOLLOW, "two lanes following each other come back as they were: silent, as the sequencer plays them");
    ok(energyLo(s) == 3 && energyHi(s) == 3, "an energy window upside down closes on its low bound");
    ok(condA(s.cond) == 3 && condB(s.cond) == 3, "A of B: A at most B");
    ok(s.micro == lim::kMicro.hi, "the timing offset stays within half a step");
}

// The lock pool against a reference: a map from (pos, key) to value.
static void testLockPool() {
    Ground& g = a.grounds[0];
    makeGround(g);
    std::map<std::pair<int, int>, int16_t> ref;
    int fails = 0;
    for (int op = 0; op < 20000; ++op) {
        const int lane = (int)(next() % 3), step = (int)(next() % 4), pos = stepPos(lane, step);
        const uint8_t key = (uint8_t)(next() % 12);
        const int16_t v = (int16_t)next();
        const uint32_t what = next() % 10;
        if (what < 6) {
            int onStep = 0;
            for (auto& e : ref) onStep += e.first.first == pos;
            const bool had = ref.count({pos, key}) > 0, room = had || ((int)ref.size() < cap::kGroundLocks && onStep < cap::kLocksPerStep);
            if (setLock(g, pos, key, v) != room) ++fails;
            if (room) ref[{pos, key}] = v;
        } else if (what < 8) {
            removeLock(g, pos, key);
            ref.erase({pos, key});
        } else if (what < 9) {
            clearLocks(g, pos);
            for (auto it = ref.begin(); it != ref.end();) it = it->first.first == pos ? ref.erase(it) : std::next(it);
        } else {
            clearLaneLocks(g, lane);
            for (auto it = ref.begin(); it != ref.end();) it = it->first.first / cap::kMaxSteps == lane ? ref.erase(it) : std::next(it);
        }
        // the pool is exactly the reference, in order
        if (g.nLocks != (int)ref.size()) { ++fails; break; }
        int i = 0;
        for (auto& e : ref) {
            const StepLock& l = g.locks[i++];
            if (l.pos != e.first.first || l.key != e.first.second || l.value != e.second) ++fails;
        }
        if (lockValue(g, pos, key, 12345) != (ref.count({pos, key}) ? ref[{pos, key}] : 12345)) ++fails;
        int first = -1;
        int n = findLocks(g, pos, &first), want = 0;
        for (auto& e : ref) want += e.first.first == pos;
        if (n != want) ++fails;
    }
    ok(fails == 0, "the lock pool matches a reference model through 20,000 random edits");
    // a full pool refuses, and changes nothing
    makeGround(g);
    int placed = 0;
    for (int pos = 0; pos < cap::kGroundSteps && placed < cap::kGroundLocks; ++pos)
        for (int k = 0; k < cap::kLocksPerStep && placed < cap::kGroundLocks; ++k) placed += setLock(g, pos, (uint8_t)k, 1);
    ok(g.nLocks == cap::kGroundLocks, "the pool fills");
    ok(!setLock(g, cap::kGroundSteps - 1, 0, 1) && g.nLocks == cap::kGroundLocks, "a full pool refuses a new lock");
    ok(setLock(g, 0, 0, 7) && lockValue(g, 0, 0, 0) == 7, "... but changes one it has");
}

// Lock keys are memory-only: they convert to ParamId given the lane's engine, and an engine change clears the engine-range locks.
static void testLockKeys() {
    core::ParamId p{};
    ok(lockParam(5, kFake, &p) && p.unit == kFake && p.index == 5, "an engine-range key is {engine, index}");
    ok(lockParam((uint8_t)(kLockColour + 2), kFake, &p) && p.unit == core::unit::Colour && p.index == 2, "a COLOUR key is {Colour, index}");
    ok(!lockParam(lockKeyOfStep(LS_STRUM), kFake, &p) && lockStep(lockKeyOfStep(LS_STRUM)) == LS_STRUM && lockStep(3) == -1, "step extras");
    ok(lockKeyOf({kFake, 5}, kFake) == 5 && lockKeyOf({core::unit::Colour, 2}, kFake) == kLockColour + 2, "and back");
    ok(lockKeyOf({kMissing, 5}, kFake) == -1 && lockKeyOf({kFake, 5}, core::kNoUnit) == -1, "another engine's lock is refused");
    ok(lockKeyOf({kFake, cap::kSoundParams}, kFake) == -1 && lockKeyOf({core::unit::Colour, cap::kColourParams}, kFake) == -1, "past a sound's room");
    for (int k = 0; k < kLockStep + kLockSteps; ++k) {   // round trip for every key a sound can hold
        if (lockStep((uint8_t)k) >= 0) continue;
        core::ParamId q{};
        if (!lockParam((uint8_t)k, kFake, &q) || lockKeyOf(q, kFake) != k) { ok(false, "key round trip"); break; }
    }

    makeProject(a, fakeParams);
    makeSound(a.sounds[2], kFake, fakeParams);
    for (int gi = 0; gi < 2; ++gi) {
        Ground& g = a.grounds[gi];
        setLock(g, stepPos(2, 1), 1, -7);                                // engine range: goes
        setLock(g, stepPos(2, 1), (uint8_t)(kLockColour + 4), 30);       // COLOUR: stays
        setLock(g, stepPos(2, 3), lockKeyOfStep(LS_CHORD), 2);           // step extra: stays
        setLock(g, stepPos(3, 1), 1, 9);                                 // another lane: stays
    }
    a.sounds[2].params[0] = 77;
    setEngine(a, 2, kMissing, fakeParams);
    bool kept = true;
    for (int gi = 0; gi < 2; ++gi) {
        const Ground& g = a.grounds[gi];
        kept = kept && g.nLocks == 3 && lockValue(g, stepPos(2, 1), 1, 0) == 0 && lockValue(g, stepPos(2, 1), (uint8_t)(kLockColour + 4), 0) == 30 &&
               lockValue(g, stepPos(2, 3), lockKeyOfStep(LS_CHORD), 0) == 2 && lockValue(g, stepPos(3, 1), 1, 0) == 9;
    }
    ok(kept, "an engine change clears only that lane's engine-range locks, in every Ground");
    ok(a.sounds[2].engine == kMissing && a.sounds[2].params[0] == 0, "... and resets its parameters");
}

// Ground::locked (P11): the sequencer skips a step whose bit is clear, so the bit must be set wherever a lock is. Every lock function keeps it
// exact; sanitize rebuilds it from the pool (a loaded or copied Ground's bits are never trusted).
static void testLockedBits() {
    Ground& g = a.grounds[0];
    makeGround(g);
    auto exact = [&]() {
        for (int lane = 0; lane < cap::kLanes; ++lane)
            for (int step = 0; step < cap::kMaxSteps; ++step)
                if (mayHaveLocks(g, lane, step) != (findLocks(g, stepPos(lane, step), nullptr) > 0)) return false;
        return true;
    };
    static const uint8_t kKeys[] = {0, 1, 2, 3, kLockColour, kLockColour + 1};
    int fails = 0;
    for (int op = 0; op < 20000; ++op) {
        const int lane = (int)(next() % 3), step = (int)(next() % cap::kMaxSteps), pos = stepPos(lane, step);
        const uint8_t key = kKeys[next() % 6];
        switch (next() % 8) {
            case 0: case 1: case 2: setLock(g, pos, key, (int16_t)next()); break;
            case 3: removeLock(g, pos, key); break;
            case 4: clearLocks(g, pos); break;
            case 5: if (next() % 4 == 0) clearLaneLocks(g, lane); else clearLaneEngineLocks(g, lane); break;
            case 6: {   // a lane rewritten in place (Print): two locks on one step
                int n = 2;
                StepLock* out = &g.locks[openLaneLocks(g, lane, &n)];
                for (int k = 0; k < n; ++k) out[k] = {(uint16_t)pos, (uint8_t)k, 0, 1};
                markLocks(g, lane);
                break;
            }
            default: if (next() % 16 == 0) { g.locked[lane] = next(); sanitize(g); } break;   // bits that lie: sanitize corrects them
        }
        if (!exact()) { ++fails; break; }
    }
    ok(fails == 0, "Ground::locked equals 'the step has a lock' through 20,000 random lock edits and sanitizes");
}

int main() {
    testLockKeys();
    testBuilders();
    testRandomBytes();
    testEdges();
    testLockPool();
    testLockedBits();
    return done();
}
