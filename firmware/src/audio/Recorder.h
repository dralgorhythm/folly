#ifndef __AUDIO_RECORDER_H
#define __AUDIO_RECORDER_H

#include <stdint.h>

#include "audio/AudioRenderer.h"
#include "audio/KeepLast.h"
#include "audio/LineIn.h"

// Takes sound into memory: the line input, or what the Drumboy plays. The audio interrupt calls block(); the main loop
// does the rest. Only start() needs the audio held. A take in bars runs from bar line to bar line, then goes round with
// the song until kept or dropped: in place of what Folly plays when that is its source, in place of the lane when it is
// of one (hosts: lanePlaysOn()), else over it.
namespace audio {

class Recorder final : public LaneTake {
   public:
    enum State : uint8_t { Idle, Armed, Capturing, Done };   // Armed: waiting for the threshold or the bar line
    enum Source : uint8_t { Line, Output, Lane };   // Lane: AudioRenderer::heardLane()
    enum Channel : uint8_t { Both, Left, Right };

    static constexpr int kPreRoll = 2205;   // 50 ms, for the start of the sound

    struct Config {
        uint8_t source = Line, channel = Both;
        int8_t lane = -1;   // of a Lane source, which
        bool autoCapture = false;
        float threshold = 0.05f;   // of full scale
        // stop after this long below the threshold, and leave that silence out. 0: only REC or a full memory
        float stopSeconds = 0.0f;
        uint8_t bars = 0;   // of the playing song (the three above don't apply). 0: not in bars
        // samples from a bar line to its sound coming back in, through the DAC and the ADC
        uint8_t late = 0;
        uint32_t rate = 44100;
        float gain = 0.0f;   // a take with parts of more than one source: levelParts()
    };

    // Main loop, with the audio held. `capacity`: frames.
    void start(int16_t* buffer, uint32_t capacity, const Config& c);
    // The same, for a take that is there already (audio/KeepLast.h). In bars it is silent until the next bar line, and
    // comes in there in the bar the song is in.
    void begin(uint32_t capacity, const Config& c, const Kept& k);
    // The same: the take is `bars` bars of it, from bar `from` on. Nothing is lost by it.
    void window(int from, int bars);
    const Kept& kept() const { return kept_; }   // bars 0: the take was made by start(), or not in bars
    // The lane that a take is of, waited for, under way or done. The hosts' keepListening hears it, not the song's,
    // till then. -1: none
    int lane() const { return state_ != Idle && c_.source == Lane ? c_.lane : -1; }
    float gain() const { return state_ == Idle ? 0.0f : c_.gain; }
    // How loud 32767 is in data(), gain() apart: Strip::kLaneWhole of a lane. After fromTheTop() as little as the take
    // needs, and it stays until the next take
    float whole() const { return whole_; }
    int windowFrom() const { return from_; }
    void stop();   // Armed: back to Idle. Capturing: Done with what there is
    void clear();
    // A Done take, about to be kept: moved down to `base`, its memory's beginning, and one in bars turned to begin
    // where a loop of its length comes round on SYNC, and as loud as fits. The audio is not held: during the turn the
    // song is heard alone.
    void fromTheTop(int16_t* base);

    void setMonitor(float gain) { monitor_ = gain; }   // the line input to the outputs (0: off)
    void setListening(bool on) { listening_ = on; }
    void setSource(uint8_t s) { source_ = s; }   // for the meter while nothing is taken

    // Audio interrupt, after the block is rendered. `left`, `right`: the block going out. A `line` that is off is
    // silence, and so is no `lane`.
    void block(const LineIn& line, float* left, float* right, int frames, const BarNow& now = {},
               const float* lane = nullptr);
    // A take of the heard lane is from before its fader, so it sounds there and not in block(). From the block after
    // the one it ended in, whose rest the lane itself plays
    void inMix(float* left, float* right, int frames, const BarNow& now, float gain, float main) override;
    // Audio interrupt, after block(): false while a take of the heard lane sounds in that lane's place
    bool lanePlaysOn() const { return c_.source != Lane || state_ != Done || turning_ || playAt_ >= used_; }

    bool inBars() const { return c_.bars && state_ != Idle; }
    int bars() const { return c_.bars; }   // of a Done take: 0 when it ended somewhere else
    // the frame of the take that sounds, or -1
    int playing() const { return state_ == Done && playAt_ < used_ ? (int)playAt_ : -1; }
    State state() const { return (State)state_; }
    uint32_t frames() const { return used_; }
    uint32_t capacity() const { return capacity_; }
    const int16_t* data() const { return buffer_; }
    float peak() {
        const float p = peak_;
        peak_ = 0.0f;
        return p;
    }   // the highest since the last call. 1: what a take of that source holds
    bool clipped() const { return clipped_; }

   private:
    void take(float x);
    void follow(const BarNow& now);
    int comeIn(const BarNow& now);
    float room() const;
    void goRound(float* left, float* right, int from, int frames, const BarNow& now, float gain);
    int16_t pre_[kPreRoll];
    uint32_t preAt_ = 0;
    bool preFull_ = false;
    int16_t* buffer_ = nullptr;
    volatile uint32_t used_ = 0;
    uint32_t capacity_ = 0;
    Config c_;
    float whole_ = 1.0f;
    volatile uint8_t state_ = Idle;
    volatile uint8_t source_ = Line;
    volatile bool listening_ = false, clipped_ = false;
    volatile float monitor_ = 0.0f;
    volatile float peak_ = 0.0f;
    float env_ = 0.0f, decay_ = 0.999f;
    int above_ = 0;
    uint32_t quiet_ = 0, quietNeed_ = 0;
    int due_ = -1;   // samples until the take in bars begins or ends; -1: no line yet
    int firstBar_ = 0, lastBar_ = 0, songBar_ = 0;
    uint32_t top_ = 0;   // the frame where such a loop comes round
    volatile bool turning_ = false;   // the main loop is turning the take
    volatile uint32_t turned_ = 0;   // frames it was turned by, for the interrupt to go on from
    volatile uint32_t playAt_ = 0;
    float out_ = 0.0f, jump_ = 0.0f;   // the last output, and what is left of the step at a cut
    bool cut_ = false, aside_ = false;
    bool waits_ = false;   // for the bar line where it comes in
    Kept kept_;
    int from_ = 0;
};

}   // namespace audio

#endif
