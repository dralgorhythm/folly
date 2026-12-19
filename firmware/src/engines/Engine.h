#ifndef __ENGINES_ENGINE_H
#define __ENGINES_ENGINE_H

// C3, the engine unit (DRAFT, first implementation: S10 Drum; frozen by the second, S11 Metal). Written from architecture-contracts.md
// section 3. What S10 changed against that draft, and why, is the "Contract diff" at the end of this file.
//
// An engine is a table row plus one .cpp. It never allocates, never touches SD, and sees no sample offsets: the host splits a block at event
// offsets and calls render() for each segment (1..16 samples). Float output is toleranced, never hashed.
#include "core/Capacity.h"
#include "core/Id.h"
#include "core/NoteEvent.h"

namespace audio { struct SharedTables; }
namespace app { class SampleLib; }

namespace engines {

using core::NoteEvent;
using core::UnitId;

// One parameter as the panel and the files see it: int16 values, index = position in the engine's table, which only ever grows.
struct ParamDef { const char* name; int16_t lo, hi, def; };
// One page of knobs: the parameter index under each knob (kNoParam for an empty knob).
constexpr uint8_t kNoParam = 0xFF;
struct PageDef { const char* name; uint8_t knob[cap::kPageKnobs]; };

enum ListenMode : uint8_t { kSmooth = 1, kPerHit = 2, kPerBar = 4 };
struct ListenPoint { const char* name; uint8_t modes; };       // name == nullptr: the point is not there
struct ModIn  { float listen[cap::kListenPoints]; float bend, wheel, pressure; };   // listen[] in -1..1, held by the host per mode
// arena: this lane's SDRAM (arenaBytes of it), null when arenaBytes is 0. An engine that needs it keeps the pointer in its patch at compile.
struct HitCtx { float sampleRate; const audio::SharedTables* tables; const app::SampleLib* samples; void* arena; };

enum EngineFlag : uint8_t { kChords = 1, kOneObject = 2, kNeedsSamples = 4, kMono = 8 };

struct EngineDesc {
    UnitId          id;
    const char*     name;
    const ParamDef* params; uint8_t nParams;    // the engine's own parameters (COLOUR is the shared stage, not listed here)
    const PageDef*  pages;  uint8_t nPages;     // EXCITE, BODY first; deeper tabs after. The host appends the shared COLOUR page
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
};

static_assert(cap::kVoices <= 32, "render() returns one bit per voice in a uint32_t");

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
#endif
