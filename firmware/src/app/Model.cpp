#include "app/LaneBytes.h"
#include "app/Lens.h"
#include "app/Model.h"

#include "app/Cards.h"
#include "app/FxParams.h"
#include "app/Kit.h"
#include "app/OldAmp.h"
#include "app/Row.h"

#include "app/SampleLib.h"
#include "app/SongMoves.h"
#include "core/Cold.h"
#include "core/ParamDef.h"
#include "engines/ColourParams.h"   // COLOUR's parameter indices (the enum only: the model links no engine code)
#include "worlds/World.h"           // what a world answers a lane that rides it (its header only)

#include <algorithm>
#include <atomic>
#include <math.h>

namespace app {

void defaultMidi(LaneMidi midi[kLanes]) {
    static const uint8_t kDrumNotes[3] = {36, 38, 42};   // the General MIDI drum map
    for (int i = 0; i < kLanes; ++i) {
        midi[i].ch = (uint8_t)(i < kDrumLane ? i + 1 : kDrumChannel);
        midi[i].note = i < kDrumLane ? 60 : kDrumNotes[i - kDrumLane];
    }
}

}  // namespace app

// ==== the v10 model
namespace app {
namespace v10 {

uint32_t rideAsked(const LaneHead& h, uint32_t away) {
    const int s = rideOf(h);
    return s && canRide(h) ? away >> 8 * (s - 1) & 0xff : 0;   // count-ok: a byte a slot
}
float riddenPlace(const LaneHead& h, float place, uint32_t away, int len) {
    const int whole = (int)place;
    const uint32_t by = rideAsked(h, away) & worlds::kRideStep;
    return by ? place + (float)((int)riddenPlace((uint32_t)whole, by, (uint32_t)len) - whole) : place;
}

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
    h.under = SRC_STEPS;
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
    setStepMarks(s, stepMarks(s) & kStepKnown);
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

LockLoss lockLoss(int lane, const Sound& was, const Sound& now) {
    LockLoss m = was.engine != now.engine ? (LockLoss)1 << lane : 0;
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (was.slots.rec[k].effect != now.slots.rec[k].effect) m |= (LockLoss)laneFxBit(lane, k) << 16;   // count-ok: LockLoss's halves
    return m;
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

void lanePlays(LaneHead& h, uint8_t source) {
    if ((source == SRC_PHRASE) != (h.under == SRC_PHRASE)) {
        const uint8_t was = h.len;
        if (h.lenAway) h.len = h.lenAway;
        h.lenAway = was;
    }
    h.under = source;
}

uint8_t laneLent(LaneHead& h, uint8_t source, uint8_t len) {
    h.over = (source & kLentOver) != 0;   // (a card's drums are heard: the lane is out of its World while the card lies)
    source &= kLentSource;
    const bool was = h.under == SRC_PHRASE, is = source == SRC_PHRASE;
    h.under = source;
    uint8_t back = h.len;
    if (is && !was) {
        back = h.lenAway;
        h.lenAway = h.len;
        h.len = len;
    } else if (was && !is) {
        if (h.lenAway) h.len = h.lenAway;   // (0: a song kept with the card down by something that did not know it)
        h.lenAway = len;
    } else if (len) h.len = len;
    return back;
}

void fitHits(LaneHead& h) {
    const int top = h.under == SRC_PHRASE ? (int)cap::kMaxSteps : (int)h.len;
    h.euK = (uint8_t)clampi(h.euK, 0, top);
    h.euR = (uint8_t)(h.under == SRC_PHRASE ? clampi(h.euR, 0, top - 1) : h.euR % h.len);
}

int laneHits(const Ground& g, int lane) {
    const LaneHead& h = g.lanes[lane];
    if (h.under != SRC_STEPS) return h.euK;
    int n = 0;
    for (int i = 0; i < h.len; ++i) n += stepOn(stepAt(g, lane, i));
    return n;
}

void laneToSteps(Ground& g, int lane) {
    LaneHead& h = g.lanes[lane];
    const bool dealt = h.under == SRC_EUCLID;
    for (int i = 0; dealt && i < h.len; ++i) setStepOn(stepAt(g, lane, i), stepPlays(g, lane, i, false));
    std::atomic_signal_fence(std::memory_order_seq_cst);
    lanePlays(h, SRC_STEPS);   // (between: the hits are the same from one step to the next, whenever the sequencer looks)
    std::atomic_signal_fence(std::memory_order_seq_cst);
    if (dealt) h.euK = h.euR = 0;
}

int hitsSometimes(const Ground& g, int lane) {
    int n = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) {
        const StepCore& s = stepAt(g, lane, i);
        n += stepPlays(g, lane, i, false) && (s.prob < 100 || s.cond != COND_ALWAYS || !playsAtAnyEnergy(s));
    }
    return n;
}

void dealHits(Ground& g, int lane) {
    LaneHead& h = g.lanes[lane];
    if (h.euK) return;
    int n = 0;
    for (int i = h.len - 1; i >= 0; --i)
        if (stepOn(stepAt(g, lane, i))) { ++n; h.euR = (uint8_t)i; }
    h.euK = (uint8_t)(n ? n : 4);   // count-ok: four on the floor
    fitHits(h);
}

void spreadHits(Ground& g, int lane, int k) {
    LaneHead& h = g.lanes[lane];
    if (h.under == SRC_STEPS) { h.euK = 0; dealHits(g, lane); }
    h.euK = (uint8_t)clampi(k, 0, h.len);
    if (h.euK) h.under = SRC_EUCLID;
    fitHits(h);
}

void turnSteps(Ground& g, int lane, int dir) {
    const int len = g.lanes[lane].len;
    if (len < 2) return;
    StepCore* s = &stepAt(g, lane, 0);
    std::rotate(s, dir > 0 ? s + len - 1 : s + 1, s + len);
    const int wraps = stepPos(lane, dir > 0 ? len - 1 : 0);   // the step that goes round: its locks go to the lane's other end
    StepLock *a = &g.locks[lowerBound(g, stepPos(lane, 0), 0)], *b = &g.locks[lowerBound(g, stepPos(lane, len), 0)];
    StepLock* cut = &g.locks[lowerBound(g, dir > 0 ? wraps : wraps + 1, 0)];
    for (StepLock* l = a; l < b; ++l) l->pos = (uint16_t)(l->pos == wraps ? stepPos(lane, dir > 0 ? 0 : len - 1) : l->pos + dir);
    std::rotate(a, cut, b);
    markLocks(g, lane);
}

void makeGround(Ground& g) {
    memset(&g, 0, sizeof(g));
    g.bars = g.fitted = 1;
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

int tunedBy(UnitId engine, const int16_t* params, ParamsOf paramsOf) {
    int n = 0;
    const core::ParamDef* d = paramsOf ? paramsOf(engine, &n) : nullptr;
    for (int i = 0; d && i < n && i < cap::kSoundParams; ++i) {
        if (d[i].show != core::Display::Pitch) continue;   // (first: the audio interrupt asks when a sound is tried, and names are far from it. GRAIN's signed TUNE brings its sample to a C)
        if (!strcmp(d[i].name, "TUNE")) return (int)lroundf((float)(params[i] - kPlainTune) / (float)kTuneOctave) * 12;
    }
    return 0;
}

int homeRoot(int role, UnitId engine, const int16_t* params, ParamsOf paramsOf) {
    const RoleDesc& r = roleDesc((uint8_t)role);
    return clampi(r.home - (r.autoFollow == Follow::Free ? 0 : tunedBy(engine, params, paramsOf)), lim::kRoot.lo, lim::kRoot.hi);   // (a drum's TUNE is its sound, not its octave)
}

int rootWith(const LaneHead& h, const Sound& was, const Sound& is, ParamsOf paramsOf) {
    if (!isSoundRole(is.role)) return h.root;
    const int home = homeRoot(is.role, is.engine, is.params, paramsOf);
    if (is.role != was.role) return saysOwnNotes((Follow)h.pitch) ? h.root : home;
    return clampi(h.root + home - homeRoot(is.role, was.engine, was.params, paramsOf), lim::kRoot.lo, lim::kRoot.hi);
}

void setEngine(Project& pj, int lane, UnitId engine, ParamsOf paramsOf) {
    Sound& s = pj.sounds[lane];
    s.engine = engine;
    s.preset = -1;
    s.trim = 0;   // (it matched the old sound, as LOUD did)
    s.colour[engines::colour::LOUD] = 0;
    defaultValues(s.params, cap::kSoundParams, engine, paramsOf);
    for (Ground& g : pj.grounds) clearLaneEngineLocks(g, lane);
}

// ---- sanitize
void sanitize(Ground& g) {
    clampTo(g.bars, 1, cap::kGroundBars);
    clampTo(g.fitted, 0, cap::kGroundBars);
    if (g.swing != kFollowSwing) clampTo(g.swing, lim::kSwing.lo, lim::kSwing.hi);
    if (g.bpm != kFollowBpm) clampTo(g.bpm, lim::kBpm.lo, lim::kBpm.hi);
    clampTo(g.rampBars, lim::kRampBars.lo, lim::kRampBars.hi);
    clampTo(g.rest, EN_BREAK, EN_PEAK);
    g.fxOff &= kFxOffAll;
    g.laneFxOff &= kLaneFxOffAll;
    memset(g.pad, 0, sizeof(g.pad));
    for (int i = 0; i < cap::kLanes; ++i) {
        LaneHead& h = g.lanes[i];
        for (const LaneByte& b : kLaneBytes) {   // each value in its range (app/LaneBytes.h)
            if (!b.ranged) continue;
            const int v = laneByteGet(h, b);
            if (v < b.lo) laneByteSet(h, b, b.lo);
            else if (v > b.hi) laneByteSet(h, b, b.over);
        }
        if (h.under == SRC_WORLD) { h.under = SRC_STEPS; h.over = 1; }
        if (h.follow == i) h.follow = (uint8_t)(i == 0 ? 1 : 0);
        fitHits(h);
        if (phraseRate(h) >= kPhraseRates) setPhraseRate(h, PR_NORMAL);
        if (!lens::homeFits(h.home)) h.home = 0;   // (where the key note is, in the first scale: what a lane never written says)
        if (stepRate(h) >= kPhraseRates) setStepRate(h, PR_NORMAL);
        if (rideOf(h) > cap::kWorldSlots) setRide(h, 0);
    }
    Progression& p = g.prog;
    for (ChordSlot& c : p.slots) {
        clampTo(c.degree, lim::kChordDegree.lo, lim::kChordDegree.hi);
        c.flags &= kSlotFlags;
    }
    for (ChordOwn& o : p.own) {
        clampTo(o.beats, 0, cap::kChordBeats);
        o.push = (int8_t)clampi(o.push, lim::kChordPush.lo, lim::kChordPush.hi);
        if (o.stack > kChordKinds) o.stack = 0;
        if (ownInv(o) >= kOwnInvs) o.voice &= (uint8_t)~7u;
        o.voice = ownVoice(ownInv(o), ownSpread(o), ownOctave(o));   // (the bits no stop has)
        if (o.bass != kBassHold && o.bass >= kMaxChordNotes) o.bass = 0;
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
    for (WorldSetup& w : g.worlds) {   // the type stays as it is: an id this build lacks is a silent placeholder, saved back untouched
        if (w.type == core::unit::Transport) w.type = core::kNoUnit;   // but world zero, which builds before #640 could put here: it plays nothing and has no page, so the slot is empty
        for (uint8_t& k : w.knobs) clampTo(k, lim::kWorldKnob.lo, lim::kWorldKnob.hi);
        clampTo(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi);
        clampTo(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi);
        clampTo(w.cycle, 0, cap::kGroundBars);
        if (w.grid >= kQGrids) w.grid = QG_16;
        memset(w.pad, 0, sizeof(w.pad));
    }
    for (WorldSetup& w : g.worlds) if (w.hear >= cap::kLanes) w.hear = kHearNone;   // (a lane the slot plays itself stays: it hears that lane's own steps, as while it was made)
    for (StepCore& s : g.steps) sanitizeStep(s);
    // The lock pool: inside the pool, known keys, sorted by (pos, key), one per key, at most kLocksPerStep a step; the rest zero.
    clampTo(g.nLocks, 0, cap::kGroundLocks);
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) {
        StepLock lk = g.locks[i];
        if (lk.pos >= cap::kGroundSteps || (lk.key >= kLockStep + kLockSteps && lk.key < kLockFx) || lk.key >= kLockEnd) continue;
        if (lk.key >= kLockFx && lk.key < kLockSlot) {   // an effect lock: held to its knob's range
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
            if (h.under == SRC_PHRASE && h.phrase == id) return true;   // (under a World too: the lane comes back to it)
    return false;
}

uint16_t nextOwnPhrase(const Project& pj) {
    for (uint16_t id = kOwnPhraseId0; isOwnPhrase(id); ++id) if (findPhrase(pj, id) < 0) return id;
    for (uint16_t id = kOwnPhraseId0; isOwnPhrase(id); ++id) if (!phraseInUse(pj, id)) return id;
    return 0;
}

int keepPhrase(Project& pj, const Phrase& ph, const uint16_t* spare, int nSpare) {
    const auto spared = [&](uint16_t id) { for (int i = 0; i < nSpare; ++i) if (spare[i] == id) return true; return false; };
    if (!ph.id) return -1;
    int at = findPhrase(pj, ph.id);
    for (int i = 0; i < cap::kProjectPhrases && at < 0; ++i)
        if (!pj.phrases[i].id) at = i;
    for (int i = 0; i < cap::kProjectPhrases && at < 0; ++i)
        if (!isOwnPhrase(pj.phrases[i].id) && !phraseInUse(pj, pj.phrases[i].id) && !spared(pj.phrases[i].id)) at = i;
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
    for (int i = 0; i < ph.len; ++i) {
        sanitizeStep(ph.steps[i]);
        setPhraseNotch(ph.steps[i], phraseNotch(ph.steps[i]), phraseAbove(ph.steps[i]));   // (its marks say a semitone beside the position, and nothing else)
    }
    constexpr int kNewGate = 20;   // a new lane's (freshLane)
    for (int i = ph.len; i < cap::kPhraseSteps; ++i) freshStep(ph.steps[i], kNewGate);
}

// A lane's own effects. `left`: how many more the song has lines for; the ones past it go. One this build lacks takes no line and stays as it is.
static void sanitizeSlots(fx::lane::Settings& s, int& left, ParamsOf paramsOf) {
    if (s.order >= fx::lane::kOrderCount) s.order = 0;
    memset(s.spare, 0, sizeof s.spare);
    for (fx::lane::Record& r : s.rec) {
        int n = 0;
        const bool known = r.effect != core::kNoUnit && paramsOf && paramsOf(r.effect, &n);
        if (r.effect == core::kNoUnit || (known && left <= 0)) { r = {}; continue; }
        if (known) --left;
        sanitizeValues(r.v, cap::kFxValues, r.effect, paramsOf);
    }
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
    sanitizeRow(pj);
    sanitizeMoves(pj, paramsOf);
    sanitizeMinted(pj);
    int nColour = 0;
    const core::ParamDef* colour = paramsOf ? paramsOf(core::unit::Colour, &nColour) : nullptr;
    int left = cap::kLaneFxRunning;
    for (Sound& s : pj.sounds) {
        if (s.preset < 0) s.preset = -1;   // an id; one the card or this build does not have shows no name
        clampTo(s.voices, 1, cap::kLaneVoices);
        clampTo(s.priority, lim::kPrio.lo, lim::kPrio.hi);
        s.mute = s.mute ? 1 : 0;
        if (s.midiCh > lim::kMidiCh.hi) s.midiCh = 0;   // a damaged channel: MIDI off, not some other channel
        clampTo(s.midiNote, lim::kMidiNote.lo, lim::kMidiNote.hi);
        if (s.out.ch > lim::kMidiCh.hi) s.out.ch = 0;
        if (s.out.note > lim::kOutNote.hi) s.out.note = 0;
        if (s.out.plays >= kLanePlays) s.out.plays = PLAYS_BOTH;
        if (s.out.patch > lim::kPatch.hi) s.out.patch = 0;
        clampTo(s.trim, lim::kTrim.lo, lim::kTrim.hi);
        sanitizeValues(s.params, cap::kSoundParams, s.engine, paramsOf);
        sanitizeValues(s.colour, cap::kColourParams, core::unit::Colour, paramsOf);
        for (Mover& m : s.movers) sanitize(m);
        sanitizeSlots(s.slots, left, paramsOf);
    }
    sanitizeFx(pj.fx);
    for (Mover& m : pj.mixMovers) sanitize(m);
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
            } else if (lk.key >= kLockSlot) {
                const fx::lane::Record& r = s.slots.rec[(lk.key - kLockSlot) / cap::kFxValues];
                const core::ParamDef* defs = paramsOf && r.effect != core::kNoUnit ? paramsOf(r.effect, &n) : nullptr;
                if (defs) lk.value = clampParam(defs, n, (lk.key - kLockSlot) % cap::kFxValues, lk.value);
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
            int swing = n ? 0 : s.flags >> kSliceSwing;
            clampTo(swing, lim::kSwing.lo, lim::kSwing.hi);
            s.flags = (uint8_t)((s.flags & (SLICE_REVERSE | SLICE_MUTED)) | swing << kSliceSwing);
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
constexpr int kSmpPage = 0, kLoopPage = 6;   // the sampler's SMP and LOOP pages in its values (kLanePageIds order)
}  // namespace

const SliceMap* findSlices(const Project& pj, int sample) {
    for (const SliceMap& m : pj.slices) if (m.sample == sample && m.count > 0) return &m;
    return nullptr;
}

SliceMap* sliceMapFor(Project& pj, int sample) {
    for (SliceMap& m : pj.slices) if (m.sample == sample) return &m;
    for (SliceMap& m : pj.slices) if (m.sample < 0) return &m;
    static SampleSet played;
    samplesUsed(pj, played, kMaxSamples);
    for (SliceMap& m : pj.slices) if (m.sample >= kMaxSamples || !played[m.sample]) return &m;
    return nullptr;
}

const LoopFit* findLoopFit(const Project& pj, int sample, int wantS, int wantE, int algo, int search, int fadeKey, int wantIn) {
    for (const LoopFit& f : pj.loops)
        if (f.sample == sample && f.wantS == wantS && f.wantE == wantE && f.algo == algo && f.search == search && f.fadeKey == fadeKey && f.wantIn == wantIn) return &f;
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
            asked = asked || (sm[0] == f.sample && sm[1] == f.wantS && sm[2] == f.wantE && lp[LP_AUTO] == f.algo && lp[LP_SEARCH] == f.search && loopFadeKey(lp) == f.fadeKey && loopInKey(sm, lp) == f.wantIn);
        }
        if (!asked) return &f;
    }
    return nullptr;
}

void samplesUsed(const Project& pj, SampleSet& used, int count) {
    used.reset();
    for (int l = 0; l < cap::kLanes; ++l) {
        const Sound& so = pj.sounds[l];
        if (!core::playsSample(so.engine)) continue;
        if (so.params[0] >= 0 && so.params[0] < count) used[so.params[0]] = true;
        for (const Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                const StepLock& k = g.locks[i];
                if (k.pos / cap::kMaxSteps == l && k.key == 0 && k.value >= 0 && k.value < count) used[k.value] = true;
            }
    }
}

void keepLanesSounding(const Project& pj, SampleLib& lib, int16_t lastHad[cap::kLanes]) {
    for (int l = 0; l < cap::kLanes; ++l) {
        const Sound& so = pj.sounds[l];
        const int want = so.params[0];
        if (so.engine != core::unit::Sampler || want < 0 || want >= lib.count) continue;
        if (lib.items[want].data) lastHad[l] = (int16_t)(want + 1);
        else lib.items[want].standIn = (uint16_t)(lib.items[want].bad ? 0 : lastHad[l]);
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
        if (!core::playsSample(so.engine)) continue;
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
    if (rtSlotLock(key)) return kLockSlot + (key - kRtSlotLock);
    if (page >= PG_COUNT) return -1;
    if (sampler) {
        const int li = lanePageIndex(page);
        return li < 0 ? -1 : li * kParamsPerPage + slot;
    }
    return page < kSynthPages ? page * kParamsPerPage + slot : -1;
}

int runtimeLock(uint8_t key, bool sampler, int16_t* value) {
    if (key < kLockColour) {   // the engine's own, which most locks are: asked first
        if (!sampler) return key < kSynthPages * kParamsPerPage ? key : -1;
        static const uint8_t kLanePage[kLanePages] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};   // lanePageIndex's inverse
        const int li = key / kParamsPerPage;
        return li < kLanePages ? app::lockKey(kLanePage[li], key % kParamsPerPage) : -1;
    }
    if (key == kLockColour + engines::colour::DELAY || key == kLockColour + engines::colour::REVERB) {
        *value = sendFromColour(*value);
        return app::lockKey(PG_FXSEND, key == kLockColour + engines::colour::DELAY ? 0 : 1);
    }
    if (key < kLockColour + cap::kColourParams) return kRtColourLock + (key - kLockColour);   // the lane's COLOUR for the step
    if (key >= kLockFx && key < kLockFx + app::kFxLockRows) return app::kRtFxLock + (key - kLockFx);
    return key >= kLockSlot && key < kLockEnd ? kRtSlotLock + (key - kLockSlot) : -1;
}

int16_t sendToColour(int send) { return (int16_t)((send * 1000 + 63) / 127); }   // an effects send (0..127) as COLOUR's 0..1000

int sendOf(const Project& pj, int sound, int e) {
    if (sound < 0 || sound >= kFxParts || e < 0 || e >= kSendsUsed) return 0;
    if (e == 2) {   // the chorus has no send of its own (X10b): it gets what goes into the slot that holds it, if one does
        for (int s = 0; s < cap::kSendSlots; ++s) if (pj.fx.slots[s] == SLOT_CHORUS) return sendOf(pj, sound, s);
        return 0;
    }
    return sendFromColour(pj.sounds[sound].colour[e == 0 ? engines::colour::DELAY : engines::colour::REVERB]);
}

const char* sendName(const Project& pj, int slot) { return fxViewName(clampi(pj.fx.slots[slot & 1], 0, SLOT_EFFECTS - 1)); }

void setSend(Project& pj, int sound, int e, int v) {
    if (sound < 0 || sound >= kFxParts || e < 0 || e >= cap::kSendSlots) return;   // (an old preset's chorus send: there is none to set)
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    pj.sounds[sound].colour[e == 0 ? engines::colour::DELAY : engines::colour::REVERB] = sendToColour(v);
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

bool lanePlaysOn(const Project& pj, const Ground& g, int lane) {
    if (pj.sounds[lane].engine == core::kNoUnit) return false;
    const LaneHead& h = g.lanes[lane];
    const bool own = ownSounds(h);
    if (own && h.under == SRC_EUCLID && h.euK) return true;
    if (h.over && h.world < cap::kWorldSlots && g.worlds[h.world].type != core::kNoUnit) return true;
    if (own && h.under == SRC_FOLLOW) return true;
    if (own && h.under == SRC_PHRASE && phraseAt(pj, h.phrase)) return true;
    for (int j = 0; j < h.len; ++j) if (stepPlays(g, lane, j, false)) return true;   // (a rhythm at 0 HITS plays none, whatever waits under it)
    return false;
}

bool loopRuns(const Project& pj, const LaneHead& h, int lane) {
    const Sound& s = pj.sounds[lane];
    return s.engine == core::unit::Sampler && (heardFrom(h) == SRC_STEPS || heardFrom(h) == SRC_EUCLID) && s.params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] == SLICE_SYNC;
}

bool lanePlays(const Project& pj, int lane) {
    for (const Ground& g : pj.grounds) if (lanePlaysOn(pj, g, lane)) return true;
    return false;
}

DBOY_COLD int groundFit(const Project& pj, const Ground& g) {
    int bars = 1;
    for (int l = 0; l < cap::kLanes; ++l) {
        const LaneHead& h = g.lanes[l];
        if (heardFrom(h) == SRC_WORLD || heardFrom(h) == SRC_FOLLOW) continue;   // (a world has its own time, and an echo its lane's)
        if (h.len > bars * cap::kStepsPerBar && lanePlaysOn(pj, g, l)) bars = (h.len + cap::kStepsPerBar - 1) / cap::kStepsPerBar;
    }
    const Progression& p = g.prog;
    if (const int chords = (progSteps(p) + cap::kStepsPerBar - 1) / cap::kStepsPerBar; p.advance != ADV_WORLD && p.length > 1 && chords > bars) bars = chords;
    return bars < cap::kGroundBars ? bars : cap::kGroundBars;
}

DBOY_COLD int barsToFit(const Project& pj, int ground) {
    const Ground& g = pj.grounds[ground];
    const int now = g.fitted == g.bars ? groundFit(pj, g) : g.bars;
    if (now < g.bars) for (int s = 0; s < pj.rowLen; ++s) if (pj.row[s].ground == ground) return g.bars;
    return now;
}

DBOY_COLD void fitBars(Project& pj, int ground, int bars) {
    Ground& g = pj.grounds[ground];
    const int was = g.bars;
    if (bars == was) return;
    g.bars = g.fitted = (uint8_t)bars;
    rowGroundBars(pj, ground, was);
}

bool groundEmpty(const Project& pj, const Ground& g) {
    for (int l = 0; l < kLanes; ++l) {
        if (lanePlaysOn(pj, g, l)) return false;
        for (int j = 0; j < g.lanes[l].len; ++j) if (stepOn(stepAt(g, l, j))) return false;   // (steps that wait under a rhythm of no hits are somebody's: not a Ground to write over)
    }
    return true;
}

void refreshIdle(Project& pj, uint32_t busy) {
    uint32_t idle = 0;
    for (int i = 0; i < cap::kLanes; ++i) {
        bool plays = false;
        for (int t = 0; t < cap::kGrounds && !plays && pj.sounds[i].engine != core::kNoUnit; ++t) {
            const LaneHead& h = pj.grounds[t].lanes[i];
            if (ownSounds(h) && h.under == SRC_EUCLID && h.euK) plays = true;
            for (int j = 0; j < h.len && !plays; ++j) plays = stepPlays(pj.grounds[t], i, j, false);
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
    copyMix(out, pj);
    out.kit = pj.kit;
    out.group = 0;
}

void putKitSound(Sound& s, const Sound& in) {
    const LaneWired as = wiredAs(s);
    const uint8_t mute = s.mute;
    s = in;
    wire(s, as);
    s.mute = mute;
}

void applyKitSound(Project& pj, int lane, const Sound& in) {
    if (const LockLoss lost = lockLoss(lane, pj.sounds[lane], in))
        for (Ground& g : pj.grounds) clearEngineLocks(g, lost);
    putKitSound(pj.sounds[lane], in);
}

DBOY_COLD int ampToSlot(fx::lane::Settings& s, int16_t* amp, bool room) {
    int at = soundsAmp(s);
    if (amp[0] == 0) {
        if (at >= 0) s.rec[at] = {};
        return -1;
    }
    if (at < 0) {
        if (!room) return -1;
        for (at = 0; at < cap::kLaneFx && s.rec[at].effect != core::kNoUnit;) ++at;
        if (at == cap::kLaneFx) return -1;
        int place = 0;
        while (s.places()[place] != at) ++place;
        for (; place > 0; --place) s.swap(place, place - 1);
    }
    fx::lane::Record r = {};
    r.effect = core::unit::LaneAmp;
    r.v[old_amp::kWet] = 1000;   // count-ok: thousandths
    r.v[old_amp::kGain] = old_amp::kOwnGain;
    for (int i = 0; i < kFxParams; ++i) {
        r.v[old_amp::slotValue(i)] = old_amp::toSlot(i, amp[i]);
        amp[i] = (int16_t)fxDefault(FX_AMP, i);
    }
    s.rec[at] = r;
    return at;
}

int laneEffects(const Project& pj) {
    int n = 0;
    for (const Sound& s : pj.sounds) for (const fx::lane::Record& r : s.slots.rec) n += r.effect != core::kNoUnit;
    return n;
}

bool laneEffectFits(const Project& pj, int lane, int record) {
    return pj.sounds[lane].slots.rec[record].effect != core::kNoUnit || laneEffects(pj) < cap::kLaneFxRunning;
}

DBOY_COLD LockLoss dropLaneEffects(Project& pj, int lane) {
    LockLoss lost = 0;
    Sound& s = pj.sounds[lane];
    for (int place = cap::kLaneFx - 1, over = laneEffects(pj) - cap::kLaneFxRunning; place >= 0 && over > 0; --place) {
        const int k = s.slots.places()[place];
        if (s.slots.rec[k].effect == core::kNoUnit) continue;
        s.slots.rec[k] = {};
        clearSlotMovers(s.movers, k);
        lost |= (LockLoss)laneFxBit(lane, k) << 16;   // count-ok: LockLoss's halves
        --over;
    }
    return lost;
}

void putLaneEffect(Project& pj, int lane, int record, const fx::lane::Record& r) {
    fx::lane::Record& now = pj.sounds[lane].slots.rec[record];
    if (now.effect != r.effect)
        for (Ground& g : pj.grounds) clearEngineLocks(g, (LockLoss)laneFxBit(lane, record) << 16);   // count-ok: LockLoss's halves
    if (now.effect != r.effect) clearSlotMovers(pj.sounds[lane].movers, record);
    now = r;
}

LockLoss kitEngineLanes(const Project& pj, const Kit& k) {
    LockLoss m = 0;
    for (int l = 0; l < cap::kLanes; ++l) if (kitHas(k, l)) m |= lockLoss(l, pj.sounds[l], k.sounds[l]);
    return m;
}

DBOY_COLD LockLoss putKitPart(Project& pj, const Kit& k, const Kit* home) {
    LockLoss lost = 0;
    for (int l = 0; l < cap::kLanes; ++l) {
        if (kitHas(k, l)) putKitSound(pj.sounds[l], k.sounds[l]);
        else if (home) putKitSound(pj.sounds[l], home->sounds[l]);
    }
    for (int l = 0; l < cap::kLanes; ++l) if (!kitHas(k, l)) lost |= dropLaneEffects(pj, l);
    copyMix(pj, k);
    pj.kit = k.kit;
    return lost;
}

void clearEngineLocks(Ground& g, LockLoss lanes) {
    g.laneFxOff &= ~marksLost(lanes);
    uint16_t hit = 0;   // the lanes that had one: only their Ground::locked bits change
    for (int l = 0; l < cap::kLanes; ++l) if ((lanes & laneLoss(l)) && g.locked[l]) hit |= (uint16_t)(1u << l);
    if (!hit) return;
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) {
        const StepLock& k = g.locks[i];
        if (lockLost(lanes, k.pos / cap::kMaxSteps, k.key)) continue;
        g.locks[n++] = k;
    }
    eraseLocks(g, n, g.nLocks - n);   // (the dropped ones are the tail now: zeroed, as every erase leaves it)
    for (uint32_t m = hit; m; m &= m - 1) markLocks(g, __builtin_ctz(m));
}

void applyKit(Project& pj, const Kit& k) {
    const LockLoss goes = kitEngineLanes(pj, k), lost = goes | putKitPart(pj, k);
    if (lost) for (Ground& g : pj.grounds) clearEngineLocks(g, lost);
}

}  // namespace app
