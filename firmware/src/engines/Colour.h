#ifndef __ENGINES_COLOUR_H
#define __ENGINES_COLOUR_H

// COLOUR (design L7, T12a): one shared per-lane stage, the same eight knobs on every lane. It runs once per lane AFTER the lane's voices are
// summed, and does nothing but a gain when neutral. Its filter envelope follows the lane's latest hit (hit()). Modelled on the lean voice's chain
// (lean/LeanDsp.h: Simper SVF, the engine's soft clip), which it uses but does not change; Cathode's own per-voice chain stays as it is.
// The sends are levels the host's bus reads (reverb, delay); the stage itself writes only the dry lane.
#include "engines/Engine.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace colour {

// Append-only, as every parameter table.
enum Param : uint8_t { FILTER, RESO, ENV, DRIVE, LEVEL, PAN, REVERB, DELAY, ENV_DECAY, kParams };
// FILTER -1000..1000: below 0 a low pass closing toward 20 Hz, above 0 a high pass opening toward 20 kHz, 0 off (one knob, a DJ filter).
// RESO 0..1000 (Q 0.7..11). ENV -1000..1000 (+-5 octaves of cutoff at full velocity). DRIVE 0..1000. LEVEL in 0.1 dB, -600 (mute)..+60.
// PAN -1000..1000 (balance: the centre is unity on both sides, so a neutral stage is exact). REVERB, DELAY 0..1000. ENV_DECAY ms (deeper tab).
extern const ParamDef kParamDefs[kParams];
extern const PageDef kPage;

struct Patch {
    uint8_t filterOn, mode;      // mode: 0 low pass, 2 high pass (lean::Svf)
    uint8_t driveOn, dsp;        // dsp: the filter or the drive runs (else: gain only)
    float cutoffHz, q, envOct, envK;
    float driveG, driveMix;
    float gainL, gainR;
    float sendReverb, sendDelay;
};
struct State {
    lean::Svf fl, fr;
    lean::SvfCoef c;
    float env;
    int32_t ctl;
};

void compile(const int16_t* v, float sampleRate, Patch& p);
inline bool neutral(const Patch& p) { return !p.dsp && p.gainL == 1.0f && p.gainR == 1.0f; }
// Lane units for the governor and the meter (1 u = one plain lean voice): 0 when neutral. From bench/engine_cost under callgrind
// (2026-12-19, host estimate): busy (filter + envelope + drive) about 0.4 to 0.6 u per lane.
float cost(const Patch& p);
// Rung 0 (bit 0): gain and pan only, the filter and the drive off. The host re-applies its mask after every compile().
void shed(Patch& p, uint16_t mask);
void reset(State& s);
void hit(State& s, const Patch& p, float vel);   // the lane's latest hit restarts the filter envelope
// Adds n samples (any count) of the lane's sum into outL/outR. inR == nullptr: a mono lane (the voices' kMono), panned here.
void process(State& s, const Patch& p, float sampleRate, const float* inL, const float* inR, float* outL, float* outR, int n);

}  // namespace colour
}  // namespace engines

#endif
