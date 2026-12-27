#ifndef __APP_PARAMS_H
#define __APP_PARAMS_H

#include <stddef.h>
#include <stdint.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "app/Mover.h"
#include "core/Capacity.h"
#include "core/Id.h"

// The sound pages: eight labelled parameters each, as in the mockup's soundPages() and samplerPages(). A sampler part has seven pages per lane
// (each lane is its own sample) plus the part's GLOBAL page. The synth pages (OSC1 .. MOD) were CATHODE's: their numbers stay, because lock
// keys and old files name values by page * 8 + knob; an engine lane's own pages are its row's (Views.h engine faces).
namespace app {

enum PageId : uint8_t {
    PG_OSC1, PG_OSC2, PG_SUB, PG_FLT1, PG_FLT2, PG_GRIT, PG_AMP, PG_MOD, PG_GLOB,   // synth (a part's pages, in this order)
    PG_SMP, PG_SFLT, PG_SAMP, PG_SLC, PG_LOOP,                                       // sampler-only pages
    PG_COUNT
};
constexpr int kSynthPages = 9;    // PG_OSC1 .. PG_GLOB
constexpr int kLanePages = 7;     // a sampler lane: SMP, SFLT, SAMP, MOD, GRIT, SLC, LOOP (a new page goes last: the file converter adds it at the end)
constexpr int kParamsPerPage = 8;
constexpr int kSlices = 32;       // a sample holds at most this many (a loop of 32 steps can give each its own)

// Where a sampler page lives inside a lane (-1: not a lane page).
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
// The value behind a knob of a sampler page. FILTER's last two are kept with what is left of the old MOD page: ENV AMT+ and WHEEL, both on its CUTOFF.
struct PageKnob { int page, param; };
constexpr PageKnob pageKnob(int page, int param) { return page == PG_SFLT && param >= 6 ? PageKnob{PG_MOD, param - 1} : PageKnob{page, param}; }   // count-ok: FILTER has six of its own
constexpr bool isSamplerCutoff(int page, int param) { return page == PG_SFLT && param == 1; }   // (engines/Points.h: the one a mover reaches)
// A step can also lock effects (X10b part 1): a sound's DELAY and REVERB sends (its COLOUR; key page PG_FXSEND at run time) and every effect
// parameter that is not setup (app/ParamIds.h kFxLocks: the run-time keys from kRtFxLock). The sequencer hands them to the effects section for
// the step's length (Sequencer.h), not to a note.
constexpr int PG_FXSEND = PG_COUNT;       // param 0..1: the DELAY, REVERB send
static constexpr uint8_t kLanePageIds[kLanePages] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};
// The SLICE page's knobs (a step can lock SLICE, RANDOM and RND REV; the others are the lane's). SLC_MODE: OFF plays the sample as ever; STEP, a step that fires plays a slice; SYNC, the
// loop plays through by itself at the tempo and each slice falls at its own place in it.
enum SlicePage : uint8_t { SLC_MODE, SLC_SLICE, SLC_RANDOM, SLC_BEATS, SLC_FIT, SLC_REVRND, SLC_SENS, SLC_GRID };
enum SliceMode : uint8_t { SLICE_OFF, SLICE_STEP, SLICE_SYNC };
enum SliceFit : uint8_t { FIT_SLICES, FIT_PITCH };   // at another tempo: the slices keep their pitch and gap or get cut, or the loop speeds up like a record
constexpr int kSliceBeatChoices = 6;
static const uint8_t kSliceBeats[kSliceBeatChoices] = {1, 2, 4, 8, 16, 32};
// The LOOP page's knobs, for a lane whose PLAY is LOOP. A step can lock XFADE.
enum LoopPage : uint8_t { LP_AUTO, LP_XFADE, LP_UNIT, LP_CURVE, LP_SFINE, LP_EFINE, LP_SEARCH, LP_IN };
enum LoopAuto : uint8_t { AUTO_OFF, AUTO_AMP, AUTO_POWER };   // find the points: matching zero crossings, or matching loudness
enum LoopUnit : uint8_t { LOOP_MS, LOOP_PCT };
enum LoopCurve : uint8_t { CURVE_LINEAR, CURVE_POWER, CURVE_LOG, CURVE_MATCH };   // MATCH: worked out from how alike the two ends are (AUTO measures that)
constexpr double kLoopFadeMaxMs = 2000.0;
constexpr int kSliceGridChoices = 5;
static const uint8_t kSliceGrid[kSliceGridChoices] = {0, 4, 8, 16, 32};   // 0: at the transients

enum class Unit : uint8_t { Plain, Pct, Cutoff, Hpf, Ms, Pan, Oct, Semi, Cents, Bend, Bits, Rate, LfoRate, Unison, MidiCh, Sample, Wave, Slice };

struct ParamDef {
    const char* name;
    int16_t min, max, def;
    const char* const* list;   // names for a list parameter, else null
    Unit unit;
};
// The sampler's GRIT, as core::kDown on an engine's knob: fewer bits and a lower rate are more grit, so a turn right goes there.
inline bool countsDown(const ParamDef& p) { return p.unit == Unit::Bits || p.unit == Unit::Rate; }

struct PageDef {
    const char* title;
    uint32_t acc;                // accent colour, 0xRRGGBB
    ParamDef p[kParamsPerPage];
};

const PageDef& pageDef(int page);   // main loop only: packed in flash (memory/Packed.h)
constexpr int samplerMax(int page, int param, int max) { return page == PG_MOD && param == 2 ? 2 : max; }   // (LFO DEST: a sample has no phase distortion to move)
const char* clockName(int clock);   // CLOCK's choices as its knob names them: INT, MIDI, SYNC
const char* pageKey(int page);     // "OSC1", "SMP", ... (the mockup's page names, used in toasts and the lock badge)

// The parameter-id registry and the lock keys (lockKey, fxLockKey ...): app/ParamIds.h, which needs the page enums and ParamDef above.
}  // namespace app
#include "app/ParamIds.h"
namespace app {

// The value in the units a player thinks in (Hz, ms, %, L/C/R, ...). `sampleName` resolves Unit::Sample.
struct SampleLib;
void formatParam(Text& out, int page, int param, int v, const SampleLib* lib);

// Curves shared by the screen, the units and the sound.
double cutHz(int v);     // 0..127 -> 30 Hz .. 16 kHz, exponential
double envMs(int v);     // 0..127 -> 2 ms .. 2.5 s
double semitones(int k); // the frequency ratio of k semitones, pow(2, k / 12.0) exactly (a table for a sampler hit's PITCH and the note's)
void fmtHz(Text& out, double hz);
void fmtMs(Text& out, double ms);

// ---- lists
extern const char* const kWaves[];
extern const char* const kModels[];      // the synth MODEL knob
constexpr int kModelCount = 8;

constexpr int kPresetCatCount = 12;   // ALL BASS LEAD PAD PLUCK STAB (the factory's) POLY KEYS FX SEQ TEXTURE BELL

// The presets as one numbered list, for every engine (C06 #334): the library on the card (/FOLLY/PRESETS, and the player's in /MY FOLLY/PRESETS), and
// the engines' own presets (built in: Drum's KICK, Metal's CLOSED HAT ...). A preset's NUMBER is its id: a project stores it (Sound::preset), and a
// number never changes meaning; app/PresetFile.h presetOwner says whose it is. The numbers are not contiguous, so walk the list with presetCount() / presetIdAt(k). The names, engines, roles, voices and banks cost nothing to ask for; a
// card preset's sound is read from its file by presetLoad() (main loop; it may take a few milliseconds), after which applyPresetSound /
// applyPresetFx can use it (also from the audio interrupt).
int presetCount();
int presetIdAt(int k);                         // the k-th preset of the list: by whose, then by number
struct PresetRow { int id; core::UnitId engine; uint8_t role, bright, length; };
PresetRow presetRowAt(int k);                  // the k-th with what a list asks of each (id -1: past the end). By its number each of these is a search, ten looks at
                                               // slow memory: a walk down the list asks by place (#1884)
int presetPlaceOf(int id);                     // where on the list it stands (-1: it is not)
uint32_t presetsStamp();                       // another number each time something on the list changes
bool presetExists(int id);
const char* presetName(int id);                // "" for a number that is not on the list
core::UnitId presetEngine(int id);                   // the engine it is for; kNoUnit for a number that is not on the list
int presetRole(int id);                        // app::Role (Role::None: none, or not on the list)
int presetBright(int id);                      // 1 dark..255 bright, one scale for every role; 0: it has no place, or is not on the list
int presetLength(int id);                      // 1 short..255 long, likewise
int presetVoices(int id);                      // 0: leave the sound's voices as they are (the built-in presets)
void presetBanks(int id, int out[2]);          // the banks it plays, -1 none
bool presetLoad(int id);                       // makes the preset's sound ready (false: its file is missing or damaged). Main loop only.
bool presetReady(int id);                      // true when applyPresetSound / applyPresetFx will find it
// The engines the presets are for, PRISM first (its presets are the card's; BROWSE's ENGINE knob walks these).
int presetEngineCount();
core::UnitId presetEngineAt(int i);
// Where a lane made that engine starts (one of presetEngineAt's): the engine's own preset that suits `role`, at the role's loudness. False: no such
// engine, nothing written.
bool engineStart(core::UnitId engine, uint8_t role, int16_t params[cap::kSoundParams], int16_t& trim, int16_t& loud);
const char* engineName(core::UnitId engine);         // "PRISM", "DRUM" ...; "?" for an id this build lacks
const char* soundName(core::UnitId engine, int preset, int role);   // what a lane is called: its preset's name, else its role, else its engine; "" for a lane with no sound
// A preset's sound on a sound's values and COLOUR: the sound's engine must be the preset's (presetEngine; changing the engine is the caller's,
// app::v10::setEngine). COLOUR's PAN stays (the mix's, not the sound's), and its LEVEL
// (the player's fader). A preset's own LEVEL is its loudness match, for `trim` (Sound::trim; 0 when it has none). false (nothing
// changed): the preset is not ready, or is for another engine.
// Whether a sound plays preset `id` as it is on the shelf: its engine values and COLOUR, but for the mix's (LEVEL, PAN, DELAY, REVERB). False for a card preset
// that has not been read (presetReady).
bool soundIsPreset(core::UnitId engine, const int16_t params[cap::kSoundParams], const int16_t colour[cap::kColourParams], const Mover movers[cap::kMovers], int id);
// A preset's movers on a sound's: its own take the place of the ones that came with the last sound or were set by hand; those on a World's readings
// or the bar's stay, for they are the song's. With no free slot left a preset's last ones are dropped. Nothing changes while it is not ready.
void applyPresetMovers(Mover movers[cap::kMovers], int id);
bool applyPresetSound(core::UnitId engine, int16_t params[cap::kSoundParams], int16_t colour[cap::kColourParams], int id, int16_t* trim = nullptr);
// A preset's effects: how much of its part goes to the delay, reverb and chorus (the sends), its amp, and the character of the shared effects it
// was made with. Loading a preset sets the part's sends and amp completely; a shared effect takes the preset's settings only if no OTHER part
// sends to it (`othersSend`: a bit per effect, 0 delay, 1 reverb, 2 chorus; app::sendsInUse), so the project's delay time or reverb decay is
// not overwritten while another part uses it. The amp and the shared effects go into fx; the sends (0..127) into sends[kSends], for the caller
// to put where they live (a project: app::setSend, DELAY and REVERB are the sound's COLOUR; a preview: the section's own send rows).
// (Generated from the upstream preset's own effects chain: content/out/FX_MAPPING.md.)
bool applyPresetFx(FxSettings& fx, int part, int id, int16_t sends[kSends], uint8_t othersSend);
// The same on settings the section reads as they are (a preview of the resolved effects, a bench's): the sends into fx.send[part], and the
// other parts' send rows say who else sends.
inline bool applyPresetFx(FxSettings& fx, int part, int id) {
    if (part < 0 || part >= kFxParts) return false;
    uint8_t others = 0;
    for (int q = 0; q < kFxParts; ++q)
        if (q != part) for (int e = 0; e < kSendsUsed; ++e) if (fx.send[q][e] > 0) others |= (uint8_t)(1u << e);
    return applyPresetFx(fx, part, id, fx.send[part], others);
}

// The library's storage, behind the card (board/Card.cpp) or a folder (the host tests). presetsOpen reads the index, or the files when the index no
// longer matches the folder, and writes a new index.
struct PresetInfo;
struct PresetStorage {
    virtual ~PresetStorage() {}
    // calls fn for every file in the preset folder (any name), false when the folder does not exist. `stamp`: its date and time.
    virtual bool list(void (*fn)(void* ctx, const char* name, uint32_t size, uint32_t stamp), void* ctx) = 0;
    virtual bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) = 0;   // the whole file (false: not readable or larger than cap)
    virtual bool indexSize(size_t& n) = 0;                                   // false: no index file
    virtual bool readIndex(size_t offset, uint8_t* buf, size_t len) = 0;     // false: shorter than that. The pieces come in order, from offset 0
    virtual bool writeIndex(size_t offset, const uint8_t* buf, size_t len) = 0;   // offset 0 starts a new file (the old one is dropped); the pieces come in order
    virtual bool endIndex() { return true; }                                 // done with the index, read or written: the last piece, or one that failed
    virtual bool writeFile(const char* name, const uint8_t* buf, size_t n) = 0;   // a preset file, whole: replaces one of that name; a failure leaves the old one
    virtual bool fileExists(const char* name) = 0;
    virtual bool removeFile(const char* /*name*/) { return false; }
};
struct PresetOpen {
    int count = 0;        // presets on the card's list
    int ignored = 0;      // files left out: unreadable, damaged, an id already taken, or beyond the list's size
    bool rebuilt = false; // the files were read (the index was missing or out of date)
    bool wrote = false;   // ... and a new index was written
    int readErrors = 0;   // ... but the card would not give some files (then no index is written, and the next start tries again)
};
// `mem`: room for `capacity` entries (the list lives there; 64 bytes each). Call once, then presetsOpen again to re-read (a card changed).
void presetsInit(PresetInfo* mem, int capacity);
PresetOpen presetsOpen(PresetStorage& st);
void presetsWriteIndex();                      // after a save or a keep, when the card may be written: the index a start could not write
bool presetsIndexWanted();                     // it has not been written yet, and the next start would read every file again
void presetsForget();                          // the library off the list (no card)

// Saves a sound as a preset: `rec` is the sound (everything but the id). overwriteId < 0: a new preset, the player's next id; else the player's
// preset with that id is replaced (its file is rewritten under the same file name). The preset goes on the list at once and the index is
// updated. Main loop only. The library's cannot be replaced: Missing.
struct PresetRecord;
enum class PresetSave : uint8_t { Ok, NoCard, Full, BadPreset, Missing, Exists, WriteFailed };
PresetSave presetSave(PresetRecord& rec, int overwriteId, int& idOut);

bool presetLibraryOpen();                      // there is a card with a library
int presetNextId();                            // the id the next new preset would get, -1 when there is no card or no room
// Every page at its default.
void defaultSynthPages(int16_t pages[kSynthPages][kParamsPerPage]);
void defaultLanePages(int16_t pages[kLanePages][kParamsPerPage]);

}  // namespace app

#endif
