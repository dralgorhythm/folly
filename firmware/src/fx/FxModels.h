#ifndef __FX_MODELS_H
#define __FX_MODELS_H

#include <stdint.h>

// The shared effects' models as data without DSP, read alike by the parameter tables (app/FxParams.cpp), the faces and the engines.
namespace fx {

struct ModelDef {
    const char* name;
    const char* character;           // the CHARACTER knob's label
    float characterDef;              // CHARACTER when the model is picked, 0..1
    const char* const* stops = nullptr;   // CHARACTER as named stops, low to high; null: a 0..100% knob
    int8_t nStops = 0;
    uint8_t ignores = 0;             // a bit per shared knob (0..7) this model does not use: the face dims it
    float level = 1.0f;              // the return's gain: keeps the mix's level across models, the median over the Starters' lanes (tests/fx/fx_models.cpp)
};

namespace detail {
// For the static_asserts that tie a model enum to its rows
constexpr bool sameName(const char* a, const char* b) { return *a == *b && (*a == 0 || sameName(a + 1, b + 1)); }
}  // namespace detail

// PUNCH FILTER at `amount` (-1000..1000), as a COLOUR value. The ends are about 110 Hz and 3.6 kHz: COLOUR's own are silence.
constexpr int punchFilter(int amount) { return amount * 3 / 4; }

inline constexpr const char* kPitchStopNames[] = {"-12", "-7", "-5", "0", "+5", "+7", "+12"};   // semitones (kPitchSteps in FxDelay.cpp)
inline constexpr int kPitchStopCount = (int)(sizeof(kPitchStopNames) / sizeof(kPitchStopNames[0]));
inline constexpr int kModKnob = 5;   // count-ok: the reverb's MOD, knob 5 of its eight (kReverb in app/FxParams.cpp)

// Projects store the row's number: append only. tests/core/ids/delay_models.ids holds the list.
inline constexpr ModelDef kDelayModels[] = {
    {"DIGITAL", "SMEAR", 0.0f},    // SMEAR is a short allpass in the loop
    {"PINGPONG", "CROSS", 1.0f, nullptr, 0, 0, 1.41f},   // CROSS 0 is two straight lines, 1 bounces every repeat to the other side
    {"TAPE", "AGE", 0.4f},         // wow, flutter, saturation and darkening grow with AGE
    {"LORES", "CRUSH", 0.5f},      // sample rate and bit depth fall, more with every repeat
    {"REVERSE", "SWELL", 0.5f, nullptr, 0, 0, 1.32f},    // TIME-long slices backwards; SWELL 0 cuts, 1 is long fades
    {"PITCH", "INTERVAL", 1.0f, kPitchStopNames, kPitchStopCount},   // every repeat moves by INTERVAL
};
inline constexpr int kDelayModelCount = (int)(sizeof(kDelayModels) / sizeof(kDelayModels[0]));

// Append only too: tests/core/ids/reverb_models.ids. One runs at a time; the eight shared knobs mean the same in every model.
inline constexpr ModelDef kReverbModels[] = {
    {"HALL", "DIFFUSE", 0.6f},     // an 8-line network; DIFFUSE: its diffusers, 0.4..0.9
    {"PLATE", "DIFFUSION", 0.7f},  // Dattorro's plate; DIFFUSION: the input allpasses
    {"ROOM", "EARLY", 0.25f, nullptr, 0, 0, 0.77f},       // the plate at a third of the size; EARLY: the early reflections' level
    {"SPRING", "TENSION", 0.5f, nullptr, 0, 1u << kModKnob, 0.43f},   // two loops through dispersing allpasses; TENSION: how tight the chirp is
    {"CLOUD", "SHIMMER", 0.5f},    // a larger plate with an octave-up shifter in its loop
};
inline constexpr int kReverbModelCount = (int)(sizeof(kReverbModels) / sizeof(kReverbModels[0]));
// PLATE, because HALL measured 4.5 u on the board against the 2.5 u slot. A new project and the engine at boot both start here.
inline constexpr int kReverbDefaultModel = 1;
static_assert(detail::sameName(kReverbModels[kReverbDefaultModel].name, "PLATE"), "the default reverb is PLATE");

}  // namespace fx

#endif
