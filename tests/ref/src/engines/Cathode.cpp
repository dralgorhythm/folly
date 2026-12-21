#include "engines/Cathode.h"

namespace engines {
namespace cathode {
namespace {
using core::Display;
const char* const kWaves[] = {"SIN", "TRI", "SAW", "SQR"};
const char* const kModels[] = {"LP", "BP", "HP", "NOTCH", "LADDER", "ACID", "SOVIET", "CLASSIC"};
const char* const kRoute[] = {"SERIES", "PARALLEL"};
const char* const kOffOn[] = {"OFF", "ON"};
const char* const kLfoDest[] = {"CUTOFF", "PITCH", "AMP", "PD AMT"};
const char* const kClock[] = {"INT", "MIDI", "SYNC"};
constexpr int16_t kWaveMax = 4 + 200 - 1;   // app::kWaveMax: four basic shapes, then the banks (test_app pins it)
constexpr uint8_t kLv = core::kLive;
}  // namespace

// The panel's own ranges and defaults (app/Params.cpp), 0..127 knobs read as they are. A retired knob keeps its range so older values stay
// valid; an empty one is 0..0.
#define K(n, d, lo, hi) {n, lo, hi, d, Display::Plain, 0, nullptr}
#define LV(n, d, lo, hi) {n, lo, hi, d, Display::Plain, kLv, nullptr}
#define L(n, d, lo, hi, l) {n, lo, hi, d, Display::List, 0, l}
#define RETIRED {"-", 0, 127, 0, Display::Plain, 0, nullptr}
#define NONE {"-", 0, 0, 0, Display::Plain, 0, nullptr}
const ParamDef kParamDefs[kParams] = {
    // OSC 1
    LV("WAVE", 0, 0, kWaveMax), K("PD SHAPE", 40, 0, 127), LV("PD AMT", 0, 0, 127), K("OCT", 0, -2, 2), K("SEMI", 0, -12, 12), K("FINE", 0, -50, 50),
    K("LEVEL", 100, 0, 127), RETIRED,
    // OSC 2
    K("WAVE", 2, 0, kWaveMax), K("PD SHAPE", 40, 0, 127), K("PD AMT", 0, 0, 127), K("OCT", 0, -2, 2), K("SEMI", 7, -12, 12), K("FINE", 6, -50, 50),
    K("LEVEL", 0, 0, 127), K("SYNC", 0, 0, 127),
    // SUB / UNISON
    K("SUB LVL", 0, 0, 127), K("SUB OCT", -1, -2, -1), K("NOISE", 0, 0, 127), K("RING", 0, 0, 127), K("UNISON", 1, 1, 4), K("UNI DET", 20, 0, 127),
    K("UNI BLND", 64, 0, 127), K("WIDTH", 64, 0, 127),
    // FILTER 1
    L("MODEL", 0, 0, 7, kModels), LV("CUTOFF", 80, 0, 127), LV("RESO", 30, 0, 127), K("DRIVE", 0, 0, 127), K("KEYTRK", 40, 0, 127),
    LV("ENV AMT", 40, 0, 127), K("HPF", 0, 0, 127), K("MIX F1/F2", 0, 0, 127),
    // FILTER 2
    L("MODEL", 1, 0, 7, kModels), K("CUTOFF", 100, 0, 127), K("RESO", 10, 0, 127), K("DRIVE", 0, 0, 127), L("ROUTE", 0, 0, 1, kRoute),
    L("ACTIVE", 0, 0, 1, kOffOn), K("KEYTRK", 0, 0, 127), K("ENV AMT", 0, 0, 127),
    // GRIT
    K("BITS", 16, 1, 16), K("COMPAND", 0, 0, 127), K("RATE", 127, 0, 127), K("DRIFT", 0, 0, 127), K("LOOP ERR", 0, 0, 127), K("WOW", 0, 0, 127),
    K("CLIP", 0, 0, 127), K("MIX", 127, 0, 127),
    // AMP ENV
    K("ATTACK", 4, 0, 127), K("DECAY", 50, 0, 127), K("SUSTAIN", 70, 0, 127), K("RELEASE", 40, 0, 127), K("VEL SENS", 80, 0, 127),
    K("LEVEL", 100, 0, 127), K("PAN", 64, 0, 127), K("VEL>ATK", 0, 0, 127),
    // MOD
    K("LFO RATE", 40, 0, 127), K("LFO DEPTH", 0, 0, 127), L("LFO DEST", 0, 0, 3, kLfoDest), L("LFO SHAPE", 0, 0, 3, kWaves), K("ENV>PD", 0, 0, 127),
    K("ENV AMT+", 0, 0, 127), K("MOD WHL", 64, 0, 127), K("AFTERT", 0, 0, 127),
    // GLOBAL
    K("MASTER", 100, 0, 127), K("BEND RNG", 2, 0, 24), K("MIDI CH", 0, 0, 16), K("TUNE", 0, -50, 50), L("CLOCK", 0, 0, 2, kClock),
    K("PREVIEW", 80, 0, 127), NONE, NONE,
};
#undef K
#undef LV
#undef L
#undef RETIRED
#undef NONE

#define PAGE(n, g, p) {n, Group::g, {p * 8 + 0, p * 8 + 1, p * 8 + 2, p * 8 + 3, p * 8 + 4, p * 8 + 5, p * 8 + 6, p * 8 + 7}}
// EXCITE: the oscillators. BODY: the filters, the converter, and GLOBAL (a fourth face, waived in tests/engines/Measure.h). COLOUR: the
// envelope and the modulation, behind the host's shared COLOUR page.
const PageDef kPages[] = {
    PAGE("OSC 1", Excite, 0), PAGE("FILTER 1", Body, 3),   // each key's first face first (C3: EXCITE, BODY lead the list)
    PAGE("OSC 2", Excite, 1), PAGE("SUB", Excite, 2),
    PAGE("FILTER 2", Body, 4), PAGE("GRIT", Body, 5), PAGE("GLOBAL", Body, 8),
    PAGE("AMP ENV", Colour, 6), PAGE("MOD", Colour, 7),
};
#undef PAGE
const uint8_t kPageCount = (uint8_t)(sizeof kPages / sizeof kPages[0]);

}  // namespace cathode
}  // namespace engines
