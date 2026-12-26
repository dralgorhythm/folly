#include "app/Params.h"

#include <math.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "app/PresetFile.h"
#include "app/OldLfo.h"
#include "app/Roles.h"
#include "app/SamplerKnob.h"
#include "app/SampleLib.h"
#include "app/WaveLib.h"
#include "app/Theory.h"
#include "engines/Bow.h"
#include "engines/Drum.h"
#include "engines/Registry.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"

namespace app {

const char* const kWaves[] = {"SIN", "TRI", "SAW", "SQR"};
const char* const kModels[] = {"LP", "BP", "HP", "NOTCH", "LADDER", "ACID", "SOVIET", "CLASSIC"};
static const char* const kRoute[] = {"SERIES", "PARALLEL"};
static const char* const kOffOn[] = {"OFF", "ON"};
static const char* const kLfoDest[] = {"CUTOFF", "PITCH", "AMP", "PD AMT"};
static const char* const kClock[] = {"INT", "MIDI", "SYNC"};
static const char* const kSmpModels[] = {"LP", "BP", "HP"};
static const char* const kPlayModes[] = {"ONESHOT", "GATED", "LOOP"};
static const char* const kChoke[] = {"OFF", "G1", "G2", "G3", "G4"};
static const char* const kSliceModes[] = {"OFF", "STEP", "SYNC"};
static const char* const kSliceBeatNames[] = {"1", "2", "4", "8", "16", "32"};
static const char* const kSliceFits[] = {"SLICES", "PITCH"};
static const char* const kSliceGrids[] = {"AUTO", "4", "8", "16", "32"};
static const char* const kLoopAutos[] = {"OFF", "EQ AMP", "EQ POWER"};
static const char* const kLoopUnits[] = {"MS", "%"};
static const char* const kLoopCurves[] = {"LINEAR", "EQ POWER", "LOG", "MATCH"};

#define P(n, v, lo, hi, u) {n, lo, hi, v, nullptr, Unit::u}
#define L(n, v, lo, hi, l) {n, lo, hi, v, l, Unit::Plain}
#define NONE {"-", 0, 0, 0, nullptr, Unit::Plain}
// a knob that is gone from the panel but whose slot is in the files: it keeps the range (older files are valid) and cannot be turned
#define RETIRED {"-", 0, 127, 0, nullptr, Unit::Plain}

static constexpr PageDef kPages[PG_COUNT] = {
    {"OSC 1", 0xd0688c, {P("WAVE", 0, 0, kWaveMax, Wave), P("PD SHAPE", 40, 0, 127, Pct), P("PD AMT", 0, 0, 127, Pct), P("OCT", 0, -2, 2, Oct),
                         P("SEMI", 0, -12, 12, Semi), P("FINE", 0, -50, 50, Cents), P("LEVEL", 100, 0, 127, Pct), RETIRED}},
    {"OSC 2", 0xd0688c, {P("WAVE", 2, 0, kWaveMax, Wave), P("PD SHAPE", 40, 0, 127, Pct), P("PD AMT", 0, 0, 127, Pct), P("OCT", 0, -2, 2, Oct),
                         P("SEMI", 7, -12, 12, Semi), P("FINE", 6, -50, 50, Cents), P("LEVEL", 0, 0, 127, Pct), P("SYNC", 0, 0, 127, Pct)}},
    {"SUB / UNISON", 0xb07ccc, {P("SUB LVL", 0, 0, 127, Pct), P("SUB OCT", -1, -2, -1, Oct), P("NOISE", 0, 0, 127, Pct), P("RING", 0, 0, 127, Pct),
                                P("UNISON", 1, 1, 4, Unison), P("UNI DET", 20, 0, 127, Pct), P("UNI BLND", 64, 0, 127, Pct), P("WIDTH", 64, 0, 127, Pct)}},
    {"FILTER 1", 0x9cc87a, {L("MODEL", 0, 0, 7, kModels), P("CUTOFF", 80, 0, 127, Cutoff), P("RESO", 30, 0, 127, Pct), P("DRIVE", 0, 0, 127, Pct),
                            P("KEYTRK", 40, 0, 127, Pct), P("ENV AMT", 40, 0, 127, Pct), P("HPF", 0, 0, 127, Hpf), P("MIX F1/F2", 0, 0, 127, Pct)}},
    {"FILTER 2", 0x9cc87a, {L("MODEL", 1, 0, 7, kModels), P("CUTOFF", 100, 0, 127, Cutoff), P("RESO", 10, 0, 127, Pct), P("DRIVE", 0, 0, 127, Pct),
                            L("ROUTE", 0, 0, 1, kRoute), L("ACTIVE", 0, 0, 1, kOffOn), P("KEYTRK", 0, 0, 127, Pct), P("ENV AMT", 0, 0, 127, Pct)}},
    {"GRIT", 0xe06650, {P("BITS", 16, 1, 16, Bits), P("COMPAND", 0, 0, 127, Pct), P("RATE", 127, 0, 127, Rate), P("DRIFT", 0, 0, 127, Pct),
                        P("LOOP ERR", 0, 0, 127, Pct), P("WOW", 0, 0, 127, Pct), P("CLIP", 0, 0, 127, Pct), P("MIX", 127, 0, 127, Pct)}},
    {"AMP ENV", 0xe0bc4c, {P("ATTACK", 4, 0, 127, Ms), P("DECAY", 50, 0, 127, Ms), P("SUSTAIN", 70, 0, 127, Pct), P("RELEASE", 40, 0, 127, Ms),
                           P("VEL SENS", 80, 0, 127, Pct), P("LEVEL", 100, 0, 127, Pct), P("PAN", 64, 0, 127, Pan), P("VEL>ATK", 0, 0, 127, Pct)}},
    {"MOD", 0x9a88c8, {P("LFO RATE", 40, 0, 127, LfoRate), P("LFO DEPTH", 0, 0, 127, Pct), L("LFO DEST", 0, 0, 3, kLfoDest), L("LFO SHAPE", 0, 0, 3, kWaves),
                       NONE, P("ENV AMT+", 0, 0, 127, Pct), P("WHEEL", 64, 0, 127, Pct), P("PRESSURE", 0, 0, 127, Pct)}},
    {"GLOBAL", 0x5cb8b0, {P("MASTER", 100, 0, 127, Pct), P("BEND RNG", 2, 0, 24, Bend), P("MIDI CH", 0, 0, 16, MidiCh), P("TUNE", 0, -50, 50, Cents),
                          L("CLOCK", 0, 0, 2, kClock), P("PREVIEW", 80, 0, 127, Pct), NONE, NONE}},
    {"SAMPLE", 0xd8805e, {P("SAMPLE", 0, 0, 0, Sample), P("START", 0, 0, 127, Pct), P("END", 127, 0, 127, Pct), L("PLAY", 0, 0, 2, kPlayModes),
                          P("PITCH", 0, -24, 24, Semi), P("FINE", 0, -50, 50, Cents), L("REVERSE", 0, 0, 1, kOffOn), P("GAIN", 110, 0, 127, Pct)}},
    {"FILTER", 0x9cc87a, {L("MODEL", 0, 0, 2, kSmpModels), P("CUTOFF", 127, 0, 127, Cutoff), P("RESO", 10, 0, 127, Pct), P("DRIVE", 0, 0, 127, Pct),
                          P("ENV AMT", 0, 0, 127, Pct), P("LOW CUT", 0, 0, 127, Hpf), NONE, NONE}},
    {"AMP ENV", 0xe0bc4c, {P("ATTACK", 0, 0, 127, Ms), P("DECAY", 60, 0, 127, Ms), P("SUSTAIN", 127, 0, 127, Pct), P("RELEASE", 30, 0, 127, Ms),
                           P("VEL SENS", 80, 0, 127, Pct), P("AMP LEVEL", 110, 0, 127, Pct), P("PAN", 64, 0, 127, Pan), L("CHOKE", 0, 0, 4, kChoke)}},
    {"SLICE", 0xf0b89c, {L("MODE", 0, 0, 2, kSliceModes), P("SLICE", 0, 0, kSlices, Slice), P("RANDOM", 0, 0, 127, Pct), L("BEATS", 3, 0, 5, kSliceBeatNames),
                         L("FIT", 0, 0, 1, kSliceFits), P("RND REV", 0, 0, 127, Pct), P("SENS", 64, 0, 127, Pct), L("GRID", 0, 0, 4, kSliceGrids)}},
    {"LOOP", 0x7fb8c8, {L("AUTO", 0, 0, 2, kLoopAutos), P("XFADE", 0, 0, 127, Plain), L("UNIT", 0, 0, 1, kLoopUnits), L("CURVE", 1, 0, 3, kLoopCurves),
                        P("S FINE", 0, -63, 63, Plain), P("E FINE", 0, -63, 63, Plain), P("SEARCH", 32, 1, 127, Pct), NONE}},
};
#undef P
#undef L
#undef NONE

static const char* const kPageKeys[PG_COUNT] = {"OSC1", "OSC2", "SUB", "FLT1", "FLT2", "GRIT", "AMP", "MOD", "GLOB", "SMP", "FLT1", "AMP", "SLC", "LOOP"};

const PageDef& pageDef(int page) { return kPages[page]; }

struct SamplerKnobs { SamplerKnob at[kLanePages * kParamsPerPage]; };
static constexpr SamplerKnobs kSamplerKnobs = [] {
    SamplerKnobs t{};
    for (int i = 0; i < kLanePages * kParamsPerPage; ++i) {
        const int page = kLanePageIds[i / kParamsPerPage], param = i % kParamsPerPage;
        const ParamDef& p = kPages[page].p[param];
        t.at[i] = {p.min, (int16_t)samplerMax(page, param, p.max), p.list || p.unit == Unit::Slice};
    }
    return t;
}();
const SamplerKnob& samplerKnob(int index) { return kSamplerKnobs.at[index]; }

const char* clockName(int clock) { return kClock[clampi(clock, 0, 2)]; }   // count-ok: the three above
const char* pageKey(int page) { return kPageKeys[page]; }

// A knob's 128 values come from a table (the same doubles: tools/gen_param_curves.py); anything else from the formula
#include "app/ParamCurves.inc"
double cutHz(int v) { return (unsigned)v < 128u ? kCutHz[v] : 30.0 * powf(16000.0f / 30.0f, v / 127.0f); }   // out of range only: float keeps double libm out of the link (W19)
double envMs(int v) { return (unsigned)v < 128u ? kEnvMs[v] : 2.0 + powf(v / 127.0f, 2.2f) * 2500.0; }
double semitones(int k) {   // a table of one octave, shifted by whole octaves (exact)
    constexpr int kMax = 72, kOctave = 12, kOctavesDown = kMax / kOctave;
    if (k < -kMax || k > kMax) return exp2f(k / 12.0f);
    const int up = k + kMax;
    return kSemitones[up % kOctave] * (double)(1u << (up / kOctave)) * (1.0 / (1u << kOctavesDown));
}

void fmtHz(Text& out, double h) {
    if (h >= 1000) out.fixed(h / 1000, h >= 10000 ? 0 : 1).ch('k');
    else out.num(jsRound(h));
    out.add(" Hz");
}
void fmtMs(Text& out, double m) {
    if (m >= 1000) out.fixed(m / 1000, m >= 10000 ? 0 : 2).add(" s");
    else out.num(jsRound(m)).add(" ms");
}

void formatParam(Text& out, int page, int param, int v, const SampleLib* lib) {
    const ParamDef& p = kPages[page].p[param];
    if (p.list) { out.add(p.list[clampi(v, p.min, p.max)]); return; }
    switch (p.unit) {
        case Unit::Pct: out.num(jsRound(v / 1.27)).ch('%'); return;
        case Unit::Cutoff: fmtHz(out, cutHz(v)); return;
        case Unit::Hpf: if (v == 0) out.add("OFF"); else fmtHz(out, cutHz(v) / 8); return;
        case Unit::Ms: fmtMs(out, envMs(v)); return;
        case Unit::Pan:
            if (v == 64) out.add("C");
            else if (v < 64) out.ch('L').num(jsRound((64 - v) / 0.64));
            else out.ch('R').num(jsRound((v - 64) / 0.63));
            return;
        case Unit::Oct: out.sgn(v).add(" oct"); return;
        case Unit::Semi: out.sgn(v).add(" st"); return;
        case Unit::Cents: out.sgn(v).add(" ct"); return;
        case Unit::Bend: out.add(GLYPH_PLUSMINUS).num(v).add(" st"); return;   // ±
        case Unit::Bits: out.num(v).add(" bit"); return;
        case Unit::Rate: out.fixed(1 + (v / 127.0) * 43.1, 1).add(" kHz"); return;
        case Unit::LfoRate: out.fixed(0.2 + (v / 127.0) * 12, 1).add(" Hz"); return;
        case Unit::Unison: out.ch('x').num(v); return;
        case Unit::MidiCh: if (v == 0) out.add("OMNI"); else out.add("CH").num(v); return;
        case Unit::Sample: out.add(lib && v >= 0 && v < lib->count ? lib->items[v].name : "?"); return;
        case Unit::Wave: formatWave(out, v); return;
        case Unit::Slice: if (v == 0) out.add("AUTO"); else out.num(v); return;
        case Unit::Plain: break;
    }
    if (p.min < 0) out.sgn(v);
    else out.num(v);
}


// ---- the engines' own presets, built in (the kernel-bound presets of each engine file): ids kPresetBuiltinFirst + the row, in this order. Append
// only: a project stores the id. tests/app/test_presets.cpp pins each row's name, so a reordered engine table is caught.
namespace {
struct EnginePreset {
    UnitId engine;
    Role role;
    uint8_t loud;              // how loud it runs into DRIVE (engines/ColourParams.h LOUD), measured with its trim
    const char* const* name;   // the engine table's own (pointers, so this table is constant data)
    const int16_t* v;          // the engine's values, all of its nParams
    int16_t trim;              // its loudness match, 0.1 dB (tools/card_levels.py measures it against the role's target)
    uint8_t place[2];          // count-ok: bright and length (tools/sound_places.py)
};
#define ROW(ns, u, i, role, trim, bright, length, loud) {core::unit::u, Role::role, loud, &engines::ns::kPresets[i].name, engines::ns::kPresets[i].v, trim, {bright, length}}
const EnginePreset kEnginePresets[] = {
    ROW(drum, Drum, 0, Kick, -110, 65, 86, 7), ROW(drum, Drum, 1, Snare, -130, 163, 69, 14), ROW(drum, Drum, 2, Snare, -120, 157, 91, 16), ROW(drum, Drum, 3, Tom, -140, 46, 108, 11), // KICK SNARE CLAP TOM
    ROW(metal, Metal, 0, Hat, -110, 216, 90, 24), ROW(metal, Metal, 1, Hat, -190, 217, 166, 27), ROW(metal, Metal, 2, Ride, -250, 207, 188, 23), ROW(metal, Metal, 3, Perc, -205, 126, 130, 17), // CLOSED HAT OPEN HAT CYMBAL COWBELL
    ROW(metal, Metal, 4, Perc, -190, 150, 192, 23), // BELL
    ROW(fm, Fm, 0, Lead, -245, 178, 197, 15), ROW(fm, Fm, 1, Bass, -35, 52, 95, 14), ROW(fm, Fm, 2, Lead, -185, 155, 127, 14), ROW(fm, Fm, 3, Chord, -175, 96, 156, 15), // BELL BASS PLUCK CHORD
    ROW(modal, Modal, 0, Tom, -5, 65, 82, 21), ROW(modal, Modal, 1, Perc, -145, 93, 110, 19), ROW(modal, Modal, 2, Perc, -150, 140, 80, 18), ROW(modal, Modal, 3, Lead, -205, 110, 174, 14), // TOM CONGA WOOD MARIMBA
    ROW(modal, Modal, 4, Lead, -145, 145, 187, 19), // BELL
    ROW(string, String, 0, Lead, -130, 140, 191, 19), ROW(string, String, 1, Bass, -105, 90, 187, 11), ROW(string, String, 2, Lead, -125, 119, 137, 18), ROW(string, String, 3, Lead, -95, 115, 112, 18), // PLUCK BASS PIPE MUTE
    ROW(grain, Grain, 0, Pad, -260, 196, 155, 21), ROW(grain, Grain, 1, Pad, -295, 102, 141, 14), ROW(grain, Grain, 2, Perc, -155, 86, 114, 20), ROW(grain, Grain, 3, Perc, -190, 181, 159, 20), // FROST HAZE STUTTER GRAVEL
    ROW(bow, Bow, 0, Lead, -160, 132, 164, 18), ROW(bow, Bow, 1, Bass, -85, 119, 125, 15), ROW(bow, Bow, 2, Lead, -195, 134, 154, 15), ROW(bow, Bow, 3, Lead, -210, 160, 155, 14), // CELLO GROWL REED FLUTE
};
#undef ROW
constexpr int kEngineRows = (int)(sizeof kEnginePresets / sizeof kEnginePresets[0]);
static_assert(kEngineRows <= kPresetBuiltins, "the built-in block is full");

// engineStart: for each engine, by role, which of its own presets, and that one's trim on the role's phrase, 0.1 dB (tools/card_levels.py; the rows are
// set by hand). An engine whose presets have none of the role has the nearest it can do.
struct Starts {
    static constexpr int kTrim = 5;   // count-ok: the tool's step, 0.1 dB, so a trim fits a byte
    UnitId engine;
    int8_t row[soundRoleCount()] = {}, trim[soundRoleCount()] = {};
    constexpr Starts(UnitId e, const int (&v)[2 * soundRoleCount()]) : engine(e) {
        for (int i = 0; i < soundRoleCount(); ++i) { row[i] = (int8_t)v[2 * i]; trim[i] = (int8_t)(v[2 * i + 1] / kTrim); }
    }
};
#define STARTS(u, ...) Starts(core::unit::u, {__VA_ARGS__})
constexpr Starts kStarts[] = {
    // KICK, SNARE, HAT, RIDE, PERC, TOM, BASS, CHORD, LEAD, PAD
    STARTS(Prism, 8, -75, 8, -125, 8, -300, 8, -295, 8, -220, 8, -85, 0, -20, 8, -200, 8, -160, 1, -350),
    STARTS(Drum, 0, -110, 1, -130, 1, -295, 1, -300, 3, -270, 3, -140, 0, -120, 3, -205, 3, -210, 3, -305),
    STARTS(Metal, 3, -65, 3, -110, 0, -110, 2, -250, 3, -205, 3, -70, 3, -105, 4, -120, 4, -140, 4, -210),
    STARTS(Fm, 1, -55, 2, -145, 2, -310, 0, -370, 2, -235, 2, -105, 1, -35, 3, -235, 2, -185, 3, -335),
    STARTS(Modal, 0, 0, 2, -60, 2, -220, 4, -270, 1, -145, 0, -5, 3, -145, 3, -190, 3, -205, 4, -215),
    STARTS(String, 1, -75, 3, -65, 3, -225, 0, -280, 3, -155, 3, -20, 1, -105, 0, -125, 0, -130, 2, -235),
    STARTS(Grain, 2, -15, 3, -95, 3, -265, 3, -265, 2, -155, 2, -20, 1, -135, 1, -200, 0, -110, 0, -260),
    STARTS(Bow, 1, -45, 2, -145, 3, -300, 3, -305, 2, -235, 0, -55, 1, -95, 0, -145, 0, -160, 0, -295),
};
#undef STARTS
int prismStartLoud(int row) { return row == 0 ? 18 : row == 1 ? 10 : 16; }   // COLOUR LOUD of SAW BASS, PWM PAD and PD KEYS: measured as the rows' is

const EnginePreset* builtinRow(int id) {
    const int row = id - kPresetBuiltinFirst;
    return row >= 0 && row < kEngineRows ? &kEnginePresets[row] : nullptr;
}
bool builtin(int id) { return builtinRow(id) != nullptr; }
}  // namespace

// ---- the library on the card (app/PresetFile.h)
static PresetInfo* gList = nullptr;     // the index, in presetOrder
static int gListN = 0, gListCap = 0;
static int gSplit = 0;                  // where the player's begin on it
static uint32_t gStamp = 0;
static void listChanged();
static PresetStorage* gStorage = nullptr;

// The presets read from their files: a small cache. Only the main loop fills it. The audio interrupt reads it (the preview), and only a preset that
// presetLoad has just made the most recently used: replacing one takes kPresetCache other loads, none of which can happen in between.
// (On the heap, SDRAM on the board: 16 records of about 250 bytes, made by presetsInit.)
constexpr int kPresetCache = 16;
static struct CacheSlot {
    PresetRecord rec;
    uint32_t used;
    volatile int32_t id;     // -1: empty
} * gCache = nullptr;
static uint32_t gCacheTick = 0;

static int listFind(int id) {
    int lo = 0, hi = gListN - 1;
    while (lo <= hi) {
        const int m = (lo + hi) / 2;
        if (gList[m].id == id) return m;
        if (presetOrder(gList[m].id) < presetOrder(id)) lo = m + 1; else hi = m - 1;
    }
    return -1;
}
static CacheSlot* cacheFind(int id) {
    for (int i = 0; gCache && i < kPresetCache; ++i) if (gCache[i].id == id) return &gCache[i];
    return nullptr;
}
static void cacheClear() {
    for (int i = 0; gCache && i < kPresetCache; ++i) { gCache[i].id = -1; gCache[i].used = 0; }
    gCacheTick = 0;
}

// Puts a record in the cache (the least recently used slot, or the preset's own). The slot is emptied before it is rewritten, so the audio
// interrupt never reads one that is half written.
static void cacheStore(const PresetRecord& rec) {
    CacheSlot* victim = cacheFind(rec.id);
    if (!victim) {
        if (!gCache) return;
        victim = &gCache[0];
        for (int i = 0; i < kPresetCache; ++i) {
            CacheSlot& s = gCache[i];
            if (s.id < 0) { victim = &s; break; }
            if (s.used < victim->used) victim = &s;
        }
    }
    victim->id = -1;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    victim->rec = rec;
    victim->used = ++gCacheTick;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    victim->id = rec.id;
}
static void cacheDrop(int id) {
    if (CacheSlot* s = cacheFind(id)) s->id = -1;
}

void presetsInit(PresetInfo* mem, int capacity) {
    if (!gCache) gCache = new CacheSlot[kPresetCache];
    gList = mem;
    gListCap = capacity < 0 ? 0 : capacity > kPresetCap ? kPresetCap : capacity;
    gListN = 0;
    listChanged();
    cacheClear();
}
void presetsForget() {
    gListN = 0;
    listChanged();
    gStorage = nullptr;
    cacheClear();
}

// Where the player's begin on the list: the walk goes the factory's, the engines' own, the player's.
static int listSplit() {
    int lo = 0, hi = gListN;
    while (lo < hi) {
        const int m = (lo + hi) / 2;
        if (presetOwner(gList[m].id) != PresetOwner::Player) lo = m + 1; else hi = m;
    }
    return lo;
}
static void listChanged() { gSplit = listSplit(); ++gStamp; }
uint32_t presetsStamp() { return gStamp; }
int presetCount() { return kEngineRows + gListN; }
PresetRow presetRowAt(int k) {
    if (k >= gSplit && k < gSplit + kEngineRows) {
        const EnginePreset& e = kEnginePresets[k - gSplit];
        return {kPresetBuiltinFirst + k - gSplit, e.engine, (uint8_t)e.role, e.place[0], e.place[1]};
    }
    if (k >= gSplit) k -= kEngineRows;
    if (k < 0 || k >= gListN) return {-1, core::kNoUnit, (uint8_t)Role::None, 0, 0};
    const PresetInfo& i = gList[k];
    return {i.id, i.engine, i.role, i.place[0], i.place[1]};
}
int presetIdAt(int k) { return presetRowAt(k).id; }
int presetPlaceOf(int id) {
    if (builtin(id)) return gSplit + id - kPresetBuiltinFirst;
    const int k = id < 0 ? -1 : listFind(id);
    return k < gSplit ? k : k + kEngineRows;
}
bool presetExists(int id) { return builtin(id) || (id >= 0 && listFind(id) >= 0); }
const char* presetName(int id) {
    if (id < 0) return "";
    if (const EnginePreset* r = builtinRow(id)) return *r->name;
    const int k = listFind(id);
    return k < 0 ? "" : gList[k].name;
}
UnitId presetEngine(int id) {
    if (id < 0) return core::kNoUnit;
    if (const EnginePreset* r = builtinRow(id)) return r->engine;
    const int k = listFind(id);
    return k < 0 ? core::kNoUnit : gList[k].engine;
}
int presetRole(int id) {
    if (id < 0) return (int)Role::None;
    if (const EnginePreset* r = builtinRow(id)) return (int)r->role;
    const int k = listFind(id);
    return k < 0 ? (int)Role::None : gList[k].role;
}
static int placeOf(int id, int which) {
    if (const EnginePreset* r = builtinRow(id)) return r->place[which];
    const int k = id < 0 ? -1 : listFind(id);
    return k < 0 ? 0 : gList[k].place[which];
}
int presetBright(int id) { return placeOf(id, 0); }
int presetLength(int id) { return placeOf(id, 1); }
int presetVoices(int id) {
    if (builtin(id)) return 0;
    const int k = listFind(id);
    return k < 0 ? 0 : gList[k].voices;
}
void presetBanks(int id, int out[2]) {
    out[0] = out[1] = -1;
    if (builtin(id)) return;
    const int k = listFind(id);
    if (k < 0) return;
    for (int s = 0; s < 2; ++s) out[s] = gList[k].bank[s] == 255 ? -1 : gList[k].bank[s];
}
int presetEngineCount() {
    int n = 1;   // PRISM (its presets are the card's: no built-in rows)
    for (int i = 0; i < kEngineRows; ++i) n += i == 0 || kEnginePresets[i].engine != kEnginePresets[i - 1].engine;
    return n;
}
UnitId presetEngineAt(int at) {
    if (at <= 0) return core::unit::Prism;
    int n = 0;
    for (int i = 0; i < kEngineRows; ++i)
        if ((i == 0 || kEnginePresets[i].engine != kEnginePresets[i - 1].engine) && ++n == at) return kEnginePresets[i].engine;
    return core::kNoUnit;
}

static void tuneToC(const core::ParamDef* d, int n, int16_t* params) {
    for (int i = 0; i < n; ++i)
        if (d[i].show == core::Display::Pitch && !strcmp(d[i].name, "TUNE")) params[i] = (int16_t)((params[i] + 60) / 120 * 120);
}

bool engineStart(UnitId engine, uint8_t role, int16_t params[cap::kSoundParams], int16_t& trim, int16_t& loud) {
    const engines::EngineDesc* const d = engines::find(engine);
    const Starts* from = nullptr;
    for (const Starts& s : kStarts) if (s.engine == engine) from = &s;
    if (!d || !from) return false;
    const int at = soundRoleIndex(isSoundRole(role) ? role : (int)Role::Lead);   // (a lane of no role plays one note, as a lead's middle)
    const int row = from->row[at];
    const int16_t* v = engines::prism::kPresets[row].v;
    if (engine == core::unit::Prism) loud = (int16_t)prismStartLoud(row);
    else {
        const EnginePreset* p = kEnginePresets;
        while (p->engine != engine) ++p;
        p += row;
        v = p->v;
        loud = p->loud;
    }
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = i < d->nParams ? v[i] : 0;
    if (const uint8_t chord = d->chord.param; chord != engines::kNoParam) params[chord] = d->params[chord].def;   // (the lane's notes may be a chord already)
    if (roleDesc(role).autoFollow != Follow::Free) {
        tuneToC(d->params, d->nParams, params);
        if (engine == core::unit::Bow) params[engines::bow::TUNE] = 0;   // (homeRoot doesn't count its octaves: a bass would play two under its home)
    }
    trim = (int16_t)(from->trim[at] * Starts::kTrim);
    return true;
}

const char* engineName(UnitId engine) {
    if (engine == core::unit::Sampler) return "SAMPLER";
    const engines::EngineDesc* d = engines::find(engine);
    return d ? d->name : "?";
}
const char* soundName(UnitId engine, int preset, int role) {
    if (engine == core::kNoUnit) return "";
    if (*presetName(preset)) return presetName(preset);
    return role != (int)Role::None ? roleDesc((uint8_t)role).name : engineName(engine);
}

bool presetReady(int id) { return builtin(id) || (id >= 0 && cacheFind(id) != nullptr); }

// A preset that plays a card sample names it by its lasting name: found again at each load, because a take kept or a card put back moves the numbers.
static void findSample(PresetRecord& rec) {
    const SampleLib* lib = rec.sample[0] ? sampleLib() : nullptr;
    rec.sampleAt = (int16_t)(lib ? lib->find(rec.sample) : -1);
}

bool presetLoad(int id) {
    if (id < 0) return false;
    if (builtin(id)) return true;
    if (CacheSlot* hit = cacheFind(id)) { hit->used = ++gCacheTick; findSample(hit->rec); return true; }
    const int k = listFind(id);
    if (k < 0 || !gStorage) return false;
    uint8_t buf[kPresetMaxBytes + 1];
    size_t n = 0;
    PresetRecord rec;
    if (!gStorage->readFile(gList[k].file, buf, sizeof(buf), n) || parsePresetFile(buf, n, rec) != PresetParse::Ok || rec.id != id) return false;
    // the file is what plays; if the index was stale (a file replaced with the same name, size and date) the list takes its description
    const PresetInfo was = gList[k];
    gList[k].engine = rec.engine;
    gList[k].role = rec.role;
    gList[k].voices = rec.voices;
    gList[k].bank[0] = rec.bank[0];
    gList[k].bank[1] = rec.bank[1];
    memcpy(gList[k].place, rec.place, sizeof rec.place);
    memcpy(gList[k].name, rec.name, sizeof(gList[k].name));
    if (memcmp(&was, &gList[k], sizeof was)) listChanged();
    findSample(rec);
    oldLfoMoves(rec.engine, rec.v, rec.movers);
    cacheStore(rec);
    return true;
}

// ---- reading the folder
static bool isPrsName(const char* name) {
    const size_t n = strlen(name);
    return n >= 4 && name[0] != '.' && name[n - 4] == '.' && (name[n - 3] | 32) == 'p' && (name[n - 2] | 32) == 'r' && (name[n - 1] | 32) == 's';   // *.PRS (not ._hidden)
}
struct OpenCtx {
    PresetStorage* st;
    uint32_t fp;
    int files;      // the .PRS files the first listing saw
    int seen;       // ... and the second (reading) pass
    int ignored;    // files that are not presets (damaged, invalid, a duplicate id, no room)
    int ioErrors;   // files the card would not give: not the files' fault, so the index is not written
};
static void stampFile(void* p, const char* name, uint32_t size, uint32_t stamp) {
    OpenCtx& c = *static_cast<OpenCtx*>(p);
    if (!isPrsName(name)) return;
    ++c.files;
    c.fp += presetFileStamp(name, size, stamp);
}
// Puts one preset on the list in presetOrder. An id that is taken: the file with the smaller name keeps it (`force`: the new one replaces it). A full list:
// the last goes (the player's newest), so the same files are kept whatever order the folder lists them in. 0 not added (left out), 1 added, 2 added and another left out.
static int listAdd(const PresetRecord& r, const char* file, bool force) {
    PresetInfo x;
    memset(&x, 0, sizeof(x));
    x.id = r.id;
    x.engine = r.engine;
    x.role = r.role;
    x.voices = r.voices;
    x.bank[0] = r.bank[0];
    x.bank[1] = r.bank[1];
    memcpy(x.place, r.place, sizeof x.place);
    memcpy(x.name, r.name, sizeof(x.name));
    strncpy(x.file, file, kPresetFileMax);
    int pos = gListN;
    while (pos > 0 && presetOrder(gList[pos - 1].id) > presetOrder(x.id)) --pos;
    if (pos > 0 && gList[pos - 1].id == x.id) {
        if (force || strcmp(x.file, gList[pos - 1].file) < 0) { gList[pos - 1] = x; listChanged(); }
        return force ? 1 : 0;
    }
    int result = 1;
    if (gListN >= gListCap) {
        if (gListN == 0 || presetOrder(x.id) > presetOrder(gList[gListN - 1].id)) return 0;
        --gListN;   // the last makes room
        result = 2;
    }
    memmove(&gList[pos + 1], &gList[pos], (size_t)(gListN - pos) * sizeof(PresetInfo));
    gList[pos] = x;
    ++gListN;
    listChanged();
    return result;
}
static void readOneFile(void* p, const char* name, uint32_t size, uint32_t) {
    OpenCtx& c = *static_cast<OpenCtx*>(p);
    if (!isPrsName(name)) return;
    ++c.seen;
    if (!presetFileNameOk(name) || !presetSizeOk(size)) { ++c.ignored; return; }
    uint8_t buf[kPresetMaxBytes + 1];
    size_t got = 0;
    PresetRecord rec;
    if (!c.st->readFile(name, buf, sizeof(buf), got)) { ++c.ioErrors; return; }
    if (parsePresetFile(buf, got, rec) != PresetParse::Ok) { ++c.ignored; return; }
    const int r = listAdd(rec, name, false);
    if (r == 0) ++c.ignored;
    else if (r == 2) ++c.ignored;
}

// The index file in pieces of 8 entries (one open for all of them: a file system open searches the folder).
constexpr size_t kIndexChunk = 8 * kPresetIndexEntry;
struct IndexReader {
    PresetStorage& st;
    size_t total, off, have, pos;
    uint8_t buf[kIndexChunk];
    uint32_t crc;
    IndexReader(PresetStorage& s, size_t n) : st(s), total(n), off(0), have(0), pos(0), crc(0xFFFFFFFFu) {}
    bool get(uint8_t* out, size_t n, bool inCrc) {
        for (size_t i = 0; i < n; ++i) {
            if (pos == have) {
                const size_t want = total - off < kIndexChunk ? total - off : kIndexChunk;
                if (want == 0 || !st.readIndex(off, buf, want)) return false;
                off += want;
                have = want;
                pos = 0;
            }
            out[i] = buf[pos++];
        }
        if (inCrc) crc = presetCrcUpdate(crc, out, n);
        return true;
    }
};
struct IndexWriter {
    PresetStorage& st;
    size_t off, fill;
    uint8_t buf[kIndexChunk];
    uint32_t crc;
    bool ok;
    explicit IndexWriter(PresetStorage& s) : st(s), off(0), fill(0), crc(0xFFFFFFFFu), ok(true) {}
    void put(const uint8_t* d, size_t n, bool inCrc) {
        if (inCrc) crc = presetCrcUpdate(crc, d, n);
        for (size_t i = 0; i < n && ok; ++i) {
            buf[fill++] = d[i];
            if (fill == kIndexChunk) flush();
        }
    }
    void flush() {
        if (fill && ok) { ok = st.writeIndex(off, buf, fill); off += fill; }
        fill = 0;
    }
};
static bool gIndexWanted = false;        // the list in memory is newer than the card's index: a start does not write, so this waits for a save, or for Card::keepIndex
static uint32_t gIndexPrint = 0;
static bool writeIndexFile(PresetStorage& st, uint32_t fp) {
    IndexWriter w(st);
    uint8_t hdr[kPresetIndexHeader], ent[kPresetIndexEntry], tail[4];
    encodePresetIndexHeader(gListN, fp, hdr);
    w.put(hdr, sizeof(hdr), true);
    for (int i = 0; i < gListN; ++i) {
        encodePresetIndexEntry(gList[i], ent);
        w.put(ent, sizeof(ent), true);
    }
    presetWr32(tail, ~w.crc);
    w.put(tail, sizeof(tail), false);
    w.flush();
    const bool ended = st.endIndex();
    return w.ok && ended;
}
// The folder's fingerprint, with the list's size in it: an index written for a smaller list is not good for a larger one.
static uint32_t folderFingerprint(PresetStorage& st, bool& ok, int* files) {
    OpenCtx c = {&st, 0, 0, 0, 0, 0};
    ok = st.list(stampFile, &c);
    if (files) *files = c.files;
    return c.fp ^ ((uint32_t)c.files * 2654435761u) ^ ((uint32_t)gListCap * 40503u);
}

PresetOpen presetsOpen(PresetStorage& st) {
    PresetOpen res;
    gListN = 0;
    listChanged();
    gStorage = nullptr;
    cacheClear();
    if (!gList) return res;
    bool listed = false;
    int files = 0;
    const uint32_t fp = folderFingerprint(st, listed, &files);
    if (!listed) return res;       // the card did not answer: the factory three only
    gStorage = &st;
    // the index is trusted only if all of it is good, its fingerprint matches the folder's and the CRC at the end holds
    bool good = false;
    size_t total = 0;
    int cnt = 0;
    uint32_t stored = 0;
    uint8_t hdr[kPresetIndexHeader];
    if (st.indexSize(total) && total >= kPresetIndexHeader + 4) {
        IndexReader rd(st, total);
        if (rd.get(hdr, sizeof(hdr), true) && decodePresetIndexHeader(hdr, cnt, stored) && total == presetIndexSize(cnt) && stored == fp && cnt <= gListCap) {
            good = true;
            int32_t last = -1;
            uint8_t ent[kPresetIndexEntry];
            for (int i = 0; i < cnt && good; ++i) {
                PresetInfo x;
                good = rd.get(ent, sizeof(ent), true) && decodePresetIndexEntry(ent, x) && presetOrder(x.id) > last;
                if (!good) break;
                last = presetOrder(x.id);
                gList[i] = x;
            }
            uint8_t tail[4];
            const uint32_t crc = ~rd.crc;
            good = good && rd.get(tail, sizeof(tail), false) && crc == presetRd32(tail);
        }
        st.endIndex();
    }
    if (good) {
        gListN = cnt;
        listChanged();
        res.count = cnt;
        return res;
    }
    OpenCtx c = {&st, 0, files, 0, 0, 0};
    const bool listedAgain = st.list(readOneFile, &c);
    res.rebuilt = true;
    res.ignored = c.ignored;
    res.count = gListN;
    res.readErrors = c.ioErrors + (listedAgain && c.seen == c.files ? 0 : 1);
    // the new index (best effort: a card that cannot be written is read again next time). Not when the card failed to give some files or the folder
    // changed under the pass: those presets would be missing from an index that then matches the folder.
    res.wrote = res.readErrors == 0 && writeIndexFile(st, fp);
    gIndexWanted = res.readErrors == 0 && !res.wrote;
    gIndexPrint = fp;
    return res;
}

bool presetsIndexWanted() { return gIndexWanted && gStorage && gListN > 0; }
void presetsWriteIndex() {
    if (gIndexWanted && gStorage && writeIndexFile(*gStorage, gIndexPrint)) gIndexWanted = false;
}

// ---- saving a preset from the panel
// The id after the player's largest, which is the list's last (ids of presets that were taken off the card are not handed out again while there is room above); when the top is
// reached, the first free id from 1000.
int presetNextId() {
    if (!gStorage || !gList || gListN >= gListCap) return -1;
    int id = gListN && presetOwner(gList[gListN - 1].id) == PresetOwner::Player ? gList[gListN - 1].id + 1 : kPresetFirstUser;
    if (presetOwner(id) == PresetOwner::Player) return id;
    id = kPresetFirstUser;
    for (int k = listSplit(); k < gListN && gList[k].id == id; ++k) ++id;
    return presetOwner(id) == PresetOwner::Player ? id : -1;
}
static void indexFollows() {
    bool listed = false;
    const uint32_t fp = folderFingerprint(*gStorage, listed, nullptr);
    gIndexWanted = !(listed && writeIndexFile(*gStorage, fp));   // (best effort: if it fails the next start reads the files again)
}

bool presetLibraryOpen() { return gStorage && gList; }
PresetSave presetSave(PresetRecord& rec, int overwriteId, int& idOut) {
    if (!gStorage || !gList) return PresetSave::NoCard;
    presetBanksOf(rec);
    if (!presetHeadOk(kPresetIdMin, rec.engine, rec.role, rec.voices, rec.bank, rec.name)) return PresetSave::BadPreset;
    int id;
    char oldFile[kPresetFileMax + 1] = {0};
    if (overwriteId >= 0) {
        const int k = presetOwner(overwriteId) != PresetOwner::Player ? -1 : listFind(overwriteId);   // (the library is the release's: an update replaces it)
        if (k < 0) return PresetSave::Missing;
        id = overwriteId;
        strcpy(oldFile, gList[k].file);
    } else {
        id = presetNextId();
        if (id < 0) return PresetSave::Full;
    }
    rec.id = (uint16_t)id;
    rec.mask &= PM_ALL;
    // a new preset gets "<id> <name>.PRS"; a replaced one keeps its file's name (the id in front is what names it), so no second file is ever involved
    char file[kPresetFileMax + 1];
    if (oldFile[0]) strcpy(file, oldFile);
    else presetFileNameFor(id, rec.name, file);
    if (overwriteId < 0 && gStorage->fileExists(file)) return PresetSave::Exists;
    uint8_t body[kPresetMoving];
    const bool resized = overwriteId >= 0 && !(presetLoad(id) && cacheFind(id)->rec.moves() == rec.moves());
    if (!gStorage->writeFile(file, body, presetFileOf(rec, body))) return PresetSave::WriteFailed;
    PresetInfo before;
    memset(&before, 0, sizeof(before));
    const int k0 = listFind(id);
    if (k0 >= 0) before = gList[k0];
    listAdd(rec, file, true);
    cacheDrop(id);
    // the index: not for a replace that changed nothing it lists (the folder's fingerprint is the same too: a replaced file keeps its name, and its size but
    // for one that began to move by itself, or stopped)
    if (k0 < 0 || resized || memcmp(&before, &gList[listFind(id)], sizeof(PresetInfo)) != 0) {
        indexFollows();   // (a preset that is loaded corrects its entry)
    }
    idOut = id;
    return PresetSave::Ok;
}

bool applyPresetFx(FxSettings& fx, int part, int id, int16_t sends[kSends], uint8_t othersSend) {
    if (part < 0 || part >= kFxParts || id < 0) return false;
    const CacheSlot* s = builtin(id) ? nullptr : cacheFind(id);
    if (!builtin(id) && !s) return false;   // not read yet: nothing changes
    for (int k = 0; k < kSends; ++k) sends[k] = 0;
    for (int k = 0; k < kFxParams; ++k) fx.amp[part][k] = (int16_t)fxDefault(FX_AMP, k);   // an amp OFF with its knobs at their defaults
    if (!s) return true;
    const PresetRecord& r = s->rec;
    for (int k = 0; k < kSendsUsed; ++k) sends[k] = r.send[k];
    if (r.mask & PM_AMP)
        for (int k = 0; k < kFxParams; ++k) fx.amp[part][k] = r.amp[k];
    auto otherUses = [&](int e) { return ((othersSend >> e) & 1) != 0; };
    if ((r.mask & PM_DELAY) && !otherUses(0)) for (int k = 0; k < kFxParams; ++k) fx.delay[k] = r.delay[k];
    if ((r.mask & PM_REVERB) && !otherUses(1)) for (int k = 0; k < kFxParams; ++k) fx.reverb[k] = r.reverb[k];
    if ((r.mask & PM_CHORUS) && !otherUses(2)) for (int k = 0; k < kFxParams; ++k) fx.chorus[k] = r.chorus[k];
    return true;
}

bool applyPresetSound(UnitId engine, int16_t params[cap::kSoundParams], int16_t colour[cap::kColourParams], int id, int16_t* trim) {
    if (engine == core::kNoUnit || presetEngine(id) != engine || !presetReady(id)) return false;
    const CacheSlot* s = builtin(id) ? nullptr : cacheFind(id);
    if (const EnginePreset* r = builtinRow(id)) {
        int n = 0;
        const core::ParamDef* d = engines::paramsOf(engine, &n);
        if (!d || n > cap::kSoundParams) return false;
        for (int i = 0; i < cap::kSoundParams; ++i) params[i] = i < n ? r->v[i] : 0;
        if (roleDesc((uint8_t)r->role).autoFollow != Follow::Free)   // a sound that follows the key or the chord has its TUNE on a C, or every note of the lane is off the key by the rest
            tuneToC(d, n, params);
    } else {
        if (!s || s->rec.engine != engine) return false;
        memcpy(params, s->rec.v, sizeof(s->rec.v));
        if (s->rec.sampleAt >= 0) params[0] = s->rec.sampleAt;
    }
    // COLOUR: the preset's (the built-in presets: its defaults), but what is the mix's (colour::ofMix); its own LEVEL (PM_LEVEL) is its trim
    int16_t was[cap::kColourParams];
    memcpy(was, colour, sizeof was);
    if (trim) *trim = !s ? builtinRow(id)->trim : s->rec.mask & PM_LEVEL ? s->rec.colour[engines::colour::LEVEL] : 0;
    if (s) memcpy(colour, s->rec.colour, sizeof(s->rec.colour));
    else {
        PresetRecord d;
        presetColourDefaults(d);
        memcpy(colour, d.colour, sizeof(d.colour));
        colour[engines::colour::LOUD] = builtinRow(id)->loud;
    }
    for (int i = 0; i < cap::kColourParams; ++i) if (engines::colour::ofMix(i)) colour[i] = was[i];
    return true;
}

void applyPresetMovers(Mover movers[cap::kMovers], int id) {
    const CacheSlot* s = builtin(id) ? nullptr : cacheFind(id);
    if (!builtin(id) && !s) return;
    const Mover none[cap::kMovers] = {};
    bringMovers(movers, s ? s->rec.movers : none);
}

bool soundIsPreset(UnitId engine, const int16_t params[cap::kSoundParams], const int16_t colour[cap::kColourParams], const Mover movers[cap::kMovers], int id) {
    int16_t p[cap::kSoundParams], c[cap::kColourParams];
    memcpy(p, params, sizeof(p));
    memcpy(c, colour, sizeof(c));
    if (!applyPresetSound(engine, p, c, id)) return false;
    c[engines::colour::DELAY] = colour[engines::colour::DELAY];   // (LEVEL and PAN are kept as they are)
    c[engines::colour::REVERB] = colour[engines::colour::REVERB];
    c[engines::colour::LOUD] = colour[engines::colour::LOUD];   // (a song from before there was one)
    // its movers, wherever they lie: loading puts them round the song's
    const CacheSlot* r = builtin(id) ? nullptr : cacheFind(id);
    int more = 0;
    for (int i = 0; r && i < cap::kMovers; ++i) more += ofSound(r->rec.movers[i]);
    for (int i = 0; i < cap::kMovers; ++i) {
        if (!ofSound(movers[i]) || !movers[i].depth) continue;
        bool known = false;
        for (int k = 0; r && k < cap::kMovers; ++k) known |= !memcmp(&r->rec.movers[k], &movers[i], sizeof(Mover));
        if (!known) return false;
        --more;
    }
    if (more) return false;
    return !memcmp(p, params, sizeof(p)) && !memcmp(c, colour, sizeof(c));
}

void defaultSynthPages(int16_t pg[kSynthPages][kParamsPerPage]) {
    for (int g = 0; g < kSynthPages; ++g)
        for (int i = 0; i < kParamsPerPage; ++i) pg[g][i] = kPages[g].p[i].def;
}

void defaultLanePages(int16_t pg[kLanePages][kParamsPerPage]) {
    for (int g = 0; g < kLanePages; ++g)
        for (int i = 0; i < kParamsPerPage; ++i) pg[g][i] = kPages[kLanePageIds[g]].p[i].def;
}

// ---- the parameter-id registry (app/ParamIds.h)
const ParamRow* findParam(ParamId id) {
    for (const ParamRow& r : kParamRows) if (r.id == id) return &r;
    return nullptr;
}
const ParamRow* findParamAt(UnitId u, int page, int slot) {
    for (const ParamRow& r : kParamRows) if (r.id.unit == u && r.page == page && r.slot == slot) return &r;
    return nullptr;
}
bool paramDesc(ParamId id, ParamDesc& out) {
    const ParamRow* r = findParam(id);
    if (!r) return false;
    out = ParamDesc{};
    out.id = id;
    out.page = r->page;
    out.slot = r->slot;
    if (unitIsFx(id.unit)) {
        const FxParamDef& d = fxDef(r->page, r->slot);
        out.fx = &d;
        out.name = d.name;
        out.lo = 0;
        out.hi = (int16_t)fxMax(d);
        out.def = (int16_t)fxDefault(r->page, r->slot);
    } else {
        const ParamDef& d = pageDef(r->page).p[r->slot];
        out.sound = &d;
        out.name = d.name;
        out.lo = d.min;
        out.hi = d.max;
        out.def = d.def;
    }
    return true;
}

}  // namespace app
