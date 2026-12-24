#ifndef __AUDIO_SAMPLER_H
#define __AUDIO_SAMPLER_H

#include <stdint.h>

#include "core/capacity/Voices.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/NoteMove.h"
#include "audio/Sounds.h"
#include "audio/StealFade.h"
#include "core/Capacity.h"

// The sampler instrument: a part whose lanes each play their own sample (the mockup's playSample). Each voice reads a mono 16-bit
// sample from SDRAM with 4-point Hermite interpolation, through a soft clip, a state-variable filter whose cutoff sweeps down from an envelope
// peak, a one-pole high-pass, an optional bit/rate reducer, an ADSR and an equal-power pan. Audio interrupt only; never allocates.
namespace audio {

// Everything one hit needs, worked out from the lane's pages and the step's locks when the note starts.
struct SampleHit {
    const app::SampleItem* smp = nullptr;
    const int16_t* data = nullptr; // the audio as it was when the hit started (the library's cache may be refilled later)
    uint32_t length = 0;
    double start = 0, end = 0;     // frames of the playing region
    double step = 1;               // frames per output sample (pitch and the sample's own rate)
    bool reverse = false;
    uint8_t mode = 0;              // 0 one-shot (plays the region, ignores the gate), 1 gated, 2 loop
    float attack = 0, decayTau = 0, sustain = 1, releaseTau = 0;   // seconds (taus are the exponential time constants)
    float level = 1, pan = 0;      // pan -1..1
    uint8_t choke = 0;             // 0 none, 1..4 a group: a new hit cuts the others in it
    uint8_t cutLane = 0;           // a slice: its lane + 1. The next slice of the lane cuts it (a chopped loop is one voice)
    double loopFade = 0;           // frames at the end of a LOOP that melt into what comes before its start (0: a plain jump)
    double loopPct = 0;            // the fade as a share of the loop (0: it is in frames)
    double loopTurn = 0, loopLen = 0;   // where the end goes back to: the start, unless the sample has too little before it for the fade; and the lap that makes
    uint8_t loopCurve = 0;         // app::LoopCurve
    float loopCorr = 0;            // 0..1: how alike the two ends are (CURVE MATCH)
    int16_t wantS = 0, wantE = 0;  // the START and END this hit asked for, and how it wants them improved (0: as they are)
    uint8_t autoLoop = 0, search = 0, fadeKey = 0;
    double sliceTail = 0;          // a slice: frames past its end it runs on and fades, so the next one crossfades with it instead of leaving a hole
    uint8_t model = 0;             // 0 LP, 1 BP, 2 HP
    float cutoff = 18000, peak = 18000, q = 0.7f;   // the cutoff starts at `peak` and settles at `cutoff` in 120 ms
    float drive = 0, hpf = 0;      // drive 0..1, high-pass Hz (0 off)
    float bits = 16, srHz = 0, gritMix = 1;   // srHz 0 = no rate reduction
    float compand = 0, clip = 0;   // GRIT: mu-law around the bits, and a soft clip
    float drift = 0, wow = 0;      // GRIT: the pitch wanders, quickly and slowly
    float loopErr = 0;             // GRIT: a loop's points land a little off on each lap
    float lfoHz = 0, lfoDepth = 0; // MOD
    uint8_t lfoDest = 0, lfoShape = 0;   // 0 cutoff, 1 pitch, 2 amp; app::kWaves
    float wheelAmt = 0, pressAmt = 0;    // MOD WHL and AFTERT, on the cutoff
};

float fileGain(const app::SampleItem& it);   // the file's own loudness match (SampleItem::level), as a factor: on every hit and preview of it
// `smp`: the sampler's pages (sounds::samplerPages). `vel` is the step's velocity (0..127); the lane's LEVEL is its fader, after all of this. `key`:
// the project's (0..11), which a pitched sample's root is tuned to (SampleLib::keyShift); -1: as it is. Returns false if the pages name no
// playable sample.
bool makeHit(const sounds::Pages* smp, const app::Lock* locks, int nLocks, int semis, float vel, const app::SampleLib& lib,
             double sampleRate, SampleHit& out, int key = -1);

// Narrows a hit to a slice: its region, its own pitch, level and direction, and FIT. `how`: HIT_FLIPPED, HIT_LOOP_BACK. False: the map is not for this
// sample as it is now, or has no such slice. The hit must not play then: the whole sample would sound where a slice was meant. `from`: where in the loop it
// starts, in kLoopParts, when that is part-way into the slice.
bool applySlice(SampleHit& h, const sounds::Pages* smp, const app::SliceMap& m, int slice, int how, int bpm, int laneIndex, int from = 0);

// A hit that loops, on the points AUTO found for its sample. False: none (or not found yet), and it plays on the knobs' points.
bool applyLoopFit(SampleHit& h, const app::Project& pj, int sample);

// A loop on points nobody chose, as while its knobs are turned: its end melts into its start over a few ms, if XFADE does not do more.
void joinLoop(SampleHit& h, double sampleRate);

class SamplerPool;

class Sampler {
   public:
    static constexpr int kVoices = 8;   // a sampler's slots (a hit's handle names one); the voices behind them come from the pool

    // `pool`: the voices this sampler shares with the others (the instrument's). Without one it gets a pool of its own, kVoices deep.
    void init(double sampleRate, SamplerPool* pool = nullptr);
    // Starts a hit `offset` samples into the next render; at most `maxVoices` sound at once (the oldest is faded out). Returns a
    // handle for release (unique per hit), or -1.
    int32_t start(const SampleHit& h, int maxVoices, int offset);
    void trim(int most, float seconds);         // no more than `most` hits sound: the oldest fade out over `seconds`
    void release(int32_t handle, int offset);   // the step's gate ended (a one-shot ignores it)
    void render(float* left, float* right, int frames);   // adds into the buffers
    void setBend(float octaves) { bend_ = octaves; }
    void setCut(float v) { cut_ = v; }           // -1..1: four octaves each way on CUTOFF (engines/Points.h)
    NoteMove* noteMove(int handle) { Voice* v = v_[handle & (kVoices - 1)]; return v ? &v->move : nullptr; }   // a hit's by its handle, or a slot's
    void setWheel(float v) { wheel_ = v; }
    void setPressure(float v) { pressure_ = v; }
    void stopAll();                              // a fast fade on everything
    void turnOld(float by);                      // the hits older than the last render, by this gain
    void stopReading(const int16_t* lo, const int16_t* hi);   // the same on the hits whose sample lies in [lo, hi)
    void cut(int cutLane);                       // a fast fade on one lane's slices
    int active() const { return held_; }   // hits sounding
    bool busy() const;           // a hit sounds, or the fade-out of a voice the pool took to another sampler still plays

   private:
    friend class SamplerPool;
    // A voice is its hit plus what the hit has done so far. A new hit resets only the second (perf audit W8: assigning a whole fresh Voice built
    // a 360-byte temporary, cleared it and copied it, about 440 instructions of a note-on's 2,000).
    struct Run {
        bool on = false;
        uint32_t gen = 0;
        uint32_t age = 0;
        int startIn = 0, releaseIn = -1;   // samples until the hit starts / the gate ends (-1: not scheduled)
        double pos = 0;
        float half[5] = {};                // a hit pitched up is read twice a sample: the last reads, oldest first // count-ok: the half-band is seven long
        int stage = 0;                     // 0 waiting, 1 attack, 2 decay/sustain, 3 release, 4 fast fade (stolen / choked)
        float env = 0, fadeStep = 0;
        float sweepT = 0;                  // seconds since the start, for the cutoff sweep
        float sweepOct = 0;                // the sweep's span: octaves from the cutoff up to its peak
        float g = 0, k = 0, a1 = 1, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;   // SVF coefficients and state
        float attackStep = 1, decayK = 0, releaseK = 0, oneShotK = 0, levels = 0, holdInc = 1;   // worked out once per hit
        double tail = 0;           // a one-shot's own release starts this many frames before the end of its region
        bool cutShort = false;     // START or END stops it inside the sample: a gated hit, or one still in its attack, gets that release too
        bool swept = false;        // the cutoff sweep is over: the coefficients no longer change
        float hpA = 0, hpX = 0, hpY = 0;
        float holdVal = 0, holdPhase = 0;  // rate reducer
        float gl = 1, gr = 1;
        int coefIn = 0;
        bool moving = false;       // something in MOD or GRIT moves this hit
        uint8_t kind = 0;          // the parts it uses (Sampler.cpp kindOf)
        int modIn = 0;
        float lfoPhase = 0, wanderT = 0, ampMod = 1, cutMul = 1;
        double stepMul = 1;
        uint32_t rng = 0x9E3779B9u;
        float mu = 0, lmuInv = 0;
        int cutIn = -1;            // a slice: samples until the next slice of its lane cuts it (-1: nothing yet)
        NoteMove move;             // the lane's movers as this hit has them
        float cutSecs = 0.002f;    // ... over this long: the attack of the slice that takes over, so at the loop's own tempo the two add up to the loop
    };
    struct Voice : Run { SampleHit h; };
    void fade(Voice& v, float seconds);
    void updateFilter(Voice& v);
    float cutOf(const Voice& v) const { return cut_ + (float)v.move.apart[0] * (1.0f / NoteMove::kOne) + wheel_ * v.h.wheelAmt + pressure_ * v.h.pressAmt; }
    float bendOf(const Voice& v) const { return bend_ + (float)v.move.apart[NoteMove::kBend] * (1.0f / NoteMove::kOne); }
    void modulate(Voice& v);
    float jitter(Voice& v);
    void drop(int slot);   // the slot's voice has ended: it goes back to the pool
    void renderVoice(Voice& v, float* left, float* right, int frames);   // adds one voice's next `frames` samples 
    int sliceEnd(Voice& v, float* left, float* right, int frames);
    void renderSpans(Voice& v, float* left, float* right, int frames);   // from one thing that happens to the next, each span in these passes
    float readOne(Voice& v, double hop);
    int read(Voice& v, float* x, int m);
    static void filter(Voice& v, float* x, int m);
    static void grit(Voice& v, float* x, int m);
    double sr_ = 44100.0;
    // The note-on's libm results and what they came from (NaN: nothing yet), so a hit like the lane's last skips expf, powf, sinf, cosf
    struct Consts {
        float pan = __builtin_nanf(""), gl = 1, gr = 1;
        float hpf = __builtin_nanf(""), hpA = 0;
        float decayTau = __builtin_nanf(""), decayK = 0;
        float releaseTau = __builtin_nanf(""), releaseK = 0;
        float bits = __builtin_nanf(""), levels = 0;
        float oneShotK = 0;   // a one-shot's release: the rate's alone
    } k_;
    bool wheelOn_ = false;
    Voice* v_[kVoices] = {};   // a slot holds a pool voice while its hit sounds (nullptr: idle)
    int held_ = 0;             // how many do
    SamplerPool* pool_ = nullptr;
    uint32_t gen_ = 1, age_ = 0;
    uint32_t ageWas_[2] = {};    // age_ at the last render and the one before (turnOld)   // count-ok: now and before
    float bend_ = 0, cut_ = 0, wheel_ = 0, pressure_ = 0;
};

// The voices the samplers share (design: one pool, cap::kSamplerVoices). A slot holds a voice only while its hit sounds: the voice comes from
// here at the hit's start and goes back when it has ended. Audio interrupt only, like the samplers.
class SamplerPool {
   public:
    void init(int voices);   // voices <= cap::kSamplerVoices; boot only
    int size() const { return n_; }
    int inUse() const;
    int peak() const { return peak_; }            // the most voices in use at once since init
    uint32_t steals() const { return steals_; }   // hits that took a sounding voice because none was free

   private:
    friend class Sampler;
    using Voice = Sampler::Voice;
    struct Owner { Sampler* s = nullptr; int8_t slot = -1; };
    Voice* acquire(Sampler* s, int slot);   // the lowest free voice, or nullptr
    // Every voice sounds: the quietest one already fading out, else the oldest hit. Taken from its sampler (ownSlot >= 0: the asking sampler's own).
    Voice* victim(const Sampler* asking, int& ownSlot);
    void give(Voice* v, Sampler* s, int slot);
    void release(Voice* v);
    void fadeOut(Sampler* from, Voice& v);   // a voice taken from another sampler fades out there (audio/StealFade.h)
    StealFades<Sampler> fades_;
    int index(const Voice* v) const;
    Voice v_[cap::kSamplerVoices];
    Owner own_[cap::kSamplerVoices];
    int n_ = 0, peak_ = 0;
    uint32_t steals_ = 0;
};

}  // namespace audio

#endif
