#ifndef __ENGINES_COLOUR_H
#define __ENGINES_COLOUR_H

// COLOUR (design L7, T12a): one shared per-lane stage, the same eight knobs on every lane. It runs once per lane AFTER the lane's voices are
// summed, and does nothing but a gain when neutral. Its filter envelope follows the lane's latest hit (hit()). Modelled on the lean voice's chain
// (lean/LeanDsp.h: Simper SVF, the engine's soft clip), which it uses but does not change; Cathode's own per-voice chain stays as it is.
// The sends are levels the host's bus reads (reverb, delay); the stage itself writes only the dry lane.
#include "engines/ColourParams.h"
#include "engines/Engine.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace colour {

// Param (engines/ColourParams.h, append-only): FILTER, RESO, ENV, DRIVE, LEVEL, PAN, REVERB, DELAY, ENV_DECAY, BITS, RATE.
// FILTER -1000..1000: below 0 a low pass closing toward 20 Hz, above 0 a high pass opening toward 20 kHz, 0 off (one knob, a DJ filter).
// RESO 0..1000 (Q 0.7..11). ENV -1000..1000 (+-5 octaves of cutoff at full velocity). DRIVE 0..1000 (level-matched: driveCut). LEVEL in 0.1 dB, -600 (mute)..+60.
// PAN -1000..1000 (balance: the centre is unity on both sides, so a neutral stage is exact). REVERB, DELAY 0..1000.
// Deeper tab: ENV_DECAY ms; BITS 0 off..1000 (10 down to 2 bits); RATE 0 off..1000 (sample and hold down to 1/64 of the rate);
// DRIFT 0 off..1000 (design L22): each hit gets its own small offset to level, pitch and tone, at full up to the k* bounds below.
// kParamDefs, kPage: engines/ColourParams.h (the panel names them without the DSP).

// DRIFT at full (design L22): a hit's level within +-kDriftDb, its pitch within +-kDriftCents (NoteEvent::detune, latched by the engine in
// start(); an engine that ignores detune is unvaried in pitch), its tone within +-kDriftOct of the filter's cutoff (only while FILTER runs:
// a lane with no filter is unvaried in tone). The three are independent draws, each triangular (most hits near the centre). The level moves
// over kDriftRamp samples from the hit, so a tail still ringing on the lane follows the new hit's level without a step.
constexpr float kDriftDb = 1.5f;
constexpr int kDriftCents = 15;
constexpr float kDriftOct = 0.25f;
constexpr int kDriftRamp = 64;

// The parts, each bypassed on its own when neutral (design L7 cost rule): a neutral part has no code in the loop that runs.
enum Part : uint8_t { kFilter = 1, kDrive = 2, kBits = 4, kRate = 8, kFilterEnv = 16 };
// shed() rungs, in the order the governor takes them (bit i of the mask = rung i): bits, rate, then filter quality (the envelope stops
// moving the cutoff). DRIVE and the filter are the sound itself and are never shed. Voices are shed last, by the engines; COLOUR never drops a note.
enum Rung : uint16_t { kShedBits = 1, kShedRate = 2, kShedFilterQuality = 4 };

struct Patch {
    uint8_t parts;               // Part bits that run
    uint8_t mode;                // 0 low pass, 2 high pass (lean::Svf)
    float cutoffHz, q, envOct, envK;
    float driveG, driveMix;
    float bitScale, bitInv;
    float rate;                  // held samples per sample (0..1]
    float gainL, gainR;          // LEVEL, PAN and driveCut
    float sendReverb, sendDelay;
    float drift;                 // DRIFT 0..1; 0: every hit identical, and no draw is made
};
struct State {
    lean::Svf fl, fr;
    lean::SvfCoef c;
    float env;
    float holdL, holdR, ph;
    int32_t ctl;
    float g = 1.0f, gTo = 1.0f, gStep = 0.0f;   // DRIFT's level: now, the hit's, and the per-sample move toward it
    int32_t gLeft = 0;                          // samples of that move left
    float tone = 0.0f;                          // DRIFT's tone: octaves on the cutoff, the latest hit's
    float ring = 0.0f;                          // and on RESO: octaves on the filter's Q
    float sweep = 0.0f;                         // a mover's: octaves on the cutoff, set by the host once a block (EngineLanes::move)
};

// One hit's DRIFT offsets. The default is none (gain 1, no detune, no tone): what every hit gets at DRIFT 0.
struct Drift {
    float gain = 1.0f;
    int8_t cents = 0;
    float oct = 0.0f;
};
// The offsets for draws rLevel, rPitch, rTone (core::rnd with purpose::DriftLevel/Pitch/Tone; the host draws them). DRIFT 0: none.
Drift drift(const Patch& p, uint32_t rLevel, uint32_t rPitch, uint32_t rTone);
Drift drift(float amount, uint32_t rLevel, uint32_t rPitch, uint32_t rTone);   // the same for an amount 0..1 that is not a patch's (a sampler lane's own DRIFT knob)

void compile(const int16_t* v, float sampleRate, Patch& p);
// The same patch after some values moved (bit i of `moved`: Param i): only what those values make is worked out again, so a step's lock on
// PAN or LEVEL costs no libm call and one on FILTER costs one. `p` must be compile()'s (or lay()'s) from values equal to `v` where `moved` is
// clear. The result equals compile(v) bit for bit; the host re-applies its shed mask, as after compile().
void lay(const int16_t* v, uint32_t moved, float sampleRate, Patch& p);
inline bool bare(const Patch& p) { return !(p.parts & (kFilter | kDrive | kBits | kRate)); }   // but for gain and pan
inline bool neutral(const Patch& p) { return !p.parts && p.gainL == 1.0f && p.gainR == 1.0f; }
// Lane units for the governor and the meter (1 u = one plain lean voice): 0 for each neutral part. Fitted to the M7's instructions
// (tests/qemu/costs.cpp).
float cost(const Patch& p);
// Takes the rungs in `mask` (Rung bits). The host re-applies its mask after every compile().
void shed(Patch& p, uint16_t mask);
// The filter runs, open, where FILTER at 0 leaves it out: a mover on FILTER sweeps it from there. The host hands a lane its patch in one
// place, and this is the last thing done to it there (EngineLanes::layColour). kSweepOct: how far a mover at full takes the cutoff, as far as ENV does.
constexpr float kSweepOct = 5.0f;
void open(Patch& p);
void reset(State& s);
void hit(State& s, const Patch& p, float vel);   // the lane's latest hit restarts the filter envelope
void hit(State& s, const Patch& p, float vel, const Drift& d);   // the same, with that hit's DRIFT (its level and tone)
// DRIFT's level on the lane's voice sum, in place, before process(): costs a test and returns while the level is 1 and still.
// inR == nullptr: a mono lane.
void level(State& s, float* inL, float* inR, int n);
// Adds n samples (any count) of the lane's sum into outL/outR. inR == nullptr: a mono lane (the voices' kMono), panned here.
// inL == nullptr: the lane's voices are silent this segment. The stage then runs only while its own tail (filter, sample-and-hold) still rings,
// and once that is under kFade it settles to exact zero and returns at once: an idle lane's COLOUR costs nothing (design L7, after K0).
constexpr float kFade = 1e-5f;   // -100 dBFS
bool ringing(const State& s);
void process(State& s, const Patch& p, float sampleRate, const float* inL, const float* inR, float* outL, float* outR, int n);

// A value that moves under a sounding note (a turn of a knob, a card, a lock let go) is faded to over kMove samples from the patch that was
// playing, both heard at once, so no part steps, starts or stops dead. A new hit takes the values as they are: a lock on its step holds from
// its first sample. The host starts a fade when it makes the new patch; while none runs a lane plays process() and nothing here costs.
constexpr int kMove = 128;   // 2.9 ms
struct Pan { float l = 1.0f, r = 1.0f; };   // a patch's gains without the host's own (its LEVEL glide, which is never faded here)
struct Fade {
    Patch was;           // what played before the move
    Pan pan;
    State old;           // and its state, which runs on
    int32_t left = 0;    // samples left; 0: no fade
};
bool same(const Patch& a, const Pan& pa, const Patch& b, const Pan& pb);   // they sound the same
void begin(Fade& f, State& s, const Patch& now);   // `now` plays from here on, faded in from `was` and `pan` (the host has set them)
// process() of the new patch with the fade over it; `gain` is the host's gain on `was`.
void processFade(Fade& f, State& s, const Patch& p, float gain, float sampleRate, const float* inL, const float* inR, float* outL, float* outR, int n);

}  // namespace colour
}  // namespace engines

#endif
