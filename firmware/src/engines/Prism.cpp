// PRISM, the macro oscillator (engines/Prism.h). Written natively from public techniques: polyBLEP (Välimäki and Huovilainen) applied as
// events with one sample of look-ahead, so a step anywhere inside a sample (a wrap, a pulse edge, a hard-sync reset) is corrected on both
// sides of it; Simper's TPT state-variable filter; Zavalishin's zero-delay ladder; the integrated-wavetable read (difference the running
// integral over the phase step: a box filter over one sample's travel, so one short table per frame needs no mip levels). Plaits' engines
// (MIT, vendored) were read for reference only. Phases are 32-bit integers and every increment is rounded to 2^-20 cycle, so an edge lands on
// the same sample on every target (S11's lesson: one float ulp of FMA moved square edges by whole samples between host and WASM).
#include "engines/Prism.h"

#include <math.h>
#include <new>

#include "audio/WaveBanks.h"
#include "engines/EngineDsp.h"
#include "engines/PrismGrit.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace prism {
namespace {
#include "engines/PrismTables.inc"

using lean::kCtl;                  // modulation, the filter's coefficients and the wave's weights move on this grid
using lean::fclamp;
using dsp::sinCycles;
using dsp::cyclesOf;
using dsp::kLn1e3;
constexpr float kIdle = dsp::kTailEnd;   // the envelope below this is over (-60 dB, engines/EngineDsp.h)
constexpr float kLevel = 0.4f;     // one voice at full velocity before the filter: room for chords and COLOUR's drive
constexpr float kInvPhase = 1.0f / 4294967296.0f;
constexpr int kWtShift = 25;       // 32 - log2(kWtLen)
static_assert(kWtLen == 1 << (32 - kWtShift), "the table length is the phase's top bits");
constexpr int kCardShift = 24;     // a card bank's frames (audio/WaveBanks.h) are twice as long
static_assert(audio::WaveBanks::kLen == 1 << (32 - kCardShift), "the card frame length is the phase's top bits");
constexpr int kPdPast = 4 * lean::kPdTaps - 3;   // PD's half-band reaches this many steps back from a sample's first (19 taps, two steps)
constexpr int kPoles = 4;              // the ladder's four one-pole stages (the SVF uses the first two)
constexpr int kOscs = kSaws + 1;
enum Held : int { kHeldOsc, kHeldTwin, kHeldO2, kHelds };   // a wave of its own past the sum: hard sync's second oscillator or a ringing one, and OSC 2
constexpr int kO2 = kOscs - 1;        // OSC 2's phase beside a model other than VA (SUPERSAW's saws use the ones under it)
// Control-rate and edit-time code, compiled for size: it runs once per 16 samples or once per knob change, and flash is the scarcer resource.
#if defined(__GNUC__) && !defined(__clang__)
#define PRISM_COLD __attribute__((noinline, optimize("Os")))
// Its two hottest loops, which card K15 timed a fifth dearer when the file was compiled for size (#1176): for speed.
#define PRISM_HOT __attribute__((noinline, flatten, optimize("O2")))
#else
#define PRISM_HOT __attribute__((noinline))
#define PRISM_COLD __attribute__((noinline))
#endif   // phases a voice keeps: SUPERSAW's saws, or VA's two oscillators and their two sync masters

const char* const kF2Names[] = {"OFF", "LP", "BP", "HP", "LP24"};
const char* const kRouteNames[] = {"SERIES", "PARALLEL"};
const char* const kModelNames[] = {"VA", "PWM", "SUPERSAW", "WAVETABLE", "FOLD", "CHIP", "ADDITIVE", "FORMANT", "PD"};
const char* const kFilterNames[] = {"LP", "BP", "HP", "LADDER", "ACID", "CLASSIC"};
const char* const kDestNames[] = {"PITCH", "TIMBRE", "CUTOFF", "MORPH", "LEVEL"};
const char* const kShapeNames[] = {"SINE", "TRI", "SAW", "HOLD", "SQR"};
const char* const kCurveNames[] = {"LINE", "RC"};
const char* const kOffOn[] = {"OFF", "ON"};
const char* const kGateNames[] = {"RING", "GATE"};
static_assert(sizeof kModelNames / sizeof kModelNames[0] == kModelCount, "a name per model");
static_assert(sizeof kFilterNames / sizeof kFilterNames[0] == kFilterTypes, "a name per filter type");
static_assert(sizeof kDestNames / sizeof kDestNames[0] == kLfoDests, "a name per LFO destination");
static_assert(sizeof kShapeNames / sizeof kShapeNames[0] == kLfoShapes, "a name per LFO shape");

// SUPERSAW: the saws' places in the spread (the centre first, then pairs outward) and their starting phases (fixed, so every hit is the same,
// and spread, so seven saws never start as one loud edge).
constexpr float kSawSpread[kSaws] = {0.0f, -0.34f, 0.34f, -0.67f, 0.67f, -1.0f, 1.0f};
// STACK: CATHODE's unison (lean/LeanPart.cpp): N members at det x 100 x (k / (N - 1) - 0.5) cents, started at these phases
constexpr int kStackMax = 4;
constexpr uint32_t kStackPhase[kStackMax] = {0xE6B39A00u, 0x85799E00u, 0xC51ADA00u, 0x5E9C3480u};   // kUnisonSeed x 2^32
constexpr uint32_t kSawPhase[kSaws] = {0u, 0x2F1A0000u, 0x9B3C0000u, 0x5D7E0000u, 0xC4210000u, 0x1E8B0000u, 0x7A650000u};

// CHIP: the arpeggios TIMBRE steps through (semitones over the note; off, then the console-tracker staples), and the pulse widths SHAPE
// picks before the 4-bit triangle.
constexpr int kArpSets = 8, kArpSteps = 4;
constexpr int8_t kArp[kArpSets][kArpSteps] = {{0, 0, 0, 0}, {0, 12, 0, 12}, {0, 7, 12, 7}, {0, 4, 7, 12}, {0, 3, 7, 12}, {0, 4, 7, 11},
                                              {0, 5, 7, 12}, {0, 12, 24, 12}};
constexpr float kChipWidth[] = {0.125f, 0.25f, 0.5f};
constexpr int kChipWidths = (int)(sizeof kChipWidth / sizeof kChipWidth[0]);

// ADDITIVE: up to this many sine partials, summed by the Chebyshev recurrence (two multiplies and two adds a partial).
constexpr int kPartials = 24;
static_assert(kPartials % 2 == 0, "addBlock sums partials in pairs");
// FORMANT: three formants per vowel (Hz) and their levels, A E I O U across SHAPE (Peterson and Barney's averages, rounded).
constexpr int kFormants = 3, kVowels = 5;
constexpr float kVowelHz[kVowels][kFormants] = {{800, 1150, 2900}, {400, 1600, 2700}, {300, 2300, 3000}, {450, 800, 2830}, {325, 700, 2530}};
constexpr float kFormantLevel[kFormants] = {1.0f, 0.63f, 0.3f};

// HI CUT: a sixth-order Butterworth low-pass, three state-variable stages at these Qs (CATHODE's mipped tables carry nothing past about
// sr/4, a brick wall a low-order filter can't stand in for)
constexpr int kHiCutStages = 3;
constexpr float kHiCutQ[kHiCutStages] = {0.5176f, 0.7071f, 1.9319f};

enum Stage : uint8_t { kIdleStage, kAttack, kDecay, kRelease };   // 0: the all-zero voice is idle

// shed()'s rungs, in the order the governor takes them (described there).
enum ShedRung : uint8_t { kFewer = 1, kNoLadder = 2, kNoLofi = 4, kOneOsc = 8, kAllShed = 15 };

struct Patch {
    uint8_t model, ftype, dest, lshape;
    uint8_t shed, saws, ens, pdLite;   // shed(): the rungs taken (0: the whole sound), SUPERSAW's saws (7, or 3), PWM's pulses (3, or 1), PD's short half-band
    float shape, timbre, morph, sub, noise, velTimb;
    float tune;                        // MIDI semitones of note 60
    float cutoff, reso, fenv, fdecBlk, keytrk, drive, velCut;   // cutoff and fenv in octaves (log2 Hz; octaves at the envelope's top)
    int32_t attackN; float attackStep;
    float decayK, sus, relK;
    float lfoInc, lfoDepth;            // the LFO's cycles per control block
    float clipG;                       // CLIP: the output drive's gain into the soft clip (0: off)
    float o2Level, o2Shape, o2Ratio;   // VA's second oscillator: level (0: the detuned twin), shape (0..1 VA's travel), pitch ratio
    float o2Sign;                      // O2 LEVEL under 0: OSC 2's polarity inverted (CATHODE's saw rises where PRISM's falls)
    float o2Sine;                      // O2 SHAPE under 0: the sine's share (1 at -1000), the triangle has the rest
    float subRatio;                    // the sub's pitch over the oscillator's (0.5: an octave under)
    float lowCut;                      // the high-pass's g (tan(pi fc / sr)); 0: the DC blocker instead
    float atkK;                        // ATK CURVE RC: the charge's per-sample step toward 1.3 (0: the line)
    grit::Coef grit;                   // GRIT: the converter, COMPAND, DRIFT, LOOP ERR, WOW (engines/PrismGrit.h)
    uint8_t lfoFree, ceil;             // ceil: a resonant filter, so the output is held under twice the input's peak (ceilBlock)
    uint8_t hiCut;                     // HI CUT: the stages to run (0: off)
    uint8_t gate;                      // GATE: SUSTAIN 0 still releases at gate-off (CATHODE's); 0: a one-shot
    uint8_t f2Type, f2Par;             // FILTER 2: off, LP, BP or HP; beside filter 1 (parallel) or after it
    uint8_t stack, stackSaw;           // STACK: SUPERSAW as CATHODE's unison of this many (0: PRISM's own spread); its wave is the saw
    uint8_t parts;                     // Part: what a voice has beyond its oscillator and its filter (plan)
    uint8_t steady;                    // nothing but the lane's hands and the filter's envelope moves a held note (plan)
    uint8_t subInv;                    // SUB INV: the sub starts half a cycle in
    int32_t ceilHold; float ceilRel;
    float sr, invSr;
    float tail;
    int32_t declickN;
    float hcA[kHiCutStages][2], hcG;   // HI CUT: each Butterworth stage's TPT SVF coefficients (a1, a2), and their g
    float outG;                        // GAIN as a factor, with kLevel folded in
    float f2Off, f2Env, f2Kt, f2K, f2G1;   // its cutoff over filter 1's (octaves), envelope (octaves at the top) and key track; SVF k; filter 1's gain beside it
    float envTimb;                     // ENV TIMB: the filter envelope's share of TIMBRE
    float ring;                        // RING: the share of osc 1 replaced by its product with OSC 2 (CATHODE's RING)
    float oscLevel;                    // OSC LEVEL: the oscillators (model and OSC 2) before the sub and noise; 0 skips them
    float stackDet, stackMix;          // WAVETABLE's STACK: the detune (0..1: 100 cents across) and the side members' level
    audio::WaveBanks::Ref bank;        // WAVETABLE's card bank (BANK): frames null for the built-in tables
    audio::WaveBanks::Ref bank2;       // OSC 2's card bank (O2 BANK): frames null for VA's wave
    const audio::WaveBanks* banks;     // the store the Ref names, checked live() once per render
    uint32_t key;                      // a number for all this patch was made from: a block set up under the same one still stands (setBlock)
};

// One control block's oscillator setup (kept in the voice: a block can span two render() calls).
struct Wave { float aTri, aSaw, aSq, dc; uint32_t w; };   // naive = aTri tri + aSaw saw + aSq pulse(w) - dc
struct Block {
    Wave wave[kEnsemble];              // VA: [0]; PWM: one per pulse
    uint32_t inc[kOscs];               // per phase
    float rinc[kOscs];                 // 1 / inc, so a step's time is a multiply
    float gain[kOscs];                 // per oscillator
    uint32_t subInc, o2Inc;
    float subC, subS;                  // the sub's rotation per sample: cos and sin of its step
    float o2C, o2S, o2SinGain;         // OSC 2's sine: its rotation's step and its gain
    lean::PdCoef pd;                   // PD: CATHODE's phase distortion this block (the knee and its slopes)
    float ringD, ringK;                // RING this block (0: off): its depth, and OSC 2's output back to CATHODE's level x wave (1 + 0.6 L)
    float g, k, a1, a2;                // the filter: SVF (g, k, a1, a2), or ladder (k; a1 = 1/(1+g), a2 = 1/(1+k G^4))
    float f2a1, f2a2, f2a3;            // FILTER 2's SVF this block
    float G, G2, G3, norm;
    float drive, driveNorm;
    float ha1, ha2, ha3;               // LOW CUT: the high-pass SVF's coefficients (k = sqrt 2)
    Wave o2;                           // OSC 2 beside a model other than VA: its wave (phase, increment and gain at index kO2)
    const int16_t *t0, *t1;            // WAVETABLE (and CHIP's triangle): the two frames read and the crossfade between them
    float mix, incCycles;
    float unscale;                     // the frames' integral to cycles x amplitude
    uint8_t card;                      // t0, t1 are in a card bank (kCardShift: twice the built-in frame's length)
    uint8_t o2Card;                    // OSC 2 reads its card bank: o2t0, o2t1 at o2Mix, o2K the integral's difference to output
    const int16_t *o2t0, *o2t1;
    float o2Mix, o2K;
    float foldA, foldBias, triMix;     // FOLD: the folder's gain and offset (cycles of its sine), the source's sine-to-triangle mix
    union {
        float amp[kPartials];          // ADDITIVE: each partial's level
        struct {                       // FORMANT
            float amp[kFormants], ratio[kFormants];                // each formant's level, and its frequency over the pitch
            struct { float e, half, h; } step[kFormants];          // its sine's step: (2 sin(angle / 2))^2, half the angle in cycles, and 2 sin(angle / 2) x level
            float breath;              // noise under the pitch window
        } vowel;
    };
    int np;                            // ADDITIVE: partials sounding
    uint8_t every;                     // ADDITIVE: 1, or the sum worked out every second or fourth sample (addBlock)
    uint8_t n, sync, table;            // oscillators running; VA's hard sync on; CHIP reading its triangle table
    uint8_t ftype;                     // the filter these coefficients are for (FTYPE, or kLp for a ladder shed)
    uint8_t hiCut;                     // HI CUT: the stages running
    uint8_t model;                     // the model all this is for: MODEL turned under a sounding note sets the block up again
    float outG, clipG;                 // the patch's, taken with the filter they are level with (shed)
    float slope;                       // SUPERSAW: what its saws together add a sample
    uint32_t wobInc;                   // WAVETABLE's own slow LFO, a block
    uint32_t key;                      // what this was set up from (setBlock): the patch and its card banks,
    float semis, timbre, morph;        // the pitch and the macros as they stood (a steady patch: the bend and the listens that move them),
    uint32_t heard;                    // a steady patch: the bend and the listens it was set up under, as one number (heardOf),
    float base;                        // and the cutoff but for the filter's envelope
    float oct, fenv;                   // and for the filter: its cutoff and FILTER 2's envelope
};

// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane.
struct Voice {
    uint32_t ph[kOscs];
    float f2s[kPoles];                 // FILTER 2's SVF state (LP24: two stages)
    float pdH[kPdPast];                // PD: the half-band's history (two steps a sample), oldest first
    uint32_t subPh, lfoPh, wobPh;      // the sub (an octave down), the LFO, PWM's and WAVETABLE's own slow LFO
    float subX, subY;                  // the sub's rotation (cos, sin), resynced to subPh on the control grid so no drift builds up
    uint32_t o2Ph; float o2X, o2Y;     // OSC 2's sine (O2 SHAPE under 0): the same kind of rotation
    float ampDev;                      // LFO to LEVEL: this control block's gain change (0: none)
    float clipX, clipF;                // CLIP's antiderivative state: the last input and its integral
    Block b;
    float body[kCtl];                  // this control block after the filter, before the envelope: the host may cut a block anywhere, so it is rendered whole
    float held[kHelds];                // the step waves' previous sample, which still takes the look-ahead half of a corner's correction (Steps)
    uint32_t lead;                     // ADDITIVE: how far ph runs early (addBlock)
    float iPrev;                       // WAVETABLE: the integral at the current phase, read with the current frames and mix
    float o2IPrev;                     // OSC 2's card bank: the same at its phase
    float s[kPoles];                   // filter state (SVF: two, ladder: four)
    float dc;                          // the DC blocker after the filter: the offset it takes out
    float hp0, hp1;                    // LOW CUT's high-pass state
    float hc[kHiCutStages][2];         // HI CUT's stages' state
    grit::State grit;                  // GRIT's clock, held value and wanders
    float ceilI, ceilO; int32_t holdI, holdO;   // the resonant ceiling's peak followers (input, output) and their holds
    float env, decayK, relK, fenv, lfoHold;
    int32_t attackN;
    float vel, hard, pitch;            // vel: the hit's gain; hard: its velocity, 0..1, for the tone. pitch: MIDI semitones of this note (TUNE, the note, its detune)
    float off, offStep; int32_t offN;  // the re-strike declick: the old voice's last value, faded to 0
    float last;
    uint32_t seed;
    int32_t ctl;
    dsp::Level lv;                     // level() (W13 B)
    uint8_t stage, active, fresh, oneShot, arp, loud, every;   // arp: CHIP's arpeggio step; loud: the ceiling's knee is in reach (bodyBlock); every: what pdH holds of ADDITIVE (addBlock)
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "PRISM patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "PRISM voice over the cap");

PRISM_COLD float kOf(float ms, float sr) {   // the per-sample multiplier that falls 60 dB over ms
    const float n = ms * 0.001f * sr;
    return expf(kLn1e3 / (n > 1.0f ? n : 1.0f));
}
// Cycles per sample to a phase increment, rounded to 2^-20 cycle (see the top of the file) and held under 0.45 of the rate.
uint32_t incOf(float cycles) { return (uint32_t)(fclamp(cycles, 0.0f, 0.45f) * 1048576.0f + 0.5f) << 12; }
float u01(int16_t v) { return (float)v * 0.001f; }

// What render() asks of a patch every control block, asked once: at compile() and after shed().
enum Part : uint8_t { kBefore = 1, kSubPart = 2, kNoisePart = 4, kDrivePart = 8, kAfter = 16 };
// Nothing but the lane's hands and the filter's envelope moves a held note. (PWM's pulses and CHIP's arpeggio have a clock of their own;
// OSC 2's sine goes back to its phase every control block.)
PRISM_COLD bool steadyOf(const Patch& P) {
    return P.lfoDepth <= 0.0f && P.envTimb == 0.0f && !P.grit.move && (P.o2Sine <= 0.0f || P.o2Level <= 0.0f) && P.model != kPwm && P.model != kChip;
}
PRISM_COLD void plan(Patch& P) {
    const bool before = P.o2Level > 0.0f || P.oscLevel < 1.0f || P.hiCut || P.lowCut > 0.0f || P.grit.on || P.ceil;
    P.parts = (uint8_t)((before ? kBefore : 0) | (P.sub > 0.0f ? kSubPart : 0) | (P.noise > 0.0f ? kNoisePart : 0) | (P.drive > 0.0f ? kDrivePart : 0) |
                        (P.f2Type || P.ceil ? kAfter : 0));
    P.steady = steadyOf(P);
}
PRISM_COLD void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    new (&P) Patch();   // the padding is zeroed too: hosts compare patches byte-wise
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.model = (uint8_t)(v[MODEL] >= 0 && v[MODEL] < kModelCount ? v[MODEL] : (int)kVa);
    P.ftype = (uint8_t)(v[FTYPE] >= 0 && v[FTYPE] < kFilterTypes ? v[FTYPE] : (int)kLp);
    P.dest = (uint8_t)(v[LFO_DEST] >= 0 && v[LFO_DEST] < kLfoDests ? v[LFO_DEST] : (int)kToPitch);
    P.lshape = (uint8_t)(v[LFO_SHAPE] >= 0 && v[LFO_SHAPE] < kLfoShapes ? v[LFO_SHAPE] : (int)kSine);
    P.saws = kSaws;
    P.ens = kEnsemble;
    P.shape = u01(v[SHAPE]); P.timbre = u01(v[TIMBRE]); P.morph = u01(v[MORPH]);
    P.sub = u01(v[SUB]); P.noise = u01(v[NOISE]); P.velTimb = u01(v[VEL_TIMB]);
    // what cost() and shed() read (HitCtx::costOnly), then the rest
    P.reso = u01(v[RESO]);
    P.drive = u01(v[DRIVE]);
    P.o2Level = fabsf(u01(v[O2_LEVEL]));
    P.clipG = v[CLIP] > 0 ? 1.0f + 6.0f * u01(v[CLIP]) : 0.0f;
    grit::compile(P.grit, v[BITS], v[RATE], v[GRIT_MIX] > 0 ? u01(v[GRIT_MIX]) : 0.0f, u01(v[COMPAND]), u01(v[DRIFT]), u01(v[LOOP_ERR]), u01(v[WOW]), P.sr);
    // CATHODE's dry ceiling, where a resonant peak can lift the output: a ladder past 0.6, an SVF past Q 3
    P.ceil = P.ftype >= kLadder ? P.reso > 0.6f : P.reso > 0.85f;
    P.lowCut = v[LOW_CUT] > 0 ? tanf(3.14159265f * fminf((float)v[LOW_CUT], 0.45f * P.sr) * P.invSr) : 0.0f;
    P.ring = u01(v[RING]);
    P.f2Type = (uint8_t)(v[F2_TYPE] > 0 && v[F2_TYPE] <= 4 ? v[F2_TYPE] : 0);
    P.oscLevel = v[OSC_LEVEL] <= -600 ? 0.0f : v[OSC_LEVEL] >= 0 ? 1.0f : powf(10.0f, (float)v[OSC_LEVEL] * 0.005f);   // -60 dB: off
    P.stack = (uint8_t)((P.model == kSupersaw || P.model == kWavetable) && v[STACK] >= 2 ? (v[STACK] < kStackMax ? v[STACK] : kStackMax) : 0);
    P.stackSaw = v[TIMBRE] >= 328 && v[TIMBRE] <= 338;
    P.hiCut = v[HI_CUT] > 0 ? kHiCutStages : 0;
    P.tune = (float)v[TUNE] * 0.1f + (float)v[FINE] * 0.01f;
    P.lfoDepth = u01(v[LFO_DEPTH]);
    P.o2Sine = v[O2_SHAPE] < 0 ? -u01(v[O2_SHAPE]) : 0.0f;
    P.envTimb = (float)v[ENV_TIMB] * 0.001f;
    P.fenv = 7.0f * (float)v[FENV] * 0.001f;
    P.steady = steadyOf(P);
    if (ctx.costOnly) return;
    P.cutoff = 4.321928f + 9.965784f * u01(v[CUTOFF]);   // log2(20) .. log2(20000)
    P.fdecBlk = powf(kOf((float)v[FDECAY], P.sr), (float)kCtl);
    P.keytrk = u01(v[KEYTRK]); P.velCut = u01(v[VEL_CUT]);
    P.attackN = (int32_t)((float)v[ATTACK] * 0.001f * P.sr + 0.5f);
    P.attackStep = P.attackN > 0 ? 1.0f / (float)P.attackN : 0.0f;
    P.decayK = kOf((float)v[DECAY], P.sr);
    P.sus = u01(v[SUSTAIN]);
    P.relK = kOf((float)v[RELEASE], P.sr);
    P.lfoInc = (float)v[LFO_RATE] * 0.01f * P.invSr * (float)kCtl;
    P.o2Sign = v[O2_LEVEL] < 0 ? -1.0f : 1.0f;   // under 0: OSC 2 inverted
    P.o2Shape = v[O2_SHAPE] > 0 ? u01(v[O2_SHAPE]) : 0.0f;   // under 0: the sine side (o2Sine)
    P.o2Ratio = v[O2_FINE] == 0 ? powf(2.0f, (float)v[O2_TUNE] * (1.0f / 120.0f))   // (O2 FINE 0: bit-identical to the tenths alone)
                                : powf(2.0f, ((float)v[O2_TUNE] * 10.0f + (float)v[O2_FINE]) * (1.0f / 1200.0f));
    P.subRatio = v[SUB_TUNE] == 0 ? powf(2.0f, -1.0f - (float)v[SUB_OCT])   // (SUB TUNE 0: bit-identical to the octaves alone)
                                  : powf(2.0f, -1.0f - (float)v[SUB_OCT] + (float)v[SUB_TUNE] * (1.0f / 120.0f));
    if (v[ATK_CURVE] > 0 && P.attackN > 1) P.atkK = 1.0f - powf(1.0f - 1.0f / 1.3f, 1.0f / (float)P.attackN);
    P.lfoFree = v[LFO_FREE] > 0;
    P.ceilHold = (int32_t)(0.025f * P.sr + 0.5f);
    P.ceilRel = expf(-1.0f / (0.150f * P.sr));
    // The one-shot ring (a gate-0 hit, what the host sends when the engine decides): the attack, then DECAY to -60 dB.
    P.tail = (float)P.attackN * P.invSr + (float)v[DECAY] * 0.001f;
    P.declickN = (int32_t)(kDeclickMs * 0.001f * P.sr + 0.5f);
    P.gate = v[GATE] > 0;
    P.subInv = v[SUB_INV] > 0;
    P.f2Par = v[F2_ROUTE] > 0;
    P.f2Off = (float)v[F2_CUT] * (1.0f / 120.0f);   // tenths of a semitone
    P.f2Env = 7.0f * (float)v[F2_ENV] * 0.001f;
    P.f2Kt = u01(v[F2_KEYT]);
    P.f2K = 2.0f - 1.96f * u01(v[F2_RESO]);
    P.f2G1 = 1.0f - u01(v[F2_BAL]);
    P.outG = kLevel * (v[GAIN] > 0 ? powf(10.0f, (float)v[GAIN] * 0.005f) : 1.0f);
    P.stackDet = u01(v[STACK_DET]); P.stackMix = u01(v[STACK_MIX]);
    if (P.hiCut) {
        const float g = tanf(3.14159265f * fminf((float)v[HI_CUT], 0.45f * P.sr) * P.invSr);
        for (int s = 0; s < kHiCutStages; ++s) {
            const float k = 1.0f / kHiCutQ[s], a1 = 1.0f / (1.0f + g * (g + k));
            P.hcA[s][0] = a1; P.hcA[s][1] = g * a1;
        }
        P.hcG = g;
    }
    if (P.model == kWavetable && v[BANK] >= 0 && ctx.banks) {   // a bank not loaded yet stays null: the host recompiles on the store's gen
        P.bank = ctx.banks->find(v[BANK]);
        if (P.bank.frames) P.banks = ctx.banks;
    }
    if (P.model != kVa && P.o2Level > 0.0f && v[O2_BANK] >= 0 && ctx.banks) {   // OSC 2's own card bank: O2 SHAPE picks its frame
        P.bank2 = ctx.banks->find(v[O2_BANK]);
        if (P.bank2.frames) { P.banks = ctx.banks; P.o2Shape = u01(v[O2_SHAPE] > 0 ? v[O2_SHAPE] : 0); P.o2Sine = 0.0f; }
    }
    uint32_t key = (uint32_t)(uintptr_t)P.bank.frames ^ (uint32_t)(uintptr_t)P.bank2.frames;
    auto mix = [&](uint32_t w) { key = ((key << 5 | key >> 27) ^ w) * 0x9E3779B1u; };   // (turned, so a sign bit moves every bit after it)
    int k = 0;
    for (; k + 1 < kParams; k += 2) { uint32_t two; memcpy(&two, v + k, sizeof two); mix(two); }
    if (k < kParams) mix((uint16_t)v[k]);
    P.key = key & ~127u;   // the low bits: setBlock's own
    plan(P);
}

// A ladder's level against the SVF's: resonance takes the bottom of its band down, a driven LADDER's input lift gives some back, and CLASSIC's
// clipped stages hold it about 7 dB down (the median over the card's presets).
inline float ladderGain(const Patch& P) {
    if (P.ftype == kClassic) return 0.45f;
    const float k = (P.ftype == kAcid ? 7.8f : 3.99f) * P.reso;
    return (1.0f + (P.ftype == kLadder && P.drive > 0.0f ? 0.7f * k : 0.0f)) / (1.0f + k);
}
// The filter this patch runs: FTYPE, or the SVF low-pass for a ladder the governor took.
inline uint8_t filterOf(const Patch& P) { return P.ftype >= kLadder && (P.shed & kNoLadder) ? (uint8_t)kLp : P.ftype; }

PRISM_COLD void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool restrike = v.active;
    const float last = v.last;
    new (&v) Voice();   // (in place: v = Voice{} is built on the stack and copied)
    for (int i = 0; i < kSaws; ++i) v.ph[i] = P.model == kSupersaw || (P.model == kWavetable && P.stack) ? (P.stack ? (i < kStackMax ? kStackPhase[i] : 0u) : kSawPhase[i]) : 0u;
    if (P.model == kChip) {   // a pulse starts halfway through its high part: the cycle is symmetric, so a fast decay leaves no offset
        const int region = (int)(P.shape * ((float)kChipWidths + 0.999f));
        if (region < kChipWidths) v.ph[0] = 0u - (uint32_t)(kChipWidth[region] * 2147483648.0f);
    }
    v.pitch = P.tune + (ev.note >= 0 ? (float)(ev.note - 60) : 0.0f) + (float)ev.detune * 0.01f;   // detune: cents (design L22)
    v.vel = dsp::velGain(ev.vel);
    v.hard = dsp::hardOf(ev.vel);
    v.decayK = P.decayK; v.relK = P.relK;
    v.subPh = P.subInv ? 0x80000000u : 0u;
    v.fenv = 1.0f;
    v.seed = dsp::laneSeed(ev.lane, 0);   // the same noise on every hit of a lane (design: identical hits by default; DRIFT varies them)
    v.oneShot = (P.sus <= 0.0f && !P.gate) || ev.gate == 0;   // gate 0: the engine decides, so a held patch rings as a one-shot
    if (P.attackN > 0) { v.stage = kAttack; v.attackN = P.attackN; }
    else { v.stage = kDecay; v.env = 1.0f; }
    v.off = restrike ? last : 0.0f;
    v.offN = restrike && P.declickN > 0 ? P.declickN : 0;
    v.offStep = v.offN ? v.off / (float)v.offN : 0.0f;
    v.last = last;
    grit::start(v.grit, 1u + ((uint32_t)ev.tick ^ ((uint32_t)ev.lane << 24)), P.sr);   // every hit wanders its own way (tick 0, lane 0: CATHODE's first note); GRIT off too: a knob can turn it on under the note
    v.ctl = 0;
    v.active = 1;
    v.fresh = 1;
    v.lv = dsp::Level{};
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (v.active && !v.oneShot && v.stage != kIdleStage) v.stage = kRelease;
}

PRISM_COLD float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.rising(v.stage == kAttack, v.vel) : 0.0f; }

// m samples of the amplitude envelope into e (m <= kCtl).
void envBlock(Voice& v, const Patch& P, float* e, int m) {
    int j = 0;
    while (j < m) {
        switch (v.stage) {
            case kAttack: {
                if (v.attackN > P.attackN) v.attackN = 1 + (int32_t)((1.0f - v.env) * (float)P.attackN);   // (ATTACK turned down under the note: what is left of it, at the new rate)
                const int k = m - j < v.attackN ? m - j : v.attackN;
                float x = v.env;
                if (P.atkK > 0.0f) for (int i = 0; i < k; ++i) { x += (1.3f - x) * P.atkK; x = x > 1.0f ? 1.0f : x; e[j++] = x; }   // RC
                else for (int i = 0; i < k; ++i) { x += P.attackStep; e[j++] = x; }
                v.env = x;
                if ((v.attackN -= k) <= 0) { v.env = 1.0f; v.stage = kDecay; }
                break;
            }
            case kDecay: {
                const float s = v.oneShot ? 0.0f : P.sus, k = v.decayK;
                float x = v.env - s;
                for (; j < m; ++j) { x *= k; e[j] = s + x; }
                v.env = s + x;
                break;
            }
            case kRelease: {
                float x = v.env;
                const float k = v.relK;
                for (; j < m; ++j) { x *= k; e[j] = x; }
                v.env = x;
                break;
            }
            default: for (; j < m; ++j) e[j] = 0.0f;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The step oscillators (VA, PWM, SUPERSAW). A naive wave plus polyBLEP corrections, one sample late: a step of J at time d after it (0..1 of
// a sample) adds J d^2 / 2 to the sample before (held, not yet out) and takes J (1 - d)^2 / 2 from the sample after.
inline float naive(const Wave& W, uint32_t ph) {
    const float c = (float)(ph >> 8) * (1.0f / 16777216.0f);
    const float tri = 1.0f - 4.0f * fabsf(c - 0.5f);
    return W.aTri * tri + W.aSaw * (1.0f - 2.0f * c) + (ph < W.w ? W.aSq : -W.aSq) - W.dc;   // the saw falls, so its harmonics share the pulse's sign
}
inline void step(float J, float d, float& held, float& cur) {
    held += 0.5f * J * d * d;
    const float e = 1.0f - d;
    cur -= 0.5f * J * e * e;
}
// The arc a phase swept this sample, (old, ph], contains x: x - old is in 1..inc.
inline bool swept(uint32_t old, uint32_t inc, uint32_t x) { return (uint32_t)(x - old - 1u) < inc; }

// All of a voice's step waves over one control block, as one line. Between two corners (a wrap, a pulse's edge, a triangle's top) a wave is
// straight, and so is any sum of them: seven saws are one level and one slope. So an oscillator costs a sample nothing. It adds where it starts
// and what it rises a sample, and each of its corners that falls in the block adds a jump, with its polyBLEP halves, or a change of slope.
// The level is read from the phases every control block, so nothing drifts. The sum goes out one sample late: held is its last sample.
struct Steps {
    float at = 0.0f, slope = 0.0f;     // the sum at the block's start, and what a sample adds
    bool any = false;                  // a corner fell in this block: x is in use
    float x[kCtl + 2];                 // what sample j (1..kCtl) adds over the one before it, besides the slope

    void open() { if (!any) { any = true; for (float& e : x) e = 0.0f; } }
    // the wave jumps by J, d samples (0..1) before sample i
    void jump(int i, float d, float J) {
        open();
        const float e = 1.0f - d, before = 0.5f * J * d * d, after = 0.5f * J * e * e;
        x[i - 1] += before; x[i] += J - before - after; x[i + 1] += after;
    }
    // its slope changes by D there
    void bend(int i, float d, float D) {
        open();
        x[i] += D * d;
        for (int j = i + 1; j <= kCtl; ++j) x[j] += D;
    }
    // Every time in this block that a phase passes a corner room + 1 steps of 2^-32 cycle ahead: at(sample, how long before it). Most blocks: never.
    template <class F>
    static void corners(uint32_t room, uint32_t inc, float rinc, F at) {
        if (room / (uint32_t)kCtl >= inc) return;
        for (int i = 0;;) {
            const uint32_t q = room / inc;
            if (q >= (uint32_t)(kCtl - i)) return;
            i += (int)q + 1;
            const uint32_t past = (q + 1u) * inc - 1u - room;
            at(i, (float)past * rinc);
            room = ~past;
        }
    }
    void add(uint32_t& phase, uint32_t inc, float rinc, const Wave& W, float g) {
        const uint32_t ph = phase;
        phase = ph + inc * (uint32_t)kCtl;
        const float rise = (float)inc * kInvPhase * g, side = 4.0f * W.aTri * rise;
        at += g * naive(W, ph);
        slope += (ph < kHalf ? side : -side) - 2.0f * W.aSaw * rise;
        const float up = 2.0f * g * (W.aSq + W.aSaw);   // the wrap: saw and pulse both rise 2
        corners(~ph, inc, rinc, [&](int i, float d) { jump(i, d, up); if (side != 0.0f) bend(i, d, 2.0f * side); });
        if (W.aSq != 0.0f) corners(W.w - ph - 1u, inc, rinc, [&](int i, float d) { jump(i, d, -2.0f * g * W.aSq); });   // the pulse's falling edge
        if (side != 0.0f) corners(kHalf - ph - 1u, inc, rinc, [&](int i, float d) { bend(i, d, -2.0f * side); });
    }
    // n plain saws; their slopes are summed already
    void saws(uint32_t* phase, const uint32_t* inc, const float* rinc, const float* g, int n, float slopes) {
        slope += slopes;
        for (int k = 0; k < n; ++k) {
            const uint32_t ph = phase[k];
            const float up = 2.0f * g[k];
            phase[k] = ph + inc[k] * (uint32_t)kCtl;
            at += g[k] - up * ((float)(ph >> 8) * (1.0f / 16777216.0f));
            corners(~ph, inc[k], rinc[k], [&](int i, float d) { jump(i, d, up); });
        }
    }
    template <bool kAdd>
    void out(float& held, float* buf) {
        const auto put = [&](int j, float v) { buf[j] = kAdd ? buf[j] + v : v; };
        float y = at;
        if (any) {
            put(0, held + x[0]);
            y += x[0];
            for (int j = 1; j < kCtl; ++j) { y += slope + x[j]; put(j, y); }
            y += slope + x[kCtl];
        } else {
            put(0, held);
#pragma GCC unroll 4
            for (int j = 1; j < kCtl; ++j) { y += slope; put(j, y); }
            y += slope;
        }
        held = y;
    }
    static constexpr uint32_t kHalf = 0x80000000u;
};

// Hard sync: VA's slave oscillator over a control block, added into out one sample late. The master's wrap is a corner too, and where it falls sets
// the slave's phase, so its corners are met in order: between two of them the wave is a straight line, stepped, and the sample one falls in runs the full sum.
__attribute__((noinline)) void syncBlock(uint32_t& psRef, uint32_t& pmRef, uint32_t incS, float rS, uint32_t incM, float rM, const Wave& Wref, float g, float& heldRef, float* out) {
    int m = kCtl;
    const Wave W = Wref;
    constexpr uint32_t kHalf = 0x80000000u, kEnd = 0xFFFFFFFFu;
    uint32_t ps = psRef, pm = pmRef;
    float held = heldRef;
    const bool edge = W.aSq != 0.0f, tri = W.aTri != 0.0f;
    const float rise = (float)incS * kInvPhase * g, saw = -2.0f * W.aSaw * rise, side = 4.0f * W.aTri * rise;   // what a sample adds
    while (m > 0) {
        uint32_t room = edge && ps < W.w ? W.w - 1u - ps : kEnd - ps;   // how far to the last phase before the next corner
        if (tri && ps < kHalf && kHalf - 1u - ps < room) room = kHalf - 1u - ps;
        uint32_t k = incS ? room / incS : (uint32_t)m;
        if (incM) {
            const uint32_t km = (kEnd - pm) / incM;
            if (km < k) k = km;
        }
        if (k > (uint32_t)m) k = (uint32_t)m;
        if (k > 0) {
            ps += incS;
            float cur = g * naive(W, ps);
            const float d = saw + (ps < kHalf ? side : -side);
            *out++ += held;
            for (uint32_t j = k - 1u; j > 0; --j) { *out++ += cur; cur += d; }
            held = cur;
            ps += (k - 1u) * incS;
            pm += k * incM;
            m -= (int)k;
            if (m <= 0) break;
        }
        // the sample the corner falls in
        const uint32_t o = ps, om = pm;
        float cur;
        pm += incM;
        if (pm < om) {   // the master wrapped d samples ago: the slave restarts from 0 then
            const float d = (float)pm * rM;
            const uint32_t at = ps + (uint32_t)((float)incS * (1.0f - d));
            ps = (uint32_t)((float)incS * d);
            cur = g * naive(W, ps);
            step(g * (naive(W, 0u) - naive(W, at)), d, held, cur);
        } else {
            ps += incS;
            cur = g * naive(W, ps);
            if (ps < o) step(2.0f * g * (W.aSq + W.aSaw), (float)ps * rS, held, cur);   // the wrap: saw and pulse both rise 2
            if (edge && swept(o, incS, W.w)) step(-2.0f * g * W.aSq, (float)(uint32_t)(ps - W.w) * rS, held, cur);   // the pulse's falling edge
        }
        *out++ += held;
        held = cur;
        --m;
    }
    pmRef = pm;
    psRef = ps;
    heldRef = held;
}

// The step oscillators (VA, PWM, SUPERSAW and CHIP's pulse) over a control block. o2: where VA's second one goes (RING keeps it apart; else buf)
__attribute__((noinline)) void stepBlock(Voice& v, int model, float* buf, float* o2) {
    const Block& b = v.b;
    if (model == kVa && b.sync) {   // two oscillators at most, each a slave phase and its sync master
        for (int j = 0; j < kCtl; ++j) buf[j] = 0.0f;
        for (int k = 0; k < b.n; ++k)
            syncBlock(v.ph[2 * k], v.ph[2 * k + 1], b.inc[2 * k], b.rinc[2 * k], b.inc[2 * k + 1], b.rinc[2 * k + 1], b.wave[k], b.gain[2 * k], v.held[k], buf);
        if (b.n > 1) return;
    } else {
        Steps s;
        if (model == kSupersaw && b.wave[0].aTri == 0.0f && b.wave[0].aSq == 0.0f) s.saws(v.ph, b.inc, b.rinc, b.gain, b.n, b.slope);
        else {
            const int each = model == kVa ? 2 : 1, n = model == kVa && o2 != buf ? 1 : b.n;
            for (int k = 0; k < n; ++k) s.add(v.ph[each * k], b.inc[each * k], b.rinc[each * k], b.wave[model == kSupersaw ? 0 : k], b.gain[each * k]);
        }
        s.out<false>(v.held[kHeldOsc], buf);
        if (model == kVa && o2 != buf && b.n > 1) {
            Steps t;
            t.add(v.ph[2], b.inc[2], b.rinc[2], b.wave[1], b.gain[2]);
            t.out<true>(v.held[kHeldTwin], o2);
            return;
        }
    }
    if (v.held[kHeldTwin] != 0.0f) { buf[0] += v.held[kHeldTwin]; v.held[kHeldTwin] = 0.0f; }   // a second one that stopped, or joined the sum, lets its last sample out
}
// OSC 2 beside another model
__attribute__((noinline)) void o2Block(Voice& v, float* buf) {
    const Block& b = v.b;
    Steps s;
    s.add(v.ph[kO2], b.inc[kO2], b.rinc[kO2], b.o2, b.gain[kO2]);
    s.out<true>(v.held[kHeldO2], buf);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// WAVETABLE: the integral at phase ph through frames f0, f1 at crossfade mix.
// kShift: the phase's shift to a sample index (built-in kWtShift, a card bank kCardShift), a constant so the loop keeps its immediates.
template <int kShift>
inline float integralOf(const int16_t* t0, const int16_t* t1, float mix, uint32_t ph) {
    const int i = (int)(ph >> kShift);
    const float fr = (float)(ph & ((1u << kShift) - 1u)) * (1.0f / (float)(1u << kShift));
    const float a = (float)t0[i] + (float)(t0[i + 1] - t0[i]) * fr;
    const float c = (float)t1[i] + (float)(t1[i + 1] - t1[i]) * fr;
    return a + mix * (c - a);
}
template <int kShift>
inline float integral(const Block& b, uint32_t ph) { return integralOf<kShift>(b.t0, b.t1, b.mix, ph); }
inline float integral(const Block& b, uint32_t ph) { return b.card ? integral<kCardShift>(b, ph) : integral<kWtShift>(b, ph); }
template <int kShift>
__attribute__((noinline)) void wtLoop(Voice& v, float* buf, int m) {
    const Block& b = v.b;
    uint32_t ph = v.ph[0];
    float prev = v.iPrev;
    const float k = b.unscale / b.incCycles;
    for (int j = 0; j < m; ++j) {
        ph += b.inc[0];
        const float cur = integral<kShift>(b, ph);
        buf[j] = (cur - prev) * k;
        prev = cur;
    }
    v.ph[0] = ph;
    v.iPrev = prev;
}
// WAVETABLE's STACK: each member its own phase and gain through the shared frames; its integral restarts from the phase each block
template <int kShift>
__attribute__((noinline)) void wtStackLoop(Voice& v, float* buf, int m) {
    const Block& b = v.b;
    for (int j = 0; j < m; ++j) buf[j] = 0.0f;
    for (int n = 0; n < b.n; ++n) {
        uint32_t ph = v.ph[n];
        float prev = integral<kShift>(b, ph);
        const uint32_t inc = b.inc[n];
        const float k = b.gain[n] * b.unscale / ((float)inc * kInvPhase);
        for (int j = 0; j < m; ++j) {
            ph += inc;
            const float cur = integral<kShift>(b, ph);
            buf[j] += (cur - prev) * k;
            prev = cur;
        }
        v.ph[n] = ph;
    }
}
inline void wtBlock(Voice& v, float* buf, int m) {
    if (v.b.n > 1) { if (v.b.card) wtStackLoop<kCardShift>(v, buf, m); else wtStackLoop<kWtShift>(v, buf, m); return; }
    if (v.b.card) wtLoop<kCardShift>(v, buf, m); else wtLoop<kWtShift>(v, buf, m);
}
// OSC 2's card bank (O2 BANK), added into buf: CATHODE's second wavetable oscillator
__attribute__((noinline)) void o2WtBlock(Voice& v, float* buf, int m) {
    const Block& b = v.b;
    uint32_t ph = v.ph[kO2];
    float prev = v.o2IPrev;
    for (int j = 0; j < m; ++j) {
        ph += b.inc[kO2];
        const float cur = integralOf<kCardShift>(b.o2t0, b.o2t1, b.o2Mix, ph);
        buf[j] += (cur - prev) * b.o2K;
        prev = cur;
    }
    v.ph[kO2] = ph;
    v.o2IPrev = prev;
}

// ADDITIVE: b.np sine partials of the phase, sin(k x) by the recurrence s(k+1) = 2 cos(x) s(k) - s(k-1), restarted from the exact
// sine and cosine at every point (no drift).
inline float partials(const float* amp, int np, uint32_t ph) {   // np: even, setBlock pads with a silent partial
    const float s1 = sinCycles(cyclesOf(ph)), c2 = 2.0f * sinCycles(cyclesOf(ph) + 0.25f);
    float lo = 0.0f, hi = s1, sum = 0.0f;   // sin((k-1) x), sin(k x): two partials a turn, so the pair never needs moving
    for (int k = 0; k < np; k += 2) {
        sum += amp[k] * hi;
        lo = c2 * hi - lo;                  // sin((k+2) x)
        sum += amp[k + 1] * lo;
        hi = c2 * lo - hi;                  // sin((k+3) x)
    }
    return sum;
}
// The sum holds nothing over its top partial, so a low note needs only every second or fourth sample worked out; a short interpolator fills in
// the rest, within -70 dB of the partial it reads worst. It reads four points ahead, so the oscillator runs that far early (6 or 12 samples),
// and v.pdH keeps the seven points a block shares with the next.
constexpr int kAddPast = 7;
constexpr float kAddHalf = 0.115f, kAddQuarter = 0.055f;   // the top partial, in cycles a sample, up to which every second or fourth is enough
inline int everyOf(float top) { return top <= kAddQuarter ? 4 : top <= kAddHalf ? 2 : 1; }
constexpr float kMid2[4] = {-0.006260577f, 0.037912394f, -0.140649825f, 0.608883458f};
constexpr float kMid4[4] = {-0.005765220f, 0.036478517f, -0.138793743f, 0.608002762f}, kSide4[2 * 4] = {-0.004431749f, 0.028953532f, -0.119048447f, 0.869652376f, 0.290035424f, -0.085170302f, 0.023754946f, -0.003857003f};   // halfway, and a quarter of the way (three quarters: mirrored)
static_assert(kAddPast <= kPdPast, "the points are kept where PD keeps its steps");
PRISM_HOT void addBlock(Voice& v, float* buf) {
    const Block& b = v.b;
    const uint32_t inc = b.inc[0];
    uint32_t ph = v.ph[0];
    const int every = b.every;
    float x[kAddPast + kCtl / 2];
    if (every != v.every) {   // the note's start, or a pitch that took the top partial over a limit: the points before, from the phase
        ph += (every > 1 ? 3u * (uint32_t)every * inc : 0u) - v.lead;   // (what was run early goes back at the pitch it was taken at)
        if (every > 1) for (int j = 0; j < kAddPast; ++j) v.pdH[j] = partials(b.amp, b.np, ph - (uint32_t)((kAddPast - 1 - j) * every) * inc);
        v.every = (uint8_t)every;
    }
    if (every == 1) for (int j = 0; j < kCtl; ++j) buf[j] = partials(b.amp, b.np, ph += inc);
    else {
        const int points = kCtl / every;
        memcpy(x, v.pdH, sizeof(float) * kAddPast);
        for (int j = 0; j < points; ++j) x[kAddPast + j] = partials(b.amp, b.np, ph += (uint32_t)every * inc);
        const float* at = x;
        float* to = buf;
        const auto even = [](const float* p, const float* h) { return h[0] * (p[0] + p[7]) + h[1] * (p[1] + p[6]) + h[2] * (p[2] + p[5]) + h[3] * (p[3] + p[4]); };
        for (int j = 0; j < points; ++j, ++at) {
            if (every == 2) *to++ = even(at, kMid2);
            else {
                const float* h = kSide4;
                *to++ = h[0] * at[0] + h[1] * at[1] + h[2] * at[2] + h[3] * at[3] + h[4] * at[4] + h[5] * at[5] + h[6] * at[6] + h[7] * at[7];
                *to++ = even(at, kMid4);
                *to++ = h[7] * at[0] + h[6] * at[1] + h[5] * at[2] + h[4] * at[3] + h[3] * at[4] + h[2] * at[5] + h[1] * at[6] + h[0] * at[7];
            }
            *to++ = at[4];
        }
        memcpy(v.pdH, x + points, sizeof(float) * kAddPast);
    }
    v.lead = every > 1 ? 3u * (uint32_t)every * inc : 0u;
    v.ph[0] = ph;
}

// FORMANT: a formant oscillator. Each pitch period restarts three sines at the formants' frequencies under one window, (1 - p)^2 over the
// period: it closes to 0 with a flat slope before the restart, so the restart has no step; the spectrum is the pitch's harmonics shaped by
// three peaks at the formants. Breath is noise under the same window (an aspirated voice pulses with its pitch).
// Within a period each sine moves by the same angle a sample, so it is stepped, y' = y + d', d' = d - e y with e = (2 sin(angle / 2))^2, and read
// from the phase again at every restart and every control block (16 steps stay within -110 dB of the sine).
__attribute__((noinline)) void formantBlock(Voice& v, float* buf) {
    const Block& b = v.b;
    const auto& w = b.vowel;
    uint32_t ph = v.ph[0];
    const uint32_t inc = b.inc[0];
    const float e0 = w.step[0].e, e1 = w.step[1].e, e2 = w.step[2].e, fall = (float)inc * kInvPhase;
    const bool breathes = w.breath > 0.0f;
    if (breathes) {
        uint32_t seed = v.seed;
        for (int j = 0; j < kCtl; ++j) buf[j] = w.breath * dsp::white(seed);
        v.seed = seed;
    }
    for (int j = 0; j < kCtl;) {
        ph += inc;
        const uint32_t left = inc ? ~ph / inc : 0xFFFFu;   // samples after this one before the period restarts
        const int n = left < (uint32_t)(kCtl - 1 - j) ? (int)left + 1 : kCtl - j;
        const float p = (float)ph * kInvPhase;
        float y[kFormants], d[kFormants], q = 1.0f - p;
        for (int k = 0; k < kFormants; ++k) {
            const float at = p * w.ratio[k];
            y[k] = w.amp[k] * sinCycles(at);
            d[k] = w.step[k].h * sinCycles(at - w.step[k].half + 0.25f);
        }
        float y0 = y[0], y1 = y[1], y2 = y[2], d0 = d[0], d1 = d[1], d2 = d[2];
        const auto play = [&](auto under) {
            for (const int end = j + n; j < end; ++j) {
                buf[j] = q * q * (y0 + y1 + y2 + under(buf[j]));
                q -= fall;
                d0 -= e0 * y0; y0 += d0;
                d1 -= e1 * y1; y1 += d1;
                d2 -= e2 * y2; y2 += d2;
            }
        };
        if (breathes) play([](const float& x) { return x; });
        else play([](const float&) { return 0.0f; });
        ph += (uint32_t)(n - 1) * inc;
    }
    v.ph[0] = ph;
}

// FOLD: a sine-to-triangle source through a sine folder, sin(2 pi (foldA x + foldBias)). The folder's output stays band-limited to about
// (pi/2 gain + 1) harmonics, so setBlock caps the gain by pitch instead of oversampling; foldBias tilts it toward the even harmonics.
// PD: CATHODE's own oscillator (lean::pdTick), a block at a time: its steps at twice the rate in one run after the last block's, then the half-band
// over them (lite: its three-tap one, on the same delay)
__attribute__((noinline)) void pdBlock(Voice& v, float* buf, int m, bool lite) {
    const lean::PdTables& T = lean::pdTables();
    const lean::PdCoef c = v.b.pd;
    float x[kPdPast + 2 * kCtl];
    memcpy(x, v.pdH, sizeof v.pdH);
    uint32_t ph = v.ph[0];
    const uint32_t half = v.b.inc[0] >> 1;
    const float s0 = 2048.0f * c.s0, s1 = 2048.0f * c.s1;
    float* to = x + kPdPast;
    for (int j = 2 * m; j > 0; --j) {
        ph += half;
        const float p = (float)ph * kInvPhase;
        const float at = p < c.knee ? s0 * p : 1024.0f + s1 * (p - c.knee);
        int i = (int)at;
        if (i > 2047) i = 2047;
        const float y = T.sine[i];
        *to++ = y + (at - (float)i) * (T.sine[i + 1] - y) - c.dc;
    }
    const float* mid = x + kPdPast + 1 - (2 * lean::kPdTaps - 1);   // the first sample's centre
    if (lite) for (int j = 0; j < m; ++j, mid += 2) buf[j] = 0.5f * mid[0] + 0.25f * (mid[-1] + mid[1]);
    else {
        static_assert(lean::kPdTaps == 5, "the sum below is written out");   // count-ok: the taps a side
        const float h0 = T.h[0], h1 = T.h[1], h2 = T.h[2], h3 = T.h[3], h4 = T.h[4];
        for (int j = 0; j < m; ++j, mid += 2)
            buf[j] = 0.5f * mid[0] + h0 * (mid[-1] + mid[1]) + h1 * (mid[-3] + mid[3]) + h2 * (mid[-5] + mid[5]) + h3 * (mid[-7] + mid[7]) + h4 * (mid[-9] + mid[9]);
    }
    memcpy(v.pdH, x + 2 * m, sizeof v.pdH);
    v.ph[0] = ph;
}

__attribute__((noinline)) void foldBlock(Voice& v, float* buf) {
    const Block& b = v.b;
    const uint32_t inc = b.inc[0];
    uint32_t ph = v.ph[0] + inc;
    const float a = b.foldA, bias = b.foldBias, t = b.triMix, half = 0.5f * (float)inc * kInvPhase;
    const float h = 2.0f * sinCycles(half), e = h * h;
    float s = sinCycles(cyclesOf(ph)), d = h * sinCycles(cyclesOf(ph) - half + 0.25f);   // the source's sine, stepped through the control block (formantBlock)
    for (int j = 0; j < kCtl; ++j) {
        const float tri = 1.0f - 4.0f * fabsf((float)(ph + 0x40000000u) * kInvPhase - 0.5f);   // in phase with the sine: 0, rising
        buf[j] = sinCycles(a * (s + t * (tri - s)) + bias);
        ph += inc;
        d -= e * s; s += d;
    }
    v.ph[0] = ph - inc;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Control-rate only: the polynomials once each, called, not inlined at every use (setBlock runs once per 16 samples; flash is the scarcer).
__attribute__((noinline)) float ex2(float x) { return lean::fastExp2(x); }
__attribute__((noinline)) float sin1(float c) { return sinCycles(c); }
__attribute__((noinline)) float tanPi(float u) { return lean::fastTanPi(u); }
__attribute__((noinline)) float tanh1(float x) { return lean::tanhFast(x); }
float lfoValue(Voice& v, const Patch& P) {
    const uint32_t o = v.lfoPh;
    v.lfoPh += (uint32_t)(P.lfoInc * 4294967296.0f);
    const float c = (float)v.lfoPh * kInvPhase;
    switch (P.lshape) {
        case kTri: { const float q = c < 0.75f ? c : c - 1.0f; return 1.0f - 4.0f * fabsf(q - 0.25f); }   // as the sine: 0 rising at the start
        case kSquare: return c < 0.5f ? 1.0f : -1.0f;
        case kSaw: return 2.0f * c - 1.0f;
        case kHold:
            if (v.lfoPh < o || v.fresh) v.lfoHold = dsp::white(v.seed);
            return v.lfoHold;
        default: return sin1(c);
    }
}
float hzOf(float semis) { return 440.0f * ex2((semis - 69.0f) * (1.0f / 12.0f)); }

// VA's wave at SHAPE: triangle -> saw -> square -> narrow pulse.
PRISM_COLD void vaWave(Wave& W, float shape) {
    W = Wave{};
    W.w = 0x80000000u;
    if (shape < 1.0f / 3.0f) { const float t = 3.0f * shape; W.aTri = 1.0f - t; W.aSaw = t; }
    else if (shape < 2.0f / 3.0f) { const float t = 3.0f * shape - 1.0f; W.aSaw = 1.0f - t; W.aSq = t; }
    else { const float t = 3.0f * shape - 2.0f; W.aSq = 1.0f; W.w = (uint32_t)((0.5f - 0.42f * t) * 4294967296.0f); }
    W.dc = W.aSq * (2.0f * (float)W.w * kInvPhase - 1.0f);
}

// The built-in frames f0, f1 (PrismTables.inc).
void builtIn(Block& b, int f0, int f1) {
    b.t0 = kWt[f0];
    b.t1 = kWt[f1];
    b.unscale = kWtUnscale;
    b.card = 0;
}

// The oscillators' increments, weights and frames. card: WAVETABLE's card bank is live this render (Patch::bank).
PRISM_COLD void setOscs(Voice& v, const Patch& P, float semis, float timbre, float morph, bool card, bool card2) {
    const float shape = P.shape;
    const float cyc = hzOf(semis) * P.invSr;
    v.grit.cyc = fminf(cyc, 0.5f);
    Block& b = v.b;
    b.card = 0;
    b.sync = 0;
    if (b.model != P.model) { v.every = 0; v.lead = 0u; }   // another model wrote over ADDITIVE's points
    b.model = P.model;
    switch (P.model) {
        case kVa: {
            vaWave(b.wave[0], shape);
            // the second oscillator: its own shape, interval and level (O2 LEVEL), or the first one's twin, faded in over TIMBRE's first 5%
            const bool own = P.o2Level > 0.0f;
            const float bLev = own ? P.o2Level : fclamp(timbre * 20.0f, 0.0f, 1.0f);
            if (own) vaWave(b.wave[1], P.o2Shape);
            else b.wave[1] = b.wave[0];
            const float cents = own && timbre <= 0.0f ? 0.0f : 3.0f + 45.0f * timbre * timbre;
            const float dn = bLev > 0.0f ? ex2(-cents * (1.0f / 2400.0f)) : 1.0f, up = (own ? P.o2Ratio : 1.0f) / dn;
            const float ratio = ex2(2.0f * morph);                         // the slave: 1 .. 4 times the master
            b.sync = morph > 0.001f;
            b.n = bLev > 0.0f ? 2 : 1;
            b.inc[1] = incOf(cyc * dn); b.inc[0] = b.sync ? incOf(cyc * dn * ratio) : b.inc[1];
            b.inc[3] = incOf(cyc * up); b.inc[2] = b.sync ? incOf(cyc * up * ratio) : b.inc[3];
            const float norm = 1.0f / (1.0f + 0.6f * bLev);
            b.gain[0] = norm; b.gain[2] = norm * bLev * (own ? P.o2Sign * (1.0f - P.o2Sine) : 1.0f);
            b.o2SinGain = own ? norm * bLev * P.o2Sign * P.o2Sine : 0.0f;
            break;
        }
        case kPwm: {
            const float w0 = 0.5f - 0.42f * shape;
            const uint32_t wobInc = (uint32_t)(0.1f * ex2(6.3f * timbre) * P.invSr * (float)kCtl * 4294967296.0f);   // 0.1 .. 8 Hz
            v.wobPh += wobInc;
            const float spread = morph;
            b.n = P.ens > 1 && spread > 0.0f ? (uint8_t)P.ens : 1;
            float tot = 0.0f;
            for (int k = 0; k < b.n; ++k) {
                const float s = sin1(cyclesOf(v.wobPh) + (float)k * (1.0f / 3.0f));
                const float w = fclamp(w0 * (1.0f + 0.6f * s), 0.03f, 0.5f);
                Wave& W = b.wave[k];
                W = Wave{};
                W.aSq = 1.0f;
                W.w = (uint32_t)(w * 4294967296.0f);
                W.dc = 2.0f * w - 1.0f;
                const float cents = k == 0 ? 0.0f : (k == 1 ? -12.0f : 12.0f) * spread;
                b.inc[k] = incOf(cyc * ex2(cents * (1.0f / 1200.0f)));
                b.gain[k] = k == 0 ? 1.0f : spread;
                tot += b.gain[k];
            }
            const float norm = 1.0f / (1.0f + 0.35f * (tot - 1.0f));
            for (int k = 0; k < b.n; ++k) b.gain[k] *= norm;
            break;
        }
        case kSupersaw: {
            Wave& W = b.wave[0];
            if (P.stack) {   // CATHODE's unison: SHAPE the detune (its 100 cents across the stack), TIMBRE VA's wave, MORPH the side members' level
                vaWave(W, P.stackSaw ? 1.0f / 3.0f : timbre);   // TIMBRE at VA's saw (333): the saw alone
                const int N = P.stack;
                float pw = 0.0f;
                for (int k = 0; k < N; ++k) {
                    const float cents = 100.0f * shape * ((float)k / (float)(N - 1) - 0.5f);
                    const bool centre = (N & 1) ? k == N / 2 : (k == N / 2 - 1 || k == N / 2);
                    b.inc[k] = incOf(cyc * ex2(cents * (1.0f / 1200.0f)));
                    b.gain[k] = centre ? 1.0f : morph;
                    pw += b.gain[k] * b.gain[k];
                }
                const float norm = 1.0f / sqrtf(pw > 1e-6f ? pw : 1.0f);
                for (int k = 0; k < N; ++k) b.gain[k] *= norm;
                b.n = (uint8_t)N;
                break;
            }
            W = Wave{};
            W.aSaw = 1.0f;
            const float cents = 90.0f * shape * sqrtf(shape);
            const int most = P.saws;
            float pw = 0.0f;
            b.n = 1;
            for (int k = 0; k < most; ++k) {
                const int pair = (k + 1) / 2;                                         // 0 the centre, then 1..3
                const float lev = pair == 0 ? 1.0f - 0.6f * morph : fclamp(timbre * 3.0f - (float)(pair - 1), 0.0f, 1.0f) * (0.5f + 0.5f * morph);
                b.inc[k] = incOf(cyc * ex2(kSawSpread[k] * cents * (1.0f / 1200.0f)));
                b.gain[k] = lev;
                pw += lev * lev;
                if (lev > 0.0f) b.n = (uint8_t)(k + 1);
            }
            const float norm = 1.0f / sqrtf(pw > 1e-6f ? pw : 1.0f);
            for (int k = 0; k < b.n; ++k) b.gain[k] *= norm;
            break;
        }
        case kPd: {   // CATHODE's phase distortion (lean/LeanDsp.h pdTick): TIMBRE the amount, SHAPE where the knee leans
            b.inc[0] = incOf(cyc);
            b.pd = lean::pdCoef(timbre, shape, cyc);
            b.n = 1;
            break;
        }
        case kFold: {
            const float a = 1.0f + 11.0f * timbre * sqrtf(timbre);           // 1: a rounded sine; 12: a dozen folds
            const float most = (0.4f / cyc - 1.0f) * (2.0f / lean::kPi);    // the gain whose harmonics reach 0.4 of the rate
            b.foldA = 0.25f * fclamp(a, 1.0f, most > 1.0f ? most : 1.0f);
            b.foldBias = 0.25f * morph;
            b.triMix = shape;
            b.inc[0] = incOf(cyc);
            b.n = 1;
            break;
        }
        case kChip: {
            const int set = (int)(timbre * ((float)kArpSets - 0.001f));
            const uint32_t o = v.wobPh;                                         // the arpeggio clock: 4 .. 64 steps a second
            v.wobPh += (uint32_t)(4.0f * ex2(4.0f * morph) * P.invSr * (float)kCtl * 4294967296.0f);
            if (v.wobPh < o) v.arp = (uint8_t)((v.arp + 1) % kArpSteps);
            const float c = set ? hzOf(semis + (float)kArp[set][v.arp]) * P.invSr : cyc;
            const int region = (int)(shape * ((float)kChipWidths + 0.999f));
            b.n = 1;
            b.inc[0] = incOf(c);
            b.table = region >= kChipWidths;
            if (b.table) {   // the 4-bit triangle, read like a wavetable frame
                builtIn(b, kWtChipTri, kWtChipTri);
                b.mix = 0.0f;
                b.incCycles = (float)b.inc[0] * kInvPhase;
                v.iPrev = integral(b, v.ph[0]);
            } else {
                Wave& W = b.wave[0];
                W = Wave{};
                W.aSq = 1.0f;
                W.w = (uint32_t)(kChipWidth[region] * 4294967296.0f);
                W.dc = 2.0f * kChipWidth[region] - 1.0f;
                b.gain[0] = 1.0f / (2.0f - 2.0f * kChipWidth[region]);   // the high part's peak at 1: a narrow pulse is all positive spike
            }
            break;
        }
        case kAdditive: {
            const float want = 1.0f + (float)(kPartials - 1) * shape;               // partials asked for (the last one fades in)
            const float fit = 0.45f / cyc;                                           // partials under 0.45 of the rate
            const float top = want < fit ? want : fit;
            b.np = (int)top + 1 > kPartials ? kPartials : (int)top + 1;
            const float slope = 2.5f * (1.0f - timbre);                               // 2.5: dark, 0: every partial at the fundamental's level
            const float even = morph < 0.5f ? 2.0f * morph : 1.0f;                    // 0: odd partials only (hollow)
            const float odd = morph < 0.5f ? 1.0f : 2.0f - 2.0f * morph;              // 1: even partials only over the fundamental (octaves)
            float pw = 0.0f;
            for (int k = 0; k < b.np; ++k) {
                const int h = k + 1;
                float a = ex2(-slope * lean::fastLog2((float)h)) * (h == 1 ? 1.0f : (h & 1 ? odd : even));
                if ((float)h > top) a *= top - (float)(h - 1);                       // the last partial's share
                b.amp[k] = a;
                pw += a * a;
            }
            const float norm = 0.8f / sqrtf(pw > 1e-6f ? pw : 1.0f);
            for (int k = 0; k < b.np; ++k) b.amp[k] *= norm;
            b.every = (uint8_t)everyOf(top * cyc);
            if (b.np & 1) b.amp[b.np++] = 0.0f;                                       // even, for addBlock's pairs (kPartials is even)
            b.inc[0] = incOf(cyc);
            b.n = 1;
            break;
        }
        case kFormant: {
            auto& w = b.vowel;
            const float pos = shape * (float)(kVowels - 1);
            const int i = (int)pos < kVowels - 1 ? (int)pos : kVowels - 2;
            const float f = pos - (float)i, shift = ex2(1.2f * (timbre - 0.5f));    // TIMBRE: the formants 0.66 .. 1.5 times
            const float hz = cyc * P.sr;
            float tot = 0.0f;
            for (int k = 0; k < kFormants; ++k) {
                const float fhz = fclamp((kVowelHz[i][k] + f * (kVowelHz[i + 1][k] - kVowelHz[i][k])) * shift, 0.0f, 0.45f * P.sr);
                w.ratio[k] = fhz / hz;
                w.amp[k] = kFormantLevel[k];
                tot += kFormantLevel[k];
            }
            w.breath = 0.6f * morph;
            b.inc[0] = incOf(cyc);
            for (int k = 0; k < kFormants; ++k) {
                w.amp[k] *= 1.4f / tot;
                const float half = 0.5f * (float)b.inc[0] * kInvPhase * w.ratio[k], h = 2.0f * sin1(half);
                w.step[k] = {h * h, half, h * w.amp[k]};
            }
            b.n = 1;
            break;
        }
        default: {   // kWavetable
            b.wobInc = (uint32_t)((0.3f + 2.7f * morph) * P.invSr * (float)kCtl * 4294967296.0f);
            v.wobPh += b.wobInc;
            const float at = fclamp(timbre + 0.35f * morph * sin1(cyclesOf(v.wobPh)), 0.0f, 1.0f);
            if (card) {   // the card bank: TIMBRE sweeps its 64 frames (SHAPE's bank choice is BANK's)
                using audio::WaveBanks;
                const float pos = at * (float)(WaveBanks::kFrames - 1);
                const int f = (int)pos < WaveBanks::kFrames - 1 ? (int)pos : WaveBanks::kFrames - 2;
                b.t0 = P.bank.frames + f * WaveBanks::kStride;
                b.t1 = b.t0 + WaveBanks::kStride;
                b.mix = pos - (float)f;
                b.unscale = P.bank.unscale;
                b.card = 1;
            } else {
                const int bank = (int)fclamp(shape * (float)kWtBanks, 0.0f, (float)(kWtBanks - 1));
                const float pos = at * (float)(kWtFrames - 1);
                const int f = (int)pos < kWtFrames - 1 ? (int)pos : kWtFrames - 2;
                builtIn(b, bank * kWtFrames + f, bank * kWtFrames + f + 1);
                b.mix = pos - (float)f;
            }
            b.inc[0] = incOf(cyc);
            b.incCycles = (float)b.inc[0] * kInvPhase;
            b.n = 1;
            v.iPrev = integral(b, v.ph[0]);   // the integral at the phase now, through this block's frames: the difference never sees a frame change
            if (P.stack) {   // CATHODE's unison on a table: N reads of the same frames, as SUPERSAW's STACK (STACK DET the detune, STACK MIX the sides)
                const int N = P.stack;
                float pw = 0.0f;
                for (int k = 0; k < N; ++k) {
                    const float cents = 100.0f * P.stackDet * ((float)k / (float)(N - 1) - 0.5f);
                    const bool centre = (N & 1) ? k == N / 2 : (k == N / 2 - 1 || k == N / 2);
                    b.inc[k] = incOf(cyc * ex2(cents * (1.0f / 1200.0f)));
                    b.gain[k] = centre ? 1.0f : P.stackMix;
                    pw += b.gain[k] * b.gain[k];
                }
                const float norm = 1.0f / sqrtf(pw > 1e-6f ? pw : 1.0f);
                for (int k = 0; k < N; ++k) b.gain[k] *= norm;
                b.n = (uint8_t)N;
            }
            break;
        }
    }
    b.o2.aSq = b.o2.aSaw = b.o2.aTri = 0.0f;
    b.o2Card = 0;
    // OSC 2's gain at O2 LEVEL L. CATHODE sums its oscillators at their levels, so beside WAVETABLE (a lead at 1) it is L and beside
    // ADDITIVE (a lone partial at 0.8) 0.8 L; the other models keep the pair near full scale, L / (1 + 0.6 L)
    const float o2G = P.model == kWavetable ? P.o2Level : P.model == kAdditive ? 0.8f * P.o2Level : P.o2Level / (1.0f + 0.6f * P.o2Level);
    // RING: on OSC 2 of its own (O2 LEVEL), VA's without sync; ringK undoes OSC 2's gain to CATHODE's level x wave (L / o2G)
    b.ringD = P.ring > 0.0f && P.o2Level > 0.0f && !(P.model == kVa && b.sync) ? P.ring : 0.0f;
    b.ringK = P.model == kWavetable ? 1.0f : P.model == kAdditive ? 1.25f : 1.0f + 0.6f * P.o2Level;
    if (P.o2Level > 0.0f && P.model != kVa) {   // OSC 2 beside the model: a VA oscillator of its own
        vaWave(b.o2, P.o2Shape);
        b.inc[kO2] = incOf(cyc * P.o2Ratio);
        b.rinc[kO2] = b.inc[kO2] ? 1.0f / (float)b.inc[kO2] : 0.0f;
        b.gain[kO2] = P.o2Sign * o2G;
        b.o2SinGain = b.gain[kO2] * P.o2Sine;
        b.gain[kO2] *= 1.0f - P.o2Sine;
        if (card2) {   // O2 BANK: its card bank, O2 SHAPE across the frames, in place of VA's wave
            using audio::WaveBanks;
            const float pos = P.o2Shape * (float)(WaveBanks::kFrames - 1);
            const int f = (int)pos < WaveBanks::kFrames - 1 ? (int)pos : WaveBanks::kFrames - 2;
            b.o2t0 = P.bank2.frames + f * WaveBanks::kStride;
            b.o2t1 = b.o2t0 + WaveBanks::kStride;
            b.o2Mix = pos - (float)f;
            b.o2K = b.inc[kO2] ? P.o2Sign * P.o2Level * P.bank2.unscale / ((float)b.inc[kO2] * kInvPhase) : 0.0f;   // at O2 LEVEL itself, as CATHODE mixes its two
            b.o2Card = 1;
            b.gain[kO2] = 0.0f;
            b.ringK = 1.0f;   // the bank plays at O2 LEVEL itself
            v.o2IPrev = integralOf<kCardShift>(b.o2t0, b.o2t1, b.o2Mix, v.ph[kO2]);
        }
    }
    if (P.o2Sine > 0.0f && P.o2Level > 0.0f) {   // OSC 2's sine: a rotation, resynced to its phase on the control grid
        b.o2Inc = incOf(cyc * P.o2Ratio);
        b.o2S = sin1((float)b.o2Inc * kInvPhase);
        b.o2C = sin1((float)b.o2Inc * kInvPhase + 0.25f);
    } else b.o2SinGain = 0.0f;
    if (P.model == kSupersaw) {
        b.slope = 0.0f;
        for (int k = 0; k < b.n; ++k) b.slope -= 2.0f * b.gain[k] * (float)b.inc[k] * kInvPhase;
    }
    const int running = P.model == kVa ? 2 * b.n : b.n;   // VA: each oscillator and its master
    for (int k = 0; k < running; ++k) b.rinc[k] = b.inc[k] ? 1.0f / (float)b.inc[k] : 0.0f;
    b.subInc = incOf(cyc * P.subRatio);
    if (P.sub > 0.0f) {   // the rotation's step
        b.subS = sin1((float)b.subInc * kInvPhase);
        b.subC = sin1((float)b.subInc * kInvPhase + 0.25f);
    }
}
// The filters, at `oct` (log2 Hz).
PRISM_COLD void setFilter(Voice& v, const Patch& P, float oct) {
    Block& b = v.b;
    const float fc = fclamp(ex2(fclamp(oct, 4.0f, 15.0f)) * P.invSr, 0.0005f, 0.45f);
    if (P.f2Type) {   // FILTER 2: filter 1's modulated cutoff times its own ratio, envelope and key track (CATHODE's cutoff2 x cutMod / cutoff x own2)
        const float oct2 = oct + P.f2Off + P.f2Env * v.fenv + P.f2Kt * (v.pitch - 60.0f) * (1.0f / 12.0f);
        const float g2 = tanPi(fclamp(ex2(fclamp(oct2, 4.0f, 15.0f)) * P.invSr, 0.0005f, 0.45f));
        b.f2a1 = 1.0f / (1.0f + g2 * (g2 + P.f2K));
        b.f2a2 = g2 * b.f2a1;
        b.f2a3 = g2 * b.f2a2;
    }
    const float g = tanPi(fc);
    const uint8_t ftype = filterOf(P);
    if (ftype != b.ftype) {   // the governor took the ladder, or gave it back, mid-note: the new filter starts from the old one's output
        if (ftype == kLp) { v.s[1] = v.s[3] / ladderGain(P); v.s[0] = 0.0f; }
        else { const float y = v.s[1] * ladderGain(P); for (float& s : v.s) s = y; }
        b.ftype = ftype;
    }
    for (int k = b.hiCut > 0 ? b.hiCut : kHiCutStages; k < P.hiCut; ++k) {   // ...and HI CUT's stages given back, from the one that ran on
        v.hc[k][0] = v.hc[0][0];
        v.hc[k][1] = v.hc[0][1];
    }
    b.hiCut = P.hiCut;
    b.outG = P.outG; b.clipG = P.clipG;
    if (ftype == kAcid) {   // ACID: CATHODE's three-pole ladder, a sixth under the cutoff, twice the feedback, saturated
        const float ga = tanPi(fc * 0.57735027f);
        b.G = ga / (1.0f + ga);
        b.G2 = b.G * b.G;
        b.G3 = b.G2 * b.G;
        b.k = 7.8f * P.reso;
        b.norm = 1.0f;
        b.a1 = 1.0f / (1.0f + ga);
        b.a2 = 1.0f / (1.0f + b.k * b.G3);
    } else if (ftype == kClassic) {   // CLASSIC: CATHODE's, every stage soft-clipped, the input lifted by 1 + k,
        b.G = g / (1.0f + g);                               // G capped where the clipped loop stays stable
        const float kc = 3.9f * P.reso, cap = 1.0f / sqrtf(1.0f + 1.5f * kc);
        if (b.G > cap) b.G = cap;
        b.G2 = b.G * b.G;
        b.G3 = b.G2 * b.G;
        b.k = kc;
        b.norm = 1.0f + kc;
        b.a1 = 1.0f - b.G;
        b.a2 = 1.0f / (1.0f + kc * b.G3 * b.G);
    } else if (ftype == kLadder) {
        b.G = g / (1.0f + g);
        b.G2 = b.G * b.G;
        b.G3 = b.G2 * b.G;
        b.k = 3.99f * P.reso;
        b.norm = P.drive > 0.0f ? 1.0f + 0.7f * b.k : 1.0f;   // clean: CATHODE's linear ladder (no input lift); driven: the lift into the tanh
        b.g = g;
        b.a1 = 1.0f / (1.0f + g);
        b.a2 = 1.0f / (1.0f + b.k * b.G3 * b.G);
    } else {
        b.g = g;
        b.k = 2.0f - 1.96f * P.reso;
        b.a1 = 1.0f / (1.0f + g * (g + b.k));
        b.a2 = g * b.a1;
    }
    if (P.drive > 0.0f) {
        b.drive = 1.0f + 6.0f * P.drive;
        b.driveNorm = 1.0f / tanh1(b.drive);
    }
    if (P.lowCut > 0.0f) {   // LOW CUT: a TPT state-variable high-pass, Q 0.707, on the oscillators and the sub before GRIT and the noise, as CATHODE's HPF (lowCutBlock)
        const float hg = P.lowCut;
        b.ha1 = 1.0f / (1.0f + hg * (hg + 1.41421356f));
        b.ha2 = hg * b.ha1;
        b.ha3 = hg * b.ha2;
    }
}
constexpr float kStill = 5e-5f;   // octaves: 0.06 cents of cutoff
inline uint32_t keyOf(const Patch& P, bool card, bool card2) { return P.key ^ ((uint32_t)P.shed << 2 | (uint32_t)card << 1 | (uint32_t)card2); }
inline uint32_t heardOf(const ModIn& mod) {
    constexpr int kWords = 4;
    uint32_t w[kWords];
    memcpy(w, &mod.bend, sizeof(uint32_t));
    memcpy(w + 1, mod.listen, 3 * sizeof(uint32_t));
    uint32_t h = w[0];
    for (int i = 1; i < kWords; ++i) h = ((h << 5 | h >> 27) ^ w[i]) * 0x9E3779B1u;
    return h;
}
// The control block: the LFO and the macros after their listens, then only what they move. A held note with nothing moving keeps its oscillators,
// and its filter once F ENV has settled.
PRISM_COLD void setBlock(Voice& v, const Patch& P, const ModIn& mod, bool card, bool card2) {
    Block& b = v.b;
    const float lfo = P.lfoDepth > 0.0f ? P.lfoDepth * lfoValue(v, P) : 0.0f;   // no depth: no LFO to run
    const float timbre = fclamp(P.timbre + mod.listen[0] + P.velTimb * (v.hard - 1.0f) + (P.dest == kToTimbre ? 0.5f * lfo : 0.0f) + P.envTimb * v.fenv, 0.0f, 1.0f);
    const float morph = fclamp(P.morph + mod.listen[1] + (P.dest == kToMorph ? 0.5f * lfo : 0.0f), 0.0f, 1.0f);
    v.ampDev = P.dest == kToLevel ? fmaxf(-1.0f, 0.5f * lfo) : 0.0f;   // as CATHODE's: 1 + depth/2 at the LFO's top
    const float semis = v.pitch + grit::control(v.grit, P.grit, kCtl, P.sr) + (P.dest == kToPitch ? 2.0f * lfo : 0.0f) + 12.0f * mod.bend;   // GRIT's DRIFT and WOW
    const uint32_t key = keyOf(P, card, card2);
    const bool kept = key == b.key && !v.fresh;
    // (PWM's pulses and CHIP's arpeggio have a clock of their own, and so has WAVETABLE's MORPH)
    const bool still = P.model != kPwm && P.model != kChip && (P.model != kWavetable || morph <= 0.0f);
    const bool same = P.steady ? b.semis == mod.bend && b.timbre == mod.listen[0] && b.morph == mod.listen[1] : semis == b.semis && timbre == b.timbre && morph == b.morph;
    if (kept && still && same) {
        if (P.model == kWavetable) v.wobPh += b.wobInc;
    } else {
        setOscs(v, P, semis, timbre, morph, card, card2);
        if (P.steady) { b.semis = mod.bend; b.timbre = mod.listen[0]; b.morph = mod.listen[1]; }
        else { b.semis = semis; b.timbre = timbre; b.morph = morph; }
    }
    if (P.o2Sine > 0.0f && P.o2Level > 0.0f) {   // the sines are rotations: back to their phases on the control grid
        v.o2Y = sin1(cyclesOf(v.o2Ph)); v.o2X = sin1(cyclesOf(v.o2Ph) + 0.25f);
        v.o2Ph += b.o2Inc * (uint32_t)kCtl;
    }
    b.heard = still ? heardOf(mod) : ~heardOf(mod);   // (WAVETABLE's MORPH has a clock of its own: never steady)
    b.base = P.cutoff + P.keytrk * (v.pitch - 60.0f) * (1.0f / 12.0f) + 3.0f * P.velCut * (v.hard - 1.0f) + (P.dest == kToCutoff ? 3.0f * lfo : 0.0f) + 5.0f * mod.listen[2];
    const float oct = b.base + P.fenv * v.fenv;
    if (!kept || fabsf(oct - b.oct) > kStill || (P.f2Type && fabsf(P.f2Env * (v.fenv - b.fenv)) > kStill)) {
        setFilter(v, P, oct);
        b.oct = oct; b.fenv = v.fenv;
    }
    b.key = key;
}
// The control block of a voice: a steady patch under still hands has only its filter's envelope to follow, until that has settled too.
inline void controlBlock(Voice& v, const Patch& P, const ModIn& mod, uint32_t key, uint32_t heard, bool card, bool card2) {
    Block& b = v.b;
    if (P.steady && !v.fresh && b.key == key && b.heard == heard) {
        const float oct = b.base + P.fenv * v.fenv;
        if (fabsf(oct - b.oct) > kStill || (P.f2Type && fabsf(P.f2Env * (v.fenv - b.fenv)) > kStill)) { setFilter(v, P, oct); b.oct = oct; b.fenv = v.fenv; }
        if (P.model == kWavetable) v.wobPh += b.wobInc;
    } else setBlock(v, P, mod, card, card2);
    if (P.parts & kSubPart) { v.subY = sin1(cyclesOf(v.subPh)); v.subX = sin1(cyclesOf(v.subPh) + 0.25f); }
    v.subPh += b.subInc * (uint32_t)kCtl;
    v.fenv *= P.fdecBlk;
}

// What is mixed into the oscillators, each in a pass of its own, so a voice without it pays nothing: the sub,
__attribute__((noinline)) void subBlock(Voice& v, const Patch& P, float* buf, int m) {
    const float sc = v.b.subC, ss = v.b.subS, sub = P.sub;
    float sy = v.subY, sx = v.subX;
    for (int j = 0; j < m; ++j) {
        const float nx = sx * sc - sy * ss;
        sy = sy * sc + sx * ss; sx = nx;
        buf[j] += sub * sy;
    }
    v.subX = sx; v.subY = sy;
}
// ... the noise,
__attribute__((noinline)) void noiseBlock(Voice& v, const Patch& P, float* buf, int m) {
    const float noise = P.noise;
    uint32_t seed = v.seed;
    for (int j = 0; j < m; ++j) buf[j] += noise * dsp::white(seed);
    v.seed = seed;
}
// ... and DRIVE over all of it, ahead of the filter.
__attribute__((noinline)) void driveBlock(const Voice& v, float* buf, int m) {
    const float g = v.b.drive, norm = v.b.driveNorm;
    for (int j = 0; j < m; ++j) buf[j] = lean::tanhFast(buf[j] * g) * norm;
}

// lean::softClip without its two branches: the M7 has a minimum and a maximum.
inline float soft(float x) {
    const float c = fmaxf(-1.0f, fminf(x, 1.0f));
    return c - c * c * c * (1.0f / 3.0f);
}
// The filter, the ceiling and the DC blocker, from x into out; returns the filter's loudest sample.
// kType: a ladder, kLp, or kBp for the SVF's other outputs (mode: a branch a sample, but most voices are low-passed).
// kKnee: the ceiling (a resonant, driven voice tops out near full scale before the envelope instead of running away): clean up to full scale, as
// CATHODE's (which only ever scales: ceilBlock below), then a soft knee to 2.5, a last guard. Without it the loop only looks for a sample past 2,
// and leaves the voice as it was when it finds one.
template <int kType, bool kKnee>
__attribute__((always_inline)) inline float bodyRun(Voice& v, const Patch& P, int mode, const float* __restrict in, float* __restrict out) {
    const Block& b = v.b;
    float s0 = v.s[0], s1 = v.s[1], s2 = v.s[2], s3 = v.s[3], dc = v.dc, top = 0.0f;
    const float G = b.G, G2 = b.G2, G3 = b.G3, k = b.k, a1 = b.a1, a2 = b.a2, g = b.g, norm = b.norm, dcK = 2.0f * lean::kPi * 8.0f * P.invSr;   // 8 Hz
    const bool driven = P.drive > 0.0f;
    // The ladder's states times a1 for the length of the loop: a stage is then y = s + G in, s = 2 a1 y - s, and the feedback needs no factor
    const float inG = norm * a2, fb = k * a2, twice = 2.0f * a1, back = 1.0f + g;
    if (kType == kLadder) { s0 *= a1; s1 *= a1; s2 *= a1; s3 *= a1; }
#pragma GCC unroll 2
    for (int j = 0; j < kCtl; ++j) {
        const float x = in[j];
        float y;
        if (kType == kLadder) {
            const float w = x * inG - fb * (G3 * s0 + G2 * s1 + G * s2 + s3);
            const float u = driven ? lean::tanhFast(w) : w;   // the loop saturates only when DRIVE is up
            const float y0 = s0 + G * u, y1 = s1 + G * y0, y2 = s2 + G * y1;
            y = s3 + G * y2;
            s0 = twice * y0 - s0; s1 = twice * y1 - s1; s2 = twice * y2 - s2; s3 = twice * y - s3;
        } else if (kType == kClassic) {   // the one-pole cascade with the soft clip at every stage's input, as CATHODE's
            const float H = a1;
            const float S = H * (G3 * s0 + G2 * s1 + G * s2 + s3);
            const float u = soft((x * norm - k * S) * a2);
            const float o1 = G * u + H * s0;
            const float o2 = G * soft(o1) + H * s1;
            const float o3 = G * soft(o2) + H * s2;
            y = G * soft(o3) + H * s3;
            s0 = 2.0f * o1 - s0; s1 = 2.0f * o2 - s1; s2 = 2.0f * o3 - s2; s3 = 2.0f * y - s3;
        } else if (kType == kAcid) {   // the clipped excess of the last output fed back a sample late (held inside +-4), as CATHODE's
            const float yc = fclamp(s3, -4.0f, 4.0f);
            const float S = (G2 * s0 + G * s1 + s2) * a1;
            const float u = (x + k * (yc - lean::softClip(yc)) - k * S) * a2;
            float t = (u - s0) * G; float y0 = t + s0; s0 = y0 + t;
            t = (y0 - s1) * G; float y1 = t + s1; s1 = y1 + t;
            t = (y1 - s2) * G; y = t + s2; s2 = y + t;
            s3 = y;
        } else {
            const float v1 = a1 * s0 + a2 * (x - s1), t = g * v1, v2 = s1 + t;   // (v2 = s1 + g v1, and 2 v2 - s1 = v2 + g v1)
            s0 = v1 + v1 - s0;
            s1 = v2 + t;
            y = kType == kLp ? v2 : (mode == kBp ? v1 : x - k * v1 - v2);   // the band-pass as CATHODE's: gain Q at its peak (the ceiling holds it)
        }
        const float ay = fabsf(y);
        top = fmaxf(top, ay);
        if (kKnee && ay > 2.0f) y = copysignf(2.0f + 0.75f * lean::softClip((ay - 2.0f) * (2.0f / 3.0f)), y);
        const float h = y - dc;   // the ceiling bends an asymmetric wave (a narrow pulse) into an offset, and lanes sum: out it goes, at 8 Hz
        dc += dcK * h;
        out[j] = h;
    }
    if (!kKnee && top > 2.0f) return top;
    if (kType == kLadder) { s0 *= back; s1 *= back; s2 *= back; s3 *= back; }
    v.s[0] = s0; v.s[1] = s1; v.s[2] = s2; v.s[3] = s3; v.dc = dc;
    return top;
}
template <int kType, bool kKnee>
__attribute__((noinline)) float bodyLoop(Voice& v, const Patch& P, int mode, const float* __restrict in, float* __restrict out) { return bodyRun<kType, kKnee>(v, P, mode, in, out); }
// The low-pass most voices play, each multiply and add an instruction of its own: a fused one keeps the M7 waiting for its sum, and this filter's
// sums follow each other (card K12, 16 samples: 701 cycles fused, 524 apart; the ladder above is as fast fused).
__attribute__((noinline, optimize("O2", "fp-contract=off"))) float lowPassLoop(Voice& v, const Patch& P, const float* __restrict in, float* __restrict out) {
    return bodyRun<kLp, false>(v, P, kLp, in, out);
}
template <int kType>
inline void bodyBlock(Voice& v, const Patch& P, int mode, const float* in, float* out) {
    if (kType == kLp || kType == kLadder) {   // the two most voices play: a loop without the knee while they stay under it
        if (!v.loud) {
            if ((kType == kLp ? lowPassLoop(v, P, in, out) : bodyLoop<kType, false>(v, P, mode, in, out)) <= 2.0f) return;
        }
    }
    v.loud = bodyLoop<kType, true>(v, P, mode, in, out) > 2.0f;
}
// OSC 2's sine (O2 SHAPE under 0), added to the oscillator's block: a pass of its own, so no other voice pays for it.
__attribute__((noinline)) void o2SineBlock(Voice& v, float* buf, int m) {
    const Block& b = v.b;
    const float c = b.o2C, sn = b.o2S, g = b.o2SinGain;
    float y = v.o2Y, x = v.o2X;
    for (int j = 0; j < m; ++j) {
        const float nx = x * c - y * sn;
        y = y * c + x * sn; x = nx;
        buf[j] += g * y;
    }
    v.o2Y = y; v.o2X = x;
}

// CLIP: the output drive, as CATHODE's GRIT CLIP: gain 1 + 6c into the soft clip after the envelope and velocity, with first-order
// antiderivative anti-aliasing. buf becomes the clipped signal over the velocity and e becomes 1, so the caller's gain loop stays one loop.
__attribute__((noinline)) void clipBlock(Voice& v, float* e, float* buf, int m) {
    const float gc = v.b.clipG, vel = v.vel, inv = vel > 0.0f ? 1.0f / vel : 0.0f;
    float xp = v.clipX, Fp = v.clipF;
    for (int j = 0; j < m; ++j) {
        const float x = gc * buf[j] * e[j] * vel;
        const float F = lean::softClipInt(x), d = x - xp;
        const float y = fabsf(d) > 1e-4f ? (F - Fp) / d : lean::softClip(0.5f * (x + xp));
        xp = x; Fp = F;
        buf[j] = y * inv; e[j] = 1.0f;
    }
    v.clipX = xp; v.clipF = Fp;
}

// The resonant ceiling, as CATHODE's: peak followers on the filter's input and output (instant attack, 25 ms hold, 150 ms release) hold
// the output under max(1.25, 2 x the input's peak). A gain, not a clip: no new harmonics. ref: |input| for each sample of the block.
static inline void follow(float& env, int32_t& hold, float x, int32_t holdN, float rel) {
    if (x >= env) { env = x; hold = holdN; }
    else if (x >= 0.97f * env) hold = holdN;
    else if (hold > 0) --hold;
    else { const float d = env * rel; env = d > x ? d : x; if (env < 1.0e-20f) env = 0.0f; }
}
// Under 1.25 it changes nothing, and it only has to be ready: then the followers take the block's peaks in one step.
inline void rest(float& env, int32_t& hold, float top, int32_t holdN, float rel) {
    if (top >= 0.97f * env) { env = fmaxf(env, top); hold = holdN; }
    else if (hold >= kCtl) hold -= kCtl;
    else { hold = 0; env = fmaxf(env * (1.0f - (float)kCtl * (1.0f - rel)), top); if (env < 1.0e-20f) env = 0.0f; }
}
__attribute__((noinline)) void ceilBlock(Voice& v, const Patch& P, const float* ref, float* buf, int m, float top) {
    if (fmaxf(v.ceilO, top) <= 1.25f) {
        float in = 0.0f;
        for (int j = 0; j < kCtl; ++j) in = fmaxf(in, ref[j]);
        rest(v.ceilI, v.holdI, in, P.ceilHold, P.ceilRel);
        rest(v.ceilO, v.holdO, top, P.ceilHold, P.ceilRel);
        return;
    }
    float ei = v.ceilI, eo = v.ceilO; int32_t hi = v.holdI, ho = v.holdO;
    const int32_t holdN = P.ceilHold; const float rel = P.ceilRel;
    for (int j = 0; j < m; ++j) {
        follow(ei, hi, ref[j], holdN, rel);
        follow(eo, ho, fabsf(buf[j]), holdN, rel);
        const float cl = ei * 2.0f > 1.25f ? ei * 2.0f : 1.25f;
        if (eo > cl) buf[j] *= cl / eo;
    }
    v.ceilI = ei; v.ceilO = eo; v.holdI = hi; v.holdO = ho;
}

// FILTER 2: CATHODE's second filter, an SVF (LP, BP or HP) after filter 1, or beside it on the same input with filter 1 turned down by BAL
__attribute__((noinline)) void f2Block(Voice& v, const Patch& P, float* buf, const float* pre, int m) {
    const Block& b = v.b;
    const float a1 = b.f2a1, a2 = b.f2a2, a3 = b.f2a3, k = P.f2K, g1 = P.f2G1;
    float s0 = v.f2s[0], s1 = v.f2s[1], s2 = v.f2s[2], s3 = v.f2s[3];
    const int mode = P.f2Type;
    for (int j = 0; j < m; ++j) {
        const float x = pre ? pre[j] : buf[j];
        const float v3 = x - s1;
        const float v1 = a1 * s0 + a2 * v3;
        const float v2 = s1 + a2 * s0 + a3 * v3;
        s0 = 2.0f * v1 - s0;
        s1 = 2.0f * v2 - s1;
        float y = mode == 1 || mode == 4 ? v2 : (mode == 2 ? v1 : x - k * v1 - v2);
        if (mode == 4) {   // LP24: the low-pass again
            const float w3 = y - s3;
            const float w1 = a1 * s2 + a2 * w3;
            y = s3 + a2 * s2 + a3 * w3;
            s2 = 2.0f * w1 - s2;
            s3 = 2.0f * y - s3;
        }
        buf[j] = pre ? g1 * buf[j] + y : y;
    }
    v.f2s[0] = s0; v.f2s[1] = s1; v.f2s[2] = s2; v.f2s[3] = s3;
}

// HI CUT: the oscillators' band limit over the block, in place, before the noise and the sub (CATHODE's noise is not mipped)
inline float hiCutStage(float x, float& s0, float& s1, float a1, float a2, float g) {
    const float v1 = a1 * s0 + a2 * (x - s1), t = g * v1, y = s1 + t;
    s0 = v1 + v1 - s0;
    s1 = y + t;
    return y;
}
__attribute__((noinline)) void hiCutBlock(Voice& v, const Patch& P, float* buf, int m) {
    const float g = P.hcG, a = P.hcA[0][0], a2 = P.hcA[0][1];
    float s0 = v.hc[0][0], s1 = v.hc[0][1];
    if (v.b.hiCut < kHiCutStages) for (int j = 0; j < m; ++j) buf[j] = hiCutStage(buf[j], s0, s1, a, a2, g);
    else {   // all three in one pass
        static_assert(kHiCutStages == 3, "the stages below are written out");   // count-ok: the stages
        const float b = P.hcA[1][0], b2 = P.hcA[1][1], c = P.hcA[2][0], c2 = P.hcA[2][1];
        float t0 = v.hc[1][0], t1 = v.hc[1][1], u0 = v.hc[2][0], u1 = v.hc[2][1];
        for (int j = 0; j < m; ++j) buf[j] = hiCutStage(hiCutStage(hiCutStage(buf[j], s0, s1, a, a2, g), t0, t1, b, b2, g), u0, u1, c, c2, g);
        v.hc[1][0] = t0; v.hc[1][1] = t1; v.hc[2][0] = u0; v.hc[2][1] = u1;
    }
    v.hc[0][0] = s0; v.hc[0][1] = s1;
}

// LOW CUT: the high-pass over the voice's block, in place (a pass of its own, so the body's loop is untouched when it is off).
__attribute__((noinline)) void lowCutBlock(Voice& v, float* buf, int m) {
    const Block& b = v.b;
    const float a1 = b.ha1, a2 = b.ha2, a3 = b.ha3;
    float s0 = v.hp0, s1 = v.hp1;
    for (int j = 0; j < m; ++j) {
        const float x = buf[j], v3 = x - s1;
        const float v1 = a1 * s0 + a2 * v3;
        const float v2 = s1 + a2 * s0 + a3 * v3;
        s0 = 2.0f * v1 - s0;
        s1 = 2.0f * v2 - s1;
        buf[j] = x - 1.41421356f * v1 - v2;
    }
    v.hp0 = s0; v.hp1 = s1;
}

// One control block of a voice, whole, up to its envelope: the oscillators, what is mixed into them, and the filters, into v.body.
// (Its parts beyond the oscillator and the filter are asked for by groups, P.parts: most voices have none.)
inline void oscillators(Voice& v, const Patch& P, float* buf, float* o2) {
    constexpr int m = kCtl;
    switch (P.model) {
        case kVa: case kPwm: case kSupersaw: stepBlock(v, P.model, buf, o2); break;
        case kFold: foldBlock(v, buf); break;
        case kPd: pdBlock(v, buf, m, P.pdLite); break;
        case kAdditive: addBlock(v, buf); break;
        case kFormant: formantBlock(v, buf); break;
        case kChip:
            if (!v.b.table) { stepBlock(v, kPwm, buf, buf); break; }
            wtBlock(v, buf, m);
            if (v.held[kHeldOsc] != 0.0f) { buf[0] += v.held[kHeldOsc]; v.held[kHeldOsc] = 0.0f; }   // the pulse's last held sample, once
            break;
        default: wtBlock(v, buf, m); break;
    }
}
// What comes before the filter besides: OSC 2, RING, OSC LEVEL, HI CUT, LOW CUT and GRIT. ref: the size of what the ceiling compares with
__attribute__((noinline)) void before(Voice& v, const Patch& P, float* buf, float* ref) {
    constexpr int m = kCtl;
    float o2b[kCtl];
    float* o2 = buf;   // OSC 2's output: into buf, or apart for RING
    if (v.b.ringD > 0.0f) { o2 = o2b; for (int j = 0; j < m; ++j) o2b[j] = 0.0f; }
    if (P.oscLevel <= 0.0f) for (int j = 0; j < m; ++j) buf[j] = 0.0f;   // OSC LEVEL 0: the sub and noise alone
    else {
        oscillators(v, P, buf, o2);
        if (P.o2Level > 0.0f && P.model != kVa && v.b.gain[kO2] != 0.0f) o2Block(v, o2);
        if (v.b.o2Card) o2WtBlock(v, o2, m);
        if (v.b.o2SinGain != 0.0f) o2SineBlock(v, o2, m);
        if (o2 != buf) {   // RING, as CATHODE's: osc 1 gives d of itself to its product with OSC 2, and OSC 2 plays on beside it
            const float d = v.b.ringD, k = d * v.b.ringK;
            for (int j = 0; j < m; ++j) buf[j] += buf[j] * (k * o2[j] - d) + o2[j];
        }
        if (P.oscLevel < 1.0f) for (int j = 0; j < m; ++j) buf[j] *= P.oscLevel;
    }
    if (v.b.hiCut) hiCutBlock(v, P, buf, m);
    if (P.lowCut > 0.0f) {   // LOW CUT as CATHODE's HPF: on the oscillators and the sub, before the converter; the noise comes after
        if (P.sub > 0.0f) subBlock(v, P, buf, m);
        lowCutBlock(v, buf, m);
    }
    if (P.grit.on) grit::block(v.grit, P.grit, buf, m);   // GRIT, before the filter
    if (P.ceil) for (int j = 0; j < m; ++j) ref[j] = fabsf(buf[j]);
}
inline void voiceBlock(Voice& v, const Patch& P) {
    constexpr int m = kCtl;
    const unsigned parts = P.parts;
    float buf[kCtl], ref[kCtl], pre[kCtl];
    if (parts & kBefore) before(v, P, buf, ref);
    else oscillators(v, P, buf, buf);
    if ((parts & kSubPart) && P.lowCut <= 0.0f) subBlock(v, P, buf, m);   // (LOW CUT took it already)
    if (parts & kNoisePart) noiseBlock(v, P, buf, m);
    const bool par = (parts & kAfter) && P.f2Type && P.f2Par;
    if (par) memcpy(pre, buf, sizeof pre);   // both filters take the same input (CATHODE drives each on its own)
    if (parts & kDrivePart) driveBlock(v, buf, m);
    float* const out = v.body;
    const int ftype = v.b.ftype;
    if (ftype == kLp) bodyBlock<kLp>(v, P, ftype, buf, out);
    else if (ftype == kLadder) bodyBlock<kLadder>(v, P, ftype, buf, out);
    else if (ftype == kAcid) bodyBlock<kAcid>(v, P, ftype, buf, out);
    else if (ftype == kClassic) bodyBlock<kClassic>(v, P, ftype, buf, out);
    else bodyBlock<kBp>(v, P, ftype, buf, out);
    if (parts & kAfter) {
        if (P.f2Type) f2Block(v, P, out, par ? pre : nullptr, m);
        if (P.ceil) {
            float top = 0.0f;
            for (float x : v.body) top = fmaxf(top, fabsf(x));
            ceilBlock(v, P, ref, out, m, top);
        }
    }
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    // the card bank's generation, once per render: a bank the main loop let go plays the built-in tables from the next control block, and the
    // block it is let go in is rendered already (voiceBlock)
    const bool card = P.bank.frames && P.banks->live(P.bank);
    const bool card2 = P.bank2.frames && P.banks->live(P.bank2);
    const uint32_t key = keyOf(P, card, card2), heard = heardOf(mod);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) {   // the per-hit listen, latched at the note's first block: DECAY scales the times by 2^(-3 listen)
            if (P.lfoFree) v.lfoPh = (uint32_t)(uint64_t)((double)mod.t * (double)(P.lfoInc * (1.0f / (float)kCtl)) * 4294967296.0);   // LFO FREE: the lane's clock
            const float d = mod.listen[3];
            if (d != 0.0f) {
                const float s = lean::fastExp2(-3.0f * d);
                v.decayK = lean::fastExp2(lean::fastLog2(v.decayK) * s);
            }
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid
                if ((v.stage == kRelease || (v.stage == kDecay && (v.oneShot || P.sus <= 0.0f))) && v.env < kIdle) { v.env = 0.0f; v.stage = kIdleStage; }
                controlBlock(v, P, mod, key, heard, card, card2);
                v.fresh = 0;
                v.ctl = kCtl;
                if (v.stage != kIdleStage) voiceBlock(v, P);
                else for (float& x : v.body) x = 0.0f;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float* const body = v.body + (kCtl - v.ctl);
            const float g = v.b.outG * v.vel * (1.0f + v.ampDev);
            float apart[kCtl], *to = l + i;
            if (r) { to = apart; for (int j = 0; j < m; ++j) apart[j] = 0.0f; }   // a stereo caller gets the same signal (PRISM is kMono)
            if (v.stage >= kDecay && v.offN <= 0 && v.b.clipG <= 0.0f) {   // most of a note: its fall and the output in one pass
                const bool falls = v.stage == kDecay;
                const float s = falls && !v.oneShot ? P.sus : 0.0f, gs = g * s, k = falls ? v.decayK : v.relK;
                float x = v.env - s, y = 0.0f, pk = 0.0f;
#pragma GCC unroll 4
                for (int j = 0; j < m; ++j) {
                    x *= k;
                    y = dsp::mulAdd(g, x, gs) * body[j];
                    pk = __builtin_fmaxf(pk, fabsf(y));
                    to[j] += y;
                }
                v.env = s + x;
                v.last = y;
                v.lv.add(pk, m);
            } else {
                float e[kCtl], y = v.last, pk = 0.0f;
                envBlock(v, P, e, m);
                if (v.b.clipG > 0.0f) clipBlock(v, e, body, m);   // CLIP: after the envelope and velocity, as CATHODE's; e now unity
                int j = 0;
                if (v.offN > 0) {   // the re-strike's fade
                    float off = v.off;
                    int32_t offN = v.offN;
                    for (; j < m && offN > 0; ++j) {
                        y = g * e[j] * body[j] + off;
                        pk = fmaxf(pk, fabsf(y));
                        off -= v.offStep;
                        --offN;
                        to[j] += y;
                    }
                    v.off = offN ? off : 0.0f; v.offN = offN;
                }
                for (; j < m; ++j) {
                    y = g * e[j] * body[j];
                    pk = fmaxf(pk, fabsf(y));
                    to[j] += y;
                }
                v.last = y;
                v.lv.add(pk, m);
            }
            if (r) for (int j = 0; j < m; ++j) { l[i + j] += apart[j]; r[i + j] += apart[j]; }
            v.ctl -= m;
            i += m;
        }
        v.active = v.stage != kIdleStage || v.offN > 0;
        if (!v.active) { v.last = 0.0f; v.lv = dsp::Level{}; }
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice). Fitted to the M7's instructions over every preset with each knob swept
// (tests/qemu/costs.cpp, which fails when a part here drifts from its count).
PRISM_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool off = P.oscLevel <= 0.0f, o2 = !off && P.o2Level > 0.0f, ladder = filterOf(P) >= kLadder;
    float c = P.steady ? 0.43f : 0.49f;   // the voice, its envelopes and the SVF; a steady patch skips the control block's sums
    if (P.fenv != 0.0f) c += 0.05f;
    if (ladder) c += P.ftype == kClassic ? 0.3f : 0.15f;
    if (P.ceil) c += 0.19f;   // (a tenth while nothing comes near it)
    if (P.drive > 0.0f) c += 0.1f;
    if (P.f2Type) c += 0.25f;
    if (P.lowCut > 0.0f) c += 0.11f;
    if (P.sub > 0.0f) c += 0.11f;
    if (P.noise > 0.0f) c += 0.12f;
    if (P.clipG > 0.0f) c += 0.23f;
    if (P.hiCut) c += P.hiCut > 1 ? 0.2f : 0.1f;
    if (o2 && P.model != kVa) c += P.bank2.frames ? 0.19f : 0.14f;
    if (o2 && P.ring > 0.0f) c += 0.08f;
    c += grit::cost(P.grit);
    if (P.lfoDepth > 0.0f && P.lshape < kHold && P.dest != kToCutoff && P.dest != kToLevel)   // the oscillators set up again every block (setOscs)
        c += P.model == kAdditive || P.model == kSupersaw ? 0.33f : P.model == kPwm || P.model == kChip ? 0.0f : 0.09f;
    if (P.model == kPwm) c += 0.2f;   // the pulses' widths, sounding or not
    if (off) return c;   // OSC LEVEL down: the sub and the noise alone
    // The step waves cost by the wave, not by the sample, and by the corners that fall in a block: only TUNE near its top shows those
    const float octave = ex2((P.tune - 60.0f) * (1.0f / 12.0f)), corners = 0.005f * octave, sawCorners = 0.002f * octave;
    constexpr float kSteps = -0.06f, kStep = 0.05f, kSaw = 0.015f;   // the sum (less what every other model's own block costs), a wave in it, a plain saw
    switch (P.model) {
        case kVa: { const float n = P.timbre > 0.0f || o2 ? 2.0f : 1.0f; c += P.morph > 0.001f ? (0.08f + 2.0f * corners) * n : kSteps + (kStep + corners) * n; break; }   // MORPH: hard sync, more corners
        case kPwm: c += kSteps + (kStep + corners) * (float)(P.morph > 0.0f ? P.ens : 1); break;
        case kSupersaw:
            if (P.stack) { c += kSteps + (P.stackSaw ? kSaw + sawCorners : 0.05f + corners) * (float)P.stack; break; }   // STACK: N of VA's wave
            { const int on = 1 + 2 * (int)ceilf(3.0f * P.timbre); c += kSteps + (kSaw + sawCorners) * (float)(on < P.saws ? on : P.saws); }   // TIMBRE brings the pairs in
            break;
        case kFold: c += 0.18f; break;
        case kPd: c += P.pdLite ? 0.33f : 0.43f; break;   // two steps and a 19-tap half-band a sample
        case kChip: c += 0.1f; break;
        case kAdditive: {
            const float cyc = 261.6f * octave * P.invSr, want = 1.0f + (float)(kPartials - 1) * P.shape, n = fminf(want, 0.45f / cyc);
            c += (0.12f + 0.072f * n) / (float)everyOf(n * cyc);
            break;
        }
        case kFormant: c += P.morph > 0.0f ? 0.29f : 0.22f; break;
        default: c += (P.stack ? 0.05f + 0.24f * (float)P.stack : 0.1f) + (P.morph > 0.0f ? 0.11f : 0.0f); break;   // STACK: N reads of the table
    }
    return c;
}

// The governor's rungs (cumulative), what is missed least first. Each only takes parts out of the compiled patch, so the render has no shed
// path of its own; every note still sounds, at its pitch. FILTER 2 stays: without it a voice can jump in level or brightness.
//   0  fewer copies: three saws, one pulse, a STACK of two (as far apart as its neighbours were), eight partials, PD's short half-band
//   1  the ladders run as the SVF low-pass
//   2  HI CUT keeps one of its three stages; GRIT's converter and LOOP ERR off (DRIFT and WOW, the pitch, stay)
//   3  one oscillator: OSC 2 (with RING), VA's twin and WAVETABLE's STACK off; not into a BP or HP, which may pass little else
PRISM_COLD void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    P.shed = (uint8_t)(mask & kAllShed);
    if (mask & kFewer) {
        P.saws = 3; P.ens = 1; P.pdLite = 1;
        if (P.stack > 2) {
            (P.model == kSupersaw ? P.shape : P.stackDet) /= (float)(P.stack - 1);
            P.stack = 2;
        }
        if (P.model == kAdditive) P.shape = fminf(P.shape, 7.0f / (float)(kPartials - 1));
    }
    if ((mask & kNoLadder) && P.ftype >= kLadder) {   // the SVF's low end is whole, a resonant ladder's is not: level with it
        const float g = ladderGain(P);
        if (P.clipG > 0.0f) P.clipG *= g; else P.outG *= g;
    }
    if (mask & kNoLofi) {
        if (P.hiCut) P.hiCut = 1;
        P.grit.conv = 0;
        P.grit.mu = P.grit.loop = 0.0f;
        P.grit.on = P.grit.move;
    }
    if ((mask & kOneOsc) && P.ftype != kBp && P.ftype != kHp) {
        P.o2Level = 0.0f;
        if (P.model == kWavetable) P.stack = 0;
        if (P.model == kVa) {   // TIMBRE is only the twin's detune here
            P.timbre = P.velTimb = P.envTimb = 0.0f;
            if (P.dest == kToTimbre) P.lfoDepth = 0.0f;
        }
    }
    plan(P);
}

float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}   // no arena: the wavetables are in flash (PrismTables.inc)

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive): on its key's first face
constexpr ParamDef kParamDefs[kParams] = {
    {"MODEL", 0, kModelCount - 1, kVa, Display::List, kLv, kModelNames},     {"SHAPE", 0, 1000, 400, Display::Permille, kLv, nullptr},
    {"TIMBRE", 0, 1000, 300, Display::Permille, kLv, nullptr},              {"MORPH", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"SUB", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},                   {"NOISE", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},
    {"TUNE", 240, 1080, 600, Display::Pitch, 0, nullptr},                 {"VEL TIMB", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"CUTOFF", 0, 1000, 700, Display::Permille, kLv, nullptr},              {"RESO", 0, 1000, 200, Display::Permille, kLv, nullptr},
    {"FTYPE", 0, kFilterTypes - 1, kLp, Display::List, kLv, kFilterNames},  {"F ENV", -1000, 1000, 300, Display::Bipolar, kLv, nullptr},
    {"F DECAY", 5, 8000, 400, Display::Ms, kLv, nullptr},                   {"KEYTRK", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"DRIVE", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},                 {"VEL CUT", 0, 1000, 300, Display::Permille, kLv, nullptr},
    {"ATTACK", 0, 4000, 2, Display::Ms, 0, nullptr},                        {"DECAY", 5, 8000, 800, Display::Ms, 0, nullptr},
    {"SUSTAIN", 0, 1000, 700, Display::Permille, kLowFine, nullptr},               {"RELEASE", 5, 8000, 300, Display::Ms, 0, nullptr},
    {"LFO RATE", 5, 2000, 500, Display::CentiHz, 0, nullptr},                 {"LFO DEPTH", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"LFO DEST", 0, kLfoDests - 1, kToPitch, Display::List, 0, kDestNames}, {"LFO SHAPE", 0, kLfoShapes - 1, kSine, Display::List, 0, kShapeNames},
    {"O2 LEVEL", -1000, 1000, 0, Display::Bipolar, 0, nullptr},                {"O2 SHAPE", -1000, 1000, 333, Display::Bipolar, 0, nullptr},
    {"O2 TUNE", -240, 240, 0, Display::Semis, 0, nullptr},                  {"SUB OCT", -1, 2, 0, Display::Plain, 0, nullptr},
    {"LOW CUT", 0, 2000, 0, Display::Hz, 0, nullptr},                   {"ATK CURVE", 0, 1, 0, Display::List, 0, kCurveNames},
    {"LFO FREE", 0, 1, 0, Display::List, 0, kOffOn},                        {"BITS", 0, 16, 16, Display::Bits, core::kDown, nullptr},
    {"RATE", 0, 441, 441, Display::HectoHz, core::kDown, nullptr},                     {"GRIT MIX", 0, 1000, 1000, Display::Permille, 0, nullptr},
    {"CLIP", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"BANK", -1, 199, -1, Display::Bank, 0, nullptr},   // WAVETABLE's card bank (the catalogue id); -1: the built-in tables
    {"HI CUT", 0, 20000, 0, Display::Hz, kOffAtTop, nullptr},   // Hz; 0 off
    {"GATE", 0, 1, 0, Display::List, 0, kGateNames},
    {"STACK", 0, 4, 0, Display::Plain, 0, nullptr},   // 0, 1: PRISM's spread
    {"GAIN", 0, 120, 0, Display::TenthDb, 0, nullptr},   // make-up after CLIP (a translated CATHODE patch can sit up to 13.5 dB over PRISM's)
    {"O2 FINE", -50, 50, 0, Display::Plain, 0, nullptr},   // cents: CATHODE's intervals (+7.06, -11.94) and 6-cent twins of two shapes
    {"O2 BANK", -1, 199, -1, Display::Bank, 0, nullptr},   // OSC 2's card bank beside a model other than VA (CATHODE's bank + bank); -1: VA's wave
    {"OSC LEVEL", -600, 0, 0, Display::TenthDb, 0, nullptr},   // -60 dB: off, the noise and sub alone (CATHODE's noise-only patches)
    {"RING", 0, 1000, 0, Display::Permille, 0, nullptr},   // OSC 2 rings osc 1, as CATHODE's RING (osc 1's share given to the product)
    {"SUB TUNE", -240, 240, 0, Display::Semis, 0, nullptr},   // the sub past SUB OCT: CATHODE's sub sits under the note, whatever the oscillator's interval
    {"ENV TIMB", -1000, 1000, 0, Display::Bipolar, 0, nullptr},   // the filter envelope onto TIMBRE (CATHODE's ENV > PD, and its wavetable position)
    {"FINE", -50, 50, 0, Display::Plain, 0, nullptr},   // cents past TUNE's tenths: off centre, a low note's period drifts against CATHODE's (Dark Warehouse Pad)
    {"F2 TYPE", 0, 4, 0, Display::List, 0, kF2Names},   // LP24: two of the SVF's low-passes (CATHODE's ladders as filter 2)
    {"F2 CUT", -1200, 1200, 0, Display::Semis, 0, nullptr},   // over filter 1's cutoff, tenths of a semitone
    {"F2 RESO", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"F2 ROUTE", 0, 1, 0, Display::List, 0, kRouteNames},
    {"F2 BAL", 0, 1000, 0, Display::Permille, 0, nullptr},   // PARALLEL: filter 1 turned down by this
    {"F2 ENV", -1000, 1000, 0, Display::Bipolar, 0, nullptr},   // the filter envelope on filter 2 alone (1000: 7 octaves), on top of filter 1's
    {"F2 KEYT", 0, 1000, 0, Display::Permille, 0, nullptr},   // filter 2's own key track, on top of filter 1's
    {"COMPAND", 0, 1000, 0, Display::Permille, 0, nullptr},   // GRIT: mu-law around the converter (1000: mu 255)
    {"DRIFT", 0, 1000, 0, Display::Permille, 0, nullptr},     // GRIT: the converter's clock wanders (pitch and level)
    {"LOOP ERR", 0, 1000, 0, Display::Permille, 0, nullptr},  // GRIT: a loop seam each cycle, a buzz at the note
    {"WOW", 0, 1000, 0, Display::Permille, 0, nullptr},       // GRIT: a slow pitch wander, up to most of a semitone
    {"STACK DET", 0, 1000, 0, Display::Permille, 0, nullptr},   // WAVETABLE's STACK: CATHODE's unison detune, 100 cents across at 1000
    {"STACK MIX", 0, 1000, 0, Display::Permille, 0, nullptr},   // WAVETABLE's STACK: the side members' level (the centre at 1)
    {"SUB INV", 0, 1, 0, Display::List, 0, kOffOn},   // the sub starts half a cycle in: against a saw, CATHODE's polarity
};
// Its own LFO has no page: a lane's movers do that, and an old sound's becomes one as it loads (app/OldLfo.h).
// One home per knob (the map: docs/CONTROLS.md). The top row is played, the bottom row is set and left; a page's name says what its knobs belong to.
constexpr PageDef kPages[] = {
    {"OSC",      Group::Excite, {MODEL, SHAPE, TIMBRE, MORPH, BANK, O2_LEVEL, SUB, NOISE}},   // the tone and what is mixed into it
    {"FILTER",   Group::Body,   {CUTOFF, RESO, FENV, FDECAY, FTYPE, DRIVE, KEYTRK, VEL_CUT}},
    {"OSC 2",    Group::Excite, {O2_SHAPE, O2_BANK, O2_TUNE, O2_FINE, RING, OSC_LEVEL, SUB_OCT, SUB_TUNE}},
    {"VOICE",    Group::Excite, {TUNE, FINE, STACK, STACK_DET, STACK_MIX, SUB_INV, GAIN, VEL_TIMB}},
    {"AMP",      Group::Body,   {ATTACK, DECAY, SUSTAIN, RELEASE, ATK_CURVE, GATE, LOW_CUT, HI_CUT}},
    {"FILTER 2", Group::Body,   {F2_CUT, F2_RESO, F2_ENV, F2_BAL, F2_TYPE, F2_ROUTE, F2_KEYT, ENV_TIMB}},
    {"GRIT",     Group::Colour, {BITS, RATE, COMPAND, CLIP, DRIFT, WOW, LOOP_ERR, GRIT_MIX}},
};

}  // namespace

// Kept beside the render's own conditions: a knob greys exactly when compile or setBlock ignores it.
PRISM_COLD const char* needs(const int16_t* v, int p) {
    const bool o2 = v[O2_LEVEL] != 0, wt = v[MODEL] == kWavetable;
    switch (p) {
        case BANK: return v[MODEL] == kWavetable ? nullptr : "WAVETABLE MODEL";
        case O2_BANK: return !o2 ? "OSC2 LEVEL" : v[MODEL] == kVa ? "ANOTHER MODEL" : nullptr;
        case RING: return !o2 ? "OSC2 LEVEL" : v[MODEL] == kVa && v[MORPH] > 0 ? "MORPH AT 0" : nullptr;
        case O2_SHAPE: case O2_TUNE: case O2_FINE: return o2 ? nullptr : "OSC2 LEVEL";
        case SUB_OCT: case SUB_TUNE: case SUB_INV: return v[SUB] > 0 ? nullptr : "SUB";
        case STACK: return wt || v[MODEL] == kSupersaw ? nullptr : "SUPERSAW OR WAVETABLE";
        case STACK_DET: case STACK_MIX: return !wt ? "WAVETABLE MODEL" : v[STACK] >= 2 ? nullptr : "STACK";
        case FDECAY: return v[FENV] || v[ENV_TIMB] || (v[F2_TYPE] && v[F2_ENV]) ? nullptr : "ENV";
        case ATK_CURVE: return v[ATTACK] > 0 ? nullptr : "ATTACK";
        case GATE: return v[SUSTAIN] <= 0 ? nullptr : "SUSTAIN AT 0";
        case F2_CUT: case F2_RESO: case F2_ENV: case F2_ROUTE: case F2_KEYT: return v[F2_TYPE] ? nullptr : "FILTER 2 TYPE";
        case F2_BAL: return !v[F2_TYPE] ? "FILTER 2 TYPE" : v[F2_ROUTE] > 0 ? nullptr : "PARALLEL ROUTE";
        case LFO_RATE: case LFO_DEST: case LFO_SHAPE: case LFO_FREE: return v[LFO_DEPTH] > 0 ? nullptr : "LFO DEPTH";
        case GRIT_MIX: return (v[BITS] > 0 && v[BITS] < 16) || (v[RATE] > 0 && v[RATE] < 441) || v[COMPAND] || v[DRIFT] || v[WOW] || v[LOOP_ERR] ? nullptr : "SOME GRIT";
        case BITS: case RATE: case COMPAND: case DRIFT: case WOW: case LOOP_ERR: return v[GRIT_MIX] > 0 ? nullptr : "GRIT MIX";
        default: return nullptr;
    }
}

PRISM_COLD const char* nameNow(const int16_t* v, int p) {
    if (v[MODEL] == kSupersaw && v[STACK] >= 2) {
        if (p == SHAPE) return "DETUNE";
        if (p == TIMBRE) return "WAVE";
        if (p == MORPH) return "SIDES";
    }
    switch (p) {   // under its page's name a knob needs no prefix; the row's own name stays the one that is unique (core/ids/prism.ids)
        case VEL_TIMB: return "VEL>TIMBRE";
        case FTYPE: case F2_TYPE: return "TYPE";
        case FENV: case F2_ENV: return "ENV";
        case FDECAY: return "DECAY";
        case KEYTRK: case F2_KEYT: return "KEY TRACK";
        case VEL_CUT: return "VEL>CUT";
        case O2_LEVEL: return "OSC2 LEVEL";
        case O2_SHAPE: return "OSC2 SHAPE";
        case O2_TUNE: return "OSC2 TUNE";
        case O2_FINE: return "OSC2 FINE";
        case O2_BANK: return "OSC2 BANK";
        case OSC_LEVEL: return "OSC1 LEVEL";
        case ENV_TIMB: return "ENV>TIMBRE";
        case F2_CUT: return "CUTOFF";
        case F2_RESO: return "RESO";
        case F2_ROUTE: return "ROUTE";
        case F2_BAL: return "BALANCE";
        case STACK_DET: return "DETUNE";
        default: return kParamDefs[p].name;
    }
}

// The presets the kernel bounds pin (tests/engines/test_prism.cpp): one per model.
//                MODEL       SHAPE TIMB MORPH SUB NOISE TUNE VELT | CUT  RESO FTYPE    FENV FDEC KEYT DRIVE VELC | ATK DEC  SUS  REL | RATE DEP DEST       SHAPE
const Preset kPresets[] = {
    {"SAW BASS", {kVa,        500,  250,   0, 400,   0, 360,   0,    430, 550, kLadder,  500, 220, 300, 250, 200,    0, 420,   0, 120,  500,  0, kToPitch,  kSine}},
    {"PWM PAD",  {kPwm,       350,  250, 700,   0,  30, 600,   0,    620, 150, kLp,      150, 900, 400,   0, 100,  250, 2000,  0, 600,  500,  0, kToPitch,  kSine}},
    {"HYPER",    {kSupersaw,  600, 1000, 500,   0,   0, 600, 200,    700, 250, kLp,      250, 350, 400,   0, 300,    2, 650,   0, 250,  500,  0, kToPitch,  kSine}},
    {"GLASS",    {kWavetable, 100,  600, 300,   0,   0, 720, 400,    850, 100, kLp,      200, 300, 300,   0, 200,    1, 420,   0, 200,  500,  0, kToPitch,  kSine}},
    {"FOLD PLUCK", {kFold,    300,  550, 150,   0,   0, 600, 400,    800, 150, kLp,      300, 300, 400,   0, 300,    1, 600,   0, 200,  500,  0, kToPitch,  kSine}},
    {"CHIP ARP", {kChip,      400,  400, 650,   0,   0, 720,   0,   1000,   0, kLp,        0, 400, 500,   0,   0,    1, 700,   0, 150,  500,  0, kToPitch,  kSine}},
    {"DRAWBAR",  {kAdditive,  300,  550, 700,   0,   0, 600,   0,    900,   0, kLp,        0, 400, 500,   0,   0,    5, 900, 800, 120,  550, 60, kToPitch,  kSine}},
    {"CHOIR",    {kFormant,     0,  500, 150,   0,   0, 480,   0,    800, 100, kLp,       0, 400, 300,   0,   0,  300, 1600, 700, 900,  450, 80, kToPitch,  kSine}},
    {"PD KEYS",  {kPd,        850,  650,   0,   0,   0, 600,   0,    850, 100, kLp,      200, 300, 400,   0, 200,    1, 700,   0, 250,  500,  0, kToPitch,  kSine}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Prism, "PRISM",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), 0,
    kChords | kMono | kBends,
    {{"TIMBRE", kSmooth | kPerHit | kPerBar, {TIMBRE, kNoParam}, ListenLaw::Add, 1000},
     {"MORPH", kSmooth | kPerHit | kPerBar, {MORPH, kNoParam}, ListenLaw::Add, 1000},
     {"CUTOFF", kSmooth | kPerHit | kPerBar, {CUTOFF, kNoParam}, ListenLaw::Add, 502},
     {"DECAY", kPerHit | kPerBar, {DECAY, kNoParam}, ListenLaw::Octaves, 3}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets), needs, nameNow,
};

}  // namespace prism
}  // namespace engines
