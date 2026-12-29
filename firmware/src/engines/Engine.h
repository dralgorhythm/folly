#ifndef __ENGINES_ENGINE_H
#define __ENGINES_ENGINE_H

// C3, the engine unit. The architecture reviewer sees every change here; an engine that doesn't fit says so in its pull
// request and never bends it. Every struct an engine fills or is handed (core/ParamDef.h's too) is append-only: a new
// member goes last with a default that means "as before"; none is moved, retyped or removed.
//
// An engine is a table row plus one .cpp. It never allocates, never touches SD and sees no sample offsets: the host
// calls render() per segment (1..32 samples). Its float output is compared within a tolerance, never hashed.
#include <stddef.h>
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/NoteEvent.h"
#include "core/ParamDef.h"

namespace audio {
class Strip;
class WaveBanks;
}
namespace app {
class SampleLib;
}

namespace engines {

using core::NoteEvent;
using core::UnitId;
using core::kHighFine;
using core::kLowCoarse;
using core::kLowFine;
using core::kOffAtTop;
using core::ParamDef;

// One page of knobs: its sound key and the parameter under each knob (kNoParam: empty). A key's faces are its group's
// pages in list order, at most cap::kFacesPerKey. The host's COLOUR page is the Colour group's first, so an engine adds
// at most two.
constexpr uint8_t kNoParam = 0xFF;
enum class Group : uint8_t { Excite, Body, Colour };
constexpr uint8_t kNoPage = 0xFF;
// behind: the pages[] index of the page shown and turned while the knob key is held, or kNoPage. It must be of the same
// group, name none itself and be named by no other; a knob of one name keeps its place on both. An engine's first
// Colour page names none: it lies behind COLOUR.
struct PageDef {
    const char* name;
    Group group;
    uint8_t knob[cap::kPageKnobs];
    uint8_t behind = kNoPage;
};

enum ListenMode : uint8_t { kSmooth = 1, kPerHit = 2, kPerBar = 4 };
// What a listen at x (-1..1) does to the point's knobs, in their own units (engines/ListenLaw.h).
// Add: adds x * by. Steps: adds whole steps of it. Octaves: times 2^(x * by). Scale: times 1 + x.
// Square: adds x to the square of value / by.
// Balance: takes the first knob down as x rises over 0, the second as it falls under.
enum class ListenLaw : uint8_t { Add, Steps, Octaves, Scale, Square, Balance };
struct ListenPoint {
    const char* name;   // null: no point
    uint8_t modes;
    uint8_t knob[2];   // the parameters it moves (kNoParam: no second)
    ListenLaw law;
    int16_t by;
};
// What the host brings a sounding note. The wheel and the pressure come as movers, so in listen[] and bend.
// listen[]: -1..1, held by the host per mode
// For an engine with kReadsStrip, in every call: at: the place on the strip of the call's first sample. It may lie past
// what has come in (a voice that fades out is rendered ahead): what isn't there yet is silence. bar: samples in
// a bar of the song, which moves on a bar line only; 0: not known. intoBar: samples since the bar line; under 0:
// stopped.
struct ModIn {
    float listen[cap::kListenPoints];
    float bend;
    uint32_t at = 0;
    float bar = 0.0f, intoBar = -1.0f;
};
// bend: octaves, 0 at rest, summed by the host (the MIDI wheel, the lane's PITCH movers). An engine with kBends moves
// its sounding notes by it at control rate (GRAIN: its new grains); 0 changes no sample.
// samples: for an engine with kNeedsSamples. PROVISIONAL: app::SampleLib's shape is not part of this contract, and a
// second such engine may change what is handed here.
// arena: this lane's SDRAM (arenaBytes), null when that is 0. An engine that needs it keeps the pointer in its patch at
// compile.
// banks: the card's wavetable banks (audio/WaveBanks.h), or null. An engine takes a Ref in compile, checks live() once
// per patch per block, and plays its built-in table when the Ref is dead.
// costOnly: the patch will only be asked cost(), perhaps after shed(), and never played (the governor, in the audio
// interrupt): compile may skip what those two do not read.
// strip: what Folly hears (audio/Strip.h), or null. It lives as long as the instrument, so a patch may keep it; only
// render() reads it, and an empty one is silence.
// tonic: for start(): the MIDI note at which a sound off the strip is as it was played.
struct HitCtx {
    float sampleRate;
    const app::SampleLib* samples = nullptr;
    void* arena = nullptr;
    const audio::WaveBanks* banks = nullptr;
    bool costOnly = false;
    const audio::Strip* strip = nullptr;
    int16_t tonic = 60;
};

// kMono: render() gets r == nullptr.
// kDecaysHeld: the sound decays while its key is down (struck or plucked), so when a voice must be taken a held one is
// ranked by level() like a released one. Without it the host takes it to sustain.
// kDearCompile: compile() takes a few hundredths of a block, not under one: the instrument leaves room for it
// (EngineLanes::compileUnits).
// kBends: the engine answers ModIn::bend. STRING can't: the strike sets its waveguide's length.
// kReadsStrip: it plays what Folly hears, so the strip never hears its lane, and NoteEvent::value is the number of a
// mark there (Strip::Mark), 0 for none.
enum EngineFlag : uint8_t {
    kChords = 1,
    kOneObject = 2,
    kNeedsSamples = 4,
    kMono = 8,
    kDecaysHeld = 16,
    kDearCompile = 32,
    kBends = 64,
    kReadsStrip = 128
};

// Whether a lane sounds without a note, for as long as it is heard, stopped too: its own patch says so. A hit whose
// patch Moves turns that open sound until its note ends: open() with its patch, then again with the lane's. One whose
// patch Adds or says No, or that names a mark, plays on top, in a voice of its own.
enum class Open : uint8_t { No, Moves, Adds };

// An engine's presets, without knowing how long its rows are. Built only by presetRows(), which checks the layout. The
// rows are constants, so a pointer from name() or values() may be kept. Never store a row's position: files and kits
// store a preset id (app/Params.cpp) or a name.
struct PresetRows {
    const void* first = nullptr;
    uint16_t rowBytes = 0;
    uint8_t count = 0;
    const char* name(int i) const { return *(const char* const*)at(i); }
    const int16_t* values(int i) const { return (const int16_t*)(at(i) + sizeof(const char*)); }

   private:
    const unsigned char* at(int i) const { return (const unsigned char*)first + (size_t)i * rowBytes; }
};
template <class Preset, size_t N>
constexpr PresetRows presetRows(const Preset (&rows)[N]) {
    static_assert(offsetof(Preset, name) == 0 && offsetof(Preset, v) == sizeof(const char*),
                  "a preset is {name, v[kParams]}: PresetRows reads it so");
    static_assert(N <= UINT8_MAX && sizeof(Preset) <= UINT16_MAX, "PresetRows counts rows in a byte");
    return {rows, (uint16_t)sizeof(Preset), (uint8_t)N};
}

// The knob that makes ONE voice a whole chord (FM's CHORD), unlike the flag kChords, where the host plays a voice for
// each note. On a chord step such a sound plays only the root, with the chord forStep names or, without forStep, its
// own (app/ChordSound.h).
struct ChordKnob {
    // kNoParam: none. Its ParamDef's default must be a single note
    uint8_t param = kNoParam;
    // bit v: at value v a voice plays three notes or more. So every value, also forStep's, stays under 32
    uint32_t whole = 0;
    // The value that plays a step's own chord: classes has bit k for a note k semitones over the root (k under 12), now
    // is the knob as set; returning now leaves the sound as it is. Asked only while now is a whole chord and the step
    // doesn't lock the knob. RUN IN THE AUDIO INTERRUPT (Sequencer::chordStep): never in a section only the main loop
    // may run, and named ...ForStep, as tools/stack_check.py finds it.
    int16_t (*forStep)(int now, uint32_t classes) = nullptr;
    bool isWhole(int v) const { return v >= 0 && v < 32 && (whole >> v & 1); }
};

// A row is an `extern const EngineDesc` in the engine's own .cpp, its id from core/Id.h; engines/Registry.cpp lists
// them.
struct EngineDesc {
    UnitId id;
    const char* name;
    const ParamDef* params;
    uint8_t nParams;   // without COLOUR's
    // The host knows TUNE by its name: call no other knob that; an engine may have none. With Display::Pitch it
    // transposes the whole sound: 600 plays a note as written, every 120 is an octave. For a sound that follows the key
    // or the chord the host brings it to a whole octave and counts those octaves in where the lane's notes lie
    // (app/Params.cpp tuneToC, app::tunedBy). Whatever it shows, MOD held and TUNE turned aims a mover at PITCH where
    // the engine has kBends, unless a listen point holds that knob (app/UiMovers.cpp). pages: a key's faces in list
    // order (EXCITE, BODY first). The host owns the COLOUR page.
    const PageDef* pages;
    uint8_t nPages;
    uint16_t patchBytes;   // <= cap::kPatchBytes
    uint16_t voiceBytes;   // <= cap::kVoiceBytes
    uint32_t arenaBytes;   // SDRAM per lane, taken in init only
    uint8_t flags;
    ListenPoint listen[cap::kListenPoints];   // the named ones first, no gap

    void (*init)(void* arena, const HitCtx&);
    // Runs when a value changes or a note with locks starts, never per block. eff: nParams stored values. The host
    // bounds none: any int16 may arrive (a write the audio interrupt got into may be out of the ParamDef's range). So
    // compile holds what would index a table, bound a loop or tune a filter (dsp::held, EngineDsp.h), and the sound
    // stays finite, under 1,000 (60 dB over full scale) and ends. The host ends the voices of a segment that closes
    // otherwise (EngineLanes::endGone); tests/audio/test_engine_lanes.cpp fails if one had to.
    void (*compile)(const int16_t* eff, const HitCtx&, void* patch);
    // All-zero bytes must be a valid, idle voice: the host zeroes a voice new to a lane. kOneObject engines: start() on
    // a voice that still sounds is a re-strike, and the engine declicks it itself; choking one lane's sound from
    // another is not in this contract. The pitch offset, NoteEvent::detune, is read here.
    void (*start)(void* voice, const void* patch, const NoteEvent&, const HitCtx&);
    void (*release)(void* voice);
    // Adds n samples (1..32) of nv voices of ONE lane into l (and r; nullptr for kMono engines). Returns a bit per
    // voice still sounding.
    uint32_t (*render)(void* const* voices, int nv, const void* patch, const ModIn&, float* l, float* r, int n);
    float (*cost)(const void* patch);   // voice units, for the governor and the meter
    void (*shed)(void* patch, uint16_t mask);   // `mask`: the degrade rungs this engine honours
    float (*tail)(const void* patch);   // seconds from note-on to -60 dB at full velocity (kernel bounds +-10%)
    // The voice's loudness now, linear, before the lane's gain: its peak over the last one to two dsp::Level buckets
    // (EngineDsp.h, 23 to 46 ms), at least its velocity until the first has filled, 0 for an all-zero or finished
    // voice. Must be a load: render keeps the peak. Read only when a voice must be taken or the governor ends quiet
    // tails (audio/VoicePool.h), never per sample. Null: unknown, which the host takes as 1.
    float (*level)(const void* voice);
    // presetRows(kPresets); left out: none. Never read in the audio interrupt
    PresetRows presets = {};
    // For its pages. v: the nParams values as set, an open step's locks over them (PRISM's picture: as heard). Never
    // called in the audio interrupt.
    // needs: what knob p waits for before it does anything ("SUB": drawn dim, the page says NEEDS SUB), or null when it
    // works.
    // nameNow: the knob's name on its page, or null for its ParamDef's.
    const char* (*needs)(const int16_t* v, int p) = nullptr;
    const char* (*nameNow)(const int16_t* v, int p) = nullptr;
    ChordKnob chord = {};
    // Both or neither. open(): the open sound begins in this voice, or the one there turns to this patch; release()
    // ends it. The host calls it again whenever the lane's patch may have changed: the same patch changes no sample.
    // The host keeps that voice at the start of the lane's arena, zeroed first, so that no hit takes it; the engine's
    // own use of the arena lies behind it.
    Open (*opens)(const void* patch) = nullptr;
    void (*open)(void* voice, const void* patch) = nullptr;
};

static_assert(cap::kLaneVoices <= 32, "render() returns one bit per voice in a uint32_t");

constexpr bool fitsCaps(const EngineDesc& d) {
    return d.patchBytes <= cap::kPatchBytes && d.voiceBytes <= cap::kVoiceBytes && d.nParams < kNoParam &&
        d.nParams <= cap::kSoundParams && !d.open == !d.opens && (!d.open || d.arenaBytes >= d.voiceBytes);
}

}   // namespace engines
#endif
