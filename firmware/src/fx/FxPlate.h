#ifndef __FX_PLATE_H
#define __FX_PLATE_H

#include <vector>

// The lean reverbs behind the PLATE and ROOM models (research/effects-models.md): the Griesinger/Dattorro figure-eight, written from the
// topology the way Mutable Instruments' fx_engine does it (MIT; Clouds, Rings): every line in ONE float ring with ONE write pointer that
// moves each sample, so a tap is the pointer plus a constant; full rate; the LFO stepped every 32 samples. Four input allpasses, then a
// loop of two arms (allpass, allpass, delay, damping) that feed each other, read at a few taps per side. ROOM is the same figure at about
// a third of the size, with early reflections tapped off the pre-delay line. CLOUD is the figure a little larger, with an octave-up pitch
// shifter in the loop (shimmer): arm B hears part of arm A shifted up each pass, so the tail climbs into a cloud. Mono in, stereo out, wet.
// FREEZE (DECAY at its top stop, FxReverb): a decay of 0 or less holds the loop: gain 1, damping and shimmer out.
namespace fx {

class FxPlate {
   public:
    enum Layout { PLATE, ROOM, CLOUD };
    void prepare(float sampleRate);   // allocates the ring: boot only
    void setLayout(Layout l) { layout_ = l; }
    // control rate. size01 0..1 (the line lengths: land them with applySize, under a dip), decay in seconds, damp in Hz, pre-delay in ms,
    // mod01 0..1, low cut in Hz, character01 0..1 (PLATE: DIFFUSION, the input allpasses; ROOM: EARLY, the early reflections' level; CLOUD:
    // SHIMMER, how much of the loop is shifted up). decaySec <= 0 freezes.
    void set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01);
    void applySize();                 // the line lengths go to the set size (the caller dips the return around it)
    void process(const float* in, float* outL, float* outR, int n, float scale = 1.0f);   // scale: on the input (FxReverb's share of its bus)
    // silences up to `samples` more of the ring per call; true once it is all silent and the state is clear (the audio interrupt cannot
    // write the whole ring at once: 256 KB)
    bool clearSome(int samples);
    void reset();   // all of it at once (main loop, boot)
    // test probe: the most ring samples one clear call has written since the last resetWritePeak (fx_switch: never more than a slice)
    int writePeak() const { return writePeak_; }
    void resetWritePeak() { writePeak_ = 0; }

   private:
    static constexpr int kLines = 11;   // count-ok: the figure's lines (4 input allpasses, 2 x (2 allpasses + delay), the pre-delay)
    static constexpr int kTaps = 4;     // count-ok: output taps per side
    static constexpr int kEarly = 3;    // count-ok: ROOM's early reflections per side
    static constexpr int kShiftWindow = 2048;   // count-ok: CLOUD's shifter window, samples (46 ms): a power of two, so the phase wraps by mask
    std::vector<float> ring_;
    int mask_ = 0, wp_ = 0, base_[kLines] = {}, len_[kLines] = {}, clearPos_ = 0, writePeak_ = 0;
    Layout layout_ = PLATE;
    float sr_ = 44100.0f, size01_ = 0.6f, decay_ = 2.5f, preMs_ = 20.0f, character_ = 0.7f;
    float kIn_ = 0.75f, kRt_ = 0.7f, kLp_ = 0.6f, kHp_ = 0.02f, depth_ = 0.0f, early_ = 0.0f;
    float lp1_ = 0.0f, lp2_ = 0.0f, hp_ = 0.0f, lfoU_ = 1.0f, lfoV_ = 0.0f, lfoC_ = 1.0f, lfoS_ = 0.0f;
    int lfoStep_ = 0, pre_ = 0, shiftBase_ = 0, shiftPh_ = 0;
    bool freeze_ = false;
    float shimmer_ = 0.0f, out_ = 0.6f;   // CLOUD: the shifted share of arm B's feedback (0 in the other layouts, and frozen)
    int head_[kLines] = {}, tail_[kLines] = {}, tapL_[kTaps] = {}, tapR_[kTaps] = {}, earlyL_[kEarly] = {}, earlyR_[kEarly] = {};
    // DBOY_PLATE_PREFETCH (#361, staged for a board A/B): the read streams' offsets from the write head, so a block can ask for every cache line
    // it will read before the loop (the ring is 256 KB in SDRAM; each stream moves one float a sample)
    static constexpr int kStreams = kLines + 2 * kTaps + 2 * kEarly + 2;   // count-ok: tails, pre-delay, taps, early, arm A's two reads
    int stream_[kStreams] = {}, nStreams_ = 0;
    void prefetch(const float* r, int wp, int n) const;
   public:
    // Board probe (#361, like FxReverb's K2 probe): 1 folds the whole ring into its first kProbeFloats, so every stream reads from the D-cache.
    // It sounds wrong (the lines overlap); the cost against probe 0 is what the SDRAM misses take. 0 is the ring as built.
    static constexpr int kProbeFloats = 4096;   // count-ok: 16 KB, half the D-cache
    void setProbe(int probe) { mask_ = probe && (int)ring_.size() > kProbeFloats ? kProbeFloats - 1 : (int)ring_.size() - 1; wp_ &= mask_; }

   private:
    float modCentre_ = 0.0f;
    void voice();   // the coefficients from the stored knobs and the current lengths
    // process, with CLOUD's shifter or without. kFlat: no stream wraps the ring in this block, so each read is a block-constant index minus
    // the sample (two instructions, not four); the same loads and stores in the same order, so the output is bit for bit the masked loop's
    template <bool kShift, bool kFlat>
    void run(const float* in, float* outL, float* outR, int n, float inGain);
    bool flat(int n) const;   // no stream, head or arm A's swing crosses the ring's end in the next n samples
  public:
    void setFlat(bool on) { flatOn_ = on; }   // tests: off forces the masked loop (fx_plate_flat compares the two)
  private:
    bool flatOn_ = true;
};

}  // namespace fx

#endif
