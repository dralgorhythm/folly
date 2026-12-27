#ifndef __FX_PLATE_H
#define __FX_PLATE_H

#include <vector>

// PLATE, ROOM and CLOUD: the Griesinger/Dattorro figure-eight, laid out as Mutable Instruments' fx_engine does it (MIT; Clouds, Rings). Four
// input allpasses, then two arms (allpass, allpass, delay, damping) that feed each other. ROOM adds early reflections off the pre-delay, CLOUD an
// octave-up shifter from arm A into arm B. Mono in, stereo out, wet.
// Two rings share one write pointer: the eight allpasses in fast memory inside the object, the long lines in SDRAM. A block touches about 28
// places, each about 110 cycles from SDRAM and 15 from the chip's own memory.
namespace fx {

class FxPlate {
   public:
    enum Layout { PLATE, ROOM, CLOUD };
    void prepare(float sampleRate);   // allocates the ring: boot only
    void setLayout(Layout l) { layout_ = l; }
    // Control rate: 0..1, seconds, Hz, ms, 0..1, Hz, 0..1. character01: PLATE's input allpasses, ROOM's early level, CLOUD's shimmer. decaySec <=
    // 0 freezes. glideSize or applySize moves the lines to size01.
    void set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01);
    void applySize();                 // the lines jump to the set size: only while nothing sounds (a jump clicks, and again every pass)
    // Under the sound, one line at a time, each read faded from the old length to the new: about 120 ms for all.
    void glideSize();
    bool gliding() const { return gliding_; }
    bool resized() const { return layout_ == ROOM && grow_ != grown_; }   // DECAY has asked for another size of room: call glideSize or applySize
    void process(const float* in, float* outL, float* outR, int n, float scale = 1.0f);
    // Silences up to `samples` more of the rings per call; true once done and the state clear. The interrupt can't write 256 KB at once.
    bool clearSome(int samples);
    void reset();   // all at once: main loop or boot
    // for tests: the most samples one clear call wrote
    int writePeak() const { return writePeak_; }
    void resetWritePeak() { writePeak_ = 0; }

   private:
    static constexpr int kLines = 11;   // count-ok: 4 input allpasses, 2 x (2 allpasses + delay), the pre-delay
    static constexpr int kTaps = 4;     // count-ok: output taps per side
    static constexpr int kEarly = 3;    // count-ok: ROOM's early reflections per side
    static constexpr int kShiftWindow = 2048;   // count-ok: samples (46 ms), a power of two: the phase wraps by mask
    static constexpr int kRings = 2;   // count-ok: the long one, the short one
    static constexpr int kShort = 8192;   // count-ok: samples (32 KB): the eight allpasses at PLATE's largest size, and their stand-ins
    static constexpr int kShortMask = kShort - 1;
    static constexpr bool isShort(int line) { return line != 6 && line < 9; }   // count-ok: 6 and 9 the arms' delays, 10 the pre-delay
    alignas(32) float short_[kShort] = {};   // count-ok: a cache line
    std::vector<float> ring_;   // the long lines; a multiple of kShort, so one pointer serves both
    int mask_ = 0, wp_ = 0, base_[kLines] = {}, len_[kLines] = {}, clearPos_ = 0, writePeak_ = 0;
    // glideSize: a line's region holds its last samples whatever its length, so the read at a new length is there already. The moving line is
    // read from a stand-in, a spare line that glide() writes ahead of each block with the two reads faded.
    static constexpr int kFade = 512;   // count-ok: samples a line's fade takes (12 ms)
    static constexpr int kGlideBlock = 32;   // count-ok: the most samples written ahead: under the shortest read of any moving line
    enum StandIn { TAIL, TAP_L, TAP_R, kStandIns };
    int tgt_[kLines] = {}, standIn_[kRings][kStandIns] = {}, from_[kStandIns] = {}, to_[kStandIns] = {};   // standIn_: long ring, short ring
    int moving_ = -1, next_ = 0, fadePos_ = 0, modBase_ = 0;   // the line that is moving (-1: none), where to look for the next, its fade
    bool gliding_ = false;
    float kRtTo_ = 0.7f;   // kRt_ eases there: a step of 2% clicks on a tone
    int lineAt(int i, float size01) const;
    void offsets();
    void sources(int i, int* at) const;   // where line i's tail and taps are read (-1: no such tap)
    void startLine();
    void glide(int n);
    float grow_ = 1.0f, grown_ = 1.0f;   // ROOM's growth with DECAY: asked for, and what the lines are at
    Layout layout_ = PLATE;
    float sr_ = 44100.0f, size01_ = 0.6f, decay_ = 2.5f, preMs_ = 20.0f, character_ = 0.7f;
    float kIn_ = 0.75f, kRt_ = 0.7f, kLp_ = 0.6f, kHp_ = 0.02f, depth_ = 0.0f, early_ = 0.0f;
    float lp1_ = 0.0f, lp2_ = 0.0f, hp_ = 0.0f, lfoU_ = 1.0f, lfoV_ = 0.0f, lfoC_ = 1.0f, lfoS_ = 0.0f;
    int lfoStep_ = 0, pre_ = 0, shiftBase_ = 0, shiftPh_ = 0;
    bool freeze_ = false;
    float shimmer_ = 0.0f, out_ = 0.6f;
    int head_[kLines] = {}, tail_[kLines] = {}, tapL_[kTaps] = {}, tapR_[kTaps] = {}, earlyL_[kEarly] = {}, earlyR_[kEarly] = {};
    // The places a block reads, as offsets from the write head in their ring
    static constexpr int kStreams = kLines + 2 * kTaps + 2 * kEarly;   // count-ok: tails, pre-delay, taps, early (arm A's swing is apart)
    int stream_[kRings][kStreams] = {}, nStreams_[kRings] = {}, modLo_ = 0, modHi_ = 0;   // modLo_, modHi_: the ends of arm A's modulated read
    float modCentre_ = 0.0f;
    void voice();
    // every index masked: for when arm A's swing lies across the ring's end
    void block(const float* in, float* outL, float* outR, int n, float scale);
    void run(const float* in, float* outL, float* outR, int n, float inGain);
    // A stage at a time with plain pointers, while no stream wraps its ring (flat()). Arm A reads arm B at least cross_ samples back, and arm B
    // reads arm A after it has run, so a block no longer than cross_ gives run()'s result bit for bit.
    void staged(const float* in, float* outL, float* outR, int n, float inGain);
    static constexpr int kStageMax = 64;   // count-ok: the staged path's scratch block (FxReverb hands in at most 64)
    int cross_ = 0;
    int flat(int n);   // how many of the next n samples no stream wraps in
    // Samples until the first stream reaches its ring's end (0: scan again)
    int flatLeft_ = 0;
    int flatScan() const;
  public:
    void setFlat(bool on) { flatOn_ = on; }   // for tests: off forces the masked loop
  private:
    bool flatOn_ = true;
};

}  // namespace fx

#endif
