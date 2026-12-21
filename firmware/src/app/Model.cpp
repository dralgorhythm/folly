#include "app/Model.h"

#include "app/Kit.h"
#include "app/Row.h"

#include "app/SampleLib.h"
#include "core/ParamDef.h"
#include "engines/ColourParams.h"   // COLOUR's parameter indices (the enum only: the model links no engine code)

#include <algorithm>
#include <math.h>

namespace app {

void defaultMidi(LaneMidi midi[kLanes]) {
    static const uint8_t kDrumNotes[3] = {36, 38, 42};   // the General MIDI drum map
    for (int i = 0; i < kLanes; ++i) {
        midi[i].ch = (uint8_t)(i < 7 ? i + 1 : 10);
        midi[i].note = i < 7 ? 60 : kDrumNotes[i - 7];
    }
}

namespace legacy {

bool Step::setLock(uint8_t key, int16_t value) {
    const int i = findLock(key);
    if (i >= 0) { locks[i].value = value; return true; }
    if (nLocks >= kLocksPerStep) return false;
    locks[nLocks].key = key;
    locks[nLocks].pad = 0;
    locks[nLocks].value = value;
    ++nLocks;
    return true;
}

void Step::removeLock(uint8_t key) {
    const int i = findLock(key);
    if (i < 0) return;
    for (int j = i; j + 1 < nLocks; ++j) locks[j] = locks[j + 1];
    --nLocks;
}

static void freshStep(Step& s, int gate) {
    memset(&s, 0, sizeof(s));
    s.vel = 100;
    s.gate = (uint8_t)gate;
    s.prob = 100;
}

void makeLane(Lane& l, int part, int root, int n, int k, int r, int gate) {
    memset(&l, 0, sizeof(l));
    if (gate <= 0) gate = 20;
    l.part = (uint8_t)part;
    l.root = (uint8_t)root;
    l.n = (uint8_t)n;
    l.k = (uint8_t)k;
    l.r = (uint8_t)r;
    l.eu = 1;
    l.level = 100;
    l.gate = (uint8_t)gate;
    l.arp = {0, 1, 1, 60};
    defaultLanePages(l.smp);
    for (Step& s : l.st) freshStep(s, gate);
}

void emptyLane(Lane& l) {
    l.eu = 0;
    l.k = 0;
    if (l.smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC) l.smpParam(PG_SLC, SLC_MODE) = SLICE_OFF;   // (it plays by itself)
    for (Step& s : l.st) freshStep(s, l.gate);
}

void makePattern(Pattern& p, int seed) {
    struct L { int part, root, n, k, r, gate; };
    static const L kSeeds[4][kLanes] = {
        {{0, 36, 16, 4, 0, 18}, {0, 43, 16, 3, 2, 14}, {0, 39, 16, 5, 1, 12}, {1, 72, 16, 7, 0, 10}, {1, 75, 12, 5, 0, 10},
         {1, 79, 16, 3, 5, 14}, {1, 82, 11, 4, 0, 10}, {2, 60, 16, 2, 0, 90}, {2, 67, 16, 1, 8, 110}, {2, 63, 8, 1, 0, 60}},
        {{0, 36, 16, 5, 0, 16}, {0, 34, 16, 2, 0, 20}, {0, 41, 14, 3, 1, 12}, {1, 70, 16, 9, 0, 8}, {1, 74, 16, 5, 3, 8},
         {1, 77, 12, 4, 0, 10}, {1, 81, 16, 2, 0, 12}, {2, 58, 16, 1, 0, 120}, {2, 65, 16, 2, 4, 80}, {2, 62, 16, 0, 0, 60}},
        {{0, 38, 16, 3, 0, 16}, {0, 45, 8, 3, 0, 12}, {0, 41, 16, 7, 0, 10}, {1, 69, 16, 6, 2, 10}, {1, 72, 16, 4, 0, 12},
         {1, 76, 9, 3, 0, 10}, {1, 79, 16, 5, 1, 8}, {2, 57, 16, 1, 0, 100}, {2, 64, 16, 1, 8, 100}, {2, 60, 16, 0, 0, 60}},
        {{0, 36, 16, 8, 0, 8}, {0, 36, 16, 3, 4, 8}, {0, 48, 16, 5, 0, 8}, {1, 84, 16, 11, 0, 4}, {1, 79, 16, 6, 2, 4},
         {1, 91, 16, 4, 0, 4}, {1, 72, 16, 8, 3, 6}, {2, 60, 16, 0, 0, 60}, {2, 60, 16, 0, 0, 60}, {2, 60, 16, 0, 0, 60}},
    };
    for (int i = 0; i < kLanes; ++i) {
        const L& s = kSeeds[seed][i];
        makeLane(p.lanes[i], s.part, s.root, s.n, s.k, s.r, s.gate);
    }
}

void makeEmptyPattern(Pattern& p) {
    makePattern(p, 0);
    for (Lane& l : p.lanes) emptyLane(l);
}

void makeDefaultProject(Project& pj) {
    memset(&pj, 0, sizeof(pj));
    strcpy(pj.name, "PROJECT");
    pj.bpm = 118;
    pj.swing = 12;
    pj.master = 100;
    for (int i = 0; i < kParts; ++i) makeNewPart(pj.parts[i], i);
    for (int i = 0; i < kPatterns; ++i) {
        if (i < 4) makePattern(pj.patterns[i], i);
        else makeEmptyPattern(pj.patterns[i]);
    }
    Song& s0 = pj.songs[0];
    const SongRow rows[4] = {{0, 2}, {1, 2}, {2, 2}, {3, 1}};
    for (int i = 0; i < 4; ++i) s0.rows[i] = rows[i];
    s0.nRows = 4;
    for (Song& s : pj.songs) s.loop = 1;

    // two voices on the synth parts, then C made a sampler (lanes 8-10 are drums)
    pj.parts[2].pages[PG_OSC1][0] = 1;
    pj.parts[2].type = PT_SAMPLER;
    pj.parts[2].voices = 4;
    pj.parts[2].preset = -1;
    // lanes 8-10: Kick, Snare and a closed Hat, each its own sample; the hat in choke group G1
    static const int kSmp[3] = {0, 2, 5}, kR[3] = {0, 4, 0};
    static const int kHits[3][4] = {{4, 5, 3, 8}, {2, 2, 2, 3}, {7, 9, 6, 11}};
    for (int pi = 0; pi < kPatterns; ++pi)
        for (int j = 0; j < 3; ++j) {
            Lane& l = pj.patterns[pi].lanes[7 + j];
            l.n = 16;
            l.k = (uint8_t)(pi < 4 ? kHits[j][pi] : 0);
            l.r = (uint8_t)kR[j];
            l.gate = 127;
            for (Step& s : l.st) s.gate = 127;
            l.smpParam(PG_SMP, 0) = (int16_t)kSmp[j];
            if (kSmp[j] == 5) l.smpParam(PG_SAMP, 7) = 1;
        }
    defaultMidi(pj.midi);
    defaultFx(pj.fx);
    for (SliceMap& m : pj.slices) m.sample = -1;
    for (LoopFit& f : pj.loops) f.sample = -1;
    refreshIdleParts(pj);
}

void makeNewPart(Part& p, int part) {
    static const uint8_t kPriority[3] = {2, 1, 3};   // A, B, C; the parts after them keep the middle one
    memset(&p, 0, sizeof(p));
    p.type = PT_CATHODE;
    p.voices = 2;
    p.level = 100;
    p.priority = part < 3 ? kPriority[part] : 1;
    p.preset = -1;
    defaultSynthPages(p.pages);
    // the boot sounds (not presets: no name)
    applyPreset(p.pages, kBootSounds[(part < 3 ? part : part - 3) % kBootSoundCount]);
    if (part == 1) p.pages[PG_FLT1][1] = 96;
}

void refreshIdleParts(Project& pj, uint32_t busy) {
    uint8_t idle = (uint8_t)((1u << kParts) - 1u);
    for (const Pattern& p : pj.patterns)
        for (const Lane& l : p.lanes) idle &= (uint8_t)~(1u << l.part);
    pj.partsIdle = (uint8_t)(idle & ~busy);
}

int patLen(const Pattern& p) {
    int m = 1;
    for (const Lane& l : p.lanes) if (l.n > m) m = l.n;
    return m;
}

bool laneHasContent(const Lane& l) {
    if (l.eu && l.k > 0) return true;
    for (int i = 0; i < kMaxSteps; ++i) if (l.st[i].ov) return true;
    return l.smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC;   // (it plays by itself)
}

int usedPatterns(const Project& pj) {
    int n = 0;
    for (const Pattern& p : pj.patterns) {
        bool used = false;
        for (const Lane& l : p.lanes) used = used || laneHasContent(l);
        n += used;
    }
    return n;
}

const SliceMap* findSlices(const Project& pj, int sample) {
    for (const SliceMap& m : pj.slices) if (m.sample == sample && m.count > 0) return &m;
    return nullptr;
}

SliceMap* sliceMapFor(Project& pj, int sample) {
    for (SliceMap& m : pj.slices) if (m.sample == sample) return &m;
    for (SliceMap& m : pj.slices) if (m.sample < 0) return &m;
    static bool played[kMaxSamples];
    samplesUsed(pj, played, kMaxSamples);
    for (SliceMap& m : pj.slices) if (m.sample >= kMaxSamples || !played[m.sample]) return &m;
    return nullptr;
}

const LoopFit* findLoopFit(const Project& pj, int sample, int wantS, int wantE, int algo, int search, int fadeKey) {
    for (const LoopFit& f : pj.loops)
        if (f.sample == sample && f.wantS == wantS && f.wantE == wantE && f.algo == algo && f.search == search && f.fadeKey == fadeKey) return &f;
    return nullptr;
}

LoopFit* loopFitFor(Project& pj) {
    for (LoopFit& f : pj.loops) if (f.sample < 0) return &f;
    for (LoopFit& f : pj.loops) {
        bool asked = false;
        for (const Pattern& p : pj.patterns)
            for (const Lane& l : p.lanes) {
                const int16_t* sm = l.smp[lanePageIndex(PG_SMP)];
                const int16_t* lp = l.smp[lanePageIndex(PG_LOOP)];
                asked = asked || (sm[0] == f.sample && sm[1] == f.wantS && sm[2] == f.wantE && lp[LP_AUTO] == f.algo && lp[LP_SEARCH] == f.search && loopFadeKey(lp) == f.fadeKey);
            }
        if (!asked) return &f;
    }
    return nullptr;
}

void samplesUsed(const Project& pj, bool* used, int count) {
    for (int i = 0; i < count; ++i) used[i] = false;
    for (const Pattern& p : pj.patterns)
        for (const Lane& l : p.lanes) {
            if (l.smp[0][0] >= 0 && l.smp[0][0] < count) used[l.smp[0][0]] = true;
            for (const Step& s : l.st) {
                const int v = s.lockValue(lockKey(PG_SMP, 0), -1);
                if (v >= 0 && v < count) used[v] = true;
            }
        }
}

void remapSamples(Project& pj, const int16_t* map, int count) {
    const uint8_t key = lockKey(PG_SMP, 0);
    for (SliceMap& m : pj.slices) {   // a map for a sample nothing plays is not in the file's table, and its number means nothing here
        if (m.sample < 0) continue;
        if (m.sample < count && map[m.sample] >= 0) m.sample = map[m.sample];
        else { m.sample = -1; m.count = 0; }
    }
    for (LoopFit& f : pj.loops) {
        if (f.sample < 0) continue;
        if (f.sample < count && map[f.sample] >= 0) f.sample = map[f.sample];
        else f.sample = -1;
    }
    for (Pattern& p : pj.patterns)
        for (Lane& l : p.lanes) {
            int16_t& s = l.smp[0][0];
            if (s >= 0 && s < count && map[s] >= 0) s = map[s];
            for (Step& st : l.st) {
                const int i = st.findLock(key);
                if (i >= 0 && st.locks[i].value >= 0 && st.locks[i].value < count && map[st.locks[i].value] >= 0)
                    st.locks[i].value = map[st.locks[i].value];
            }
        }
}

}  // namespace legacy
}  // namespace app

// ==== the v10 model
namespace app {
namespace v10 {

namespace {

template <typename T> void clampTo(T& v, int lo, int hi) { v = (T)clampi((int)v, lo, hi); }
inline bool lockBefore(const StepLock& a, int pos, int key) { return a.pos < pos || (a.pos == pos && a.key < key); }

// Where (pos, key) is or would go: the first lock not before it.
int lowerBound(const Ground& g, int pos, int key) {
    int lo = 0, hi = g.nLocks;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (lockBefore(g.locks[mid], pos, key)) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

void eraseLocks(Ground& g, int at, int n) {
    if (n <= 0) return;
    memmove(&g.locks[at], &g.locks[at + n], (size_t)(g.nLocks - at - n) * sizeof(StepLock));
    g.nLocks = (uint16_t)(g.nLocks - n);
    memset(&g.locks[g.nLocks], 0, (size_t)n * sizeof(StepLock));   // the unused tail stays zero: a saved Ground is the same bytes every time
}

void freshLane(LaneHead& h, int lane) {
    memset(&h, 0, sizeof(h));
    h.source = SRC_STEPS;
    h.follow = (uint8_t)(lane == 0 ? 1 : 0);   // anything but itself
    h.combine = COMB_WORLD;
    h.energy = ER_BOTH;                        // L13: accent plus a ratchet on its last hit of the bar
    h.len = cap::kStepsPerBar;
    h.root = 60;
    h.gate = 20;
    h.arp = {0, 1, 1, 60};
    h.pitch = (uint8_t)Follow::Auto;           // 14.2: the sound's role says (a sound with none, or a drum's: FREE)
}

void sanitizeStep(StepCore& s) {
    s.flags &= kStepOn;
    clampTo(s.note, lim::kNote.lo, lim::kNote.hi);
    clampTo(s.vel, lim::kVel.lo, lim::kVel.hi);
    clampTo(s.gate, lim::kGate.lo, lim::kGate.hi);
    clampTo(s.prob, lim::kProb.lo, lim::kProb.hi);
    clampTo(s.micro, lim::kMicro.lo, lim::kMicro.hi);
    const int lo = clampi(energyLo(s), 0, cap::kRanks - 1), hi = clampi(energyHi(s), lo, cap::kRanks - 1);
    s.energy = packEnergy(lo, hi, clampi(ratchet(s), 1, cap::kRatchets));
    if (s.cond < kCondAofB) {
        if (s.cond >= kCondBasic) s.cond = COND_ALWAYS;
    } else {
        const int b = clampi(condB(s.cond), 2, cap::kCondCycle);
        s.cond = condAofB(clampi(condA(s.cond), 1, b), b);
    }
}

int16_t clampParam(const core::ParamDef* defs, int n, int i, int16_t v) {
    return i < n ? (int16_t)clampi(v, defs[i].lo, defs[i].hi) : 0;
}

// A unit's values: clamped to its table and zero past its count; an unknown unit's kept as they are.
void sanitizeValues(int16_t* v, int size, UnitId unit, ParamsOf paramsOf) {
    int n = 0;
    const core::ParamDef* defs = paramsOf && unit != core::kNoUnit ? paramsOf(unit, &n) : nullptr;
    if (!defs) return;
    for (int i = 0; i < size; ++i) v[i] = clampParam(defs, n, i, v[i]);
}

void defaultValues(int16_t* v, int size, UnitId unit, ParamsOf paramsOf) {
    memset(v, 0, (size_t)size * sizeof(int16_t));
    int n = 0;
    const core::ParamDef* defs = paramsOf && unit != core::kNoUnit ? paramsOf(unit, &n) : nullptr;
    for (int i = 0; defs && i < n && i < size; ++i) v[i] = defs[i].def;
}

}  // namespace

// ---- the lock pool
int findLocks(const Ground& g, int pos, int* first) {
    const int a = lowerBound(g, pos, 0);
    int b = a;
    while (b < g.nLocks && g.locks[b].pos == pos) ++b;
    if (first) *first = a;
    return b - a;
}

int16_t lockValue(const Ground& g, int pos, uint8_t key, int16_t otherwise) {
    const int i = lowerBound(g, pos, key);
    return i < g.nLocks && g.locks[i].pos == pos && g.locks[i].key == key ? g.locks[i].value : otherwise;
}

void markLocks(Ground& g, int lane) {
    uint64_t m = 0;
    for (int i = lowerBound(g, stepPos(lane, 0), 0); i < g.nLocks && g.locks[i].pos < stepPos(lane + 1, 0); ++i)
        m |= 1ull << (g.locks[i].pos - stepPos(lane, 0));
    g.locked[lane] = m;
}

bool setLock(Ground& g, int pos, uint8_t key, int16_t value) {
    const int i = lowerBound(g, pos, key);
    if (i < g.nLocks && g.locks[i].pos == pos && g.locks[i].key == key) { g.locks[i].value = value; return true; }
    if (g.nLocks >= cap::kGroundLocks || findLocks(g, pos, nullptr) >= cap::kLocksPerStep) return false;
    g.locked[pos / cap::kMaxSteps] |= 1ull << (pos % cap::kMaxSteps);   // (before the lock: the interrupt may read the step meanwhile)
    memmove(&g.locks[i + 1], &g.locks[i], (size_t)(g.nLocks - i) * sizeof(StepLock));
    g.locks[i] = {(uint16_t)pos, key, 0, value};
    ++g.nLocks;
    return true;
}

void removeLock(Ground& g, int pos, uint8_t key) {
    const int i = lowerBound(g, pos, key);
    if (i < g.nLocks && g.locks[i].pos == pos && g.locks[i].key == key) { eraseLocks(g, i, 1); markLocks(g, pos / cap::kMaxSteps); }
}

void clearLocks(Ground& g, int pos) {
    int first = 0;
    const int n = findLocks(g, pos, &first);
    eraseLocks(g, first, n);
    markLocks(g, pos / cap::kMaxSteps);
}

void clearLaneLocks(Ground& g, int lane) {
    const int a = lowerBound(g, stepPos(lane, 0), 0), b = lowerBound(g, stepPos(lane + 1, 0), 0);
    eraseLocks(g, a, b - a);
    g.locked[lane] = 0;
}

void clearLaneEngineLocks(Ground& g, int lane) {
    const int a = lowerBound(g, stepPos(lane, 0), 0), b = lowerBound(g, stepPos(lane + 1, 0), 0);
    int n = a;
    for (int i = a; i < b; ++i)
        if (g.locks[i].key >= kLockColour) g.locks[n++] = g.locks[i];
    eraseLocks(g, n, b - n);
    markLocks(g, lane);
}

// ---- lock keys <-> what they name
bool lockParam(uint8_t key, UnitId engine, core::ParamId* out) {
    if (key < kLockColour) { *out = {engine, key}; return true; }
    if (key < kLockStep) { *out = {core::unit::Colour, (uint8_t)(key - kLockColour)}; return true; }
    if (key >= kLockFx && key < kLockFx + app::kFxLockRows) { *out = app::kFxLocks.id[key - kLockFx]; return true; }
    return false;
}

int lockStep(uint8_t key) { return key >= kLockStep && key < kLockStep + kLockSteps ? key - kLockStep : -1; }

int lockKeyOf(core::ParamId p, UnitId engine) {
    if (p.unit == core::unit::Colour) return p.index < cap::kColourParams ? kLockColour + p.index : -1;
    if (p.unit == engine && engine != core::kNoUnit) return p.index < cap::kSoundParams ? p.index : -1;
    if (app::unitIsFx(p.unit)) {   // an effect lock, on any lane; -1 for one this build does not lock (setup, retired, newer)
        const int row = app::fxLockRow(p);
        return row < 0 ? -1 : kLockFx + row;
    }
    return -1;
}

// ---- builders
void freshStep(StepCore& s, int gate) {
    memset(&s, 0, sizeof(s));
    s.vel = 100;
    s.gate = (uint8_t)gate;
    s.prob = 100;
    s.energy = packEnergy(0, cap::kRanks - 1, 1);   // plays at every Energy, one hit
}

int openLaneLocks(Ground& g, int lane, int* n) {
    const int a = lowerBound(g, stepPos(lane, 0), 0), b = lowerBound(g, stepPos(lane + 1, 0), 0);
    const int others = g.nLocks - (b - a);
    if (*n > cap::kGroundLocks - others) *n = cap::kGroundLocks - others;
    if (*n < 0) *n = 0;
    memmove(&g.locks[a + *n], &g.locks[b], (size_t)(g.nLocks - b) * sizeof(StepLock));
    const int was = g.nLocks;
    g.nLocks = (uint16_t)(others + *n);
    if (g.nLocks < was) memset(&g.locks[g.nLocks], 0, (size_t)(was - g.nLocks) * sizeof(StepLock));   // the unused tail stays zero
    g.locked[lane] = *n > 0 ? ~0ull : 0;   // the caller writes the new ones: any step may have one (markLocks after makes it exact)
    return a;
}

void makeGround(Ground& g) {
    memset(&g, 0, sizeof(g));
    g.bars = 1;
    g.swing = kFollowSwing;
    g.bpm = kFollowBpm;
    g.seed = kDefaultSeed;
    g.rest = EN_GROUND;
    for (int i = 0; i < cap::kLanes; ++i) freshLane(g.lanes[i], i);
    for (int i = 0; i < cap::kLanes; ++i)
        for (int j = 0; j < cap::kMaxSteps; ++j) freshStep(stepAt(g, i, j), g.lanes[i].gate);
    for (WorldSetup& w : g.worlds) {
        w.type = core::kNoUnit;
        w.seed = kDefaultSeed;
        w.hear = kHearNone;
        w.grid = QG_16;
        memset(w.knobs, 64, sizeof(w.knobs));   // the middle of 0..127
    }
    g.prog.length = 1;   // a drone on I (the rest of the harmony is 0: FREE lanes, bar-line advance, no WANDER)
    g.prog.rate = 1;
}

void makeSound(Sound& s, UnitId engine, ParamsOf paramsOf) {
    memset(&s, 0, sizeof(s));
    s.engine = engine;
    s.preset = -1;
    s.voices = 1;   // the plan's voice cap: one, raised per sound for chords
    s.priority = 1;
    defaultValues(s.params, cap::kSoundParams, engine, paramsOf);
    defaultValues(s.colour, cap::kColourParams, core::unit::Colour, paramsOf);
}

void makeProject(Project& pj, ParamsOf paramsOf) {
    memset(&pj, 0, sizeof(pj));
    memcpy(pj.name, "NEW", 4);
    pj.bpm = 120;
    pj.master = 100;
    LaneMidi midi[cap::kLanes];
    defaultMidi(midi);
    for (int i = 0; i < cap::kLanes; ++i) {
        makeSound(pj.sounds[i], core::kNoUnit, paramsOf);
        pj.sounds[i].midiCh = midi[i].ch;
        pj.sounds[i].midiNote = midi[i].note;
    }
    defaultFx(pj.fx);
    for (Ground& g : pj.grounds) makeGround(g);
    for (SliceMap& m : pj.slices) m.sample = -1;
    for (LoopFit& f : pj.loops) f.sample = -1;
}

void setEngine(Project& pj, int lane, UnitId engine, ParamsOf paramsOf) {
    Sound& s = pj.sounds[lane];
    s.engine = engine;
    s.preset = -1;
    defaultValues(s.params, cap::kSoundParams, engine, paramsOf);
    for (Ground& g : pj.grounds) clearLaneEngineLocks(g, lane);
}

// ---- sanitize
void sanitize(Ground& g) {
    clampTo(g.bars, 1, cap::kGroundBars);
    if (g.swing != kFollowSwing) clampTo(g.swing, lim::kSwing.lo, lim::kSwing.hi);
    if (g.bpm != kFollowBpm) clampTo(g.bpm, lim::kBpm.lo, lim::kBpm.hi);
    clampTo(g.rampBars, 0, cap::kGroundBars);
    clampTo(g.rest, EN_BREAK, EN_PEAK);
    for (int i = 0; i < cap::kLanes; ++i) {
        LaneHead& h = g.lanes[i];
        if (h.source >= kSources) h.source = SRC_STEPS;
        clampTo(h.world, 0, cap::kWorldSlots - 1);
        clampTo(h.follow, 0, cap::kLanes - 1);
        if (h.follow == i) h.follow = (uint8_t)(i == 0 ? 1 : 0);
        clampTo(h.channel, 0, cap::kWorldChannels - 1);
        if (h.combine >= kCombines) h.combine = COMB_WORLD;
        if (h.energy >= kEnergyResponses) h.energy = ER_BOTH;
        clampTo(h.len, 1, cap::kMaxSteps);
        clampTo(h.euK, 0, h.len);
        h.euR = (uint8_t)(h.euR % h.len);
        clampTo(h.root, lim::kRoot.lo, lim::kRoot.hi);
        clampTo(h.gate, lim::kGate.lo, lim::kGate.hi);
        h.pad = 0;
        clampTo(h.arp.mode, 0, kArpModeCount - 1);
        clampTo(h.arp.rate, 0, kArpRateCount - 1);
        clampTo(h.arp.oct, lim::kArpOct.lo, lim::kArpOct.hi);
        clampTo(h.arp.gate, lim::kArpGate.lo, lim::kArpGate.hi);
        if (h.pitch >= kFollows) h.pitch = (uint8_t)Follow::Free;
        clampTo(h.base, lim::kBase.lo, lim::kBase.hi);
        clampTo(h.range, lim::kRange.lo, lim::kRange.hi);
        clampTo(h.stray, lim::kStray.lo, lim::kStray.hi);
        clampTo(h.reach, lim::kReach.lo, lim::kReach.hi);
        clampTo(h.rotate, 0, cap::kPhraseSteps - 1);
        if (h.rate >= kPhraseRates) h.rate = PR_NORMAL;
    }
    Progression& p = g.prog;
    for (ChordSlot& c : p.slots) {
        clampTo(c.degree, lim::kChordDegree.lo, lim::kChordDegree.hi);
        c.flags &= kSlotFlags;
    }
    clampTo(p.length, 1, cap::kChordSlots);
    clampTo(p.rate, lim::kChordRate.lo, lim::kChordRate.hi);
    clampTo(p.wander, lim::kWander.lo, lim::kWander.hi);
    if (p.advance >= kAdvances) p.advance = ADV_BAR;
    clampTo(p.world, 0, cap::kWorldSlots - 1);
    clampTo(p.channel, 0, cap::kWorldChannels - 1);
    clampTo(p.turnaround, 0, 1);
    clampTo(p.stack, lim::kStack.lo, lim::kStack.hi);
    clampTo(p.spread, lim::kSpread.lo, lim::kSpread.hi);
    for (int i = 0; i < cap::kLanes; ++i) {   // two lanes following each other hear nothing (longer rings are the sequencer's to break)
        LaneHead& h = g.lanes[i];
        if (h.source == SRC_FOLLOW && g.lanes[h.follow].source == SRC_FOLLOW && g.lanes[h.follow].follow == i) h.source = SRC_STEPS;
    }
    for (WorldSetup& w : g.worlds) {   // the type stays as it is: an id this build lacks is a silent placeholder, saved back untouched
        for (uint8_t& k : w.knobs) clampTo(k, lim::kWorldKnob.lo, lim::kWorldKnob.hi);
        clampTo(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi);
        clampTo(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi);
        clampTo(w.cycle, 0, cap::kGroundBars);
        if (w.grid >= kQGrids) w.grid = QG_16;
        memset(w.pad, 0, sizeof(w.pad));
    }
    for (int s = 0; s < cap::kWorldSlots; ++s) {   // C2's coupling order: never hear a lane this slot or a higher one plays
        WorldSetup& w = g.worlds[s];
        if (w.hear == kHearNone) continue;
        if (w.hear >= cap::kLanes || (g.lanes[w.hear].source == SRC_WORLD && g.lanes[w.hear].world >= s)) w.hear = kHearNone;
    }
    for (StepCore& s : g.steps) sanitizeStep(s);
    // The lock pool: inside the pool, known keys, sorted by (pos, key), one per key, at most kLocksPerStep a step; the rest zero.
    clampTo(g.nLocks, 0, cap::kGroundLocks);
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) {
        StepLock lk = g.locks[i];
        if (lk.pos >= cap::kGroundSteps || (lk.key >= kLockStep + kLockSteps && lk.key < kLockFx) || lk.key >= kLockFx + app::kFxLockRows) continue;
        if (lk.key >= kLockFx) {   // an effect lock: held to its knob's range
            const int row = lk.key - kLockFx;
            clampTo(lk.value, 0, app::fxMax(app::fxDef(app::kFxLocks.view[row], app::kFxLocks.index[row])));
        }
        lk.pad = 0;
        switch (lk.key - kLockStep) {
            case LS_CHORD: clampTo(lk.value, 0, kChordCount - 1); break;
            case LS_INV: clampTo(lk.value, lim::kInv.lo, lim::kInv.hi); break;
            case LS_SPREAD: lk.value = lk.value ? 1 : 0; break;
            case LS_STRUM: clampTo(lk.value, lim::kStrum.lo, lim::kStrum.hi); break;
            default: break;   // a sound's parameter: the project's sanitize knows its range
        }
        int at = n;   // insertion sort: a load is the only place an unsorted pool can come from
        while (at > 0 && lockBefore(lk, g.locks[at - 1].pos, g.locks[at - 1].key)) --at;
        if (at > 0 && g.locks[at - 1].pos == lk.pos && g.locks[at - 1].key == lk.key) continue;   // the first of a key wins
        int onStep = 0;
        for (int j = at - 1; j >= 0 && g.locks[j].pos == lk.pos; --j) ++onStep;
        for (int j = at; j < n && g.locks[j].pos == lk.pos; ++j) ++onStep;
        if (onStep >= cap::kLocksPerStep) continue;
        memmove(&g.locks[at + 1], &g.locks[at], (size_t)(n - at) * sizeof(StepLock));
        g.locks[at] = lk;
        ++n;
    }
    // (the loop reads locks[i] with i >= n, ahead of every write, so compacting in place is safe)
    g.nLocks = (uint16_t)n;
    memset(&g.locks[n], 0, (size_t)(cap::kGroundLocks - n) * sizeof(StepLock));
    for (int lane = 0; lane < cap::kLanes; ++lane) markLocks(g, lane);   // derived: a loaded or copied Ground's bits are never trusted
}

// ---- phrases
int findPhrase(const Project& pj, uint16_t id) {
    if (!id) return -1;
    for (int i = 0; i < cap::kProjectPhrases; ++i)
        if (pj.phrases[i].id == id) return i;
    return -1;
}

bool phraseInUse(const Project& pj, uint16_t id) {
    for (const Ground& g : pj.grounds)
        for (const LaneHead& h : g.lanes)
            if (h.source == SRC_PHRASE && h.phrase == id) return true;
    return false;
}

int keepPhrase(Project& pj, const Phrase& ph) {
    if (!ph.id) return -1;
    int at = findPhrase(pj, ph.id);
    for (int i = 0; i < cap::kProjectPhrases && at < 0; ++i)
        if (!pj.phrases[i].id) at = i;
    for (int i = 0; i < cap::kProjectPhrases && at < 0; ++i)
        if (!phraseInUse(pj, pj.phrases[i].id)) at = i;
    if (at < 0) return -1;
    pj.phrases[at] = ph;
    sanitize(pj.phrases[at]);
    return at;
}

void sanitize(Phrase& ph) {
    if (!ph.id) { memset(&ph, 0, sizeof(ph)); return; }
    if (!isPhraseKind(ph.kind)) ph.kind = (uint8_t)Role::None;
    clampTo(ph.len, 1, cap::kPhraseSteps);
    ph.name[kPhraseName - 1] = 0;
    const size_t n = strlen(ph.name);
    memset(ph.name + n, 0, (size_t)kPhraseName - n);   // the same bytes every time
    for (int i = 0; i < ph.len; ++i) sanitizeStep(ph.steps[i]);
    constexpr int kNewGate = 20;   // a new lane's (freshLane)
    for (int i = ph.len; i < cap::kPhraseSteps; ++i) freshStep(ph.steps[i], kNewGate);
}

void sanitize(Project& pj, ParamsOf paramsOf) {
    pj.name[sizeof(pj.name) - 1] = 0;
    clampTo(pj.bpm, lim::kBpm.lo, lim::kBpm.hi);
    clampTo(pj.swing, lim::kSwing.lo, lim::kSwing.hi);
    clampTo(pj.key, lim::kKey.lo, lim::kKey.hi);
    clampTo(pj.scale, 0, kScaleCount - 1);
    clampTo(pj.master, lim::kLevel.lo, lim::kLevel.hi);
    clampTo(pj.tempRelease, 0, kTempReleases - 1);
    clampTo(pj.tempLand, 0, kTempLands - 1);
    clampTo(pj.clock, lim::kClock.lo, lim::kClock.hi);
    sanitizeRow(pj);
    int nColour = 0;
    const core::ParamDef* colour = paramsOf ? paramsOf(core::unit::Colour, &nColour) : nullptr;
    for (Sound& s : pj.sounds) {
        clampTo(s.preset, -1, 32000);   // an id; one the card no longer has shows no name
        clampTo(s.voices, 1, cap::kVoices);
        clampTo(s.priority, lim::kPrio.lo, lim::kPrio.hi);
        s.mute = s.mute ? 1 : 0;
        if (s.midiCh > lim::kMidiCh.hi) s.midiCh = 0;   // a damaged channel: MIDI off, not some other channel
        clampTo(s.midiNote, lim::kMidiNote.lo, lim::kMidiNote.hi);
        memset(s.pad, 0, sizeof(s.pad));
        sanitizeValues(s.params, cap::kSoundParams, s.engine, paramsOf);
        sanitizeValues(s.colour, cap::kColourParams, core::unit::Colour, paramsOf);
        for (Listen& l : s.listens) {
            if (l.source >= kListenSources) l.source = LSRC_OFF;
            clampTo(l.slot, 0, cap::kWorldSlots - 1);
            clampTo(l.index, 0, cap::kReadings - 1);
            if (l.mode >= kListenModes) l.mode = LM_SMOOTH;
            clampTo(l.depth, lim::kDepth.lo, lim::kDepth.hi);
        }
    }
    sanitizeFx(pj.fx);
    for (int i = 0; i < cap::kProjectPhrases; ++i) {   // one slot per id: a second copy goes
        Phrase& ph = pj.phrases[i];
        if (ph.id && findPhrase(pj, ph.id) != i) ph.id = 0;
        sanitize(ph);
    }
    for (Ground& g : pj.grounds) {
        sanitize(g);
        for (int i = 0; i < g.nLocks; ++i) {   // a sound parameter's lock, against the lane's sound
            StepLock& lk = g.locks[i];
            const Sound& s = pj.sounds[lk.pos / cap::kMaxSteps];
            int n = 0;
            if (lk.key < kLockColour) {
                const core::ParamDef* defs = paramsOf && s.engine != core::kNoUnit ? paramsOf(s.engine, &n) : nullptr;
                if (defs && lk.key < n) lk.value = clampParam(defs, n, lk.key, lk.value);
            } else if (lk.key < kLockStep && colour && lk.key - kLockColour < nColour) {
                lk.value = clampParam(colour, nColour, lk.key - kLockColour, lk.value);
            }
        }
    }
    for (LoopFit& f : pj.loops)
        if (f.sample < 0 || f.start >= f.end || f.end >= f.frames) f.sample = -1;
    for (SliceMap& m : pj.slices) {
        if (m.sample < 0) { m.sample = -1; m.count = 0; continue; }
        clampTo(m.count, 0, kSlices);
        uint32_t last = 0;
        int n = 0;
        for (int i = 0; i < m.count; ++i) {   // in order and inside the sample, or not at all
            Slice s = m.s[i];
            if (s.start >= m.frames || (n > 0 && s.start <= last)) continue;
            clampTo(s.pitch, lim::kNote.lo, lim::kNote.hi);
            clampTo(s.level, 0, 127);
            s.flags &= SLICE_REVERSE | SLICE_MUTED;
            s.pad = 0;
            last = s.start;
            m.s[n++] = s;
        }
        m.count = (uint8_t)n;
    }
}


// ---- samples, slices and loop fits on the v10 project: a sampler sound's sample is its value 0 (SMP page, SAMPLE), and a step's lock on key 0
namespace {
inline bool samplerSound(const Sound& s) { return s.engine == core::unit::Sampler; }
constexpr int kSmpPage = 0, kLoopPage = 6;   // the sampler's SMP and LOOP pages in its values (legacy::kLanePageIds order)
}  // namespace

const SliceMap* findSlices(const Project& pj, int sample) {
    for (const SliceMap& m : pj.slices) if (m.sample == sample && m.count > 0) return &m;
    return nullptr;
}

SliceMap* sliceMapFor(Project& pj, int sample) {
    for (SliceMap& m : pj.slices) if (m.sample == sample) return &m;
    for (SliceMap& m : pj.slices) if (m.sample < 0) return &m;
    static bool played[kMaxSamples];
    samplesUsed(pj, played, kMaxSamples);
    for (SliceMap& m : pj.slices) if (m.sample >= kMaxSamples || !played[m.sample]) return &m;
    return nullptr;
}

const LoopFit* findLoopFit(const Project& pj, int sample, int wantS, int wantE, int algo, int search, int fadeKey) {
    for (const LoopFit& f : pj.loops)
        if (f.sample == sample && f.wantS == wantS && f.wantE == wantE && f.algo == algo && f.search == search && f.fadeKey == fadeKey) return &f;
    return nullptr;
}

LoopFit* loopFitFor(Project& pj) {
    for (LoopFit& f : pj.loops) if (f.sample < 0) return &f;
    for (LoopFit& f : pj.loops) {
        bool asked = false;
        for (const Sound& so : pj.sounds) {
            if (!samplerSound(so)) continue;
            const int16_t* sm = so.params + kSmpPage * kParamsPerPage;
            const int16_t* lp = so.params + kLoopPage * kParamsPerPage;
            asked = asked || (sm[0] == f.sample && sm[1] == f.wantS && sm[2] == f.wantE && lp[LP_AUTO] == f.algo && lp[LP_SEARCH] == f.search && loopFadeKey(lp) == f.fadeKey);
        }
        if (!asked) return &f;
    }
    return nullptr;
}

void samplesUsed(const Project& pj, bool* used, int count) {
    for (int i = 0; i < count; ++i) used[i] = false;
    for (int l = 0; l < cap::kLanes; ++l) {
        const Sound& so = pj.sounds[l];
        if (!samplerSound(so)) continue;
        if (so.params[0] >= 0 && so.params[0] < count) used[so.params[0]] = true;
        for (const Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                const StepLock& k = g.locks[i];
                if (k.pos / cap::kMaxSteps == l && k.key == 0 && k.value >= 0 && k.value < count) used[k.value] = true;
            }
    }
}

void remapSamples(Project& pj, const int16_t* map, int count) {
    for (SliceMap& m : pj.slices) {   // a map for a sample nothing plays is not in the file's table, and its number means nothing here
        if (m.sample < 0) continue;
        if (m.sample < count && map[m.sample] >= 0) m.sample = map[m.sample];
        else { m.sample = -1; m.count = 0; }
    }
    for (LoopFit& f : pj.loops) {
        if (f.sample < 0) continue;
        if (f.sample < count && map[f.sample] >= 0) f.sample = map[f.sample];
        else f.sample = -1;
    }
    auto remap = [&](int16_t& v) { if (v >= 0 && v < count && map[v] >= 0) v = map[v]; };
    for (int l = 0; l < cap::kLanes; ++l) {
        Sound& so = pj.sounds[l];
        if (!samplerSound(so)) continue;
        remap(so.params[0]);
        for (Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i)
                if (g.locks[i].pos / cap::kMaxSteps == l && g.locks[i].key == 0) remap(g.locks[i].value);
    }
}

// ---- the cutover's bridge (X04): today's model as a v10 project, until the content is regenerated (X06)
// A legacy lock key as the v10 key space has it for this lane's sound, or -1 (no home: dropped). Cathode's pages keep page * 8 + slot; a
// sampler's pages are its values in lane-page order; an effects send is COLOUR's REVERB or DELAY (design L7). Chorus sends and the amp's
// knobs have no per-step home in v10 until the effect slots (X10).
int lockFromRuntime(uint8_t key, bool sampler) {
    const int page = app::lockPage(key), slot = app::lockParam(key);
    if (page == PG_FXSEND) return slot == 0 ? kLockColour + engines::colour::DELAY : slot == 1 ? kLockColour + engines::colour::REVERB : -1;
    if (app::rtFxLock(key)) return kLockFx + (key - app::kRtFxLock);
    if (rtColourLock(key)) return kLockColour + (key - kRtColourLock);
    if (page >= PG_COUNT) return -1;
    if (sampler) {
        const int li = lanePageIndex(page);
        return li < 0 ? -1 : li * kParamsPerPage + slot;
    }
    return page < kSynthPages ? page * kParamsPerPage + slot : -1;
}

int runtimeLock(uint8_t key, bool sampler, int16_t* value) {
    if (key == kLockColour + engines::colour::DELAY || key == kLockColour + engines::colour::REVERB) {
        *value = sendFromColour(*value);
        return app::lockKey(PG_FXSEND, key == kLockColour + engines::colour::DELAY ? 0 : 1);
    }
    if (key >= kLockFx && key < kLockFx + app::kFxLockRows) return app::kRtFxLock + (key - kLockFx);
    if (key >= kLockColour && key < kLockColour + cap::kColourParams) return kRtColourLock + (key - kLockColour);   // the lane's COLOUR for the step
    if (key >= kLockColour) return -1;
    if (!sampler) return key < kSynthPages * kParamsPerPage ? key : -1;
    static const uint8_t kLanePage[kLanePages] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};   // lanePageIndex's inverse
    const int li = key / kParamsPerPage;
    return li < kLanePages ? app::lockKey(kLanePage[li], key % kParamsPerPage) : -1;
}

int16_t sendToColour(int send) { return (int16_t)((send * 1000 + 63) / 127); }   // an effects send (0..127) as COLOUR's 0..1000

int sendOf(const Project& pj, int sound, int e) {
    if (sound < 0 || sound >= kFxParts || e < 0 || e >= kSendsUsed) return 0;
    if (e == 2) return pj.fx.send[sound][2];   // FxSend's old chorus column: retired (X10b: the chorus is a slot's, fed by send A or B); kept for the file
    return sendFromColour(pj.sounds[sound].colour[e == 0 ? engines::colour::DELAY : engines::colour::REVERB]);
}

void setSend(Project& pj, int sound, int e, int v) {
    if (sound < 0 || sound >= kFxParts || e < 0 || e >= kSendsUsed) return;
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    if (e == 2) pj.fx.send[sound][2] = (int16_t)v;
    else pj.sounds[sound].colour[e == 0 ? engines::colour::DELAY : engines::colour::REVERB] = sendToColour(v);
}

bool applyPresetFx(Project& pj, int sound, int id) {
    int16_t sends[kSends];
    if (!applyPresetFx(pj.fx, sound, id, sends, sendsInUse(pj, sound))) return false;
    for (int e = 0; e < kSendsUsed; ++e) setSend(pj, sound, e, sends[e]);
    return true;
}

uint8_t sendsInUse(const Project& pj, int except) {
    uint8_t m = 0;
    for (int s = 0; s < cap::kLanes; ++s)
        if (s != except) for (int e = 0; e < kSendsUsed; ++e) if (sendOf(pj, s, e) > 0) m |= (uint8_t)(1u << e);
    return m;
}

int16_t levelToColour(int partLevel, int laneLevel) {
    const double g = (double)partLevel / 127.0 * ((double)laneLevel / 127.0);
    if (g <= 0.0) return -600;
    const double db10 = 200.0 * log10f((float)g);   // COLOUR LEVEL is in 0.1 dB
    return (int16_t)clampi((int)lround(db10), -600, 60);
}

void fromLegacy(const legacy::Project& old, Project& pj, ParamsOf paramsOf) {
    makeProject(pj, paramsOf);
    memcpy(pj.name, old.name, sizeof(pj.name));
    pj.bpm = old.bpm;
    pj.swing = old.swing;
    pj.key = old.key;
    pj.scale = old.scale;
    pj.master = old.master;
    pj.fx = old.fx;
    memcpy(pj.slices, old.slices, sizeof(pj.slices));
    memcpy(pj.loops, old.loops, sizeof(pj.loops));
    // the sounds: lane i's part in the first pattern, copied (lanes that shared a part get a sound each)
    const legacy::Pattern& first = old.patterns[0];
    for (int i = 0; i < cap::kLanes; ++i) {
        const legacy::Lane& l = first.lanes[i];
        const legacy::Part& part = old.parts[l.part];
        const bool smp = part.type == legacy::PT_SAMPLER;
        Sound& so = pj.sounds[i];
        so.engine = smp ? core::unit::Sampler : core::unit::Cathode;
        so.preset = smp ? -1 : part.preset;
        int sharing = 0;   // a shared part's voices are split over its lanes (at least one each): the sum stays what the part had, and the plan's cap is one
        for (int j = 0; j < cap::kLanes; ++j) sharing += first.lanes[j].part == l.part && !first.lanes[j].mute;   // a muted lane takes none
        so.voices = (uint8_t)std::max(1, (part.voices + sharing - 1) / std::max(1, sharing));
        so.priority = part.priority;
        so.mute = l.mute;
        memset(so.params, 0, sizeof(so.params));
        if (smp) {   // its seven lane pages, and the part's GLOBAL page where CATHODE keeps it (page 8: past the lane pages)
            memcpy(so.params, l.smp, sizeof(l.smp));
            memcpy(so.params + PG_GLOB * kParamsPerPage, part.pages[PG_GLOB], sizeof(part.pages[PG_GLOB]));
        } else memcpy(so.params, part.pages, sizeof(part.pages));
        so.colour[engines::colour::LEVEL] = levelToColour(part.level, l.level);
        so.colour[engines::colour::DELAY] = sendToColour(old.fx.send[l.part][0]);
        so.colour[engines::colour::REVERB] = sendToColour(old.fx.send[l.part][1]);
        so.midiCh = old.midi[i].ch;
        so.midiNote = old.midi[i].note;
        for (int k = 0; k < kFxParams; ++k) pj.fx.amp[i][k] = old.fx.amp[l.part][k];   // the effects' rows go by sound now
        pj.fx.send[i][2] = old.fx.send[l.part][2];   // the chorus (DELAY and REVERB went into COLOUR above)
    }
    // the Grounds: one per pattern; a Euclid lane stays one (its taps are its steps: stepPlays), its locks go into the pool
    for (int t = 0; t < legacy::kPatterns && t < cap::kGrounds; ++t) {
        const legacy::Pattern& pat = old.patterns[t];
        Ground& g = pj.grounds[t];
        const int len = legacy::patLen(pat);
        g.bars = (uint8_t)clampi((len + cap::kStepsPerBar - 1) / cap::kStepsPerBar, 1, cap::kGroundBars);
        for (int i = 0; i < cap::kLanes; ++i) {
            const legacy::Lane& l = pat.lanes[i];
            const bool smp = pj.sounds[i].engine == core::unit::Sampler;
            LaneHead& h = g.lanes[i];
            h.source = l.eu ? SRC_EUCLID : SRC_STEPS;   // a Euclid lane keeps its rhythm (FILL doubles it); its steps are the tapped overlay
            h.len = (uint8_t)clampi(l.n, 1, cap::kMaxSteps);
            h.euK = (uint8_t)clampi(l.k, 0, h.len);
            h.euR = (uint8_t)clampi(l.r, 0, h.len - 1);
            h.root = l.root;
            h.gate = l.gate;
            h.arp = l.arp;
            for (int j = 0; j < legacy::kMaxSteps && j < cap::kMaxSteps; ++j) {
                const legacy::Step& st = l.st[j];
                StepCore& c = stepAt(g, i, j);
                c.flags = st.ov ? kStepOn : 0;
                c.note = st.note;
                c.vel = st.vel;
                c.gate = st.gate;
                c.prob = st.prob;
                const int pos = stepPos(i, j);
                const uint8_t extras[kLockSteps] = {st.chord, st.inv, st.spread, st.strum};
                for (int e = 0; e < kLockSteps; ++e)
                    if (extras[e]) setLock(g, pos, lockKeyOfStep((LockStep)e), extras[e]);
                for (int k = 0; k < st.nLocks; ++k) {
                    const int key = lockFromRuntime(st.locks[k].key, smp);
                    if (key < 0) continue;
                    const bool send = key == kLockColour + engines::colour::DELAY || key == kLockColour + engines::colour::REVERB;
                    setLock(g, pos, (uint8_t)key, send ? sendToColour(st.locks[k].value) : st.locks[k].value);
                }
            }
        }
    }
    refreshIdle(pj);
}

void refreshIdle(Project& pj, uint32_t busy) {
    uint32_t idle = 0;
    for (int i = 0; i < cap::kLanes; ++i) {
        bool plays = false;
        for (int t = 0; t < cap::kGrounds && !plays && pj.sounds[i].engine != core::kNoUnit; ++t) {
            const LaneHead& h = pj.grounds[t].lanes[i];
            if (h.source == SRC_EUCLID && h.euK) plays = true;
            for (int j = 0; j < h.len && !plays; ++j) plays = stepOn(stepAt(pj.grounds[t], i, j));
        }
        if (!plays) idle |= 1u << i;
    }
    pj.idle = (uint16_t)(idle & ~busy);
}

}  // namespace v10

// ---- kits (app/Kit.h)
void kitOf(const Project& pj, const char* name, Kit& out) {
    memset(out.name, 0, sizeof(out.name));
    strncpy(out.name, name, sizeof(out.name) - 1);
    memcpy(out.sounds, pj.sounds, sizeof(out.sounds));
    out.fx = pj.fx;
    out.kit = pj.kit;
}

void putKitSound(Sound& s, const Sound& in) {
    const uint8_t ch = s.midiCh, note = s.midiNote, mute = s.mute;
    s = in;
    s.midiCh = ch;
    s.midiNote = note;
    s.mute = mute;
}

void applyKitSound(Project& pj, int lane, const Sound& in) {
    if (pj.sounds[lane].engine != in.engine)
        for (Ground& g : pj.grounds) clearLaneEngineLocks(g, lane);
    putKitSound(pj.sounds[lane], in);
}

uint16_t kitEngineLanes(const Project& pj, const Kit& k) {
    uint16_t m = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        if (pj.sounds[l].engine != k.sounds[l].engine) m |= (uint16_t)(1u << l);
    return m;
}

void clearEngineLocks(Ground& g, uint16_t lanes) {
    uint16_t hit = 0;   // the lanes that had one: only their Ground::locked bits change
    for (uint32_t m = lanes; m; m &= m - 1) if (g.locked[__builtin_ctz(m)]) hit |= (uint16_t)(1u << __builtin_ctz(m));
    if (!hit) return;
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) {
        const StepLock& k = g.locks[i];
        if (k.key < kLockColour && ((hit >> (k.pos / cap::kMaxSteps)) & 1)) continue;
        g.locks[n++] = k;
    }
    eraseLocks(g, n, g.nLocks - n);   // (the dropped ones are the tail now: zeroed, as every erase leaves it)
    for (uint32_t m = hit; m; m &= m - 1) markLocks(g, __builtin_ctz(m));
}

void applyKit(Project& pj, const Kit& k) {
    for (int l = 0; l < cap::kLanes; ++l) applyKitSound(pj, l, k.sounds[l]);
    pj.fx = k.fx;
    pj.kit = k.kit;
}

}  // namespace app
