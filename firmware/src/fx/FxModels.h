#ifndef __FX_MODELS_H
#define __FX_MODELS_H

#include <stdint.h>

// The effect slots' model registries (C5 model rows, design 12.1a): plain data with no DSP, so the parameter tables (app/FxParams.cpp)
// and the faces read the same rows the engines run. FxDelay.h and FxReverb.h tie their Model enums to these rows.
namespace fx {

struct ModelDef {
    const char* name;
    const char* character;           // the CHARACTER knob's label in this model
    float characterDef;              // where CHARACTER lands when the model is picked (0..1)
    const char* const* stops = nullptr;   // CHARACTER as a list of stops (PITCH's INTERVAL): their labels, low to high; null: a 0..100% knob
    int8_t nStops = 0;
    uint8_t ignores = 0;             // a bit per shared knob (0..7 of the effect's eight) this model does not use: the face dims it
    float level = 1.0f;              // its return's gain, so a new model changes the space and not the mix: the median over the Starters' 82
                                     // lanes against DIGITAL or PLATE (held by tests/fx/fx_models.cpp)
};

namespace detail {
// two names the same, at compile time: ties a model enum to its registry's rows (FxDelay.h, FxReverb.h)
constexpr bool sameName(const char* a, const char* b) { return *a == *b && (*a == 0 || sameName(a + 1, b + 1)); }
}  // namespace detail

// PUNCH FILTER's COLOUR value at `amount` (-1000..1000): the knob's ends stop where a mix is still heard, the low pass at about 110 Hz (the kick
// and the bass) and the high pass at about 3.6 kHz (the hats). COLOUR's own ends, 20 Hz and 20 kHz, are silence.
constexpr int punchFilter(int amount) { return amount * 3 / 4; }

inline constexpr const char* kPitchStopNames[] = {"-12", "-7", "-5", "0", "+5", "+7", "+12"};   // semitones (FxDelay.cpp kPitchSteps)
inline constexpr int kPitchStopCount = (int)(sizeof(kPitchStopNames) / sizeof(kPitchStopNames[0]));
inline constexpr int kModKnob = 5;   // count-ok: the reverb's MOD, knob 5 of its eight (app/FxParams.cpp kReverb)

// The delay models, a registry with stable ids: append a row, never renumber or remove one (a project will store the id). The committed list
// tests/core/ids/delay_models.ids holds it (tests/fx/fx_models.cpp, check_ids.py); the Model enum in FxDelay is tied to the rows below.
inline constexpr ModelDef kDelayModels[] = {
    {"DIGITAL", "SMEAR", 0.0f},    // 0: clean repeats; SMEAR diffuses each pass through a short allpass
    {"PINGPONG", "CROSS", 1.0f, nullptr, 0, 0, 1.41f},   // 1: CROSS 0 is two straight lines, 1 bounces every repeat to the other side
    {"TAPE", "AGE", 0.4f},         // 2: wow and flutter, saturation and darkening, all growing with AGE
    {"LORES", "CRUSH", 0.5f},      // 3: sample rate and bit depth fall with CRUSH, and every repeat goes through them again
    {"REVERSE", "SWELL", 0.5f, nullptr, 0, 0, 1.32f},    // 4: each TIME-long slice played backwards by two crossfaded heads; SWELL 0 cuts, 1 swells (long fades)
    {"PITCH", "INTERVAL", 1.0f, kPitchStopNames, kPitchStopCount},   // 5: a pitch shifter in the loop, so every repeat climbs (or falls) by INTERVAL: -12 -7 -5 0 +5 +7 +12 semitones
};
inline constexpr int kDelayModelCount = (int)(sizeof(kDelayModels) / sizeof(kDelayModels[0]));

// The reverb models, a registry with stable ids: append a row, never renumber or remove one (a project will store the id). The committed list
// tests/core/ids/reverb_models.ids holds it (tests/fx/fx_models.cpp, check_ids.py); the Model enum in FxReverb is tied to the rows below. One runs at a time
// (research/effects-models.md, design section 12.1a); the shared eight knobs mean the same in every model, CHARACTER is the model's own.
inline constexpr ModelDef kReverbModels[] = {
    {"HALL", "DIFFUSE", 0.6f},     // 0: the 8-line network (CHARACTER: its diffusers, 0.4..0.9; untouched until turned, so the default is today's)
    {"PLATE", "DIFFUSION", 0.7f},  // 1: Dattorro's plate on one full-rate ring (CHARACTER: the input allpasses)
    {"ROOM", "EARLY", 0.5f, nullptr, 0, 0, 0.77f},       // 2: the same figure at a third of the size, plus early reflections (CHARACTER: their level)
    {"SPRING", "TENSION", 0.5f, nullptr, 0, 1u << kModKnob, 0.43f},   // 3: two springs, each a delay loop through a chain of dispersing allpasses (CHARACTER: how tight the chirp is)
    {"CLOUD", "SHIMMER", 0.5f},    // 4: the plate a little larger, an octave-up shifter in its loop (CHARACTER: how much of the loop climbs)
};
inline constexpr int kReverbModelCount = (int)(sizeof(kReverbModels) / sizeof(kReverbModels[0]));
// The default reverb: PLATE (Jordan, 2026-12-20, when the board measured HALL at 4.5 u against the 2.5 u slot). A new project's MODEL
// (app/FxParams.cpp) and the engine at boot (FxReverb) both start here
inline constexpr int kReverbDefaultModel = 1;
static_assert(detail::sameName(kReverbModels[kReverbDefaultModel].name, "PLATE"), "the default reverb is PLATE");

}  // namespace fx

#endif
