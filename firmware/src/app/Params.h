#ifndef __APP_PARAMS_H
#define __APP_PARAMS_H

#include <stddef.h>
#include <stdint.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "app/Mover.h"
#include "core/Capacity.h"
#include "core/Id.h"

// The sound pages, eight parameters each. The synth pages (OSC1 .. MOD) have no engine but their numbers must stay: lock keys and old files name values by page * 8 + knob.
namespace app {

enum PageId : uint8_t {
    PG_OSC1, PG_OSC2, PG_SUB, PG_FLT1, PG_FLT2, PG_GRIT, PG_AMP, PG_MOD, PG_GLOB,   // synth
    PG_SMP, PG_SFLT, PG_SAMP, PG_SLC, PG_LOOP,                                       // sampler
    PG_COUNT
};
constexpr int kSynthPages = 9;    // PG_OSC1 .. PG_GLOB
constexpr int kLanePages = 7;     // SMP, SFLT, SAMP, MOD, GRIT, SLC, LOOP: a new page goes last, where the file converter adds it
constexpr int kParamsPerPage = 8;
constexpr int kSlices = 32;       // the most a sample holds

inline int lanePageIndex(int page) {
    switch (page) {
        case PG_SMP: return 0;
        case PG_SFLT: return 1;
        case PG_SAMP: return 2;
        case PG_MOD: return 3;
        case PG_GRIT: return 4;
        case PG_SLC: return 5;
        case PG_LOOP: return 6;
        default: return -1;
    }
}
// FILTER's last two, ENV AMT+ and WHEEL, are stored in the old MOD page.
struct PageKnob { int page, param; };
constexpr PageKnob pageKnob(int page, int param) { return page == PG_SFLT && param >= 6 ? PageKnob{PG_MOD, param - 1} : PageKnob{page, param}; }
constexpr bool isSamplerCutoff(int page, int param) { return page == PG_SFLT && param == 1; }   // the one a mover reaches (engines/Points.h)
// A step can also lock a sound's sends (key page PG_FXSEND, at run time) and the effect parameters in app/ParamIds.h kFxLocks. They go to the effects section for the step's length, not to a note.
constexpr int PG_FXSEND = PG_COUNT;       // param 0..1: the DELAY, REVERB send
static constexpr uint8_t kLanePageIds[kLanePages] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};
// A step can lock SLICE, RANDOM and RND REV. SLC_MODE: OFF plays the whole sample; STEP: a step plays a slice; SYNC: the loop plays at the tempo.
enum SlicePage : uint8_t { SLC_MODE, SLC_SLICE, SLC_RANDOM, SLC_BEATS, SLC_FIT, SLC_REVRND, SLC_SENS, SLC_GRID };
enum SliceMode : uint8_t { SLICE_OFF, SLICE_STEP, SLICE_SYNC };
enum SliceFit : uint8_t { FIT_SLICES, FIT_PITCH };   // at another tempo: slices keep their pitch, or the loop speeds up like a record
constexpr int kSliceBeatChoices = 6;
static const uint8_t kSliceBeats[kSliceBeatChoices] = {1, 2, 4, 8, 16, 32};
// For PLAY on LOOP. A step can lock XFADE.
enum LoopPage : uint8_t { LP_AUTO, LP_XFADE, LP_UNIT, LP_CURVE, LP_SFINE, LP_EFINE, LP_SEARCH, LP_IN };
enum LoopAuto : uint8_t { AUTO_OFF, AUTO_AMP, AUTO_POWER };   // zero crossings, or matching loudness
enum LoopUnit : uint8_t { LOOP_MS, LOOP_PCT };
enum LoopCurve : uint8_t { CURVE_LINEAR, CURVE_POWER, CURVE_LOG, CURVE_MATCH };   // MATCH: from how alike the two ends are
constexpr double kLoopFadeMaxMs = 2000.0;
constexpr int kSliceGridChoices = 5;
static const uint8_t kSliceGrid[kSliceGridChoices] = {0, 4, 8, 16, 32};   // 0: at the transients

enum class Unit : uint8_t { Plain, Pct, Cutoff, Hpf, Ms, Pan, Oct, Semi, Cents, Bend, Bits, Rate, LfoRate, Unison, MidiCh, Sample, Slice };

struct ParamDef {
    const char* name;
    int16_t min, max, def;
    const char* const* list;   // names, else null
    Unit unit;
};
// Fewer bits and a lower rate are more grit, as core::kDown.
inline bool countsDown(const ParamDef& p) { return p.unit == Unit::Bits || p.unit == Unit::Rate; }

struct PageDef {
    const char* title;
    uint32_t acc;                // 0xRRGGBB
    ParamDef p[kParamsPerPage];
};

const PageDef& pageDef(int page);   // main loop only: packed in flash (memory/Packed.h)
constexpr int samplerMax(int page, int param, int max) { return page == PG_MOD && param == 2 ? 2 : max; }   // LFO DEST: a sample has no phase distortion
const char* pageKey(int page);     // for toasts and the lock badge

// Here because it needs the enums and ParamDef above.
}  // namespace app
#include "app/ParamIds.h"
namespace app {

// In a player's units (Hz, ms, %, L/C/R). `lib` resolves Unit::Sample.
struct SampleLib;
void formatParam(Text& out, int page, int param, int v, const SampleLib* lib);

double cutHz(int v);     // 0..127 -> 30 Hz .. 16 kHz, exponential
double envMs(int v);     // 0..127 -> 2 ms .. 2.5 s
double semitones(int k); // pow(2, k / 12.0) exactly
void fmtHz(Text& out, double hz);
void fmtMs(Text& out, double ms);

// ---- lists
extern const char* const kWaves[];
extern const char* const kModels[];
constexpr int kModelCount = 8;

constexpr int kPresetCatCount = 12;   // ALL BASS LEAD PAD PLUCK STAB (the factory's) POLY KEYS FX SEQ TEXTURE BELL

// The presets of every engine as one list: the card's and the engines' built-in ones. A preset's number is its id: stored in projects (Sound::preset), never changes meaning (app/PresetFile.h presetOwner). Numbers have gaps: walk with presetCount() / presetIdAt(k).
// presetLoad() reads a card preset (main loop; a few ms); after it applyPresetSound / applyPresetFx also work from the audio interrupt.
int presetCount();
int presetIdAt(int k);                         // by owner, then number
struct PresetRow { int id; core::UnitId engine; uint8_t role, bright, length; };
PresetRow presetRowAt(int k);                  // id -1: past the end. Walk a list with this: a call by id searches slow memory
int presetPlaceOf(int id);                     // -1: not on the list
uint32_t presetsStamp();                       // changes with the list
bool presetExists(int id);
const char* presetName(int id);                // "" when not on the list
core::UnitId presetEngine(int id);                   // kNoUnit when not on the list
int presetRole(int id);                        // app::Role; None also when not on the list
int presetBright(int id);                      // 1 dark..255 bright, one scale for every role; 0: unknown
int presetLength(int id);                      // 1 short..255 long; 0: unknown
int presetVoices(int id);                      // 0: leave the sound's voices as they are
bool presetLoad(int id);                       // main loop only. False: file missing or damaged
bool presetReady(int id);
// The engines with presets, PRISM first.
int presetEngineCount();
core::UnitId presetEngineAt(int i);
// Where a new lane on that engine starts: its own preset for `role`, at the role's loudness. False: no such engine, nothing written.
bool engineStart(core::UnitId engine, uint8_t role, int16_t params[cap::kSoundParams], int16_t& trim, int16_t& loud);
const char* engineName(core::UnitId engine);         // "?" for an id this build lacks
const char* soundName(core::UnitId engine, int preset, int role);   // its preset's name, else its role, else its engine; "": no sound
// Whether a sound plays preset `id` unchanged, but for the mix's (LEVEL, PAN, DELAY, REVERB). False while a card preset is not ready.
bool soundIsPreset(core::UnitId engine, const int16_t params[cap::kSoundParams], const int16_t colour[cap::kColourParams], const Mover movers[cap::kMovers], int id);
// The preset's movers replace the sound's, except those on a World's readings or the bar's, which are the song's. With no free slot its last ones are dropped.
// applyPresetSound: the caller must give the sound the preset's engine first (v10::setEngine). COLOUR's PAN and LEVEL stay; `trim` gets the preset's loudness match.
// Neither changes anything while the preset is not ready.
void applyPresetMovers(Mover movers[cap::kMovers], int id);
bool applyPresetSound(core::UnitId engine, int16_t params[cap::kSoundParams], int16_t colour[cap::kColourParams], int id, int16_t* trim = nullptr);
// A preset's sends and amp are always set; a shared effect only if no OTHER part sends to it (`othersSend`: bit 0 delay, 1 reverb, 2 chorus; app::sendsInUse). The sends (0..127) go into sends[kSends], which the caller must store (app::setSend).
bool applyPresetFx(FxSettings& fx, int part, int id, int16_t sends[kSends], uint8_t othersSend);
// On resolved settings: sends go into fx.send[part].
inline bool applyPresetFx(FxSettings& fx, int part, int id) {
    if (part < 0 || part >= kFxParts) return false;
    uint8_t others = 0;
    for (int q = 0; q < kFxParts; ++q)
        if (q != part) for (int e = 0; e < kSendsUsed; ++e) if (fx.send[q][e] > 0) others |= (uint8_t)(1u << e);
    return applyPresetFx(fx, part, id, fx.send[part], others);
}

// The library's storage. presetsOpen reads the index, or every file when it no longer matches the folder, and then writes a new one.
struct PresetInfo;
struct PresetStorage {
    virtual ~PresetStorage() {}
    // fn for every file in the folder; false: no folder. `stamp`: its date and time.
    virtual bool list(void (*fn)(void* ctx, const char* name, uint32_t size, uint32_t stamp), void* ctx) = 0;
    virtual bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) = 0;   // false: not readable, or larger than cap
    virtual bool indexSize(size_t& n) = 0;                                   // false: no index
    virtual bool readIndex(size_t offset, uint8_t* buf, size_t len) = 0;     // in order from offset 0
    virtual bool writeIndex(size_t offset, const uint8_t* buf, size_t len) = 0;   // in order; offset 0 starts a new file
    virtual bool endIndex() { return true; }                                 // after the last piece, read or written, or one that failed
    virtual bool writeFile(const char* name, const uint8_t* buf, size_t n) = 0;   // a failure must leave the old one
    virtual bool fileExists(const char* name) = 0;
    virtual bool removeFile(const char* /*name*/) { return false; }
};
struct PresetOpen {
    int count = 0;        // on the card's list
    int ignored = 0;      // unreadable, damaged, an id already taken, or the list full
    bool rebuilt = false;
    bool wrote = false;
    int readErrors = 0;   // then no index is written, and the next start tries again
};
// `mem`: room for `capacity` entries of 64 bytes, where the list lives. Call once; presetsOpen again when a card changed.
void presetsInit(PresetInfo* mem, int capacity);
PresetOpen presetsOpen(PresetStorage& st);
void presetsWriteIndex();                      // the index a start could not write: call when the card may be written
bool presetsIndexWanted();                     // not written yet: the next start would read every file
void presetsForget();                          // no card

// Main loop only. overwriteId < 0: a new preset; else replaces the player's preset of that id in its file. The library's own cannot be replaced: Missing.
struct PresetRecord;
enum class PresetSave : uint8_t { Ok, NoCard, Full, BadPreset, Missing, Exists, WriteFailed };
PresetSave presetSave(PresetRecord& rec, int overwriteId, int& idOut);

bool presetLibraryOpen();
int presetNextId();                            // -1: no card or no room
void defaultSynthPages(int16_t pages[kSynthPages][kParamsPerPage]);
void defaultLanePages(int16_t pages[kLanePages][kParamsPerPage]);

}  // namespace app

#endif
