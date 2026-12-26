#include "app/LaneBytes.h"
#include "app/ProjectFile.h"

#include "app/Kit.h"

#include <stddef.h>
#include <string.h>

#include "app/CostBridge.h"
#include "app/FxParams.h"
#include "app/OldSynth.h"
#include "app/Row.h"
#include "app/SongMoves.h"
#include "app/Spelling.h"
#include "app/OldAmp.h"
#include "app/OldLfo.h"
#include "engines/ColourParams.h"
#include "engines/Metal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

namespace app {

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the project file is little-endian (host and Cortex-M7 both are)"
#endif

// The project file is NMPJ (v10 below), written and read with the registries. DBPJ, the file before the flip, has no importer (sequencing-plan
// decision 5): its reader went with the type flip (X04).
// Until the sampler is a registry row (X04 phase 2), the registries don't know its ranges: today's page tables clamp them here.
static int gOldSounds = 0, gOldLocksLost = 0;
int oldSoundsConverted() { return gOldSounds; }
int oldLocksLost() { return gOldLocksLost; }

// STACK in the file: 2 was the only ninth until 2026-12-22, and it kept every flat ninth, so it still says that one, and 3 the ninth that eases them.
static uint8_t fileStack(uint8_t stack) {
    if (stack == STACK_NINTH) return STACK_FLAT_NINTH;
    if (stack == STACK_FLAT_NINTH) return STACK_NINTH;
    return stack;
}

// `by` more on the LEVEL step `pos` plays at (its lock, or the lane's own), 0.1 dB. A step whose locks are full stays as it is.
static void raiseStep(const Project& pj, Ground& g, int lane, int pos, int by) {
    namespace col = engines::colour;
    constexpr int kKey = kLockColour + col::LEVEL;
    int level = pj.sounds[lane].colour[col::LEVEL], first = 0;
    for (int n = findLocks(g, pos, &first), i = first; i < first + n; ++i) if (g.locks[i].key == kKey) level = g.locks[i].value;
    const core::ParamDef& d = col::kParamDefs[col::LEVEL];
    if (by && level > d.lo) setLock(g, pos, kKey, (int16_t)clampi(level + by, d.lo, d.hi));
}

// DRIVE locks from before DRIVE kept a lane's loudness: the lane's own cut is in its trim (getSound), so a step gets the difference in LEVEL.
static void keepDriveLocks(Project& pj) {
    namespace col = engines::colour;
    for (Ground& g : pj.grounds)
        for (int pos = 0; pos < cap::kGroundSteps && g.nLocks; ++pos) {
            int first = 0;
            const int n = findLocks(g, pos, &first), lane = pos / cap::kMaxSteps;
            for (int i = first; i < first + n; ++i)
                if (g.locks[i].key == kLockColour + col::DRIVE) {
                    raiseStep(pj, g, lane, pos, col::driveTrim(g.locks[i].value) - col::driveTrim(pj.sounds[lane].colour[col::DRIVE]));
                    break;   // (the locks moved)
                }
        }
}

// A song whose compressor was on, from before it read peaks: it holds the hits down further, so the whole mix came back about 2.3 dB quieter
// (0.8 to 4.7 over the factory songs of K6, K7 and K8): MAKEUP gives that back.
static void keepCompLevel(Project& pj) {
    constexpr int kActive = 0, kMakeup = 5, kQuieter = 12;   // count-ok: COMP's knobs (app/FxParams.cpp kComp); 2.3 dB in MAKEUP's steps
    if (pj.fx.comp[kActive]) pj.fx.comp[kMakeup] = (int16_t)clampi(pj.fx.comp[kMakeup] + kQuieter, 0, 127);
}

// A STRING or METAL lane from before those engines held their loudness across the keys: its trim takes what the notes it plays gained or lost, on
// average, so the song keeps its mix.
static void keepKeyLevel(Project& pj, int lane) {
    Sound& snd = pj.sounds[lane];
    const bool string = snd.engine == core::unit::String;
    if (!string && snd.engine != core::unit::Metal) return;
    int notes = 0, hits = 0;
    for (const Ground& g : pj.grounds) {
        const LaneHead& h = g.lanes[lane];
        int on = 0;
        for (int s = 0; h.source == SRC_STEPS && s < h.len; ++s)
            if (stepOn(stepAt(g, lane, s))) { notes += h.root + stepNotch(pj, g, lane, stepAt(g, lane, s)); ++on; }   // (its position, as semitones on every lane: what the trim was worked out from, and a song this old has no other kind)
        if (!on && h.source != SRC_STEPS) { notes += h.root; on = 1; }   // (a world, a phrase: near its root)
        hits += on;
    }
    if (!hits) return;
    const float note = (float)notes / (float)hits;
    snd.trim = (int16_t)clampi(snd.trim + (string ? engines::string::keyTrim(note) : engines::metal::keyTrim(snd.params, note)), lim::kTrim.lo, lim::kTrim.hi);
}

// PRISM's knobs, the most heard first, after MODEL and the level: the order that kept 250 random crowded steps closest to their whole conversion
// (on 250 others: 2.7 dB off on average over the spectrum, about 4 when taken by knob number).
constexpr uint8_t kHeardFirst[] = {
    engines::prism::NOISE, engines::prism::F2_TYPE, engines::prism::TUNE, engines::prism::TIMBRE, engines::prism::KEYTRK, engines::prism::FDECAY,
    engines::prism::RESO, engines::prism::SHAPE, engines::prism::F2_CUT, engines::prism::CUTOFF, engines::prism::O2_TUNE, engines::prism::O2_SHAPE,
    engines::prism::FTYPE, engines::prism::SUB, engines::prism::O2_LEVEL, engines::prism::BANK, engines::prism::STACK, engines::prism::OSC_LEVEL,
};

// CATHODE is gone (N-C5 #368): lane `lane`'s sound becomes the PRISM sound nearest to it, and so does every step that locks its knobs.
static void convertOldSynth(Project& pj, int lane) {
    namespace col = engines::colour;
    namespace pr = engines::prism;
    Sound& so = pj.sounds[lane];
    int16_t old[old_synth::kValues], step[old_synth::kValues], v[pr::kParams];
    memcpy(old, so.params, sizeof old);
    int trim = 0;
    memset(so.params, 0, sizeof so.params);
    old_synth::toPrism(old, so.params, &trim);
    so.engine = core::unit::Prism;
    if (presetEngine(so.preset) != core::unit::Prism) so.preset = -1;   // (a card preset that was translated keeps its number)
    so.trim = (int16_t)clampi(so.trim + trim, lim::kTrim.lo, lim::kTrim.hi);
    so.colour[col::PAN] = (int16_t)clampi(so.colour[col::PAN] + old_synth::pan(old), -1000, 1000);
    memset(so.movers, 0, sizeof so.movers);   // it had no points to move: a world moved nothing on it
    for (Ground& g : pj.grounds)
        for (int s = 0; s < cap::kMaxSteps; ++s) {
            const int pos = stepPos(lane, s);
            int first = 0;
            StepLock was[cap::kLocksPerStep];
            const int n = findLocks(g, pos, &first);
            memcpy(was, &g.locks[first], (size_t)n * sizeof was[0]);
            memcpy(step, old, sizeof old);
            bool any = false;
            for (int i = 0; i < n; ++i)
                if (was[i].key < old_synth::kValues) {
                    step[was[i].key] = was[i].value;
                    removeLock(g, pos, was[i].key);
                    any = true;
                }
            if (!any) continue;
            int stepTrim = 0;
            old_synth::toPrism(step, v, &stepTrim);
            // One old knob can need more locks than a step holds (a louder OSC 2 trades places with OSC 1): then the least heard are left out, and counted.
            // (True: it is in, or none is needed.)
            const auto lock = [&](int i) { return v[i] == so.params[i] || pr::needs(v, i) || setLock(g, pos, (uint8_t)i, v[i]); };
            lock(pr::MODEL);
            raiseStep(pj, g, lane, pos, stepTrim - trim);
            if (old_synth::pan(step) != old_synth::pan(old) && !setLock(g, pos, kLockColour + col::PAN, (int16_t)old_synth::pan(step))) ++gOldLocksLost;
            for (const uint8_t i : kHeardFirst) lock(i);
            for (int i = 0; i < pr::kParams; ++i) if (!lock(i)) ++gOldLocksLost;   // (every knob: one that found no room above finds none here)
        }
}

static void sanitizeTodaysPages(Project& pj) {
    gOldSounds = gOldLocksLost = 0;
    auto clampPage = [](int16_t* v, int page) {
        for (int i = 0; i < kParamsPerPage; ++i) {
            const ParamDef& d = pageDef(page).p[i];
            if (d.unit == Unit::Sample) continue;   // a sample number: the file's SMPL remap owns it
            if (v[i] < d.min) v[i] = (int16_t)d.min;
            if (v[i] > d.max) v[i] = (int16_t)d.max;
        }
    };
    for (int i = 0; i < kSounds; ++i) {
        Sound& so = pj.sounds[i];
        if (so.engine == core::unit::Cathode) {
            convertOldSynth(pj, i);
            ++gOldSounds;
        } else if (so.engine == core::unit::Sampler) {
            for (int g = 0; g < kLanePages; ++g) clampPage(so.params + g * kParamsPerPage, kLanePageIds[g]);
            clampPage(so.params + PG_GLOB * kParamsPerPage, PG_GLOB);
        }
    }
}

bool readProject(ByteSource& in, Project& scratch, Project& out, const SampleLib* lib, int* missing) {
    const bool ok = v10::readProject(in, scratch, out, engines::paramsOf, lib, missing);
    if (ok) sanitizeTodaysPages(out);
    return ok;
}
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, const SampleLib* lib) { return v10::encodeProject(pj, out, room, engines::paramsOf, lib); }
bool packMore(v10::ProjectPack& pack, const Project& pj, const SampleLib* lib) { return pack.more(pj, engines::paramsOf, lib); }
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, const SampleLib* lib) { return v10::encodeKit(k, out, room, engines::paramsOf, lib); }
bool readKit(ByteSource& in, Project& scratch, Kit& out, const SampleLib* lib, int* missing) {
    if (!v10::readKit(in, scratch, out, engines::paramsOf, lib, missing)) return false;
    const uint8_t group = out.group;
    sanitizeTodaysPages(scratch);
    kitOf(scratch, scratch.name, out);
    out.group = group;
    for (Sound& s : out.sounds) s.stacks = 0;   // (a kit has no steps of its own to keep)
    return true;
}
void sanitize(Project& pj) {
    v10::sanitize(pj, engines::paramsOf);
    sanitizeTodaysPages(pj);
}

namespace v10 {
namespace {

static_assert(cap::kLanes <= 255 && cap::kMaxSteps <= 256 && cap::kWorldSlots <= 255 && cap::kGrounds <= 255, "a lane, a step, a slot and a Ground are a byte each");
static_assert(cap::kSoundParams <= 255 && cap::kColourParams <= 255 && cap::kListenPoints <= 255 && cap::kWorldKnobs <= 255 && cap::kChordSlots <= 255, "counts stored as bytes");
static_assert(cap::kGroundSteps <= 65535 && cap::kGroundLocks <= 65535, "a Ground's step and lock counts are 16 bits");
static_assert(kSliceMaps <= 255 && kLoopFits <= 255 && kSlices <= 255, "slice and loop tables are counted in bytes");

// Section versions. A section's payload changes meaning: its version moves and an older reader skips it. Appending a field does not.
constexpr uint16_t kSectionVersion = 1;
// The size of one table record as written now (a reader takes what it knows of a longer one and defaults what a shorter one lacks).
constexpr int kStepBytes = 10, kLockBytes = 8, kMoverBytes = 14, kSlotBytes = 2 + 2 * cap::kFxValues, kSliceBytes = 7, kChordSlotBytes = 2, kChordOwnBytes = 5;
enum LockKind : uint8_t { LK_PARAM, LK_STEP, LK_SLOT };   // append-only: a lock names a ParamId, a step extra (LockStep), or a value of the lane's own effect (index: record * kSlotStride + value; the unit is the effect)
constexpr int kSkipChunk = 64;

// ---- writing: every encoder writes into memory, once. A record's length is filled in when the record has been written, and the header, which has
// the body's size and CRC, when the body has.
struct Out {
    uint8_t* mem;
    uint32_t room, n = 0;
    bool ok = true;   // false from the first byte that found no room; nothing is written past it
    Out(uint8_t* m, uint32_t bytes) : mem(m), room(bytes) {}
    void raw(const void* p, size_t len) {
        ok = ok && len <= room - n;
        if (!ok) return;
        memcpy(mem + n, p, len);
        n += (uint32_t)len;
    }
    void u8(int v) {
        ok = ok && n < room;
        if (ok) mem[n++] = (uint8_t)v;
    }
    void u16(int v) { u8(v & 0xFF); u8((v >> 8) & 0xFF); }
    void u32(uint32_t v) { u16((int)(v & 0xFFFF)); u16((int)(v >> 16)); }
    void fill(uint32_t at, uint32_t v, int bytes) { if (ok) for (int i = 0; i < bytes; ++i) mem[at + (uint32_t)i] = (uint8_t)(v >> (8 * i)); }
};
template <class F> void record(Out& o, F&& f) {   // u16 length, then the payload
    o.u16(0);
    const uint32_t from = o.n;
    f(o);
    o.fill(from - (uint32_t)sizeof(uint16_t), o.n - from, sizeof(uint16_t));
}
template <class F> void section(Out& o, uint32_t t, int* count, F&& f) {
    o.u32(t);
    o.u16(kSectionVersion);
    o.u16(0);   // flags: none yet
    o.u32(0);
    const uint32_t from = o.n;
    f(o);
    o.fill(from - (uint32_t)sizeof(uint32_t), o.n - from, sizeof(uint32_t));
    ++*count;
}

// ---- reading: a cursor over a bounded span of the stream. A read past its end gives the caller's default (a shorter record from an older
// writer); a span that claims more than its parent holds is damage and fails the file. Bytes left in a span are skipped (a newer writer's).
struct In {
    ByteSource* src;
    bool ok;
    uint32_t crc;
    bool raw(void* p, size_t n) {
        if (ok && !src->read(p, n)) ok = false;
        if (ok) crc = crc32(p, n, crc);
        return ok;
    }
};
struct Cur {
    In* in;
    uint32_t left;
    bool take(void* p, size_t n) {
        if (n > left || !in->ok) return false;
        left -= (uint32_t)n;
        return in->raw(p, n);
    }
    int u8(int def) { uint8_t b; return take(&b, 1) ? b : def; }
    int u16(int def) { uint16_t v; return take(&v, 2) ? v : def; }   // (little-endian host: checked above)
    uint32_t u32(uint32_t def) { uint32_t v; return take(&v, 4) ? v : def; }
    int16_t i16(int def) { return (int16_t)u16((uint16_t)def); }
    Cur sub(uint32_t len) {
        if (len > left) { in->ok = false; return {in, 0}; }
        left -= len;
        return {in, len};
    }
    Cur sub16() { return sub((uint32_t)u16(0)); }
    void skip() {
        uint8_t junk[kSkipChunk];
        while (left && in->ok) {
            const uint32_t n = left < (uint32_t)kSkipChunk ? left : (uint32_t)kSkipChunk;
            take(junk, n);
        }
    }
};

// What a fresh Ground is, for "is this Ground worth a section" and "is this step worth a record". Made by projectFileInit (the SDRAM heap on
// the board): exactly makeGround's bytes, so the reader, which starts every Ground from makeGround, agrees.
Ground* gBlank = nullptr;
const Ground& blank() {
    if (!gBlank) {
        gBlank = new Ground;
        makeGround(*gBlank);
    }
    return *gBlank;
}
// The sample library's numbers against a file's: which ones a save names, and where each of a load's is on this card. (8.5 KB, taken with blank()'s.)
struct SampleTable { SampleSet used; int16_t map[kMaxSamples]; };
SampleTable& sampleTable() {
    static SampleTable* t = nullptr;
    if (!t) t = new SampleTable();
    return *t;
}
// What a file's sounds are, written after each: 0 (or nothing), then DRIVE and BITS as they are today (engines/ColourParams.h), then STRING and METAL level across the keys,
// then a chord sound playing a chord step's root (app/ChordSound.h), then REVERB DECAY reaching 30 s
enum : uint8_t { kSoundsDrive = 1, kSoundsKeys = 2, kSoundsRoot = 3, kSoundsTails = 4, kSoundsNow = kSoundsTails };
bool gOldColour;   // the file being read is from before DRIVE and BITS changed: its BITS locks are converted (KIT is read first)
bool gOldDecay;    // ... from before DECAY reached 30 s: every value that sets it is converted
bool isDecay(int unit, int index) { return unit == core::unit::FxReverb && index == 1; }   // count-ok: DECAY's place among REVERB's knobs

// How many of a unit's values to write: its table's count when the build knows it (a later firmware gives appended ones their defaults), else
// up to the last non-zero (an unknown unit keeps its values, and a missing value reads as 0).
int textLen(const char* s, int max) {   // (strnlen is POSIX, not in every C library the board builds with)
    int n = 0;
    while (n < max && s[n]) ++n;
    return n;
}

int valueCount(const int16_t* v, int size, UnitId unit, ParamsOf paramsOf) {
    int n = 0;
    if (paramsOf && unit != core::kNoUnit && paramsOf(unit, &n)) return n < size ? n : size;
    n = size;
    while (n > 0 && v[n - 1] == 0) --n;
    return n;
}
void putValues(Out& o, const int16_t* v, int n) {
    o.u8(n);
    for (int i = 0; i < n; ++i) o.u16(v[i]);
}
void getValues(Cur& c, int16_t* v, int size) {
    const int n = c.u8(0);
    for (int i = 0; i < n; ++i) {
        const int16_t x = c.i16(i < size ? v[i] : 0);
        if (i < size) v[i] = x;
    }
}

// ---- META
void putMeta(Out& o, const Project& pj) {
    const int len = textLen(pj.name, (int)sizeof(pj.name) - 1);
    o.u8(len);
    o.raw(pj.name, (size_t)len);
    o.u16(pj.bpm);
    o.u8(pj.swing);
    o.u8(pj.key);
    o.u8(pj.scale);
    o.u8(pj.master);
    o.u8(pj.tempRelease);   // (appended: an older file loads PUNCH at the 16th)
    o.u8(pj.tempLand);
    for (uint16_t id : pj.hand) o.u16(id);   // (appended: an older file loads an empty hand)
    o.u8(pj.kit);   // (appended: an older file loads no kit, so no role alternates)
    o.u8(pj.clock);   // (appended: an older file kept it on its sounds, see oldClock)
    o.u8(pj.loud);   // (appended: an older file was never measured)
}
constexpr uint8_t kNoClock = 0xff;   // META had no CLOCK: an older file
void getMeta(Cur& c, Project& pj) {
    const int len = c.u8(-1);
    if (len >= 0) {
        memset(pj.name, 0, sizeof(pj.name));
        bool end = false;
        for (int i = 0; i < len; ++i) {
            const int ch = c.u8(0);
            end = end || ch == 0;   // the name ends at its first zero
            if (!end && i < (int)sizeof(pj.name) - 1) pj.name[i] = (char)ch;
        }
    }
    pj.bpm = (uint16_t)c.u16(pj.bpm);
    pj.swing = (uint8_t)c.u8(pj.swing);
    pj.key = (uint8_t)c.u8(pj.key);
    pj.scale = (uint8_t)c.u8(pj.scale);
    pj.master = (uint8_t)c.u8(pj.master);
    pj.tempRelease = (uint8_t)c.u8(pj.tempRelease);
    pj.tempLand = (uint8_t)c.u8(pj.tempLand);
    for (uint16_t& id : pj.hand) id = (uint16_t)c.u16(id);
    pj.kit = (uint8_t)c.u8(pj.kit);
    pj.clock = (uint8_t)c.u8(kNoClock);
    pj.loud = (uint8_t)c.u8(0);
}
// An older file's CLOCK: on its first sound's GLOBAL page, which only CATHODE and the sampler have (another engine's file never held it: INT).
uint8_t oldClock(const Project& pj) {
    const Sound& s = pj.sounds[0];
    const int v = s.engine == core::unit::Cathode || s.engine == core::unit::Sampler ? s.params[PG_GLOB * kParamsPerPage + 4] : 0;
    return (uint8_t)clampi(v, lim::kClock.lo, lim::kClock.hi);
}

// ---- KIT: one record per lane's sound
void putSound(Out& o, const Sound& s, ParamsOf paramsOf) {
    o.u16(s.engine);
    o.u16(s.preset);
    o.u8(s.voices);
    o.u8(s.priority);
    o.u8(s.mute);
    o.u8(s.midiCh);
    o.u8(s.midiNote);
    putValues(o, s.params, valueCount(s.params, cap::kSoundParams, s.engine, paramsOf));
    putValues(o, s.colour, valueCount(s.colour, cap::kColourParams, core::unit::Colour, paramsOf));
    o.u8(0);   // (LISTEN's columns were here, each with its bytes: they are movers now, at the end)
    o.u8(0);
    o.u8(s.role);   // (appended: an older file's sounds play NONE)
    o.u16(s.trim);  // (appended: an older file's sounds have their loudness match inside LEVEL)
    o.u8(kSoundsNow);   // (appended: an older file's sounds are converted)
    o.u8(s.stacks);
    o.u8(cap::kMovers);   // (appended: an older file's LISTEN columns become movers)
    o.u8(kMoverBytes);
    for (const Mover& m : s.movers) {
        o.u8(m.source);
        o.u8(m.target);
        o.u8(m.start);
        o.u8(m.follow);
        for (int v : {(int)m.depth, (int)m.rate, (int)m.skew, (int)m.phase, (int)m.fade}) o.u16(v);
    }
    const bool own = s.slots.any() || s.slots.order;
    o.u8(own ? cap::kLaneFx : 0);   // (appended: the lane's own effects; an older file's sounds have none)
    if (!own) return;
    o.u8(kSlotBytes);
    o.u8(s.slots.order);
    for (const fx::lane::Record& r : s.slots.rec) {
        o.u16(r.effect);
        for (int v : r.v) o.u16(v);
    }
}
// A LISTEN column of a file from before the movers: column i drove the engine's point i from a source kind, a slot and a reading.
void moverOfListen(Cur& r, int i, Mover& m) {
    const int kind = r.u8(0), slot = r.u8(0), index = r.u8(0), follow = r.u8(0), depth = r.i16(0);
    if (kind < 1 || kind > 4) return;   // count-ok: OFF, a World, the song's own, VEL, VALUE
    const int sl = slot < cap::kWorldSlots ? slot : cap::kWorldSlots - 1, rd = index < cap::kReadings ? index : cap::kReadings - 1;   // (as it was read)
    const uint8_t source[] = {moverWorld(sl, rd), (uint8_t)(MSRC_ZERO + rd), MSRC_VEL, MSRC_VALUE};
    m = moverOn(source[kind - 1], (uint8_t)i, depth, follow < kMoverFollows ? (MoverFollow)follow : MFOL_SMOOTH);
}
int getSound(Cur& c, Sound& s, ParamsOf paramsOf) {   // what the file's sounds are (kSoundsNow)
    const uint8_t ch = s.midiCh, note = s.midiNote;   // makeProject's channel map stays unless the file says otherwise
    makeSound(s, (UnitId)c.u16(core::kNoUnit), paramsOf);
    s.preset = c.i16(s.preset);
    s.voices = (uint8_t)c.u8(s.voices);
    s.priority = (uint8_t)c.u8(s.priority);
    s.mute = (uint8_t)c.u8(s.mute);
    s.midiCh = (uint8_t)c.u8(ch);
    s.midiNote = (uint8_t)c.u8(note);
    getValues(c, s.params, cap::kSoundParams);
    getValues(c, s.colour, cap::kColourParams);
    const int n = c.u8(0), bytes = c.u8(0);
    for (int i = 0; i < n; ++i) {
        Cur r = c.sub((uint32_t)bytes);
        if (i < cap::kListenPoints) {
            moverOfListen(r, i, s.movers[i]);
        }
        r.skip();
    }
    const int role = c.u8(0);
    s.trim = c.i16(0);
    s.role = isSoundRole((uint8_t)role) ? (uint8_t)role : 0;   // (a newer file's role this build lacks reads as NONE)
    const int made = c.u8(0);
    if (made < kSoundsDrive) {
        s.trim = (int16_t)(s.trim + engines::colour::driveTrim(s.colour[engines::colour::DRIVE]));   // (sanitize clamps it)
        s.colour[engines::colour::BITS] = engines::colour::bitsFromOld(s.colour[engines::colour::BITS]);
    }
    s.stacks = c.u8(0) != 0 || made < kSoundsRoot;   // (an older song's chords sound as they did)
    const int movers = c.u8(0), each = c.u8(0);
    for (int i = 0; i < movers; ++i) {
        Cur r = c.sub((uint32_t)each);
        if (i < cap::kMovers) {
            Mover& m = s.movers[i];
            m.source = (uint8_t)r.u8(0);
            m.target = (uint8_t)r.u8(0);
            m.start = (uint8_t)r.u8(0);
            m.follow = (uint8_t)r.u8(0);
            m.depth = r.i16(0);
            m.rate = r.i16(0);
            m.skew = r.i16(0);
            m.phase = (uint16_t)r.u16(0);
            m.fade = (uint16_t)r.u16(0);
        }
        r.skip();
    }
    const int slots = c.u8(0), wide = slots ? c.u8(0) : 0;
    if (slots) s.slots.order = (uint8_t)c.u8(0);
    for (int i = 0; i < slots; ++i) {
        Cur r = c.sub((uint32_t)wide);
        if (i < cap::kLaneFx) {
            s.slots.rec[i].effect = (UnitId)r.u16(core::kNoUnit);
            for (int16_t& v : s.slots.rec[i].v) v = r.i16(0);
        }
        r.skip();
    }
    return made;
}

// ---- FX: blocks keyed by the effect's unit id, each a rows x columns table (X04/X10 re-key them into slots, as new blocks)
struct FxBlock { UnitId unit; int16_t* v; int rows, cols; };
int fxBlocks(FxSettings& fx, FxBlock* out) {
    int n = 0;
    out[n++] = {core::unit::FxDelay, fx.delay, 1, kFxValues};     // (X10: + MODEL, CHARACTER; an 8-column block loads them as defaults. After launch a missing MODEL column must mean the default of the version that wrote the file, never today's: a default change must not re-voice a saved project)
    out[n++] = {core::unit::FxReverb, fx.reverb, 1, kFxValues};
    out[n++] = {core::unit::FxChorus, fx.chorus, 1, kFxParams};
    out[n++] = {core::unit::FxComp, fx.comp, 1, kCompValues};     // (N09: + DUCK DEPTH, RELEASE; B16: + SOURCE; a shorter block loads them as defaults)
    out[n++] = {core::unit::FxAmp, &fx.amp[0][0], kFxParts, kFxParams};
    out[n++] = {core::unit::FxSend, &fx.send[0][0], kFxParts, kSends};   // (retired: written as zeros, read and dropped, for older readers)
    out[n++] = {core::unit::FxPunch, fx.punch, 1, kPunchValues};       // (X10b: a file without it loads the defaults: PUNCH off)
    out[n++] = {core::unit::FxSlot, fx.slots, 1, kSlotValues};         // (X10b: a file without it loads A = DELAY, B = REVERB, as before)
    return n;
}
constexpr int kFxBlocks = 8;
bool gOldFx;   // the file being read is from before COMP's knobs and ROOM's EARLY did what they say (FX is read before every GRND)
uint16_t gOldNotes;   // bit g: Ground g of the file being read is from before a step stored its pitch (issue 1935): its lanes' records end before their home
static_assert(cap::kGrounds <= 16, "a bit a Ground");

// A song from before a step stored its pitch and the chord it was written over (issue 1935). Each step held a position, as its lane counted, and
// SCALE pulled every lane that said FREE. So the song plays as it did: FREE is IN KEY, each lane's home is where it stands, and every step that
// holds a note is written again at its position, over the chord its Ground has there (a rhythm's lane: every step it can play). After sanitize.
static void spellOldNotes(Project& pj) {
    for (int gi = 0; gi < cap::kGrounds; ++gi) {
        if (!(gOldNotes >> gi & 1)) continue;
        Ground& g = pj.grounds[gi];
        for (int l = 0; l < cap::kLanes; ++l) {
            LaneHead& h = g.lanes[l];
            if (h.pitch == (uint8_t)Follow::Free) h.pitch = (uint8_t)Follow::InKey;
            homeLane(pj, g, l);
            const Follow grid = gridOf(lensOf(pj, h, l));
            const int rhythm = h.source == SRC_EUCLID ? h.len : 0;
            for (int i = 0; i < cap::kMaxSteps; ++i) {
                StepCore& s = stepAt(g, l, i);
                if (!stepOn(s) && !stepNote(s) && i >= rhythm) continue;   // (never written: the hand that turns it on writes it then)
                const lens::Spelt sp = lens::atNotch(stepNote(s), grid, laneHome(h), tagAt(g, i));
                setStepNote(s, sp.note);
                setStepMarks(s, sp.marks);
            }
        }
    }
}
constexpr int kFxNow = 1;   // the byte after FX's blocks: they do. A file with no value that an older build heard otherwise goes without it
bool fxMoved(const FxSettings& fx, core::UnitId unit, int index, int16_t v) { return fxFromOld(fx, unit, index, v) != v; }
bool fxMoved(const FxSettings& fx) {
    for (int i = 0; i < kCompValues; ++i) if (fxMoved(fx, core::unit::FxComp, i, fx.comp[i])) return true;
    return fxMoved(fx, core::unit::FxReverb, kFxCharacter, fx.reverb[kFxCharacter]) || fxMoved(fx, core::unit::FxPunch, kPunchAmount, fx.punch[kPunchAmount]);
}
bool fxMoved(const Project& pj) {   // ... or a step's lock, or a move of the song
    for (const Ground& g : pj.grounds)
        for (int i = 0; i < g.nLocks; ++i) {
            core::ParamId p;
            if (lockParam(g.locks[i].key, core::kNoUnit, &p) && fxMoved(pj.fx, p.unit, p.index, g.locks[i].value)) return true;
        }
    for (int i = 0; i < pj.moves.n; ++i) if (fxMoved(pj.fx, pj.moves.v[i].unit, pj.moves.v[i].index, pj.moves.v[i].value)) return true;
    return fxMoved(pj.fx);
}
void putFx(Out& o, const FxSettings& fxIn, bool moved) {
    FxBlock b[kFxBlocks];
    const int n = fxBlocks(const_cast<FxSettings&>(fxIn), b);   // (read only)
    o.u8(n);
    for (int i = 0; i < n; ++i) {
        o.u16(b[i].unit);
        o.u8(b[i].rows);
        o.u8(b[i].cols);
        for (int k = 0; k < b[i].rows * b[i].cols; ++k) o.u16(b[i].v[k]);
    }
    if (moved) o.u8(kFxNow);
}
void getFx(Cur& c, FxSettings& fx) {
    FxBlock b[kFxBlocks];
    const int known = fxBlocks(fx, b), n = c.u8(0);
    for (int i = 0; i < n; ++i) {
        const UnitId unit = (UnitId)c.u16(core::kNoUnit);
        const int rows = c.u8(0), cols = c.u8(0);
        const FxBlock* to = nullptr;
        for (int k = 0; k < known; ++k) if (b[k].unit == unit) to = &b[k];
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < cols; ++k) {
                const bool in = to && r < to->rows && k < to->cols;
                const int16_t v = c.i16(in ? to->v[r * to->cols + k] : 0);
                if (in) to->v[r * to->cols + k] = v;
            }
    }
    if (gOldDecay) fx.reverb[1] = decayFromOld(fx.reverb[1]);   // count-ok: DECAY (isDecay)
    // A compressor that is off, with the ATTACK (10 ms) and RELEASE (150 ms) every project had until 2026-12-22: nobody chose them, so it takes
    // today's when it is first turned on. One that is on keeps what its song was saved with.
    constexpr int kActive = 0, kAttack = 3, kRelease = 4, kMakeup = 5;   // count-ok: COMP's knobs (app/FxParams.cpp kComp)
    if (!fx.comp[kActive] && fx.comp[kAttack] == 85 && fx.comp[kRelease] == 75)
        for (int k = kAttack; k <= kMakeup; ++k) fx.comp[k] = (int16_t)fxDefault(FX_COMP, k);
    gOldFx = c.u8(0) < kFxNow;
    if (!gOldFx) return;
    for (int k = 0; k < kCompValues; ++k) fx.comp[k] = fxFromOld(fx, core::unit::FxComp, k, fx.comp[k]);
    fx.reverb[kFxCharacter] = fxFromOld(fx, core::unit::FxReverb, kFxCharacter, fx.reverb[kFxCharacter]);
    fx.punch[kPunchAmount] = fxFromOld(fx, core::unit::FxPunch, kPunchAmount, fx.punch[kPunchAmount]);
}

// ---- GRND: one section per Ground that differs from a new one
// A lock goes in as what it names: a ParamId against its lane's engine, or a step extra. One the reader would refuse (an engine lock on a
// silent sound) is false here; the writer leaves it out and a load drops it, so a load and a save give back the same bytes.
struct Named { int lane, step, kind, index; UnitId unit; int16_t value; };
bool nameLock(const StepLock& lk, const Project& pj, Named* out) {
    if (lk.pos >= cap::kGroundSteps) return false;
    const int lane = lk.pos / cap::kMaxSteps;
    const UnitId engine = pj.sounds[lane].engine;
    core::ParamId p;
    *out = {lane, lk.pos % cap::kMaxSteps, LK_PARAM, 0, core::kNoUnit, lk.value};
    if (lockParam(lk.key, engine, &p)) {
        if (lockKeyOf(p, engine) != lk.key) return false;
        out->index = p.index;
        out->unit = p.unit;
        return true;
    }
    if (lk.key >= kLockSlot && lk.key < kLockEnd) {
        const int record = (lk.key - kLockSlot) / cap::kFxValues;
        out->unit = pj.sounds[lane].slots.rec[record].effect;
        out->kind = LK_SLOT;
        out->index = record * kSlotStride + (lk.key - kLockSlot) % cap::kFxValues;
        return out->unit != core::kNoUnit;
    }
    const int e = lockStep(lk.key);
    if (e < 0) return false;
    out->kind = LK_STEP;
    out->index = e;
    return true;
}

bool sameStep(const StepCore& a, const StepCore& b) {
    uint64_t x, y;   // (no call: every step of every Ground is looked at)
    static_assert(sizeof(StepCore) == sizeof(x), "read as one number");
    memcpy(&x, &a, sizeof(x));
    memcpy(&y, &b, sizeof(y));
    return x == y;
}
// A step's flags as the file's one byte: the on bit and the marks, as they are stored.
__attribute__((always_inline)) inline uint8_t flagByte(const StepCore& s) { return (uint8_t)((stepOn(s) ? kStepOn : 0) | stepMarks(s)); }
__attribute__((always_inline)) inline void setFlagByte(StepCore& s, int b) { setStepOn(s, b & kStepOn); setStepMarks(s, (uint8_t)b); }
void putGround(Out& o, const Ground& g, int index, const Project& pj) {
    const Ground& z = blank();
    o.u8(index);
    record(o, [&](Out& r) {
        r.u8(g.bars);
        r.u8(g.swing);
        r.u16(g.bpm);
        r.u8(g.rampBars);
        r.u32(g.seed);
        const Progression& p = g.prog;   // H02: the progression, appended (an older file's Ground loads a new one's drone)
        r.u8(p.length); r.u8(p.rate); r.u8(p.wander); r.u8(p.advance); r.u8(p.world); r.u8(p.channel); r.u8(p.turnaround);
        r.u8(cap::kChordSlots);
        r.u8(kChordSlotBytes);
        for (const ChordSlot& s : p.slots) { r.u8(s.degree); r.u8(s.flags); }
        r.u8(g.rest);   // (appended: a file without it rests at a new Ground's level)
        r.u8(fileStack(p.stack)); r.u8(p.spread);   // H03, appended after the slot list (an older file's chord lanes play close triads)
        r.u8(g.fxOff);   // M23, appended (an older file's Grounds have every effect on)
        r.u8(g.flatNinths);
        r.u8(g.fitted);   // W69, appended (an older file's Grounds keep the BARS they have)
        r.u8(g.plainPeak);   // #1149, appended (an older file's Grounds keep the PEAK they had)
        r.u32(g.laneFxOff);   // #1240, appended
        r.u8(cap::kChordSlots);   // #1923, appended: what each chord has of its own (an older file's are a bar each, stacked as the Ground says)
        r.u8(kChordOwnBytes);
        for (const ChordOwn& o : p.own) { r.u8(o.beats); r.u8((uint8_t)o.push); r.u8(o.stack); r.u8(o.voice); r.u8(o.bass); }
    });
    o.u8(cap::kLanes);
    for (const LaneHead& h : g.lanes)
        record(o, [&](Out& r) {
            for (const LaneByte& b : kLaneBytes) {   // (the order is the file's: app/LaneBytes.h)
                if (b.wide == 2) r.u16((uint16_t)laneByteGet(h, b));
                else r.u8((uint8_t)laneByteGet(h, b));
            }
        });
    o.u8(cap::kWorldSlots);
    for (const WorldSetup& w : g.worlds)
        record(o, [&](Out& r) {
            r.u16(w.type);
            r.u8(cap::kWorldKnobs);
            for (uint8_t k : w.knobs) r.u8(k);
            r.u8(w.mischief); r.u8(w.quantize); r.u8(w.cycle); r.u8(w.hear); r.u8(w.grid);
            r.u32(w.seed);
            r.u8(w.shyMischief);   // (appended: an older song's Worlds keep the MISCHIEF they had)
        });
    // One look at each step and lock, and the counts filled in after: a song is packed inside one pass of the main loop (#1661)
    int steps = 0;
    const uint32_t stepsAt = o.n;
    o.u16(0);
    o.u8(kStepBytes);
    for (int i = 0; i < cap::kGroundSteps; ++i) {
        const StepCore& s = g.steps[i];
        if (sameStep(s, z.steps[i])) continue;
        ++steps;
        const uint8_t r[kStepBytes] = {(uint8_t)(i / cap::kMaxSteps), (uint8_t)(i % cap::kMaxSteps), flagByte(s), (uint8_t)stepNote(s), s.vel, s.gate, s.prob, (uint8_t)s.micro, s.energy, s.cond};
        o.raw(r, sizeof(r));   // (whole: a byte at a time looks for room at each)
    }
    o.fill(stepsAt, (uint32_t)steps, sizeof(uint16_t));
    const int nLocks = g.nLocks < cap::kGroundLocks ? g.nLocks : cap::kGroundLocks;
    int locks = 0;
    Named l;
    const uint32_t locksAt = o.n;
    o.u16(0);
    o.u8(kLockBytes);
    for (int i = 0; i < nLocks; ++i) {
        if (!nameLock(g.locks[i], pj, &l)) continue;
        ++locks;
        const uint8_t r[kLockBytes] = {(uint8_t)l.lane, (uint8_t)l.step, (uint8_t)l.kind, (uint8_t)l.index, (uint8_t)l.unit, (uint8_t)(l.unit >> 8), (uint8_t)l.value, (uint8_t)(l.value >> 8)};
        o.raw(r, sizeof(r));
    }
    o.fill(locksAt, (uint32_t)locks, sizeof(uint16_t));
}
void getGround(Cur& c, Project& pj) {
    const int index = c.u8(-1);
    if (index < 0 || index >= cap::kGrounds) return;
    Ground& g = pj.grounds[index];
    makeGround(g);   // a second section for the same Ground replaces the first
    {
        Cur r = c.sub16();
        g.bars = (uint8_t)r.u8(g.bars);
        g.swing = (uint8_t)r.u8(g.swing);
        g.bpm = (uint16_t)r.u16(g.bpm);
        g.rampBars = (uint8_t)r.u8(g.rampBars);
        g.seed = r.u32(g.seed);
        Progression& p = g.prog;
        p.length = (uint8_t)r.u8(p.length); p.rate = (uint8_t)r.u8(p.rate); p.wander = (uint8_t)r.u8(p.wander);
        p.advance = (uint8_t)r.u8(p.advance); p.world = (uint8_t)r.u8(p.world); p.channel = (uint8_t)r.u8(p.channel);
        p.turnaround = (uint8_t)r.u8(p.turnaround);
        const int slots = r.u8(0), slotBytes = r.u8(0);
        for (int i = 0; i < slots && slotBytes > 0; ++i) {
            Cur s = r.sub((uint32_t)slotBytes);
            const int d = s.u8(i < cap::kChordSlots ? p.slots[i].degree : 0);
            const int f = s.u8(i < cap::kChordSlots ? p.slots[i].flags : 0);   // a one-byte slot (before BORROW) has none
            if (i < cap::kChordSlots) { p.slots[i].degree = (uint8_t)d; p.slots[i].flags = (uint8_t)f; }
            s.skip();
        }
        g.rest = (uint8_t)r.u8(g.rest);
        p.stack = fileStack((uint8_t)r.u8(fileStack(p.stack))); p.spread = (uint8_t)r.u8(p.spread);
        g.fxOff = (uint8_t)r.u8(g.fxOff);
        g.flatNinths = r.u8(1) != 0;   // (an older file: decided below, by its steps)
        g.fitted = (uint8_t)r.u8(0);
        g.plainPeak = r.u8(1) != 0;
        g.laneFxOff = r.u32(0);
        const int owns = r.u8(0), ownBytes = r.u8(0);
        for (int i = 0; i < owns && ownBytes > 0; ++i) {
            Cur s = r.sub((uint32_t)ownBytes);
            ChordOwn o{};
            o.beats = (uint8_t)s.u8(0); o.push = (int8_t)s.u8(0); o.stack = (uint8_t)s.u8(0); o.voice = (uint8_t)s.u8(0); o.bass = (uint8_t)s.u8(0);
            if (i < cap::kChordSlots) p.own[i] = o;
            s.skip();
        }
        r.skip();
    }
    const int lanes = c.u8(0);
    for (int i = 0; i < lanes; ++i) {
        Cur r = c.sub16();
        if (i < cap::kLanes) {
            LaneHead& h = g.lanes[i];
            if (r.left < (uint32_t)laneBytesThrough(offsetof(LaneHead, home))) gOldNotes |= (uint16_t)(1u << index);   // (no home: its steps hold positions, spellOldNotes)
            for (const LaneByte& b : kLaneBytes) {   // (a file that ends sooner leaves the rest as a new lane has them)
                const int was = laneByteGet(h, b);
                laneByteSet(h, b, b.wide == 2 ? (int)r.u16((uint16_t)was) : (int)r.u8((uint8_t)was));
            }
        }
        r.skip();
    }
    const int worlds = c.u8(0);
    for (int i = 0; i < worlds; ++i) {
        Cur r = c.sub16();
        if (i < cap::kWorldSlots) {
            WorldSetup& w = g.worlds[i];
            w.type = (UnitId)r.u16(w.type);
            const int knobs = r.u8(0);
            for (int k = 0; k < knobs; ++k) {
                const int v = r.u8(k < cap::kWorldKnobs ? w.knobs[k] : 0);
                if (k < cap::kWorldKnobs) w.knobs[k] = (uint8_t)v;
            }
            w.mischief = (uint8_t)r.u8(w.mischief); w.quantize = (uint8_t)r.u8(w.quantize); w.cycle = (uint8_t)r.u8(w.cycle);
            w.hear = (uint8_t)r.u8(w.hear); w.grid = (uint8_t)r.u8(w.grid);
            w.seed = r.u32(w.seed);
            w.shyMischief = r.u8(1) != 0 && w.type != core::kNoUnit;
        }
        r.skip();
    }
    const int steps = c.u16(0), stepBytes = c.u8(0);
    for (int i = 0; i < steps && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)stepBytes);
        const int lane = r.u8(-1), step = r.u8(-1);
        if (lane >= 0 && lane < cap::kLanes && step >= 0 && step < cap::kMaxSteps) {
            StepCore& s = stepAt(g, lane, step);
            setFlagByte(s, r.u8(flagByte(s))); setStepNote(s, r.u8((uint8_t)stepNote(s))); s.vel = (uint8_t)r.u8(s.vel);
            s.gate = (uint8_t)r.u8(s.gate); s.prob = (uint8_t)r.u8(s.prob); s.micro = (int8_t)r.u8((uint8_t)s.micro);
            s.energy = (uint8_t)r.u8(s.energy); s.cond = (uint8_t)r.u8(s.cond);
        }
        r.skip();
    }
    // Locks resolve against the lane's engine as KIT gave it (KIT is written first). One that names another unit is dropped.
    const int locks = c.u16(0), lockBytes = c.u8(0);
    for (int i = 0; i < locks && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)lockBytes);
        const int lane = r.u8(-1), step = r.u8(-1), kind = r.u8(-1), index = r.u8(-1);
        const UnitId unit = (UnitId)r.u16(core::kNoUnit);
        int16_t value = r.i16(0);
        r.skip();
        if (gOldColour && kind == LK_PARAM && unit == core::unit::Colour && index == engines::colour::BITS) value = engines::colour::bitsFromOld(value);
        if (gOldDecay && kind == LK_PARAM && isDecay(unit, index)) value = decayFromOld(value);
        if (gOldFx && kind == LK_PARAM) value = fxFromOld(pj.fx, unit, index, value);
        if (lane < 0 || lane >= cap::kLanes || step < 0 || step >= cap::kMaxSteps || index < 0) continue;
        int key = -1;
        if (kind == LK_PARAM) key = lockKeyOf({unit, (uint8_t)index}, pj.sounds[lane].engine);
        else if (kind == LK_STEP && index < kLockSteps) key = lockKeyOfStep((LockStep)index);
        else if (kind == LK_SLOT) {
            const int record = index / kSlotStride, value = index % kSlotStride;
            if (record < cap::kLaneFx && value < cap::kFxValues && unit != core::kNoUnit && pj.sounds[lane].slots.rec[record].effect == unit) key = slotLockKey(record, value);
        }
        if (key >= 0) setLock(g, stepPos(lane, step), (uint8_t)key, value);   // (a full step or pool drops it)
    }
    bool ninths = false;
    for (int i = 0; i < g.nLocks; ++i) {
        const StepLock& l = g.locks[i];
        ninths |= l.key == lockKeyOfStep(LS_CHORD) && l.value > 0 && l.value < kChordCount && kChords[l.value].count == kNinth;
    }
    g.flatNinths = g.flatNinths && ninths;
}

// ---- SLIC, LOOP: the used entries, each with its place in the table
// PHRS (F01): the project's phrases, each a record: its slot, id, KIND, length, name, then its steps (only the `len` in use), field by field
void putPhrases(Out& o, const Project& pj) {
    int n = 0;
    for (const Phrase& ph : pj.phrases) n += ph.id != 0;
    o.u8(n);
    for (int k = 0; k < cap::kProjectPhrases; ++k) {
        const Phrase& ph = pj.phrases[k];
        if (!ph.id) continue;
        record(o, [&](Out& r) {
            r.u8(k);
            r.u16(ph.id);
            r.u8(ph.kind);
            const int len = ph.len < cap::kPhraseSteps ? ph.len : cap::kPhraseSteps;
            r.u8(len);
            const int name = textLen(ph.name, kPhraseName - 1);
            r.u8(name);
            r.raw(ph.name, (size_t)name);
            r.u8(kStepBytes - 2);   // (a Ground's step record less its lane and step)
            for (int i = 0; i < len; ++i) {
                const StepCore& st = ph.steps[i];
                r.u8(flagByte(st)); r.u8(stepNote(st)); r.u8(st.vel); r.u8(st.gate); r.u8(st.prob); r.u8(st.micro); r.u8(st.energy); r.u8(st.cond);
            }
        });
    }
}
void getPhrases(Cur& c, Project& pj) {
    const int n = c.u8(0);
    for (int e = 0; e < n && c.in->ok; ++e) {
        Cur r = c.sub16();
        const int at = r.u8(-1);
        if (at >= 0 && at < cap::kProjectPhrases) {
            Phrase& ph = pj.phrases[at];
            memset(&ph, 0, sizeof(ph));
            ph.id = (uint16_t)r.u16(0);
            ph.kind = (uint8_t)r.u8(0);
            const int len = r.u8(0);
            ph.len = (uint8_t)len;
            const int name = r.u8(0);
            for (int i = 0; i < name; ++i) {
                const int ch = r.u8(0);
                if (i < kPhraseName - 1) ph.name[i] = (char)ch;
            }
            const int bytes = r.u8(0);
            for (int i = 0; i < len && r.in->ok; ++i) {
                Cur q = r.sub((uint32_t)bytes);
                if (i < cap::kPhraseSteps) {
                    StepCore& st = ph.steps[i];
                    setFlagByte(st, q.u8(0)); setStepNote(st, q.u8(0)); st.vel = (uint8_t)q.u8(0); st.gate = (uint8_t)q.u8(0);
                    st.prob = (uint8_t)q.u8(0); st.micro = (int8_t)q.u8(0); st.energy = (uint8_t)q.u8(0); st.cond = (uint8_t)q.u8(0);
                }
                q.skip();
            }
        }
        r.skip();
    }
}
// ROW: the song row. `loop`, then the slots (count, record size, records) and the changes (count, record size, records). A change's kind
// and grid are core::LandKind and core::LandGrid by value (append-only); a kind this build lacks is kept (app/Row.h).
constexpr int kRowSlotBytes = 4, kRowEventBytes = 8;
void putRow(Out& o, const Project& pj) {
    o.u8(pj.rowLoop);
    o.u8(pj.rowLen);
    o.u8(kRowSlotBytes);
    for (int i = 0; i < pj.rowLen; ++i) { o.u8(pj.row[i].ground); o.u8(pj.row[i].times); o.u8(pj.row[i].flags); o.u8(pj.row[i].kit); }
    o.u16(pj.nRowEvents);
    o.u8(kRowEventBytes);
    for (int i = 0; i < pj.nRowEvents; ++i) {
        const RowEvent& e = pj.rowEvents[i];
        o.u8(e.slot); o.u16(e.step); o.u8((int)e.what.kind); o.u8((int)e.what.grid); o.u8(e.what.a); o.u16(e.what.v);
    }
}
void getRow(Cur& c, Project& pj) {
    pj.rowLoop = (uint8_t)c.u8(0);
    const int slots = c.u8(0), slotBytes = c.u8(0);
    pj.rowLen = 0;
    for (int i = 0; i < slots && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)slotBytes);
        if (i < cap::kRowSlots) {
            RowSlot& r = pj.row[pj.rowLen++];
            r.ground = (uint8_t)q.u8(0); r.times = (uint8_t)q.u8(1); r.flags = (uint8_t)q.u8(0); r.kit = (uint8_t)q.u8(0);
        }
        q.skip();
    }
    const int events = c.u16(0), eventBytes = c.u8(0);
    pj.nRowEvents = 0;
    for (int i = 0; i < events && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)eventBytes);
        if (pj.nRowEvents < cap::kRowEvents) {
            RowEvent& e = pj.rowEvents[pj.nRowEvents++];
            e.slot = (uint8_t)q.u8(0); e.pad = 0; e.step = (uint16_t)q.u16(0);
            e.what.kind = (core::LandKind)q.u8(0); e.what.grid = (core::LandGrid)q.u8(0); e.what.a = (uint8_t)q.u8(0); e.what.flags = 0;
            e.what.v = (uint16_t)q.u16(0);
        }
        q.skip();
    }
}
// RKIT: the names of the card's kits and the player's own that slots play on (count, bytes a name, the names; a slot says which by place).
void putRowKits(Out& o, const Project& pj) {
    o.u8(cap::kRowKits);
    o.u8((int)sizeof(pj.rowKits[0]));
    constexpr char kFree[sizeof(pj.rowKits[0])] = {};   // (a name no slot plays on any more: a load drops it, so a save does)
    for (int i = 0; i < cap::kRowKits; ++i) o.raw(rowKitUsed(pj, i) ? pj.rowKits[i] : kFree, sizeof(kFree));
}
void getRowKits(Cur& c, Project& pj) {
    const int names = c.u8(0), bytes = c.u8(0);
    memset(pj.rowKits, 0, sizeof(pj.rowKits));
    for (int i = 0; i < names && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)bytes);
        if (i < cap::kRowKits) q.take(pj.rowKits[i], (size_t)bytes < sizeof(pj.rowKits[i]) - 1 ? (size_t)bytes : sizeof(pj.rowKits[i]) - 1);
        q.skip();
    }
}
// AUTO: the song's knob moves (count, record size, records), written after ROW, whose slots they are in.
// A song with a move that jumps has a byte more in each: a build before it reads the rest, and glides there.
constexpr int kMoveBytes = 10;
enum : uint8_t { kMovesSampler = 1, kMovesNow = kMovesSampler };   // what plays, written last. 0 (or nothing): a take kept a sampler's knobs and they played nothing
void putMoves(Out& o, const Project& pj) {
    bool jumps = false;
    for (int i = 0; i < pj.moves.n; ++i) jumps = jumps || pj.moves.v[i].jump;
    o.u16(pj.moves.n);
    o.u8(kMoveBytes + jumps);
    for (int i = 0; i < pj.moves.n; ++i) {
        const SongMove& m = pj.moves.v[i];
        o.u8(m.slot); o.u16(m.step); o.u8((int)m.kind); o.u16(m.unit); o.u8(m.index); o.u8(m.at); o.u16(m.value);
        if (jumps) o.u8(m.jump);
    }
    o.u8(kMovesNow);
}
void getMoves(Cur& c, Project& pj) {
    const int n = c.u16(0), bytes = c.u8(0);
    pj.moves.n = 0;
    for (int i = 0; i < n && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)bytes);
        if (pj.moves.n < cap::kSongMoves) {
            SongMove& m = pj.moves.v[pj.moves.n++];
            m.slot = (uint8_t)q.u8(0); m.step = (uint16_t)(q.u16(0) & 0x7fff); m.kind = (MoveKind)q.u8(0); m.unit = (UnitId)q.u16(0);
            m.index = (uint8_t)q.u8(0); m.at = (uint8_t)q.u8(0); m.value = (int16_t)q.u16(0);
            m.jump = q.u8(0) & 1;
            if (gOldDecay && m.kind == MoveKind::Fx && isDecay(m.unit, m.index)) m.value = decayFromOld(m.value);
            if (gOldFx) m.value = fxFromOld(pj.fx, m.unit, m.index, m.value);
        }
        q.skip();
    }
    if (c.u8(0) >= kMovesSampler) return;
    for (int i = pj.moves.n - 1; i >= 0; --i)   // the song stays as it was heard
        if (pj.moves.v[i].kind == MoveKind::Sound && pj.moves.v[i].unit == core::unit::Sampler) movesCut(pj.moves, i, i + 1);
}
// DECK: the project's own cards (app/Mint.h). The count so far, then a record per card: its id, slot and LIFE, the name's size and the name,
// then its moves (count, record size, records). A move's kind and target are CardDo and CardTarget by value (append-only); sanitize drops
// one this build cannot make.
constexpr int kMintFxBytes = 8;
void putDeck(Out& o, const Project& pj) {
    int n = 0;
    for (const MintedCard& m : pj.minted) n += m.id != 0;
    o.u16(pj.mints);
    o.u8(n);
    for (const MintedCard& m : pj.minted) {
        if (!m.id) continue;
        record(o, [&](Out& r) {
            r.u16(m.id); r.u8(m.slot); r.u8(m.life);
            r.u8((int)sizeof(m.name));
            for (char ch : m.name) r.u8((uint8_t)ch);
            r.u8(m.nFx);
            r.u8(kMintFxBytes);
            for (int i = 0; i < m.nFx; ++i) { const MintFx& f = m.fx[i]; r.u8(f.what); r.u8(f.target); r.u8(f.index); r.u8(f.ramp); r.u16((uint16_t)f.by); r.u16(f.arg); }
        });
    }
}
void getDeck(Cur& c, Project& pj) {
    memset(pj.minted, 0, sizeof(pj.minted));
    pj.mints = (uint16_t)c.u16(0);
    const int n = c.u8(0);
    for (int e = 0, at = 0; e < n && c.in->ok; ++e) {
        Cur r = c.sub16();
        if (at < cap::kMintedCards) {
            MintedCard& m = pj.minted[at++];
            m.id = (uint16_t)r.u16(0); m.slot = (uint8_t)r.u8(0); m.life = (uint8_t)r.u8(0);
            const int chars = r.u8(0);
            for (int i = 0; i < chars && c.in->ok; ++i) { const int ch = r.u8(0); if (i < (int)sizeof(m.name)) m.name[i] = (char)ch; }
            const int moves = r.u8(0), bytes = r.u8(0);
            for (int i = 0; i < moves && c.in->ok; ++i) {
                Cur q = r.sub((uint32_t)bytes);
                if (m.nFx < cap::kMintFx) {
                    MintFx& f = m.fx[m.nFx++];
                    f.what = (uint8_t)q.u8(0xff); f.target = (uint8_t)q.u8(0xff); f.index = (uint8_t)q.u8(0); f.ramp = (uint8_t)q.u8(0);
                    f.by = (int16_t)q.u16(0); f.arg = (uint16_t)q.u16(0);
                }
                q.skip();
            }
        }
        r.skip();
    }
}
void putSlices(Out& o, const Project& pj) {
    int n = 0;
    for (const SliceMap& m : pj.slices) n += m.sample >= 0;
    o.u8(n);
    for (int i = 0; i < kSliceMaps; ++i) {
        const SliceMap& m = pj.slices[i];
        if (m.sample < 0) continue;
        record(o, [&](Out& r) {
            r.u8(i);
            r.u16(m.sample);
            r.u32(m.frames);
            const int count = m.count < kSlices ? m.count : kSlices;
            r.u8(count);
            r.u8(kSliceBytes);
            for (int k = 0; k < count; ++k) {
                r.u32(m.s[k].start);
                r.u8(m.s[k].pitch);
                r.u8(m.s[k].level);
                r.u8(m.s[k].flags);
            }
        });
    }
}
void getSlices(Cur& c, Project& pj) {
    const int n = c.u8(0);
    for (int e = 0; e < n; ++e) {
        Cur r = c.sub16();
        const int i = r.u8(-1);
        if (i >= 0 && i < kSliceMaps) {
            SliceMap& m = pj.slices[i];
            memset(&m, 0, sizeof(m));
            m.sample = r.i16(-1);
            m.frames = r.u32(0);
            const int count = r.u8(0), bytes = r.u8(0);
            int kept = 0;
            for (int k = 0; k < count; ++k) {
                Cur q = r.sub((uint32_t)bytes);
                Slice s = {};
                s.start = q.u32(0);
                s.pitch = (int8_t)q.u8(0);
                s.level = (uint8_t)q.u8(127);
                s.flags = (uint8_t)q.u8(0);
                q.skip();
                if (kept < kSlices) m.s[kept++] = s;
            }
            m.count = (uint8_t)kept;
        }
        r.skip();
    }
}
void putLoops(Out& o, const Project& pj) {
    int n = 0;
    for (const LoopFit& f : pj.loops) n += f.sample >= 0;
    o.u8(n);
    for (int i = 0; i < kLoopFits; ++i) {
        const LoopFit& f = pj.loops[i];
        if (f.sample < 0) continue;
        record(o, [&](Out& r) {
            r.u8(i);
            r.u16(f.sample); r.u16(f.wantS); r.u16(f.wantE);
            r.u8(f.algo); r.u8(f.search); r.u8(f.fadeKey); r.u8(f.corr);
            r.u32(f.frames); r.u32(f.start); r.u32(f.end);
        });
    }
}
void getLoops(Cur& c, Project& pj) {
    const int n = c.u8(0);
    for (int e = 0; e < n; ++e) {
        Cur r = c.sub16();
        const int i = r.u8(-1);
        if (i >= 0 && i < kLoopFits) {
            LoopFit& f = pj.loops[i];
            memset(&f, 0, sizeof(f));
            f.sample = r.i16(-1); f.wantS = r.i16(0); f.wantE = r.i16(0);
            f.algo = (uint8_t)r.u8(0); f.search = (uint8_t)r.u8(0); f.fadeKey = (uint8_t)r.u8(0); f.corr = (uint8_t)r.u8(0);
            f.frames = r.u32(0); f.start = r.u32(0); f.end = r.u32(0);
        }
        r.skip();
    }
}

// ---- SMPL: the lasting name (SampleLib::keyOf) of every sample number the project uses, so another card's numbering finds them.
// Slices, loop points, and the sample of a sound that plays one with its sample locks (playsSample: value 0 and lock key 0).
void markSamples(const Project& pj, int count) {
    samplesUsed(pj, sampleTable().used, count);
    for (const SliceMap& m : pj.slices) if (m.sample >= 0 && m.sample < count) sampleTable().used[m.sample] = true;
    for (const LoopFit& f : pj.loops) if (f.sample >= 0 && f.sample < count) sampleTable().used[f.sample] = true;
}
// SMPL: the lasting name of every sample SampleTable::used marks (set by the caller for `count` samples)
void putMarked(Out& o, const SampleLib* lib, int count) {
    char key[256];
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (sampleTable().used[i]) {
            lib->keyOf(i, key, sizeof(key));
            n += key[0] != 0;
        }
    o.u16(n);
    for (int i = 0; i < count; ++i) {
        if (!sampleTable().used[i]) continue;
        lib->keyOf(i, key, sizeof(key));
        const size_t len = (size_t)textLen(key, 255);
        if (!len) continue;
        o.u16(i);
        o.u8((int)len);
        o.raw(key, len);
    }
}
int sampleCount(const SampleLib* lib) { return lib ? (lib->count < kMaxSamples ? lib->count : kMaxSamples) : 0; }
void putSamples(Out& o, const Project& pj, const SampleLib* lib) {
    markSamples(pj, sampleCount(lib));
    putMarked(o, lib, sampleCount(lib));
}
void putKitSamples(Out& o, const Sound* sounds, const SampleLib* lib) {   // a kit's: the samples its sounds play
    const int count = sampleCount(lib);
    sampleTable().used.reset();
    for (int l = 0; l < cap::kLanes; ++l)
        if (core::playsSample(sounds[l].engine) && sounds[l].params[0] >= 0 && sounds[l].params[0] < count) sampleTable().used[sounds[l].params[0]] = true;
    putMarked(o, lib, count);
}
void getSamples(Cur& c, const SampleLib* lib, int* missing) {
    const int n = c.u16(0);
    char key[256];
    for (int e = 0; e < n && c.in->ok; ++e) {
        const int old = c.i16(-1), len = c.u8(0);
        int got = 0;
        for (int k = 0; k < len; ++k) {
            const int ch = c.u8(-1);
            if (ch >= 0) key[got++] = (char)ch;
        }
        key[got] = 0;
        if (!lib || old < 0 || old >= kMaxSamples) continue;
        const int now = lib->find(key);
        sampleTable().map[old] = (int16_t)now;
        if (now < 0 && missing) ++*missing;
    }
}
void remap(Project& pj) {   // a number SMPL did not name, or one this card lacks: its slices or loop points go
    auto to = [](int s) { return s >= 0 && s < kMaxSamples ? sampleTable().map[s] : (int16_t)-1; };
    for (SliceMap& m : pj.slices)
        if (m.sample >= 0 && (m.sample = to(m.sample)) < 0) m.count = 0;
    for (LoopFit& f : pj.loops)
        if (f.sample >= 0) f.sample = to(f.sample);
    for (int l = 0; l < kLanes; ++l) {   // a sound whose sample this card lacks plays sample 0; a lock to one plays the sound's own
        Sound& so = pj.sounds[l];
        if (!core::playsSample(so.engine)) continue;
        if (so.params[0] >= 0) { const int16_t t = to(so.params[0]); so.params[0] = t < 0 ? 0 : t; }
        for (Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                StepLock& k = g.locks[i];
                if (k.pos / kMaxSteps != l || k.key != 0 || k.value < 0) continue;
                const int16_t t = to(k.value);
                k.value = t < 0 ? so.params[0] : t;
            }
    }
}

// After sanitize: what no section stores goes back to its new value (a free slice map or loop fit, slices past a map's count), so the project a
// file loads is the one it saves back.
void tidy(Project& pj) {
    for (SliceMap& m : pj.slices) {
        if (m.sample < 0) {
            memset(&m, 0, sizeof(m));
            m.sample = -1;
        } else {
            memset(&m.s[m.count], 0, (size_t)(kSlices - m.count) * sizeof(Slice));
        }
    }
    for (LoopFit& f : pj.loops)
        if (f.sample < 0) {
            memset(&f, 0, sizeof(f));
            f.sample = -1;
        }
    Named l;
    for (Ground& g : pj.grounds)   // a lock a later KIT section left nameless (its lane went silent)
        for (int i = g.nLocks - 1; i >= 0; --i)
            if (!nameLock(g.locks[i], pj, &l)) removeLock(g, g.locks[i].pos, g.locks[i].key);
}

void putKit(Out& o, const Sound* sounds, ParamsOf paramsOf, int* sections) {
    section(o, kTagKit, sections, [&](Out& s) {
        s.u8(cap::kLanes);
        for (int l = 0; l < cap::kLanes; ++l) record(s, [&](Out& r) { putSound(r, sounds[l], paramsOf); });
    });
}

// The body, a part a call: what comes before the Grounds, each Ground, and what comes after them in three. False: `part` is past the last.
constexpr int kTailParts = 3;
bool putPart(Out& o, const Project& pj, ParamsOf paramsOf, const SampleLib* lib, int* sections, int* grounds, int part) {
    if (part == 0) {
        section(o, kTagMeta, sections, [&](Out& s) { putMeta(s, pj); });
        putKit(o, pj.sounds, paramsOf, sections);   // ahead of every GRND: a lock resolves against its lane's engine
        section(o, kTagFx, sections, [&](Out& s) { putFx(s, pj.fx, fxMoved(pj)); });
        return true;
    }
    if (const int i = part - 1; i < cap::kGrounds) {
        if (!memcmp(&pj.grounds[i], &blank(), sizeof(Ground))) return true;
        section(o, kTagGround, sections, [&](Out& s) { putGround(s, pj.grounds[i], i, pj); });
        bool plays = false;
        for (int l = 0; l < cap::kLanes && !plays; ++l) plays = lanePlaysOn(pj, pj.grounds[i], l);
        *grounds += plays;   // (a Starter sets all its Grounds up; the slot list counts the ones with something in them)
        return true;
    }
    switch (part - 1 - cap::kGrounds) {
        case 0:
            section(o, kTagSlices, sections, [&](Out& s) { putSlices(s, pj); });
            section(o, kTagLoops, sections, [&](Out& s) { putLoops(s, pj); });
            section(o, kTagSamples, sections, [&](Out& s) { putSamples(s, pj, lib); });
            break;
        case 1: {
            bool phrases = false;
            for (const Phrase& ph : pj.phrases) phrases = phrases || ph.id;
            if (phrases) section(o, kTagPhrases, sections, [&](Out& s) { putPhrases(s, pj); });
            break;
        }
        case kTailParts - 1: {
            if (pj.rowLen || pj.rowLoop) section(o, kTagRow, sections, [&](Out& s) { putRow(s, pj); });   // (LOOP can be set before the first slot is; with neither, the file is as before)
            if (rowNamesKit(pj)) section(o, kTagRowKits, sections, [&](Out& s) { putRowKits(s, pj); });   // (a song on its own sounds and the factory's is the file it was)
            if (pj.rowLen && pj.moves.n) section(o, kTagMoves, sections, [&](Out& s) { putMoves(s, pj); });
            bool deck = pj.mints != 0;   // (the count outlives its cards: a number is never used twice)
            for (const MintedCard& m : pj.minted) deck = deck || m.id;
            if (deck) section(o, kTagDeck, sections, [&](Out& s) { putDeck(s, pj); });   // (after META in the file: the hand is checked against it by sanitize, not by order)
            break;
        }
        default: return false;
    }
    return true;
}

}  // namespace

// The header, once the `bytes` after it are there. The file's size.
static uint32_t putHead(uint8_t* out, uint32_t bytes, uint32_t crc, const char* nameIn, int bpm, int group, int sections, int grounds) {
    Out o(out, (uint32_t)kFileHeaderBytes);
    o.raw("NMPJ", 4);
    o.u16(kFormatVersion);
    o.u16(sections);
    o.u32((uint32_t)kFileHeaderBytes + bytes);
    o.u32(crc);
    char name[sizeof(Project::name)] = {};
    memcpy(name, nameIn, (size_t)textLen(nameIn, (int)sizeof(name) - 1));
    o.raw(name, sizeof(name));
    o.u16(bpm);
    o.u8(grounds);
    o.u8(group);
    return o.n + bytes;
}
// The body `body(out, &sections, &grounds)` writes, and then the header before it. The file's size; 0: it does not fit.
template <class Body> static uint32_t encodeFile(uint8_t* out, uint32_t room, const char* nameIn, int bpm, int group, Body&& body) {
    if (room < (uint32_t)kFileHeaderBytes) return 0;
    int sections = 0, grounds = 0;
    Out b(out + kFileHeaderBytes, room - (uint32_t)kFileHeaderBytes);
    body(b, &sections, &grounds);
    return b.ok ? putHead(out, b.n, crc32(b.mem, b.n), nameIn, bpm, group, sections, grounds) : 0;
}

uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib) {
    ProjectPack pack(out, room);
    while (pack.more(pj, paramsOf, lib)) {}
    return pack.bytes();
}
bool ProjectPack::more(const Project& pj, ParamsOf paramsOf, const SampleLib* lib) {
    if (room_ < (uint32_t)kFileHeaderBytes) return false;
    uint8_t* const body = out_ + kFileHeaderBytes;
    Out o(body, room_ - (uint32_t)kFileHeaderBytes);
    o.n = n_;
    const bool more = putPart(o, pj, paramsOf, lib, &sections_, &grounds_, part_++);
    if (!o.ok) return false;
    crc_ = crc32(body + n_, o.n - n_, crc_);
    n_ = o.n;
    if (!more) bytes_ = putHead(out_, n_, crc_, pj.name, pj.bpm, 0, sections_, grounds_);
    return more;
}

uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib) {
    return encodeFile(out, room, k.name, 0, k.group, [&](Out& o, int* sections, int*) {
        section(o, kTagMeta, sections, [&](Out& s) {   // the name only: a reader gives the rest a new project's values
            const int len = textLen(k.name, (int)sizeof(k.name) - 1);
            s.u8(len);
            s.raw(k.name, (size_t)len);
        });
        putKit(o, k.sounds, paramsOf, sections);
        section(o, kTagFx, sections, [&](Out& s) { putFx(s, k.fx, fxMoved(k.fx)); });
        section(o, kTagSamples, sections, [&](Out& s) { putKitSamples(s, k.sounds, lib); });
    });
}

// The file as it is read, and the header's last byte kept: a kit's group, which a project has no place for.
struct HeadSeen : ByteSource {
    ByteSource& in;
    uint32_t at = 0;
    uint8_t last = 0;
    explicit HeadSeen(ByteSource& i) : in(i) {}
    bool read(void* data, size_t len) override {
        if (!in.read(data, len)) return false;
        constexpr uint32_t kLast = kFileHeaderBytes - 1;
        if (at <= kLast && kLast - at < len) last = ((const uint8_t*)data)[kLast - at];
        at += (uint32_t)len;
        return true;
    }
};

bool readKit(ByteSource& in, Project& scratch, Kit& out, ParamsOf paramsOf, const SampleLib* lib, int* missing) {
    HeadSeen seen(in);
    if (!readProject(seen, scratch, scratch, paramsOf, lib, missing)) return false;
    kitOf(scratch, scratch.name, out);
    out.group = seen.last < kKitGroupCount ? seen.last : 0;
    for (Sound& s : out.sounds) s.stacks = 0;   // (a kit has no steps of its own to keep)
    return true;
}

bool readHeader(ByteSource& in, FileHeader& h) {
    uint8_t b[kFileHeaderBytes];
    if (!in.read(b, sizeof(b))) return false;
    auto u16 = [&](int at) { return (uint16_t)(b[at] | b[at + 1] << 8); };
    auto u32 = [&](int at) { return (uint32_t)u16(at) | (uint32_t)u16(at + 2) << 16; };
    memcpy(h.magic, b, 4);
    h.version = u16(4);
    h.sections = u16(6);
    h.size = u32(8);
    h.crc = u32(12);
    memcpy(h.name, b + 16, sizeof(h.name));
    h.name[sizeof(h.name) - 1] = 0;
    h.bpm = u16(32);
    h.grounds = b[34];
    h.group = b[35];
    return !memcmp(h.magic, "NMPJ", 4) && h.version == kFormatVersion && h.size >= (uint32_t)kFileHeaderBytes && h.size <= kMaxFileBytes;
}

bool readProject(ByteSource& src, Project& scratch, Project& out, ParamsOf paramsOf, const SampleLib* lib, int* missing) {
    if (missing) *missing = 0;
    FileHeader h;
    if (!readHeader(src, h)) return false;
    makeProject(scratch, paramsOf);   // what no section says stays new
    for (int16_t& m : sampleTable().map) m = -1;
    gOldColour = gOldDecay = gOldFx = false;
    gOldNotes = 0;
    bool samples = false, oldKeys = false;
    In in{&src, true, 0};
    Cur body{&in, h.size - (uint32_t)kFileHeaderBytes};
    for (int i = 0; i < h.sections && in.ok; ++i) {
        if (body.left < 12) return false;   // count-ok: a section's frame is 12 bytes
        const uint32_t t = body.u32(0);
        const int version = body.u16(0);
        body.u16(0);   // flags (none yet)
        Cur s = body.sub(body.u32(0));
        if (version == kSectionVersion) {
            if (t == kTagMeta) getMeta(s, scratch);
            else if (t == kTagKit) {
                const int n = s.u8(0);
                for (int k = 0; k < n && in.ok; ++k) {
                    Cur r = s.sub16();
                    if (k < cap::kLanes) {
                        const int made = getSound(r, scratch.sounds[k], paramsOf);
                        gOldColour |= made < kSoundsDrive;
                        oldKeys |= made < kSoundsKeys;
                        gOldDecay |= made < kSoundsTails;
                    }
                    r.skip();
                }
            } else if (t == kTagFx) getFx(s, scratch.fx);
            else if (t == kTagGround) getGround(s, scratch);
            else if (t == kTagSlices) getSlices(s, scratch);
            else if (t == kTagLoops) getLoops(s, scratch);
            else if (t == kTagSamples) { getSamples(s, lib, missing); samples = true; }
            else if (t == kTagPhrases) getPhrases(s, scratch);
            else if (t == kTagRow) getRow(s, scratch);
            else if (t == kTagRowKits) getRowKits(s, scratch);
            else if (t == kTagMoves) getMoves(s, scratch);
            else if (t == kTagDeck) getDeck(s, scratch);
        }
        s.skip();   // the rest of a known section, or all of one this build does not know
    }
    if (!in.ok || body.left != 0 || in.crc != h.crc) return false;
    if (lib && samples) remap(scratch);
    if (scratch.clock == kNoClock) scratch.clock = oldClock(scratch);   // (before CATHODE's lanes become PRISM's)
    sanitize(scratch, paramsOf);
    if (gOldNotes) spellOldNotes(scratch);
    if (gOldColour) {
        keepDriveLocks(scratch);
        keepCompLevel(scratch);
    }
    for (int l = 0; l < cap::kLanes && oldKeys; ++l) keepKeyLevel(scratch, l);
    tidy(scratch);
    oldLfosMove(scratch);
    oldAmpsMove(scratch);
    out = scratch;
    return true;
}

void headerInfo(const FileHeader& h, SlotInfo& out) {
    memcpy(out.name, h.name, sizeof(out.name));
    out.name[sizeof(out.name) - 1] = 0;
    out.usedPatterns = h.grounds;
    out.songs = 0;
    out.bpm = h.bpm;
}

}  // namespace v10

void projectFileInit() { blank(); sampleTable(); }

}  // namespace app
