#ifndef __ENGINES_ENGINE_H
#define __ENGINES_ENGINE_H

// C3, the engine unit. FROZEN by its second implementation (S11 Metal) after its first (S10 Drum). Written from architecture-contracts.md
// section 3. What each implementation changed against that draft, and why, is the "Contract diff" at the end of this file. From here a change
// to this header goes through the architecture reviewer, and an engine that does not fit it says so in its PR rather than bending it.
//
// An engine is a table row plus one .cpp. It never allocates, never touches SD, and sees no sample offsets: the host splits a block at event
// offsets and calls render() for each segment (1..16 samples). Float output is toleranced, never hashed.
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
struct PageDef { const char* name; Group group; uint8_t knob[cap::kPageKnobs]; };

enum ListenMode : uint8_t { kSmooth = 1, kPerHit = 2, kPerBar = 4 };
// How a listen at x (-1..1) moves the point's knobs, in the knob's own units (engines/ListenLaw.h): adds x * by; adds whole steps of it; times
// 2^(x * by); times 1 + x; adds x to the square of value / by; takes the first knob down as x rises over 0, the second as it falls under.
enum class ListenLaw : uint8_t { Add, Steps, Octaves, Scale, Square, Balance };
struct ListenPoint {
    const char* name;   // nullptr: the point is not there
    uint8_t modes;      // ListenMode bits
    uint8_t knob[2];    // count-ok: a pair at most (two layers, two bands). The parameters it moves (kNoParam: no second one); their capsules show where they are now
    ListenLaw law;
    int16_t by;
};
struct ModIn  { float listen[cap::kListenPoints]; float bend, wheel, pressure; uint32_t t; };   // listen[] in -1..1, held by the host per mode
// bend: octaves, signed, 0 at rest: the MIDI wheel's (audio/Instrument.cpp scales it) and what moves the lane's PITCH, added up by the host. An
// engine with kBends moves its sounding notes by it at control rate (GRAIN: its new grains); at 0 it changes no sample.
// t: the lane's sample clock at this segment's start. An engine with lane-wide state that moves with time (CATHODE's free-running LFO) advances
// it by t minus the t it last saw, so a lane rendered once per distinct patch in one segment moves it once (architecture review on #138).
// arena: this lane's SDRAM (arenaBytes of it), null when arenaBytes is 0. An engine that needs it keeps the pointer in its patch at compile.
// banks: the card's wavetable banks (audio/WaveBanks.h), null when there are none. An engine takes a Ref in compile and checks live() once per
// patch per block, playing its built-in table when the Ref is dead (architecture ruling 2026-12-21: generations, not reference counts).
// costOnly: the patch will only be asked cost(), after shed() or not, and never played (the governor's ladder asks that of every changed sound
// in the audio interrupt): compile may leave out whatever they do not read.
struct HitCtx { float sampleRate; const audio::SharedTables* tables; const app::SampleLib* samples; void* arena; const audio::WaveBanks* banks = nullptr; bool costOnly = false; };

// kDecaysHeld: the sound falls away while its key is down (a struck or plucked body), so a held voice of it is ranked by level() like a
// released one when a voice must be taken (W13 B); an engine without it sustains under a held gate.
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

struct EngineDesc {
    UnitId          id;
    const char*     name;
    const ParamDef* params; uint8_t nParams;    // the engine's own parameters (COLOUR is the shared stage, not listed here)
    const PageDef*  pages;  uint8_t nPages;     // a key's faces in list order (EXCITE, BODY first). The host owns the shared COLOUR page
    uint16_t        patchBytes;                 // <= cap::kPatchBytes
    uint16_t        voiceBytes;                 // <= cap::kVoiceBytes
    uint32_t        arenaBytes;                 // SDRAM per lane, taken in init only
    uint8_t         flags;                      // EngineFlag
    ListenPoint     listen[cap::kListenPoints];

    void  (*init   )(void* arena, const HitCtx&);
    // int16 values in (nParams of them), physical units out. Runs when a value changes or a note with locks starts. Never per block.
    void  (*compile)(const int16_t* eff, const HitCtx&, void* patch);
    // Voice memory: all-zero bytes are a valid, idle voice of every engine, and the pool zeroes a voice when it binds it to an engine (so one
    // pool serves them all). kOneObject engines: start() on a voice that is still sounding is a re-strike, and the engine declicks it itself.
    void  (*start  )(void* voice, const void* patch, const NoteEvent&, const HitCtx&);
    void  (*release)(void* voice);
    // Adds n samples (1..16) of nv voices of ONE lane into l (and r; r is nullptr for kMono engines). Returns a bit per voice still sounding.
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
    PresetRows presets = {};                    // presetRows(kPresets). Last member: a row that leaves it out has none. Never read in the audio interrupt
};

static_assert(cap::kLaneVoices <= 32, "render() returns one bit per voice in a uint32_t");

constexpr bool fitsCaps(const EngineDesc& d) {
    return d.patchBytes <= cap::kPatchBytes && d.voiceBytes <= cap::kVoiceBytes && d.nParams < kNoParam;
}

}  // namespace engines

// Contract diff (S10 against architecture-contracts.md section 3, for the architecture review and the S11 freeze):
// 1. ParamDef / PageDef are defined here; the draft named PageDef without a shape. A page is kPageKnobs indices, so a knob can be empty.
// 2. cap::kPageKnobs (8) is new, in core/Capacity.h.
// 3. kMono: render() gets r == nullptr. Drum (and likely Metal, Modal) is mono before COLOUR's pan; writing the same signal twice and
//    filtering it twice in COLOUR would double the stage's cost for nothing.
// 4. tail(): the descriptor's decay. The kernel bounds hold the measured -60 dB time to it within 10%, and the voice pool can use it.
// 5. The pages list holds the engine's pages only; COLOUR is one shared stage (design L7, T12a), so the host owns its page.
// 7. HitCtx carries the lane's arena (architecture review: init alone could not hand it on). The zero-voice rule above is contract.
// 6. Ids come from core/Id.h's unit:: list (core::unit::Drum, core::unit::Colour). engines/Registry.cpp is a table of pointers to the
//    extern const descriptors (one .cpp per unit rules out constexpr value rows), the same shape as worlds/Registry.cpp (C2).
// 9. level() and kDecaysHeld (W13 B, architecture 2026-12-21): appended, so older rows are unchanged (null = unknown = 1).
//
// Contract diff (S11 Metal, the freeze):
// 8. ParamDef moved to core/ParamDef.h, one shape for every kind that needs it (the S10 review asked for one core ParamDef). C2 froze with
//    WorldKnob {name, def} and keeps it; a world that needs a display format later gains a ParamDef pointer, additively. It gained `show` (core::Display), `flags` (kLive) and `list` (names for a List value): the panel formats any engine's
//    value from the row alone, as app::ParamDef's Unit and list do today.
// 9. PageDef gained `group` (design section 11): the key a page sits behind. cap::kFacesPerKey (3) is new, a soft ceiling. The host's shared
//    COLOUR page is face one of the Colour key, so an engine's Colour pages (Cathode's AMP, MOD) are deeper faces. Depth is a bias: the engines
//    test prints a DEPTH line for a key over the ceiling or a kLive parameter off face one, and passes it only with a reasoned waiver row.
// 10. Metal fitted the rest unchanged: kOneObject | kMono, no arena, no samples, four listen points, tail() as the longest band's decay, shed()
//    with two rungs. Nothing in render() needed a new field. A cymbal choked by a closed hat is the kOneObject re-strike, so choke groups across
//    lanes are not part of C3.
// Additive after the freeze (X04 #138, architecture review 06:57Z): ModIn::t, above. CATHODE (the first engine with a lane-wide LFO) reads it.
// Additive (PRISM card banks, architecture ruling 2026-12-21): HitCtx::banks, last and defaulting to null, so every brace-built HitCtx stands.
// Additive (engine presets, architecture review 2026-12-22): EngineDesc::presets, last and empty by default, so every older row stands. The kits
// and the tests walk engines::Registry for them; nothing in the audio interrupt does.
// Not frozen here, and why: per-hit pitch (design L22) arrives as NoteEvent::detune with S05; an engine reads it in start() from then on, which
// adds nothing to this header. SampleLib's shape belongs to the Sample engine's stream. COLOUR's sends against the FxSend unit is a cutover
// choice, and COLOUR as an effect row is C5's (the first FX stream).
#endif
