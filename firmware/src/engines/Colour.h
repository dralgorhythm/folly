#ifndef __ENGINES_COLOUR_H
#define __ENGINES_COLOUR_H

// COLOUR: one stage per lane, run once AFTER the lane's voices are summed; only a gain when neutral. It writes the dry lane: the host's bus reads the sends.
#include "engines/ColourParams.h"
#include "engines/Engine.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace colour {

// Ranges (engines/ColourParams.h):
// FILTER -1000..1000: below 0 a low pass closing toward 20 Hz, above 0 a high pass opening toward 20 kHz, 0 off.
// RESO 0..1000 (Q 0.7..11). ENV -1000..1000 (+-5 octaves of cutoff at full velocity). DRIVE 0..1000 (level-matched: driveCut). LEVEL 0.1 dB, -600 (mute)..60.
// PAN -1000..1000 (balance: the centre is unity on both sides, so a neutral stage is exact). ENV_DECAY ms. BITS 0 off..1000 (10 down to 2 bits).
// RATE 0 off..1000 (sample and hold, down to 1/64 of the rate). DRIFT 0 off..1000.

// DRIFT at full: each hit's level, pitch and tone move within these, three independent triangular draws. Pitch goes by NoteEvent::detune (an engine that ignores it
// doesn't vary), tone by the filter's cutoff (only while FILTER runs). The level moves over kDriftRamp samples, so a ringing tail doesn't step.
constexpr float kDriftDb = 1.5f;
constexpr int kDriftCents = 15;
constexpr float kDriftOct = 0.25f;
constexpr int kDriftRamp = 64;

// A neutral part has no code in the loop that runs.
enum Part : uint8_t { kFilter = 1, kDrive = 2, kBits = 4, kRate = 8, kFilterEnv = 16 };
// shed() rungs, in the governor's order (bit i of the mask = rung i); kShedFilterQuality stops the envelope moving the cutoff. DRIVE and the filter are the sound
// itself: never shed. COLOUR never drops a note.
enum Rung : uint16_t { kShedBits = 1, kShedRate = 2, kShedFilterQuality = 4 };

struct Patch {
    uint8_t parts;
    uint8_t mode;                // 0 low pass, 2 high pass (lean::Svf)
    float cutoffHz, q, envOct, envK;
    float driveG, driveMix;
    float bitScale, bitInv;
    float rate;                  // held samples per sample (0..1]
    float gainL, gainR;          // LEVEL, PAN and driveCut
    float sendReverb, sendDelay;
    float drift;                 // 0: every hit identical, no draw made
};
struct State {
    lean::Svf fl, fr;
    lean::SvfCoef c;
    float env;
    float holdL, holdR, ph;
    int32_t ctl;
    float g = 1.0f, gTo = 1.0f, gStep = 0.0f;   // DRIFT's level: now, the hit's, the step a sample
    int32_t gLeft = 0;
    float tone = 0.0f;                          // DRIFT's octaves on the cutoff
    float ring = 1.0f;                          // a mover on RESO: times Q
    float sweep = 0.0f;                         // a mover on FILTER: octaves on the cutoff, set by the host once a block (EngineLanes::move)
};

struct Drift {
    float gain = 1.0f;
    int8_t cents = 0;
    float oct = 0.0f;
};
// The draws are the host's (core::rnd with purpose::DriftLevel/Pitch/Tone).
Drift drift(const Patch& p, uint32_t rLevel, uint32_t rPitch, uint32_t rTone);
Drift drift(float amount, uint32_t rLevel, uint32_t rPitch, uint32_t rTone);   // `amount` 0..1, for a sampler lane's own DRIFT

void compile(const int16_t* v, float sampleRate, Patch& p);
// compile() after some values moved (bit i of `moved`: Param i), bit for bit the same but cheaper: no libm for PAN or LEVEL. `p` must come from values equal to `v`
// where `moved` is clear. The host re-applies its shed mask, as after compile().
void lay(const int16_t* v, uint32_t moved, float sampleRate, Patch& p);
inline bool bare(const Patch& p) { return !(p.parts & (kFilter | kDrive | kBits | kRate)); }   // but for gain and pan
inline bool neutral(const Patch& p) { return !p.parts && p.gainL == 1.0f && p.gainR == 1.0f; }
// Lane units (1 u = one plain lean voice); a neutral part costs 0. Fitted in tests/qemu/costs.cpp.
float cost(const Patch& p);
// The host re-applies `mask` after every compile().
void shed(Patch& p, uint16_t mask);
// Runs the filter, open, where FILTER at 0 leaves it out, so a mover can sweep it. The host calls this last on a lane's patch (EngineLanes::layColour).
// kSweepOct: a mover at full, as far as ENV goes.
constexpr float kSweepOct = 5.0f;
void open(Patch& p);
void reset(State& s);
void hit(State& s, const Patch& p, float vel);   // restarts the filter envelope
void hit(State& s, const Patch& p, float vel, const Drift& d);
// DRIFT's level on the lane's sum, in place; call before process(). inR == nullptr: a mono lane.
void level(State& s, float* inL, float* inR, int n);
// Adds n samples of the lane's sum into outL/outR. inR == nullptr: a mono lane, panned here. inL == nullptr: the voices are silent, and the stage runs only until
// its own tail falls under kFade, then settles to exact zero and costs nothing.
constexpr float kFade = 1e-5f;   // -100 dBFS
bool ringing(const State& s);
void process(State& s, const Patch& p, float sampleRate, const float* inL, const float* inR, float* outL, float* outR, int n);

// A value that moves under a sounding note is crossfaded over kMove samples from the patch that was playing, so nothing steps. A new hit takes its values as they
// are: a lock on its step holds from its first sample. The host starts a fade when it makes the new patch.
constexpr int kMove = 128;   // 2.9 ms
struct Pan { float l = 1.0f, r = 1.0f; };   // a patch's gains without the host's LEVEL glide, which is not faded here
struct Fade {
    Patch was;
    Pan pan;
    State old;           // its state, which runs on
    int32_t left = 0;    // samples left; 0: no fade
};
bool same(const Patch& a, const Pan& pa, const Patch& b, const Pan& pb);
void begin(Fade& f, State& s, const Patch& now);   // `now` fades in from f.was and f.pan, which the host has set
// process() with the fade over it; `gain` is the host's gain on `was`.
void processFade(Fade& f, State& s, const Patch& p, float gain, float sampleRate, const float* inL, const float* inR, float* outL, float* outR, int n);

}  // namespace colour
}  // namespace engines

#endif
