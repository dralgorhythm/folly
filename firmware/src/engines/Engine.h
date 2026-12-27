#ifndef __ENGINES_ENGINE_H
#define __ENGINES_ENGINE_H

// C3, the engine unit. Frozen since its second engine (DRUM, then METAL). A change to this header goes through the architecture reviewer, and
// an engine that does not fit it says so in its pull request rather than bending it. Every struct here that an engine fills or is handed (and
// core/ParamDef.h's) grows at the end only: a member is added last, with a default that means "as before", and none is moved, retyped or removed
// (docs/ARCHITECTURE.md, "Adding instead of changing"),
// so an engine written today compiles tomorrow. How the header came to this shape is in git's history of this file.
//
// An engine is a table row plus one .cpp. It never allocates, never touches SD, and sees no sample offsets: the host splits a block at event
// offsets and calls render() for each segment (1..32 samples). Float output is toleranced, never hashed.
#include <stddef.h>
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/NoteEvent.h"
#include "core/ParamDef.h"

namespace audio { struct SharedTables; class WaveBanks; }
namespace app { class SampleLib; }

namespace engines {

using core::NoteEvent;
using core::UnitId;
using core::kHighFine;
using core::kLowCoarse;
using core::kLowFine;
using core::kOffAtTop;
using core::ParamDef;   // core/ParamDef.h: name, range, default, how it reads, kLive, list names

// One page of knobs: the sound key it sits behind, and the parameter index under each knob (kNoParam for an empty knob). A key's faces are its
// group's pages in list order, so the first page listed for a group is that key's first face; a group should hold at most cap::kFacesPerKey faces (a bias: the engines test reports more), and the host's
// shared COLOUR page is face one of the Colour group, so an engine adds at most two there.
constexpr uint8_t kNoParam = 0xFF;
enum class Group : uint8_t { Excite, Body, Colour };
constexpr uint8_t kNoPage = 0xFF;
// behind: the index in pages[] of the page whose knobs lie behind these, place for place (the panel shows them while the knob key is held, and these behind
// them there): a page of the same group that names none itself and that no other names. A knob of one name keeps its place on both. kNoPage: a page with none,
// or one that another names. An engine's first Colour page names nothing: it lies behind the host's shared COLOUR page.
struct PageDef { const char* name; Group group; uint8_t knob[cap::kPageKnobs]; uint8_t behind = kNoPage; };

enum ListenMode : uint8_t { kSmooth = 1, kPerHit = 2, kPerBar = 4 };
// How a listen at x (-1..1) moves the point's knobs, in the knob's own units (engines/ListenLaw.h): adds x * by; adds whole steps of it; times
// 2^(x * by); times 1 + x; adds x to the square of value / by; takes the first knob down as x rises over 0, the second as it falls under.
enum class ListenLaw : uint8_t { Add, Steps, Octaves, Scale, Square, Balance };
struct ListenPoint {
    const char* name;   // nullptr: the point is not there
    uint8_t modes;      // ListenMode bits
    uint8_t knob[2];    // a pair at most (two layers, two bands). The parameters it moves (kNoParam: no second one); their capsules show where they are now
    ListenLaw law;
    int16_t by;
};
struct ModIn  { float listen[cap::kListenPoints]; float bend, wheel, pressure; uint32_t t; };   // listen[] in -1..1, held by the host per mode: cap::kListenPoints of them, and an engine reads those it names
// bend: octaves, signed, 0 at rest: the MIDI wheel's (audio/Instrument.cpp scales it) and what moves the lane's PITCH, added up by the host. An
// engine with kBends moves its sounding notes by it at control rate (GRAIN: its new grains); at 0 it changes no sample.
// t: the lane's sample clock at this segment's start, for what moves with time across a lane's notes: every note
// of the lane is on one wave, however many patches the lane is rendered with in a segment. (No engine
// the board runs reads it; one that only the tests build does.)
// samples: the sample library, for an engine with kNeedsSamples. PROVISIONAL: app::SampleLib's shape is the sampler's own and not part of this
// contract; GRAIN is the one engine that reads it, and a second may still change what an engine is handed here.
// arena: this lane's SDRAM (arenaBytes of it), null when arenaBytes is 0. An engine that needs it keeps the pointer in its patch at compile.
// banks: the card's wavetable banks (audio/WaveBanks.h), null when there are none. An engine takes a Ref in compile and checks live() once per
// patch per block, playing its built-in table when the Ref is dead (generations, not reference counts).
// costOnly: the patch will only be asked cost(), after shed() or not, and never played (the governor's ladder asks that of every changed sound
// in the audio interrupt): compile may leave out whatever they do not read.
struct HitCtx { float sampleRate; const audio::SharedTables* tables; const app::SampleLib* samples; void* arena; const audio::WaveBanks* banks = nullptr; bool costOnly = false; };

// kMono: one channel until COLOUR's pan. render() gets r == nullptr, so COLOUR filters the sound once, not the same signal twice.
// kDecaysHeld: the sound falls away while its key is down (a struck or plucked body), so a held voice of it is ranked by level() like a
// released one when a voice must be taken; an engine without it sustains under a held gate.
// kDearCompile: compile() takes a few hundredths of a block, not under one: the instrument leaves room for it (EngineLanes::compileUnits).
// kBends: the engine answers ModIn::bend. STRING does not: its waveguide's length is set by the strike.
enum EngineFlag : uint8_t { kChords = 1, kOneObject = 2, kNeedsSamples = 4, kMono = 8, kDecaysHeld = 16, kDearCompile = 32, kBends = 64 };

// An engine's presets (its kPresets table), read without knowing how long its rows are: worlds/World.h's `preset` and `presets` in one member,
// because a World's row is one fixed size and an engine's is as long as its parameter list. Built only by presetRows(), which checks the
// layout. The rows are constants, so a pointer from name() or values() may be kept. A row's position is for walking the list, never stored: files and kits store a preset id (app/Params.cpp pins id to row) or a name.
struct PresetRows {
    const void* first = nullptr;
    uint16_t    rowBytes = 0;
    uint8_t     count = 0;
    const char*    name(int i) const { return *(const char* const*)at(i); }
    const int16_t* values(int i) const { return (const int16_t*)(at(i) + sizeof(const char*)); }   // nParams of them
private:
    const unsigned char* at(int i) const { return (const unsigned char*)first + (size_t)i * rowBytes; }
};
template <class Preset, size_t N>
constexpr PresetRows presetRows(const Preset (&rows)[N]) {
    static_assert(offsetof(Preset, name) == 0 && offsetof(Preset, v) == sizeof(const char*), "a preset is {name, v[kParams]}: PresetRows reads it so");
    static_assert(N <= UINT8_MAX && sizeof(Preset) <= UINT16_MAX, "PresetRows counts rows in a byte");
    return {rows, (uint16_t)sizeof(Preset), (uint8_t)N};
}

// The knob that makes ONE voice a whole chord (FM's CHORD). Not the flag kChords: there the host plays the chord, a voice for each of its notes.
// On a step that is a chord such a sound plays the step's root alone, in the chord forStep names; without forStep, in its own (app/ChordSound.h).
struct ChordKnob {
    uint8_t  param = kNoParam;   // the knob; kNoParam: this engine has none. Its ParamDef's default is a single note: a sound dealt onto a lane gets that
    uint32_t whole = 0;          // bit v: at value v a voice plays three notes or more. So its values stay under 32, those only forStep gives too
    // The value that plays a step's own chord: classes has bit k for a note k semitones over the root (k under 12), now is the knob as the sound has
    // it. Answering now leaves the sound as it is. Asked only while now is a whole chord, and not on a step that locks the knob itself. RUN IN THE
    // AUDIO INTERRUPT (Sequencer::chordStep): never in a section only the main loop may run, and named ...ForStep, as tools/stack_check.py finds it.
    int16_t (*forStep)(int now, uint32_t classes) = nullptr;
    bool isWhole(int v) const { return v >= 0 && v < 32 && (whole >> v & 1); }   // the bits of `whole`
};

// A row is an `extern const EngineDesc` in the engine's own .cpp, with its id from core/Id.h; engines/Registry.cpp lists pointers to the rows.
struct EngineDesc {
    UnitId          id;
    const char*     name;
    const ParamDef* params; uint8_t nParams;    // the engine's own parameters (COLOUR is the shared stage, not listed here)
    // One of them the host knows by its name, TUNE. A knob called TUNE that shows Display::Pitch is where the whole sound lies: 600 plays a note as it is
    // written and every 120 is an octave (app/Model.h kPlainTune, kTuneOctave). For a sound that follows the key or the chord the host brings it to a whole
    // octave and counts those octaves in where the lane's notes lie (app/Params.cpp tuneToC, app::tunedBy). MOD held and a knob called TUNE turned aims a
    // mover at PITCH, whatever it shows, where the engine has kBends and none of its listen points holds that knob: a point that does is aimed at first
    // (app/UiMovers.cpp). So call no other knob TUNE; an engine without one has none of this.
    const PageDef*  pages;  uint8_t nPages;     // a key's faces in list order (EXCITE, BODY first). The host owns the shared COLOUR page
    uint16_t        patchBytes;                 // <= cap::kPatchBytes
    uint16_t        voiceBytes;                 // <= cap::kVoiceBytes
    uint32_t        arenaBytes;                 // SDRAM per lane, taken in init only
    uint8_t         flags;                      // EngineFlag
    ListenPoint     listen[cap::kListenPoints]; // the named ones first, no gap

    void  (*init   )(void* arena, const HitCtx&);
    // int16 values in (nParams of them), physical units out. Runs when a value changes or a note with locks starts. Never per block.
    // The values come as they are stored and the host bounds none: any int16 may arrive (the song's reader and the knobs keep to the ParamDef's range, a write the
    // audio interrupt got into does not). compile holds what would index a table, bound a loop or tune a filter (dsp::held, EngineDsp.h), and the sound it gives
    // stays finite and under 1,000 (60 dB over full scale) and ends: a lane ends the voices of a segment that closes otherwise (EngineLanes::endGone), and
    // tests/audio/test_engine_lanes.cpp fails if one had to.
    void  (*compile)(const int16_t* eff, const HitCtx&, void* patch);
    // Voice memory: all-zero bytes are a valid, idle voice of every engine, and the pool zeroes a voice when it binds it to an engine (so one
    // pool serves them all). kOneObject engines: start() on a voice that is still sounding is a re-strike, and the engine declicks it itself
    // (a cymbal choked by its closed hat is that; choking one lane's sound from another is no part of this contract). The hit's pitch offset
    // is NoteEvent::detune, read here.
    void  (*start  )(void* voice, const void* patch, const NoteEvent&, const HitCtx&);
    void  (*release)(void* voice);
    // Adds n samples (1..32) of nv voices of ONE lane into l (and r; r is nullptr for kMono engines). Returns a bit per voice still sounding.
    uint32_t (*render)(void* const* voices, int nv, const void* patch, const ModIn&, float* l, float* r, int n);
    float (*cost   )(const void* patch);        // voice units, for the governor and the meter
    void  (*shed   )(void* patch, uint16_t mask);   // the degrade rungs this engine honours
    float (*tail   )(const void* patch);        // seconds from note-on to -60 dB at full velocity: the descriptor's decay (kernel bounds +-10%)
    // The voice's loudness now, linear, before the lane's gain: the peak of what it rendered over its last one to two dsp::Level buckets
    // (engines/EngineDsp.h, 23 to 46 ms), at least its velocity until the first bucket has filled (a new note never reads as quiet), 0 for an
    // all-zero or finished voice. A load: render keeps the peak, one max per voice-sample. tests/engines/test_level.cpp holds it exactly
    // inside that window on every preset. Read only when a voice must be taken or the governor ends quiet tails (audio/VoicePool.h), never
    // per sample. A row that leaves it out is null: unknown, which the host takes as 1.
    float (*level  )(const void* voice);
    PresetRows presets = {};                    // presetRows(kPresets). A row that leaves it out has none. Never read in the audio interrupt
    // For its pages, in the values v (nParams of them) as they are set, an open step's locks over them. (PRISM's picture asks with the values as
    // they are heard.) needs: what knob p waits for before it does anything ("SUB": the knob is drawn dim and the page says NEEDS SUB), or null when
    // it works. nameNow: the knob's name on its page, or null for its ParamDef's. A row that leaves them out: every knob always works, under its own
    // name. These two are never called in the audio interrupt.
    const char* (*needs  )(const int16_t* v, int p) = nullptr;
    const char* (*nameNow)(const int16_t* v, int p) = nullptr;
    ChordKnob chord = {};
};

static_assert(cap::kLaneVoices <= 32, "render() returns one bit per voice in a uint32_t");

constexpr bool fitsCaps(const EngineDesc& d) {
    return d.patchBytes <= cap::kPatchBytes && d.voiceBytes <= cap::kVoiceBytes && d.nParams < kNoParam && d.nParams <= cap::kSoundParams;
}

}  // namespace engines
#endif
