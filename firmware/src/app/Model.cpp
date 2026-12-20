#include "app/Model.h"

#include "app/SampleLib.h"
#include "core/ParamDef.h"

namespace app {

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

void defaultMidi(LaneMidi midi[kLanes]) {
    static const uint8_t kDrumNotes[3] = {36, 38, 42};   // the General MIDI drum map
    for (int i = 0; i < kLanes; ++i) {
        midi[i].ch = (uint8_t)(i < 7 ? i + 1 : 10);
        midi[i].note = i < 7 ? 60 : kDrumNotes[i - 7];
    }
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

void freshStep(StepCore& s, int gate) {
    memset(&s, 0, sizeof(s));
    s.vel = 100;
    s.gate = (uint8_t)gate;
    s.prob = 100;
    s.energy = packEnergy(0, cap::kRanks - 1, 1);   // plays at every Energy, one hit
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

bool setLock(Ground& g, int pos, uint8_t key, int16_t value) {
    const int i = lowerBound(g, pos, key);
    if (i < g.nLocks && g.locks[i].pos == pos && g.locks[i].key == key) { g.locks[i].value = value; return true; }
    if (g.nLocks >= cap::kGroundLocks || findLocks(g, pos, nullptr) >= cap::kLocksPerStep) return false;
    memmove(&g.locks[i + 1], &g.locks[i], (size_t)(g.nLocks - i) * sizeof(StepLock));
    g.locks[i] = {(uint16_t)pos, key, 0, value};
    ++g.nLocks;
    return true;
}

void removeLock(Ground& g, int pos, uint8_t key) {
    const int i = lowerBound(g, pos, key);
    if (i < g.nLocks && g.locks[i].pos == pos && g.locks[i].key == key) eraseLocks(g, i, 1);
}

void clearLocks(Ground& g, int pos) {
    int first = 0;
    const int n = findLocks(g, pos, &first);
    eraseLocks(g, first, n);
}

void clearLaneLocks(Ground& g, int lane) {
    const int a = lowerBound(g, stepPos(lane, 0), 0), b = lowerBound(g, stepPos(lane + 1, 0), 0);
    eraseLocks(g, a, b - a);
}

void clearLaneEngineLocks(Ground& g, int lane) {
    const int a = lowerBound(g, stepPos(lane, 0), 0), b = lowerBound(g, stepPos(lane + 1, 0), 0);
    int n = a;
    for (int i = a; i < b; ++i)
        if (g.locks[i].key >= kLockColour) g.locks[n++] = g.locks[i];
    eraseLocks(g, n, b - n);
}

// ---- lock keys <-> what they name
bool lockParam(uint8_t key, UnitId engine, core::ParamId* out) {
    if (key < kLockColour) { *out = {engine, key}; return true; }
    if (key < kLockStep) { *out = {core::unit::Colour, (uint8_t)(key - kLockColour)}; return true; }
    return false;
}

int lockStep(uint8_t key) { return key >= kLockStep && key < kLockStep + kLockSteps ? key - kLockStep : -1; }

int lockKeyOf(core::ParamId p, UnitId engine) {
    if (p.unit == core::unit::Colour) return p.index < cap::kColourParams ? kLockColour + p.index : -1;
    if (p.unit == engine && engine != core::kNoUnit) return p.index < cap::kSoundParams ? p.index : -1;
    return -1;
}

// ---- builders
void makeGround(Ground& g) {
    memset(&g, 0, sizeof(g));
    g.bars = 1;
    g.swing = kFollowSwing;
    g.bpm = kFollowBpm;
    g.seed = kDefaultSeed;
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
    g.pad = 0;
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
    }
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
        if (lk.pos >= cap::kGroundSteps || lk.key >= kLockStep + kLockSteps) continue;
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
}

void sanitize(Project& pj, ParamsOf paramsOf) {
    pj.name[sizeof(pj.name) - 1] = 0;
    clampTo(pj.bpm, lim::kBpm.lo, lim::kBpm.hi);
    clampTo(pj.swing, lim::kSwing.lo, lim::kSwing.hi);
    clampTo(pj.key, lim::kKey.lo, lim::kKey.hi);
    clampTo(pj.scale, 0, kScaleCount - 1);
    clampTo(pj.master, lim::kLevel.lo, lim::kLevel.hi);
    memset(pj.pad, 0, sizeof(pj.pad));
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

}  // namespace v10
}  // namespace app
