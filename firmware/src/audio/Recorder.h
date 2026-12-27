#ifndef __AUDIO_RECORDER_H
#define __AUDIO_RECORDER_H

#include <stdint.h>

#include "audio/AudioRenderer.h"

// Takes sound into memory: the line input, or what the Drumboy plays. The audio interrupt calls block(); the main loop does the rest.
// Only start() needs the audio held. A take in bars begins on the next bar line, ends on another, then goes round with the song until kept or dropped: in
// place of what Folly plays when that is its source, else over it.
namespace audio {

class Recorder {
   public:
    enum State : uint8_t { Idle, Armed, Capturing, Done };   // Armed: waiting for the threshold, or for the bar line
    enum Source : uint8_t { Line, Output };
    enum Channel : uint8_t { Both, Left, Right };

    static constexpr int kPreRoll = 2205;   // 50 ms before the trigger stay in the take, for the start of the sound

    struct Config {
        uint8_t source = Line, channel = Both;
        bool autoCapture = false;
        float threshold = 0.05f;      // 0..1 of full scale
        float stopSeconds = 0.0f;     // stop after this long below the threshold, and leave that silence out. 0: only REC or a full memory
        uint8_t bars = 0;             // bars of the playing song (the three above don't apply). 0: not in bars
        uint8_t late = 0;             // samples from a bar line to its sound coming back in: out through the DAC and in again
        uint32_t rate = 44100;
    };

    // Main loop, with the audio held. `capacity`: frames of mono.
    void start(int16_t* buffer, uint32_t capacity, const Config& c);
    void stop();              // Armed: back to Idle. Capturing: Done with what there is
    void clear();
    // A Done take in bars, about to be kept: turns it to begin where a loop of its length comes round on SYNC. The audio is not held: during the turn
    // the song is heard alone.
    void fromTheTop();

    void setMonitor(float gain) { monitor_ = gain; }     // the line input to the outputs (0: not at all)
    void setListening(bool on) { listening_ = on; }      // the meter runs
    void setSource(uint8_t s) { source_ = s; }           // what the meter shows while nothing is taken

    // Audio interrupt, after the block is rendered. `rx`: the codec's words, left then right. `left`, `right`: the block going out.
    void block(const uint32_t* rx, float* left, float* right, int frames, const BarNow& now = {});

    bool hears() const { return source_ == Line && (listening_ || state_ != Idle); }
    bool inBars() const { return c_.bars && state_ != Idle; }
    int bars() const { return c_.bars; }                       // of a Done take: 0 when it ended somewhere else
    int playing() const { return state_ == Done && playAt_ < used_ ? (int)playAt_ : -1; }   // the frame of the take that sounds, or -1
    State state() const { return (State)state_; }
    uint32_t frames() const { return used_; }
    uint32_t capacity() const { return capacity_; }
    const int16_t* data() const { return buffer_; }
    float peak() { const float p = peak_; peak_ = 0.0f; return p; }   // the highest level since the last call
    bool clipped() const { return clipped_; }

   private:
    void take(float x);
    void follow(const BarNow& now);
    void goRound(float* left, float* right, int from, int frames, const BarNow& now);
    int16_t pre_[kPreRoll];
    uint32_t preAt_ = 0;
    bool preFull_ = false;
    int16_t* buffer_ = nullptr;
    volatile uint32_t used_ = 0;
    uint32_t capacity_ = 0;
    Config c_;
    volatile uint8_t state_ = Idle;
    volatile uint8_t source_ = Line;
    volatile bool listening_ = false, clipped_ = false;
    volatile float monitor_ = 0.0f;
    volatile float peak_ = 0.0f;
    float env_ = 0.0f, decay_ = 0.999f;
    float dcInL_ = 0.0f, dcOutL_ = 0.0f, dcInR_ = 0.0f, dcOutR_ = 0.0f;
    int above_ = 0;
    uint32_t quiet_ = 0, quietNeed_ = 0;
    int due_ = -1;          // samples until the take in bars begins or ends; -1: no line yet
    int firstBar_ = 0, lastBar_ = 0;
    uint32_t top_ = 0;      // the frame where such a loop comes round
    volatile bool turning_ = false;   // the main loop is turning the take
    volatile uint32_t turned_ = 0;    // frames it was turned by, for the interrupt to go on from
    volatile uint32_t playAt_ = 0;
    float out_ = 0.0f, jump_ = 0.0f;   // the last output, and what is left of the step at a cut
    bool cut_ = false, aside_ = false;
};

}  // namespace audio

#endif
