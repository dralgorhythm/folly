#ifndef __FX_PLATE_H
#define __FX_PLATE_H

#include <vector>

// The lean reverbs behind the PLATE and ROOM models: the Griesinger/Dattorro figure-eight, written from the
// topology the way Mutable Instruments' fx_engine does it (MIT; Clouds, Rings): every line in ONE float ring with ONE write pointer that
// moves each sample, so a tap is the pointer plus a constant; full rate; the LFO stepped every 32 samples. Four input allpasses, then a
// loop of two arms (allpass, allpass, delay, damping) that feed each other, read at a few taps per side. ROOM is the same figure at about
// a third of the size (up to twice that at a long DECAY), with early reflections tapped off the pre-delay line. CLOUD is the figure a little larger, with an octave-up pitch
// shifter in the loop (shimmer): arm B hears part of arm A shifted up each pass, so the tail climbs into a cloud. Mono in, stereo out, wet.
// FREEZE (DECAY at its top stop, FxReverb): a decay of 0 or less holds the loop: gain 1, damping and shimmer out.
namespace fx {

class FxPlate {
   public:
    enum Layout { PLATE, ROOM, CLOUD };
    void prepare(float sampleRate);   // allocates the ring: boot only
    void setLayout(Layout l) { layout_ = l; }
    // control rate. size01 0..1 (the line lengths: glideSize or applySize moves them), decay in seconds, damp in Hz, pre-delay in ms,
    // mod01 0..1, low cut in Hz, character01 0..1 (PLATE: DIFFUSION, the input allpasses; ROOM: EARLY, the early reflections' level; CLOUD:
    // SHIMMER, how much of the loop is shifted up). decaySec <= 0 freezes.
    void set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01);
    void applySize();                 // the line lengths jump to the set size (nothing is sounding: a jump clicks, and again every pass)
    // the lines move to the set size while they sound (#297): one line at a time, its read faded from the old length to the new, so the tail
    // carries on through a turn of SIZE. A new size mid-way is where the lines not yet moved go next. About 120 ms for all of them
    void glideSize();
    bool gliding() const { return gliding_; }
    bool resized() const { return layout_ == ROOM && grow_ != grown_; }   // DECAY has asked for another size of room (grow_): glideSize or applySize moves to it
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
    // glideSize. Every line's whole region holds its last samples whatever its length, so the read at a new length is there already. The line
    // that is moving is read from a stand-in: a spare line of the ring that glide() writes ahead of each block with the two reads faded. Its
    // tail and its taps then point at stand-ins and the loops run as they are, so SIZE costs nothing while it is still
    static constexpr int kFade = 512;   // count-ok: samples a line's fade takes (12 ms)
    static constexpr int kGlideBlock = 32;   // count-ok: the most samples written ahead: under the shortest read of any moving line
    enum StandIn { TAIL, TAP_L, TAP_R, kStandIns };
    int tgt_[kLines] = {}, standIn_[kStandIns] = {}, from_[kStandIns] = {}, to_[kStandIns] = {};
    int moving_ = -1, next_ = 0, fadePos_ = 0, modBase_ = 0;   // the line that is moving (-1: none), where to look for the next, its fade
    bool gliding_ = false;
    float kRtTo_ = 0.7f;   // the loop gain for the lengths a glide is heading to: kRt_ eases there with it (a step of 2% clicks on a tone)
    int lineAt(int i, float size01) const;
    void offsets();   // every read's place in the ring, from the lengths and the line that is moving
    void sources(int i, int* at) const;   // where line i's tail and taps are read at its present length (-1: it has no such tap)
    void startLine();
    void glide(int n);
    float grow_ = 1.0f, grown_ = 1.0f;   // ROOM: how much larger DECAY makes it, and what the lines are at
    Layout layout_ = PLATE;
    float sr_ = 44100.0f, size01_ = 0.6f, decay_ = 2.5f, preMs_ = 20.0f, character_ = 0.7f;
    float kIn_ = 0.75f, kRt_ = 0.7f, kLp_ = 0.6f, kHp_ = 0.02f, depth_ = 0.0f, early_ = 0.0f;
    float lp1_ = 0.0f, lp2_ = 0.0f, hp_ = 0.0f, lfoU_ = 1.0f, lfoV_ = 0.0f, lfoC_ = 1.0f, lfoS_ = 0.0f;
    int lfoStep_ = 0, pre_ = 0, shiftBase_ = 0, shiftPh_ = 0;
    bool freeze_ = false;
    float shimmer_ = 0.0f, out_ = 0.6f;   // CLOUD: the shifted share of arm B's feedback (0 in the other layouts, and frozen)
    int head_[kLines] = {}, tail_[kLines] = {}, tapL_[kTaps] = {}, tapR_[kTaps] = {}, earlyL_[kEarly] = {}, earlyR_[kEarly] = {};
    // the read streams' offsets from the write head (the ring is 256 KB in SDRAM; each stream moves one float a sample)
    static constexpr int kStreams = kLines + 2 * kTaps + 2 * kEarly + 2;   // count-ok: tails, pre-delay, taps, early, arm A's two reads
    int stream_[kStreams] = {}, nStreams_ = 0;
   public:
    // Board probe (#361, like FxReverb's K2 probe): 1 folds the whole ring into its first kProbeFloats, so every stream reads from the D-cache.
    // It sounds wrong (the lines overlap); the cost against probe 0 is what the SDRAM misses take. 0 is the ring as built.
    static constexpr int kProbeFloats = 4096;   // count-ok: 16 KB, half the D-cache
    void setProbe(int probe) { mask_ = probe && (int)ring_.size() > kProbeFloats ? kProbeFloats - 1 : (int)ring_.size() - 1; wp_ &= mask_; flatLeft_ = 0; }

   private:
    float modCentre_ = 0.0f;
    void voice();   // the coefficients from the stored knobs and the lengths (those a glide is heading to)
    // process, with CLOUD's shifter or without: a sample at a time, every index masked (a block where some stream wraps the ring's end)
    void block(const float* in, float* outL, float* outR, int n, float scale);
    template <bool kShift>
    void run(const float* in, float* outL, float* outR, int n, float inGain);
    // #361: a flat block (no stream wraps the ring in it: flat()) a stage at a time (input, input allpasses, arm A, arm B, taps), each a
    // short loop over the block with its few streams in registers as plain pointers, where a per-sample loop holds some 25 indices on the
    // stack and reloads them every sample. The arms only meet across their long lines (arm A reads arm B's end at least cross_ samples
    // back; arm B reads arm A's end after A has run), so a block no longer than cross_ computes the same values in the same order: bit for
    // bit run()
    template <bool kShift>
    void staged(const float* in, float* outL, float* outR, int n, float inGain);
    static constexpr int kStageMax = 64;   // count-ok: the staged path's scratch block (FxReverb hands in at most 64)
    int cross_ = 0;   // the nearest arm A reads arm B's line back (voice())
    bool flat(int n);   // no stream, head or arm A's swing crosses the ring's end in the next n samples
    // the samples the streams can still move before the first of them reaches the ring's end (0: one is across it, or not yet scanned).
    // Every stream moves one a sample, so one scan answers flat() for the blocks until then: a scan is ~30 streams, a block a subtraction
    int flatLeft_ = 0;
    int flatScan() const;
  public:
    void setFlat(bool on) { flatOn_ = on; }   // tests: off forces the masked loop (fx_plate_flat compares the two)
  private:
    bool flatOn_ = true;
};

}  // namespace fx

#endif
