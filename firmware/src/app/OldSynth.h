// The retired CATHODE synth's sounds, in songs saved before PRISM took its place (N-C5 #368): each comes back as the PRISM sound nearest to it.
// The rules were fitted over the CATHODE preset library (tools/prism_translate.cpp grades them against the engine itself, tests/ref).
#ifndef __APP_OLD_SYNTH_H
#define __APP_OLD_SYNTH_H

#include <stdint.h>

#include "app/Params.h"

namespace app::old_synth {

constexpr int kValues = (PG_GLOB + 1) * kParamsPerPage;   // its nine pages, by page * 8 + knob

// What PRISM has no counterpart for, and the rules dropped: a bit each (the grader lists them; a song's load does not ask).
enum Gap : uint32_t {
    kGapBank = 1, kGapRing = 2, kGapFilter2 = 4, kGapGrit = 8, kGapNotch = 16, kGapHpf = 32, kGapLfoAmp = 64, kGapOsc2 = 128,
    kGapSubPitch = 256, kGapLfoSquare = 512, kGapNoiseOnly = 1024, kGapPd = 2048, kGapMissingBank = 4096, kGapStack = 8192,
};

// `old`: kValues CATHODE values. `v`: engines::prism::kParams PRISM values. `trim`: what those need to play as loud as `old` did, 0.1 dB
// (Sound::trim; half of the library lands within 0.2 dB, nine in ten within 2.6). Returns the gaps.
uint32_t toPrism(const int16_t* old, int16_t* v, int* trim = nullptr);
int pan(const int16_t* old);   // its AMP PAN as COLOUR PAN

}  // namespace app::old_synth

#endif
