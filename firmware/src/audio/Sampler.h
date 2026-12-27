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

// The sampler: each lane plays its own mono 16-bit sample from SDRAM. Audio interrupt only; never allocates.
namespace audio {

struct SampleHit {
    const app::SampleItem* smp = nullptr;
    const int16_t* data = nullptr; // held from the start: the library's cache may be refilled
    uint32_t length = 0;
    double start = 0, end = 0;     // frames of the region
    double step = 1;               // frames per output sample
    bool reverse = false;
    uint8_t mode = 0;              // 0 one-shot (ignores the gate), 1 gated, 2 loop
    float attack = 0, decayTau = 0, sustain = 1, releaseTau = 0;   // seconds (taus are time constants)
    float level = 1, pan = 0;      // pan -1..1
    uint8_t choke = 0;             // 0 none, 1..4 a group: a new hit cuts the others in it
    uint8_t cutLane = 0;           // a slice: its lane + 1. The lane's next slice cuts it
    double loopIn = 0;             // LOOP IN: the share of the region, 0..1, that plays once before the lap
    double loopFade = 0;           // frames at a LOOP's end that melt into what comes before its start
    double loopPct = 0;            // the fade as a share of the loop (0: it is in frames)
    double loopTurn = 0, loopLen = 0;   // where the end goes back to (the start, or later if too little lies before it for the fade), and the lap that makes
    uint8_t loopCurve = 0;
    float loopCorr = 0;            // 0..1: how alike the two ends are (CURVE MATCH)
    int16_t wantS = 0, wantE = 0, wantIn = 0;   // the START, END and LOOP IN this hit asked for; below, how to improve them (0: as they are)
    uint8_t autoLoop = 0, search = 0, fadeKey = 0;
    double sliceTail = 0;          // a slice: frames past its end that it plays and fades over, to crossfade with the next
    uint8_t model = 0;             // 0 LP, 1 BP, 2 HP
    float cutoff = 18000, peak = 18000, q = 0.7f;   // the cutoff goes from `peak` to `cutoff` in 120 ms
    float drive = 0, hpf = 0;      // 0..1, and Hz (0 off)
    float bits = 16, srHz = 0, gritMix = 1;   // srHz 0 = no rate reduction
    float compand = 0, clip = 0;   // GRIT: mu-law around the bits, and a soft clip
    float drift = 0, wow = 0;      // GRIT: the pitch wanders, quickly and slowly
    float loopErr = 0;             // GRIT: a loop's points land a little off each lap
    float wheelAmt = 0;
};

float fileGain(const app::SampleItem& it);   // the file's own loudness match, as a factor
// `smp`: the sampler's pages (sounds::samplerPages). `vel` 0..127. `key`: the project's (0..11), which a pitched sample is tuned to
// (SampleLib::keyShift); -1: as it is. False: no playable sample.
bool makeHit(const sounds::Pages* smp, const app::Lock* locks, int nLocks, int semis, float vel, const app::SampleLib& lib,
             double sampleRate, SampleHit& out, int key = -1);

// Narrows a hit to a slice. `how`: HIT_FLIPPED, HIT_LOOP_BACK. `from`: where in the loop it starts, in kLoopParts, if part-way into the slice.
// False: the map isn't for this sample or has no such slice, and the hit must not play (the whole sample would).
bool applySlice(SampleHit& h, const sounds::Pages* smp, const app::SliceMap& m, int slice, int how, int bpm, int laneIndex, int from = 0);

// Puts a looping hit on the points AUTO found. False: none yet, and it plays on the knobs' points.
bool applyLoopFit(SampleHit& h, const app::Project& pj, int sample);

// For loop points nobody chose, as while knobs turn: a fade of a few ms, if XFADE is not longer.
void joinLoop(SampleHit& h, double sampleRate);

class SamplerPool;

class Sampler {
   public:
    static constexpr int kVoices = 8;   // a hit's handle names one; the voices behind them come from the pool

    // `pool`: the voices shared with other samplers. Without one it allocates its own, kVoices deep.
    void init(double sampleRate, SamplerPool* pool = nullptr);
    // Starts a hit `offset` samples into the next render; at most `maxVoices` sound (the oldest fades out). Returns a handle for release, or -1.
    int32_t start(const SampleHit& h, int maxVoices, int offset);
    void trim(int most, float seconds);         // at most `most` hits sound: the oldest fade out over `seconds`
    void release(int32_t handle, int offset);   // a one-shot ignores it
    void render(float* left, float* right, int frames);   // adds into the buffers
    void setBend(float octaves) { bend_ = octaves; }
    void setCut(float v) { cut_ = v; }           // -1..1: four octaves each way on CUTOFF
    NoteMove* noteMove(int handle) { Voice* v = v_[handle & (kVoices - 1)]; return v ? &v->move : nullptr; }   // by a hit's handle or a slot
    void setWheel(float v) { wheel_ = v; }
    void stopAll();
    void turnOld(float by);                      // hits older than the last render, by this gain
    void stopReading(const int16_t* lo, const int16_t* hi);   // a fast fade on hits whose sample lies in [lo, hi)
    void cut(int cutLane);                       // a fast fade on one lane's slices
    int active() const { return held_; }
    bool busy() const;           // also while the fade-out of a voice taken by another sampler plays

   private:
    friend class SamplerPool;
    // A start resets only this part: assigning a whole Voice builds a 360-byte temporary.
    struct Run {
        bool on = false;
        uint32_t gen = 0;
        uint32_t age = 0;
        int startIn = 0, releaseIn = -1;   // samples until the hit starts / the gate ends (-1: not scheduled)
        double pos = 0;
        float half[5] = {};                // the last reads of a hit read twice a sample, oldest first // count-ok: the half-band is seven long
        int stage = 0;                     // 0 waiting, 1 attack, 2 decay/sustain, 3 release, 4 fast fade, 5 a one-shot's own release
        float env = 0, fadeStep = 0;
        float sweepT = 0;                  // seconds since the start, for the cutoff sweep
        float sweepOct = 0;                // octaves from the cutoff to its peak
        float g = 0, k = 0, a1 = 1, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
        float attackStep = 1, decayK = 0, releaseK = 0, oneShotK = 0, levels = 0, holdInc = 1;
        double tail = 0;           // a one-shot's own release starts this many frames before its region ends
        bool cutShort = false;     // START or END stops it inside the sample: a gated hit, or one still in its attack, gets that release too
        bool swept = false;        // the coefficients no longer change
        float hpA = 0, hpX = 0, hpY = 0;
        float holdVal = 0, holdPhase = 0;  // rate reducer
        float gl = 1, gr = 1;
        int coefIn = 0;
        bool moving = false;
        uint8_t kind = 0;          // Sampler.cpp kindOf
        int modIn = 0;
        float wanderT = 0, cutMul = 1;
        double stepMul = 1;
        uint32_t rng = 0x9E3779B9u;
        float mu = 0, lmuInv = 0;
        int cutIn = -1;            // samples until the lane's next slice cuts it (-1: nothing yet)
        NoteMove move;
        float cutSecs = 0.002f;    // the cut's length: the next slice's attack, so the two add up to the loop
    };
    struct Voice : Run { SampleHit h; };
    void fade(Voice& v, float seconds);
    void updateFilter(Voice& v);
    float cutOf(const Voice& v) const { return cut_ + (float)v.move.apart[0] * (1.0f / NoteMove::kOne) + wheel_ * v.h.wheelAmt; }
    float bendOf(const Voice& v) const { return bend_ + (float)v.move.apart[NoteMove::kBend] * (1.0f / NoteMove::kOne); }
    void modulate(Voice& v);
    float jitter(Voice& v);
    void drop(int slot);
    void renderVoice(Voice& v, float* left, float* right, int frames);
    int sliceEnd(Voice& v, float* left, float* right, int frames);
    void renderSpans(Voice& v, float* left, float* right, int frames);
    float readOne(Voice& v, double hop);
    int read(Voice& v, float* x, int m);
    static void filter(Voice& v, float* x, int m);
    static void grit(Voice& v, float* x, int m);
    double sr_ = 44100.0;
    // The note-on's libm results and their inputs (NaN: nothing yet), so a hit like the lane's last skips expf, powf, sinf, cosf
    struct Consts {
        float pan = __builtin_nanf(""), gl = 1, gr = 1;
        float hpf = __builtin_nanf(""), hpA = 0;
        float decayTau = __builtin_nanf(""), decayK = 0;
        float releaseTau = __builtin_nanf(""), releaseK = 0;
        float bits = __builtin_nanf(""), levels = 0;
        float oneShotK = 0;
    } k_;
    bool wheelOn_ = false;
    Voice* v_[kVoices] = {};   // a pool voice while its hit sounds (nullptr: idle)
    int held_ = 0;
    SamplerPool* pool_ = nullptr;
    uint32_t gen_ = 1, age_ = 0;
    uint32_t ageWas_[2] = {};    // age_ at the last two renders // count-ok: now and before
    float bend_ = 0, cut_ = 0, wheel_ = 0;
};

// The voices the samplers share: a slot holds one only while its hit sounds. Audio interrupt only.
class SamplerPool {
   public:
    void init(int voices);   // <= cap::kSamplerVoices; boot only
    int size() const { return n_; }
    int inUse() const;
    int peak() const { return peak_; }            // since init
    uint32_t steals() const { return steals_; }   // hits that took a sounding voice

   private:
    friend class Sampler;
    using Voice = Sampler::Voice;
    struct Owner { Sampler* s = nullptr; int8_t slot = -1; };
    Voice* acquire(Sampler* s, int slot);
    // With every voice sounding: the quietest already fading, else the oldest hit, taken from its sampler (ownSlot >= 0: the asking sampler's own).
    Voice* victim(const Sampler* asking, int& ownSlot);
    void give(Voice* v, Sampler* s, int slot);
    void release(Voice* v);
    void fadeOut(Sampler* from, Voice& v);
    StealFades<Sampler> fades_;
    int index(const Voice* v) const;
    Voice v_[cap::kSamplerVoices];
    Owner own_[cap::kSamplerVoices];
    int n_ = 0, peak_ = 0;
    uint32_t steals_ = 0;
};

}  // namespace audio

#endif
