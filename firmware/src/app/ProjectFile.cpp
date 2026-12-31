#include "app/LaneBytes.h"
#include "app/ProjectFile.h"

#include "app/Kit.h"

#include <stddef.h>
#include <string.h>
#include <strings.h>

#include "app/CostBridge.h"
#include "app/FxParams.h"
#include "app/Row.h"
#include "app/SongMoves.h"
#include "app/OldAmp.h"
#include "engines/ColourParams.h"
#include "engines/Prism.h"
#include "engines/Registry.h"

namespace app {

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the project file is little-endian (host and Cortex-M7 both are)"
#endif

// STACK in the file: 2 and 3 are swapped from the code's numbers.
static uint8_t fileStack(uint8_t stack) {
    if (stack == STACK_NINTH) return STACK_FLAT_NINTH;
    if (stack == STACK_FLAT_NINTH) return STACK_NINTH;
    return stack;
}

static void sanitizeTodaysPages(Project& pj) {
    auto clampPage = [](int16_t* v, int page) {
        for (int i = 0; i < kParamsPerPage; ++i) {
            const ParamDef& d = pageDef(page).p[i];
            if (d.unit == Unit::Sample) continue;   // the file's SMPL remap owns it
            if (v[i] < d.min) v[i] = (int16_t)d.min;
            if (v[i] > d.max) v[i] = (int16_t)d.max;
        }
    };
    for (int i = 0; i < kSounds; ++i) {
        Sound& so = pj.sounds[i];
        if (so.engine == core::unit::Sampler) {
            for (int g = 0; g < kLanePages; ++g) clampPage(so.params + g * kParamsPerPage, kLanePageIds[g]);
            clampPage(so.params + PG_GLOB * kParamsPerPage, PG_GLOB);
        }
    }
}

bool readProject(ByteSource& in, Project& scratch, Project& out, SampleLib* lib, int* missing) {
    const bool ok = readProject(in, scratch, out, engines::paramsOf, lib, missing);
    if (ok) sanitizeTodaysPages(out);
    return ok;
}
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, const SampleLib* lib) {
    return encodeProject(pj, out, room, engines::paramsOf, lib);
}
ProjectReader::Part readPart(ProjectReader& r, ByteSource& src, Project& into, SampleLib* lib) {
    const ProjectReader::Part p = r.more(src, into, engines::paramsOf, lib);
    if (p == ProjectReader::Part::Whole) sanitizeTodaysPages(into);
    return p;
}
bool packMore(ProjectPack& pack, const Project& pj, const SampleLib* lib) {
    return pack.more(pj, engines::paramsOf, lib);
}
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, const SampleLib* lib) {
    return encodeKit(k, out, room, engines::paramsOf, lib);
}
bool readKit(ByteSource& in, Project& scratch, Kit& out, SampleLib* lib, int* missing) {
    if (!readKit(in, scratch, out, engines::paramsOf, lib, missing)) return false;
    const uint8_t group = out.group;
    sanitizeTodaysPages(scratch);
    kitOf(scratch, scratch.name, out);
    out.group = group;
    return true;
}
void sanitize(Project& pj) {
    sanitize(pj, engines::paramsOf);
    sanitizeTodaysPages(pj);
}

namespace {

static_assert(cap::kLanes <= 255 && cap::kMaxSteps <= 256 && cap::kWorldSlots <= 255 && cap::kGrounds <= 255,
              "a lane, a step, a slot and a Ground are a byte each");
static_assert(cap::kSoundParams <= 255 && cap::kColourParams <= 255 && cap::kListenPoints <= 255 &&
                  cap::kWorldKnobs <= 255 && cap::kChordSlots <= 255,
              "counts stored as bytes");
static_assert(cap::kGroundSteps <= 65535 && cap::kGroundLocks <= 65535, "a Ground's step and lock counts are 16 bits");
static_assert(kSliceMaps <= 255 && kLoopFits <= 255 && kSlices <= 255, "slice and loop tables are counted in bytes");

// Move it when a section's payload changes meaning: an older reader then skips it. Appending a field needs no move.
constexpr uint16_t kSectionVersion = 1;
constexpr int kStepBytes = 10, kLockBytes = 8, kMoverBytes = 14, kSlotBytes = 2 + 2 * cap::kFxValues, kSliceBytes = 7,
              kChordSlotBytes = 2, kChordOwnBytes = 5;
// append-only. SLOT: a value of the lane's own effect (index: record * kSlotStride + value; the unit is the effect)
enum LockKind : uint8_t { LK_PARAM, LK_STEP, LK_SLOT };
constexpr int kSkipChunk = 64;
constexpr int kFrameBytes = 12;   // before a section: tag, version, flags, length

// Lengths, the header's size and CRC are filled in after.
struct Out {
    uint8_t* mem;
    uint32_t room, n = 0;
    bool ok = true;   // false once a byte found no room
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
    void u16(int v) {
        u8(v & 0xFF);
        u8((v >> 8) & 0xFF);
    }
    void u32(uint32_t v) {
        u16((int)(v & 0xFFFF));
        u16((int)(v >> 16));
    }
    void fill(uint32_t at, uint32_t v, int bytes) {
        if (ok)
            for (int i = 0; i < bytes; ++i) mem[at + (uint32_t)i] = (uint8_t)(v >> (8 * i));
    }
};
template <class F>
void record(Out& o, F&& f) {   // u16 length, then the payload
    o.u16(0);
    const uint32_t from = o.n;
    f(o);
    o.fill(from - (uint32_t)sizeof(uint16_t), o.n - from, sizeof(uint16_t));
}
template <class F>
void section(Out& o, uint32_t t, int* count, F&& f) {
    o.u32(t);
    o.u16(kSectionVersion);
    o.u16(0);   // flags
    o.u32(0);
    const uint32_t from = o.n;
    f(o);
    o.fill(from - (uint32_t)sizeof(uint32_t), o.n - from, sizeof(uint32_t));
    ++*count;
}

// A cursor over a bounded span. Reading past its end gives the default (an older record), leftover bytes are skipped (a
// newer one); a span longer than its parent fails the file.
struct In {
    ByteSource* src;
    bool ok;
    uint32_t crc;
    int steps = 0;   // META's kStepsNow; 0: it does not say
    bool raw(void* p, size_t n) {
        if (ok && !src->read(p, n)) ok = false;
        if (ok) crc = core::crc32(p, n, crc);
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
    int u8(int def) {
        uint8_t b;
        return take(&b, 1) ? b : def;
    }
    int u16(int def) {
        uint16_t v;
        return take(&v, 2) ? v : def;
    }   // little-endian: checked above
    uint32_t u32(uint32_t def) {
        uint32_t v;
        return take(&v, 4) ? v : def;
    }
    int16_t i16(int def) { return (int16_t)u16((uint16_t)def); }
    Cur sub(uint32_t len) {
        if (len > left) {
            in->ok = false;
            return {in, 0};
        }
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

// Must be exactly makeGround's bytes: the reader starts every Ground from that. Made by projectFileInit.
Ground* gBlank = nullptr;
const Ground& blank() {
    if (!gBlank) {
        gBlank = new Ground;
        makeGround(*gBlank);
    }
    return *gBlank;
}
// 8.5 KB, made by projectFileInit.
struct SampleTable {
    SampleSet used;
    int16_t map[kMaxSamples];
};
SampleTable& sampleTable() {
    static SampleTable* t = nullptr;
    if (!t) t = new SampleTable();
    return *t;
}
// What a sound's values mean. A file below kSoundsOldest is refused, not misread.
constexpr int kSoundsNow = 5, kSoundsOldest = 4;   // 5: a mover's FADE is a reading's GLIDE too
// Marks a song that must sound as an older one: nothing plays that way now, so it is refused.
void noOldMark(Cur& c) {
    if (c.u8(0)) c.in->ok = false;
}
constexpr int kNoOldMark = 0, kTodays = 1;   // what older builds take for "as today"

int textLen(const char* s, int max) {   // strnlen is not in every C library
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

// What a song's steps mean, in META. 1: a step under a rhythm waits. 0: it flips the rhythm's hit, and a song with such
// a lane is refused (getGround).
constexpr int kStepsNow = 1;

// A lane's or the mix's: count, record size, records.
void putMovers(Out& o, const Mover (&all)[cap::kMovers]) {
    o.u8(cap::kMovers);
    o.u8(kMoverBytes);
    for (const Mover& m : all) {
        o.u8(m.source);
        o.u8(m.target);
        o.u8(m.start);
        o.u8(m.follow);
        for (int v : {(int)m.depth, (int)m.rate, (int)m.skew, (int)m.phase, (int)m.fade}) o.u16(v);
    }
}
void getMovers(Cur& c, Mover (&all)[cap::kMovers], int mark) {   // `mark`: what the sound's values mean
    const int movers = c.u8(0), each = c.u8(0);
    for (int i = 0; i < movers; ++i) {
        Cur r = c.sub((uint32_t)each);
        if (i < cap::kMovers) {
            Mover& m = all[i];
            m.source = (uint8_t)r.u8(0);
            m.target = (uint8_t)r.u8(0);
            m.start = (uint8_t)r.u8(0);
            m.follow = (uint8_t)r.u8(0);
            m.depth = r.i16(0);
            m.rate = r.i16(0);
            m.skew = r.i16(0);
            m.phase = (uint16_t)r.u16(0);
            m.fade = (uint16_t)r.u16(0);
            if (mark < 5 && !isWave(m.source)) m.fade = 0;   // before mark 5 a reading had no GLIDE
        }
        r.skip();
    }
}
void putMeta(Out& o, const Project& pj) {
    const int len = textLen(pj.name, (int)sizeof(pj.name) - 1);
    o.u8(len);
    o.raw(pj.name, (size_t)len);
    o.u16(pj.bpm);
    o.u8(pj.swing);
    o.u8(pj.key);
    o.u8(pj.scale);
    o.u8(pj.master);
    o.u8(pj.tempRelease);   // appended from here on
    o.u8(pj.tempLand);
    for (uint16_t id : pj.hand) o.u16(id);
    o.u8(pj.kit);
    o.u8(0);   // unused
    o.u8(pj.loud);
    o.u8(kStepsNow);
    o.u8(pj.hears);
    o.u8(pj.lineGain);
    o.u8(pj.lineSide);
}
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
    c.u8(0);   // unused
    pj.loud = (uint8_t)c.u8(0);
    c.in->steps = c.u8(0);
    if (c.in->steps > kStepsNow) c.in->ok = false;   // a later build's steps, unknown here
    pj.hears = (uint8_t)c.u8(0);
    pj.lineGain = (uint8_t)c.u8(0);
    pj.lineSide = (uint8_t)c.u8(0);
}
// Fills values an effect does not have, so a knob appended later takes its default.
constexpr int kNoValue = INT16_MIN;
// Records of kOldFxBytes have 0 there, but four effects have a ninth knob whose default is not 0.
constexpr int kOldFxBytes = 22, kNinth = 8;   // ROOM DIFFUSION, PHASER STAGES, STUTTER LUCK, ICE TONE
constexpr bool ninthRestsUp(UnitId e) {
    return e == core::unit::LaneRoom || e == core::unit::LanePhaser || e == core::unit::LaneStutter ||
        e == core::unit::LaneIce;
}
void getLaneEffect(Cur& r, int bytes, fx::lane::Record& rec, ParamsOf paramsOf) {
    rec.effect = (UnitId)r.u16(core::kNoUnit);
    int n = 0;
    const core::ParamDef* defs = rec.effect != core::kNoUnit ? paramsOf(rec.effect, &n) : nullptr;
    for (int k = 0; k < cap::kFxValues; ++k) {
        int v = r.i16(kNoValue);
        if (bytes <= kOldFxBytes && k == kNinth && ninthRestsUp(rec.effect)) v = kNoValue;
        rec.v[k] = (int16_t)(v != kNoValue ? v : k < n ? defs[k].def : 0);
    }
}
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
    o.u8(0);   // unused
    o.u8(0);
    o.u8(s.role);
    o.u16(s.trim);
    o.u8(kSoundsNow);
    o.u8(kNoOldMark);   // unused
    putMovers(o, s.movers);
    const bool own = s.slots.any() || s.slots.order;
    o.u8(own ? cap::kLaneFx : 0);   // the lane's own effects
    if (own) {   // no early return: the sends come after
        o.u8(kSlotBytes);
        o.u8(s.slots.order);
        for (const fx::lane::Record& r : s.slots.rec) {
            int n = cap::kFxValues;   // an effect this build lacks keeps every value
            if (r.effect != core::kNoUnit) paramsOf(r.effect, &n);
            o.u16(r.effect);
            for (int k = 0; k < cap::kFxValues; ++k) o.u16(k < n ? r.v[k] : kNoValue);
        }
    }
    o.u8(s.out.ch);   // appended: missing reads as 0
    o.u8(s.out.note);
    o.u8(s.out.plays);
    o.u8(s.out.patch);
    o.u8((uint8_t)s.slots.choke);
}
void getSound(Cur& c, Sound& s, ParamsOf paramsOf) {
    const uint8_t ch = s.midiCh, note = s.midiNote;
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
    c.sub((uint32_t)(n * bytes)).skip();
    const int role = c.u8(0);
    s.trim = c.i16(0);
    s.role = isSoundRole((uint8_t)role) ? (uint8_t)role : 0;   // unknown: NONE
    const int mark = c.u8(0);
    if (mark < kSoundsOldest) c.in->ok = false;
    noOldMark(c);
    getMovers(c, s.movers, mark);
    const int slots = c.u8(0), wide = slots ? c.u8(0) : 0;
    if (slots) s.slots.order = (uint8_t)c.u8(0);
    for (int i = 0; i < slots; ++i) {
        Cur r = c.sub((uint32_t)wide);
        if (i < cap::kLaneFx) getLaneEffect(r, wide, s.slots.rec[i], paramsOf);
        r.skip();
    }
    s.out.ch = (uint8_t)c.u8(0);
    s.out.note = (uint8_t)c.u8(0);
    s.out.plays = (uint8_t)c.u8(0);
    s.out.patch = (uint8_t)c.u8(0);
    s.slots.choke = (int16_t)c.u8(0);
}

struct FxBlock {
    UnitId unit;
    int16_t* v;
    int rows, cols;
};
int fxBlocks(FxSettings& fx, FxBlock* out) {
    int n = 0;
    // a missing MODEL column must keep the default of the version that wrote the file: a new default would re-voice a
    // saved project
    out[n++] = {core::unit::FxDelay, fx.delay, 1, kFxValues};
    out[n++] = {core::unit::FxReverb, fx.reverb, 1, kFxValues};
    out[n++] = {core::unit::FxChorus, fx.chorus, 1, kFxParams};
    out[n++] = {core::unit::FxComp, fx.comp, 1, kCompValues};
    out[n++] = {core::unit::FxAmp, &fx.amp[0][0], kFxParts, kFxParams};
    // retired: zeros for older readers, read and dropped
    out[n++] = {core::unit::FxSend, &fx.send[0][0], kFxParts, kSends};
    out[n++] = {core::unit::FxPunch, fx.punch, 1, kPunchValues};
    out[n++] = {core::unit::FxSlot, fx.slots, 1, kSlotValues};
    return n;
}
constexpr int kFxBlocks = 8;
void putFx(Out& o, const FxSettings& fxIn) {
    FxBlock b[kFxBlocks];
    const int n = fxBlocks(const_cast<FxSettings&>(fxIn), b);   // read only
    o.u8(n);
    for (int i = 0; i < n; ++i) {
        o.u16(b[i].unit);
        o.u8(b[i].rows);
        o.u8(b[i].cols);
        for (int k = 0; k < b[i].rows * b[i].cols; ++k) o.u16(b[i].v[k]);
    }
    o.u8(kTodays);
}
void getFx(Cur& c, FxSettings& fx) {
    FxBlock b[kFxBlocks];
    const int known = fxBlocks(fx, b), n = c.u8(0);
    for (int i = 0; i < n; ++i) {
        const UnitId unit = (UnitId)c.u16(core::kNoUnit);
        const int rows = c.u8(0), cols = c.u8(0);
        const FxBlock* to = nullptr;
        for (int k = 0; k < known; ++k)
            if (b[k].unit == unit) to = &b[k];
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < cols; ++k) {
                const bool in = to && r < to->rows && k < to->cols;
                const int16_t v = c.i16(in ? to->v[r * to->cols + k] : 0);
                if (in) to->v[r * to->cols + k] = v;
            }
    }
}

// A lock is stored as what it names. False: the reader would refuse it (an engine lock on a silent sound), so it is not
// written.
struct Named {
    int lane, step, kind, index;
    UnitId unit;
    int16_t value;
};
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
    uint64_t x, y;   // no call: every step of every Ground is compared
    static_assert(sizeof(StepCore) == sizeof(x), "read as one number");
    memcpy(&x, &a, sizeof(x));
    memcpy(&y, &b, sizeof(y));
    return x == y;
}
__attribute__((always_inline)) inline uint8_t flagByte(const StepCore& s) {
    return (uint8_t)((stepOn(s) ? kStepOn : 0) | stepMarks(s));
}
__attribute__((always_inline)) inline void setFlagByte(StepCore& s, int b) {
    setStepOn(s, b & kStepOn);
    setStepMarks(s, (uint8_t)b);
}
void putGround(Out& o, const Ground& g, int index, const Project& pj) {
    const Ground& z = blank();
    o.u8(index);
    record(o, [&](Out& r) {
        r.u8(g.bars);
        r.u8(g.swing);
        r.u16(g.bpm);
        r.u8(g.rampBars);
        r.u32(g.seed);
        const Progression& p = g.prog;   // appended from here on
        r.u8(p.length);
        r.u8(p.rate);
        r.u8(p.wander);
        r.u8(p.advance);
        r.u8(p.world);
        r.u8(p.channel);
        r.u8(p.turnaround);
        r.u8(cap::kChordSlots);
        r.u8(kChordSlotBytes);
        for (const ChordSlot& s : p.slots) {
            r.u8(s.degree);
            r.u8(s.flags);
        }
        r.u8(g.rest);
        r.u8(fileStack(p.stack));
        r.u8(p.spread);
        r.u8(g.fxOff);
        r.u8(kNoOldMark);   // unused
        r.u8(g.fitted);
        r.u8(kNoOldMark);   // unused
        r.u32(g.laneFxOff);
        r.u8(cap::kChordSlots);   // absent: a bar each, stacked as the Ground says
        r.u8(kChordOwnBytes);
        for (const ChordOwn& o : p.own) {
            r.u8(o.beats);
            r.u8((uint8_t)o.push);
            r.u8(o.stack);
            r.u8(o.voice);
            r.u8(o.bass);
        }
    });
    o.u8(cap::kLanes);
    for (const LaneHead& h : g.lanes)
        record(o, [&](Out& r) {
            for (const LaneByte& b : kLaneBytes) {   // app/LaneBytes.h order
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
            r.u8(w.mischief);
            r.u8(w.quantize);
            r.u8(w.cycle);
            r.u8(w.hear);
            r.u8(w.grid);
            r.u32(w.seed);
            r.u8(kNoOldMark);   // unused
        });
    // One pass: a song is packed inside one pass of the main loop.
    int steps = 0;
    const uint32_t stepsAt = o.n;
    o.u16(0);
    o.u8(kStepBytes);
    for (int i = 0; i < cap::kGroundSteps; ++i) {
        const StepCore& s = g.steps[i];
        if (sameStep(s, z.steps[i])) continue;
        ++steps;
        const uint8_t r[kStepBytes] = {(uint8_t)(i / cap::kMaxSteps),
                                       (uint8_t)(i % cap::kMaxSteps),
                                       flagByte(s),
                                       (uint8_t)stepNote(s),
                                       s.vel,
                                       s.gate,
                                       s.prob,
                                       (uint8_t)s.micro,
                                       s.energy,
                                       s.cond};
        o.raw(r, sizeof(r));   // whole: checks for room once, not at each byte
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
        const uint8_t r[kLockBytes] = {(uint8_t)l.lane,  (uint8_t)l.step,        (uint8_t)l.kind,
                                       (uint8_t)l.index, (uint8_t)l.unit,        (uint8_t)(l.unit >> 8),
                                       (uint8_t)l.value, (uint8_t)(l.value >> 8)};
        o.raw(r, sizeof(r));
    }
    o.fill(locksAt, (uint32_t)locks, sizeof(uint16_t));
}
void getGround(Cur& c, Project& pj) {
    const int index = c.u8(-1);
    if (index < 0 || index >= cap::kGrounds) return;
    Ground& g = pj.grounds[index];
    makeGround(g);   // a second section replaces the first
    {
        Cur r = c.sub16();
        g.bars = (uint8_t)r.u8(g.bars);
        g.swing = (uint8_t)r.u8(g.swing);
        g.bpm = (uint16_t)r.u16(g.bpm);
        g.rampBars = (uint8_t)r.u8(g.rampBars);
        g.seed = r.u32(g.seed);
        Progression& p = g.prog;
        p.length = (uint8_t)r.u8(p.length);
        p.rate = (uint8_t)r.u8(p.rate);
        p.wander = (uint8_t)r.u8(p.wander);
        p.advance = (uint8_t)r.u8(p.advance);
        p.world = (uint8_t)r.u8(p.world);
        p.channel = (uint8_t)r.u8(p.channel);
        p.turnaround = (uint8_t)r.u8(p.turnaround);
        const int slots = r.u8(0), slotBytes = r.u8(0);
        for (int i = 0; i < slots && slotBytes > 0; ++i) {
            Cur s = r.sub((uint32_t)slotBytes);
            const int d = s.u8(i < cap::kChordSlots ? p.slots[i].degree : 0);
            const int f = s.u8(i < cap::kChordSlots ? p.slots[i].flags : 0);   // a one-byte slot has none
            if (i < cap::kChordSlots) {
                p.slots[i].degree = (uint8_t)d;
                p.slots[i].flags = (uint8_t)f;
            }
            s.skip();
        }
        g.rest = (uint8_t)r.u8(g.rest);
        p.stack = fileStack((uint8_t)r.u8(fileStack(p.stack)));
        p.spread = (uint8_t)r.u8(p.spread);
        g.fxOff = (uint8_t)r.u8(g.fxOff);
        noOldMark(r);
        g.fitted = (uint8_t)r.u8(0);
        noOldMark(r);
        g.laneFxOff = r.u32(0);
        const int owns = r.u8(0), ownBytes = r.u8(0);
        for (int i = 0; i < owns && ownBytes > 0; ++i) {
            Cur s = r.sub((uint32_t)ownBytes);
            ChordOwn o{};
            o.beats = (uint8_t)s.u8(0);
            o.push = (int8_t)s.u8(0);
            o.stack = (uint8_t)s.u8(0);
            o.voice = (uint8_t)s.u8(0);
            o.bass = (uint8_t)s.u8(0);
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
            // no home: its steps hold positions in a scale, not pitches
            if (r.left < (uint32_t)laneBytesThrough(offsetof(LaneHead, home))) c.in->ok = false;
            for (const LaneByte& b : kLaneBytes) {   // what a shorter file lacks stays new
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
            w.mischief = (uint8_t)r.u8(w.mischief);
            w.quantize = (uint8_t)r.u8(w.quantize);
            w.cycle = (uint8_t)r.u8(w.cycle);
            w.hear = (uint8_t)r.u8(w.hear);
            w.grid = (uint8_t)r.u8(w.grid);
            w.seed = r.u32(w.seed);
            noOldMark(r);
        }
        r.skip();
    }
    const int steps = c.u16(0), stepBytes = c.u8(0);
    for (int i = 0; i < steps && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)stepBytes);
        const int lane = r.u8(-1), step = r.u8(-1);
        if (lane >= 0 && lane < cap::kLanes && step >= 0 && step < cap::kMaxSteps) {
            StepCore& s = stepAt(g, lane, step);
            setFlagByte(s, r.u8(flagByte(s)));
            setStepNote(s, r.u8((uint8_t)stepNote(s)));
            s.vel = (uint8_t)r.u8(s.vel);
            s.gate = (uint8_t)r.u8(s.gate);
            s.prob = (uint8_t)r.u8(s.prob);
            s.micro = (int8_t)r.u8((uint8_t)s.micro);
            s.energy = (uint8_t)r.u8(s.energy);
            s.cond = (uint8_t)r.u8(s.cond);
            if (c.in->steps < kStepsNow && g.lanes[lane].under == SRC_EUCLID && step < g.lanes[lane].len && stepOn(s))
                c.in->ok = false;
        }
        r.skip();
    }
    // Locks resolve against the lane's engine, so KIT must come first in the file. A lock on another unit is dropped.
    const int locks = c.u16(0), lockBytes = c.u8(0);
    for (int i = 0; i < locks && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)lockBytes);
        const int lane = r.u8(-1), step = r.u8(-1), kind = r.u8(-1), index = r.u8(-1);
        const UnitId unit = (UnitId)r.u16(core::kNoUnit);
        const int16_t value = r.i16(0);
        r.skip();
        if (lane < 0 || lane >= cap::kLanes || step < 0 || step >= cap::kMaxSteps || index < 0) continue;
        int key = -1;
        if (kind == LK_PARAM) key = lockKeyOf({unit, (uint8_t)index}, pj.sounds[lane].engine);
        else if (kind == LK_STEP && index < kLockSteps) key = lockKeyOfStep((LockStep)index);
        else if (kind == LK_SLOT) {
            const int record = index / kSlotStride, value = index % kSlotStride;
            if (record < cap::kLaneFx && value < cap::kFxValues && unit != core::kNoUnit &&
                pj.sounds[lane].slots.rec[record].effect == unit)
                key = slotLockKey(record, value);
        }
        if (key >= 0) setLock(g, stepPos(lane, step), (uint8_t)key, value);   // a full step or pool drops it
    }
}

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
            r.u8(kStepBytes - 2);   // a step record less its lane and step
            for (int i = 0; i < len; ++i) {
                const StepCore& st = ph.steps[i];
                r.u8(flagByte(st));
                r.u8(stepNote(st));
                r.u8(st.vel);
                r.u8(st.gate);
                r.u8(st.prob);
                r.u8(st.micro);
                r.u8(st.energy);
                r.u8(st.cond);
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
                    setFlagByte(st, q.u8(0));
                    setStepNote(st, q.u8(0));
                    st.vel = (uint8_t)q.u8(0);
                    st.gate = (uint8_t)q.u8(0);
                    st.prob = (uint8_t)q.u8(0);
                    st.micro = (int8_t)q.u8(0);
                    st.energy = (uint8_t)q.u8(0);
                    st.cond = (uint8_t)q.u8(0);
                }
                q.skip();
            }
        }
        r.skip();
    }
}
// `loop`, then the slots and the changes. A change's kind and grid are core::LandKind and LandGrid by value:
// append-only. An unknown kind is kept.
constexpr int kRowSlotBytes = 4, kRowEventBytes = 8;
void putRow(Out& o, const Project& pj) {
    o.u8(pj.rowLoop);
    o.u8(pj.rowLen);
    o.u8(kRowSlotBytes);
    for (int i = 0; i < pj.rowLen; ++i) {
        o.u8(pj.row[i].ground);
        o.u8(pj.row[i].times);
        o.u8((uint8_t)pj.row[i].move);
        o.u8(pj.row[i].kit);
    }
    o.u16(pj.nRowEvents);
    o.u8(kRowEventBytes);
    for (int i = 0; i < pj.nRowEvents; ++i) {
        const RowEvent& e = pj.rowEvents[i];
        o.u8(e.slot);
        o.u16(e.step);
        o.u8((int)e.what.kind);
        o.u8((int)e.what.grid);
        o.u8(e.what.a);
        o.u16(e.what.v);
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
            r.ground = (uint8_t)q.u8(0);
            r.times = (uint8_t)q.u8(1);
            r.move = (int8_t)q.u8(0);
            r.kit = (uint8_t)q.u8(0);
        }
        q.skip();
    }
    const int events = c.u16(0), eventBytes = c.u8(0);
    pj.nRowEvents = 0;
    for (int i = 0; i < events && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)eventBytes);
        if (pj.nRowEvents < cap::kRowEvents) {
            RowEvent& e = pj.rowEvents[pj.nRowEvents++];
            e.slot = (uint8_t)q.u8(0);
            e.pad = 0;
            e.step = (uint16_t)q.u16(0);
            e.what.kind = (core::LandKind)q.u8(0);
            e.what.grid = (core::LandGrid)q.u8(0);
            e.what.a = (uint8_t)q.u8(0);
            e.what.flags = 0;
            e.what.v = (uint16_t)q.u16(0);
        }
        q.skip();
    }
}
// The names of the kits slots play on; a slot names its kit by place.
void putRowKits(Out& o, const Project& pj) {
    o.u8(cap::kRowKits);
    o.u8((int)sizeof(pj.rowKits[0]));
    constexpr char kFree[sizeof(pj.rowKits[0])] = {};
    for (int i = 0; i < cap::kRowKits; ++i) o.raw(rowKitUsed(pj, i) ? pj.rowKits[i] : kFree, sizeof(kFree));
}
void getRowKits(Cur& c, Project& pj) {
    const int names = c.u8(0), bytes = c.u8(0);
    memset(pj.rowKits, 0, sizeof(pj.rowKits));
    for (int i = 0; i < names && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)bytes);
        if (i < cap::kRowKits)
            q.take(pj.rowKits[i],
                   (size_t)bytes < sizeof(pj.rowKits[i]) - 1 ? (size_t)bytes : sizeof(pj.rowKits[i]) - 1);
        q.skip();
    }
}
// Must follow ROW, whose slots they are in. If any move jumps, each record has one more byte: an older build glides
// there.
constexpr int kMoveBytes = 10;
void putMoves(Out& o, const Project& pj) {
    bool jumps = false;
    for (int i = 0; i < pj.moves.n; ++i) jumps = jumps || pj.moves.v[i].jump;
    o.u16(pj.moves.n);
    o.u8(kMoveBytes + jumps);
    for (int i = 0; i < pj.moves.n; ++i) {
        const SongMove& m = pj.moves.v[i];
        o.u8(m.slot);
        o.u16(m.step);
        o.u8((int)m.kind);
        o.u16(m.unit);
        o.u8(m.index);
        o.u8(m.at);
        o.u16(m.value);
        if (jumps) o.u8(m.jump);
    }
    o.u8(kTodays);
}
void getMoves(Cur& c, Project& pj) {
    const int n = c.u16(0), bytes = c.u8(0);
    pj.moves.n = 0;
    for (int i = 0; i < n && c.in->ok; ++i) {
        Cur q = c.sub((uint32_t)bytes);
        if (pj.moves.n < cap::kSongMoves) {
            SongMove& m = pj.moves.v[pj.moves.n++];
            m.slot = (uint8_t)q.u8(0);
            m.step = (uint16_t)(q.u16(0) & 0x7fff);
            m.kind = (MoveKind)q.u8(0);
            m.unit = (UnitId)q.u16(0);
            m.index = (uint8_t)q.u8(0);
            m.at = (uint8_t)q.u8(0);
            m.value = (int16_t)q.u16(0);
            m.jump = q.u8(0) & 1;
        }
        q.skip();
    }
}
// The project's own cards (app/Mint.h). A move's kind and target are CardDo and CardTarget by value: append-only.
// sanitize drops one this build cannot make.
constexpr int kMintFxBytes = 8;
void putDeck(Out& o, const Project& pj) {
    int n = 0;
    for (const MintedCard& m : pj.minted) n += m.id != 0;
    o.u16(pj.mints);
    o.u8(n);
    for (const MintedCard& m : pj.minted) {
        if (!m.id) continue;
        record(o, [&](Out& r) {
            r.u16(m.id);
            r.u8(m.slot);
            r.u8(m.life);
            r.u8((int)sizeof(m.name));
            for (char ch : m.name) r.u8((uint8_t)ch);
            r.u8(m.nFx);
            r.u8(kMintFxBytes);
            for (int i = 0; i < m.nFx; ++i) {
                const MintFx& f = m.fx[i];
                r.u8(f.what);
                r.u8(f.target);
                r.u8(f.index);
                r.u8(f.ramp);
                r.u16((uint16_t)f.by);
                r.u16(f.arg);
            }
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
            m.id = (uint16_t)r.u16(0);
            m.slot = (uint8_t)r.u8(0);
            m.life = (uint8_t)r.u8(0);
            const int chars = r.u8(0);
            for (int i = 0; i < chars && c.in->ok; ++i) {
                const int ch = r.u8(0);
                if (i < (int)sizeof(m.name)) m.name[i] = (char)ch;
            }
            const int moves = r.u8(0), bytes = r.u8(0);
            for (int i = 0; i < moves && c.in->ok; ++i) {
                Cur q = r.sub((uint32_t)bytes);
                if (m.nFx < cap::kMintFx) {
                    MintFx& f = m.fx[m.nFx++];
                    f.what = (uint8_t)q.u8(0xff);
                    f.target = (uint8_t)q.u8(0xff);
                    f.index = (uint8_t)q.u8(0);
                    f.ramp = (uint8_t)q.u8(0);
                    f.by = (int16_t)q.u16(0);
                    f.arg = (uint16_t)q.u16(0);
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
            r.u16(f.sample);
            r.u16(f.wantS);
            r.u16(f.wantE);
            r.u8(f.algo);
            r.u8(f.search);
            r.u8(f.fadeKey);
            r.u8(f.corr);
            r.u32(f.frames);
            r.u32(f.start);
            r.u32(f.end);
            r.u16(f.wantIn);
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
            f.sample = r.i16(-1);
            f.wantS = r.i16(0);
            f.wantE = r.i16(0);
            f.algo = (uint8_t)r.u8(0);
            f.search = (uint8_t)r.u8(0);
            f.fadeKey = (uint8_t)r.u8(0);
            f.corr = (uint8_t)r.u8(0);
            f.frames = r.u32(0);
            f.start = r.u32(0);
            f.end = r.u32(0);
            f.wantIn = r.i16(0);
        }
        r.skip();
    }
}

// Marks every sample in use: its lasting name (SampleLib::keyOf) is saved, as another card numbers samples differently.
void markSamples(const Project& pj, int count) { samplesNamed(pj, sampleTable().used, count); }
// The caller must have set SampleTable::used.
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
void putKitSamples(Out& o, const Sound* sounds, const SampleLib* lib) {
    const int count = sampleCount(lib);
    sampleTable().used.reset();
    for (int l = 0; l < cap::kLanes; ++l)
        if (core::playsSample(sounds[l].engine) && sounds[l].params[0] >= 0 && sounds[l].params[0] < count)
            sampleTable().used[sounds[l].params[0]] = true;
    putMarked(o, lib, count);
}
// One of SMPL's: its number in the song. `key`: 256 bytes.
int getSample(Cur& c, char* key) {
    const int old = c.i16(-1), len = c.u8(0);
    int got = 0;
    for (int k = 0; k < len; ++k) {
        const int ch = c.u8(-1);
        if (ch >= 0) key[got++] = (char)ch;
    }
    key[got] = 0;
    return old;
}
void getSamples(Cur& c, SampleLib* lib, int* missing) {
    const int n = c.u16(0);
    char key[256];
    for (int e = 0; e < n && c.in->ok; ++e) {
        const int old = getSample(c, key);
        if (!lib || old < 0 || old >= kMaxSamples) continue;
        int now = -1;
        if (!lib->besideSong(key, now)) {
            now = lib->find(key);
            if (now < 0) now = lib->addMissing(key);
        }
        sampleTable().map[old] = (int16_t)now;
        if (missing && (now < 0 || lib->items[now].gone)) ++*missing;
    }
}
void remap(Project& pj) {   // a sample SMPL did not name, or with no place in the list, loses its slices or loop points
    auto to = [](int s) { return s >= 0 && s < kMaxSamples ? sampleTable().map[s] : (int16_t)-1; };
    for (SliceMap& m : pj.slices)
        if (m.sample >= 0 && (m.sample = to(m.sample)) < 0) m.count = 0;
    for (LoopFit& f : pj.loops)
        if (f.sample >= 0) f.sample = to(f.sample);
    for (int l = 0; l < kLanes; ++l) {   // a sound whose sample has no number plays sample 0; a lock, the sound's own
        Sound& so = pj.sounds[l];
        if (!core::playsSample(so.engine)) continue;
        if (so.params[0] >= 0) {
            const int16_t t = to(so.params[0]);
            so.params[0] = t < 0 ? 0 : t;
        }
        for (Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                StepLock& k = g.locks[i];
                if (k.pos / kMaxSteps != l || k.key != 0 || k.value < 0) continue;
                const int16_t t = to(k.value);
                k.value = t < 0 ? so.params[0] : t;
            }
    }
}

// After sanitize: resets what no section stores, so a save writes the same bytes again.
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
    for (Ground& g : pj.grounds)   // a later KIT silenced its lane: the lock has no name
        for (int i = g.nLocks - 1; i >= 0; --i)
            if (!nameLock(g.locks[i], pj, &l)) removeLock(g, g.locks[i].pos, g.locks[i].key);
}

void putKit(Out& o, const Sound* sounds, ParamsOf paramsOf, int* sections) {
    section(o, kTagKit, sections, [&](Out& s) {
        s.u8(cap::kLanes);
        for (int l = 0; l < cap::kLanes; ++l) record(s, [&](Out& r) { putSound(r, sounds[l], paramsOf); });
    });
}

// A part a call: before the Grounds, each Ground, then the rest in three. False: `part` is past the last.
constexpr int kTailParts = 3;
bool putPart(Out& o, const Project& pj, ParamsOf paramsOf, const SampleLib* lib, int* sections, int* grounds,
             int part) {
    if (part == 0) {
        section(o, kTagMeta, sections, [&](Out& s) { putMeta(s, pj); });
        putKit(o, pj.sounds, paramsOf, sections);   // ahead of every GRND: a lock resolves against its lane's engine
        section(o, kTagFx, sections, [&](Out& s) {
            putFx(s, pj.fx);
            putMovers(s, pj.mixMovers);
        });
        return true;
    }
    if (const int i = part - 1; i < cap::kGrounds) {
        if (!memcmp(&pj.grounds[i], &blank(), sizeof(Ground))) return true;
        section(o, kTagGround, sections, [&](Out& s) { putGround(s, pj.grounds[i], i, pj); });
        bool plays = false;
        for (int l = 0; l < cap::kLanes && !plays; ++l) plays = lanePlaysOn(pj, pj.grounds[i], l);
        *grounds += plays;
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
            // LOOP can be set before the first slot is
            if (pj.rowLen || pj.rowLoop) section(o, kTagRow, sections, [&](Out& s) { putRow(s, pj); });
            if (rowNamesKit(pj)) section(o, kTagRowKits, sections, [&](Out& s) { putRowKits(s, pj); });
            if (pj.rowLen && pj.moves.n) section(o, kTagMoves, sections, [&](Out& s) { putMoves(s, pj); });
            bool deck = pj.mints != 0;   // the count outlives its cards: a number is never used twice
            for (const MintedCard& m : pj.minted) deck = deck || m.id;
            // sanitize checks the hand against it, so it may follow META
            if (deck) section(o, kTagDeck, sections, [&](Out& s) { putDeck(s, pj); });
            break;
        }
        default: return false;
    }
    return true;
}

}   // namespace

// Call once the `bytes` after the header are written.
static uint32_t putHead(uint8_t* out, uint32_t bytes, uint32_t crc, const char* nameIn, int bpm, int group,
                        int sections, int grounds) {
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
// 0: it does not fit.
template <class Body>
static uint32_t encodeFile(uint8_t* out, uint32_t room, const char* nameIn, int bpm, int group, Body&& body) {
    if (room < (uint32_t)kFileHeaderBytes) return 0;
    int sections = 0, grounds = 0;
    Out b(out + kFileHeaderBytes, room - (uint32_t)kFileHeaderBytes);
    body(b, &sections, &grounds);
    return b.ok ? putHead(out, b.n, core::crc32(b.mem, b.n), nameIn, bpm, group, sections, grounds) : 0;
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
    crc_ = core::crc32(body + n_, o.n - n_, crc_);
    n_ = o.n;
    if (!more) bytes_ = putHead(out_, n_, crc_, pj.name, pj.bpm, 0, sections_, grounds_);
    return more;
}

uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib) {
    return encodeFile(out, room, k.name, 0, k.group, [&](Out& o, int* sections, int*) {
        section(o, kTagMeta, sections, [&](Out& s) {   // the name only: the rest loads as new
            const int len = textLen(k.name, (int)sizeof(k.name) - 1);
            s.u8(len);
            s.raw(k.name, (size_t)len);
        });
        putKit(o, k.sounds, paramsOf, sections);
        section(o, kTagFx, sections, [&](Out& s) {
            putFx(s, k.fx);
            putMovers(s, k.mixMovers);
        });
        section(o, kTagSamples, sections, [&](Out& s) { putKitSamples(s, k.sounds, lib); });
    });
}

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

bool readKit(ByteSource& in, Project& scratch, Kit& out, ParamsOf paramsOf, SampleLib* lib, int* missing) {
    HeadSeen seen(in);
    if (!readProject(seen, scratch, scratch, paramsOf, lib, missing)) return false;
    kitOf(scratch, scratch.name, out);
    out.group = seen.last < kKitGroupCount ? seen.last : 0;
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
    return !memcmp(h.magic, "NMPJ", 4) && h.version == kFormatVersion && h.size >= (uint32_t)kFileHeaderBytes &&
        h.size <= kMaxFileBytes;
}

// The table follows everything it renumbers, and is done with in one go: a kit read between two parts uses the same
// map.
void ProjectReader::table(void* section, Project& into, SampleLib* lib) {
    char* const room = lib && lib->pathRoom ? lib->pathRoom(0) : nullptr;
    listed_ = lib ? lib->count : 0;
    for (int16_t& m : sampleTable().map) m = -1;
    getSamples(*static_cast<Cur*>(section), lib, &missing_);
    if (!lib) return;
    remap(into);
    added_ = lib->count - listed_;
    paths_ = room;
    pathsEnd_ = room ? lib->pathRoom(0) : nullptr;
}
// A damaged file's names go again, unless something came after them.
ProjectReader::Part ProjectReader::bad(SampleLib* lib) {
    if (added_ && lib->count == listed_ + added_ && (!paths_ || lib->pathRoom(0) == pathsEnd_)) {
        lib->count = listed_;
        if (paths_) lib->pathRoom((int)(paths_ - pathsEnd_));
    }
    return Part::Bad;
}
ProjectReader::Part ProjectReader::more(ByteSource& src, Project& into, ParamsOf paramsOf, SampleLib* lib) {
    if (!at_) {
        FileHeader h;
        if (!readHeader(src, h)) return Part::Bad;
        at_ = (uint32_t)kFileHeaderBytes;
        left_ = h.size - at_;
        want_ = h.crc;
        sections_ = h.sections;
        makeProject(into, paramsOf);
        memcpy(into.name, h.name, sizeof(into.name));
        return Part::More;
    }
    if (!sections_) {
        if (left_ || crc_ != want_) return bad(lib);
        sanitize(into, paramsOf);
        tidy(into);
        oldAmpsMove(into);
        return Part::Whole;
    }
    In in{&src, left_ >= (uint32_t)kFrameBytes, crc_, steps_};
    Cur body{&in, left_};
    const uint32_t t = body.u32(0);
    const int version = body.u16(0);
    body.u16(0);   // flags
    Cur s = body.sub(body.u32(0));
    if (version == kSectionVersion) {
        if (t == kTagMeta) getMeta(s, into);
        else if (t == kTagKit) {
            const int n = s.u8(0);
            for (int k = 0; k < n && in.ok; ++k) {
                Cur r = s.sub16();
                if (k < cap::kLanes) getSound(r, into.sounds[k], paramsOf);
                r.skip();
            }
        } else if (t == kTagFx) {
            getFx(s, into.fx);
            s.u8(0);
            getMovers(s, into.mixMovers, kSoundsNow);
        } else if (t == kTagGround) getGround(s, into);
        else if (t == kTagSlices) getSlices(s, into);
        else if (t == kTagLoops) getLoops(s, into);
        else if (t == kTagSamples) {
            table(&s, into, lib);
        } else if (t == kTagPhrases) getPhrases(s, into);
        else if (t == kTagRow) getRow(s, into);
        else if (t == kTagRowKits) getRowKits(s, into);
        else if (t == kTagMoves) getMoves(s, into);
        else if (t == kTagDeck) getDeck(s, into);
    }
    s.skip();   // the rest, or an unknown section
    if (!in.ok) return bad(lib);
    at_ += left_ - body.left;
    left_ = body.left;
    crc_ = in.crc;
    steps_ = in.steps;
    --sections_;
    return Part::More;
}

bool readProject(ByteSource& src, Project& scratch, Project& out, ParamsOf paramsOf, SampleLib* lib, int* missing) {
    ProjectReader r;
    ProjectReader::Part p;
    do p = r.more(src, scratch, paramsOf, lib);
    while (p == ProjectReader::Part::More);
    if (missing) *missing = r.missing();
    if (p != ProjectReader::Part::Whole) return false;
    if (&out != &scratch) out = scratch;
    return true;
}

bool ByteSource::skip(size_t len) {
    uint8_t junk[kSkipChunk];
    while (len) {
        const size_t n = len < sizeof(junk) ? len : sizeof(junk);
        if (!read(junk, n)) return false;
        len -= n;
    }
    return true;
}

// f(tag, payload) for each section, until it says false. False: the file does not read.
template <class F>
static bool eachSection(ByteSource& src, FileHeader& h, F f) {
    if (!readHeader(src, h)) return false;
    uint32_t left = h.size - (uint32_t)kFileHeaderBytes;
    for (int k = 0; k < h.sections && left >= (uint32_t)kFrameBytes; ++k) {
        In in{&src, true, 0};
        Cur frame{&in, (uint32_t)kFrameBytes};
        const uint32_t t = frame.u32(0);
        const int version = frame.u16(0);
        frame.u16(0);   // flags
        const uint32_t len = frame.u32(0);
        left -= (uint32_t)kFrameBytes;
        if (!in.ok || len > left) return false;
        left -= len;
        Cur c{&in, len};
        if (version == kSectionVersion && !f(t, c)) return in.ok;
        if (!in.ok || !src.skip(c.left)) return false;
    }
    return true;
}
// f(key) for each sample of SMPL, until it says false
template <class F>
static void eachSample(Cur& c, F f) {
    char key[256];
    for (int e = 0, n = c.u16(0); e < n && c.left && c.in->ok; ++e) {
        const int old = getSample(c, key);
        if (old >= 0 && old < kMaxSamples && !f(key)) return;
    }
}

// A Ground's lanes that play, as lanePlaysOn has it. A phrase counts by its number: the file has its notes later.
static void groundTells(Cur& c, uint16_t sounds, SongTold& t, UnitId (&worlds)[cap::kWorldSlots]) {
    c.u8(0);
    c.sub16().skip();
    uint16_t steps = 0;   // lanes that play if they have a step
    uint8_t len[cap::kLanes] = {};
    static_assert(cap::kLanes <= 16, "a bit a lane");
    uint16_t on[cap::kWorldSlots] = {};
    for (int i = 0, n = c.u8(0); i < n; ++i) {
        Cur r = c.sub16();
        if (i < cap::kLanes && sounds >> i & 1) {
            LaneHead h = blank().lanes[i];
            for (const LaneByte& b : kLaneBytes) {
                const int was = laneByteGet(h, b);
                laneByteSet(h, b, b.wide == 2 ? (int)r.u16((uint16_t)was) : (int)r.u8((uint8_t)was));
            }
            const uint16_t bit = (uint16_t)(1u << i);
            const bool own = ownSounds(h);
            if (h.over && h.world < cap::kWorldSlots) on[h.world] |= bit;
            if (own &&
                ((h.under == SRC_EUCLID && h.euK) || h.under == SRC_FOLLOW || (h.under == SRC_PHRASE && h.phrase)))
                t.lanes |= bit;
            if (h.under != SRC_EUCLID) steps |= bit;
            len[i] = h.len;
        }
        r.skip();
    }
    for (int i = 0, n = c.u8(0); i < n; ++i) {
        Cur r = c.sub16();
        const UnitId type = (UnitId)r.u16(core::kNoUnit);
        r.skip();
        if (i >= cap::kWorldSlots || type == core::kNoUnit || !on[i]) continue;
        t.lanes |= on[i];
        int k = 0;
        while (k < t.worlds && worlds[k] != type) ++k;
        if (k == t.worlds && k < cap::kWorldSlots) worlds[t.worlds++] = type;
    }
    const int n = c.u16(0), bytes = c.u8(0);
    for (int i = 0; i < n && bytes && c.in->ok && (steps & ~t.lanes); ++i) {
        Cur r = c.sub((uint32_t)bytes);
        const int lane = r.u8(0), step = r.u8(0);
        if (lane < cap::kLanes && step < len[lane] && steps >> lane & 1 && r.u8(0) & kStepOn)
            t.lanes |= (uint16_t)(1u << lane);
        r.skip();
    }
}

constexpr int kMissingMost = 255;   // each looks through the whole list; SongTold::missing holds no more
SongTold songTells(ByteSource& src, const SampleLib& lib) {
    FileHeader h;
    SongTold t;
    uint16_t sounds = 0;   // lanes that have one
    UnitId worlds[cap::kWorldSlots] = {};
    const bool whole = eachSection(src, h, [&](uint32_t tag, Cur& c) {
        if (tag == kTagMeta) {
            c.sub((uint32_t)c.u8(0)).skip();
            c.sub(3).skip();   // the tempo and the swing
            t.key = (uint8_t)c.u8(0);
            t.scale = (uint8_t)c.u8(0);
        } else if (tag == kTagKit) {
            for (int i = 0, n = c.u8(0); i < n; ++i) {
                Cur r = c.sub16();
                if (i < cap::kLanes && r.u16(core::kNoUnit) != core::kNoUnit) sounds |= (uint16_t)(1u << i);
                r.skip();
            }
        } else if (tag == kTagGround) groundTells(c, sounds, t, worlds);
        else if (tag == kTagSamples) {
            int missing = 0;
            eachSample(c, [&](const char* key) { return (missing += lib.lacks(key)) < kMissingMost; });
            t.missing = (uint8_t)missing;
            return false;   // what follows tells nothing more
        }
        return true;
    });
    if (!whole || t.key >= 12 || t.scale >= kScaleCount) return {};
    t.world = worlds[0];
    t.known = true;
    return t;
}

bool namesSample(ByteSource& src, const char* key, const char* orKey, char (&name)[16], bool& whole) {
    FileHeader h;
    bool named = false;
    whole = eachSection(src, h, [&](uint32_t t, Cur& c) {
        if (t != kTagSamples) return true;
        eachSample(c, [&](const char* k) { return !(named = !strcasecmp(k, key) || !strcasecmp(k, orKey)); });
        return false;
    });
    if (named) memcpy(name, h.name, sizeof name);
    return named;
}

void headerInfo(const FileHeader& h, SlotInfo& out) {
    memcpy(out.name, h.name, sizeof(out.name));
    out.name[sizeof(out.name) - 1] = 0;
    out.usedPatterns = h.grounds;
    out.before = false;
    out.bpm = h.bpm;
}

void projectFileInit() {
    blank();
    sampleTable();
}

void samplesNamed(const Project& pj, SampleSet& used, int count) {
    samplesUsed(pj, used, count);
    for (const SliceMap& m : pj.slices)
        if (m.sample >= 0 && m.sample < count) used[m.sample] = true;
    for (const LoopFit& f : pj.loops)
        if (f.sample >= 0 && f.sample < count) used[f.sample] = true;
}

}   // namespace app
