#ifndef __AUDIO_RECORDER_H
#define __AUDIO_RECORDER_H

#include <stdint.h>

#include "audio/AudioRenderer.h"

// Takes sound into memory: what comes in at the line input, or what the Drumboy itself is playing. No HAL in here. The audio interrupt calls block() once per audio
// block; the main loop starts it, stops it and takes the result. A word each way, so nothing has to be held except the start.
// A take in bars begins on the next bar line, ends by itself on another, and then goes round with the song until it is kept or dropped: in place of what Folly plays when
// that is what it took, else over it.
namespace audio {

class Recorder {
   public:
    enum State : uint8_t { Idle, Armed, Capturing, Done };   // Armed: waiting for the input to pass the threshold, or for the bar line
    enum Source : uint8_t { Line, Output };
    enum Channel : uint8_t { Both, Left, Right };

    static constexpr int kPreRoll = 2205;   // 50 ms before the trigger stay in the take: what crosses the threshold is rarely the very start of the sound

    struct Config {
        uint8_t source = Line, channel = Both;
        bool autoCapture = false;     // start when the input passes `threshold`
        float threshold = 0.05f;      // 0..1 of full scale
        float stopSeconds = 0.0f;     // stop after this long below the threshold, and leave that silence out. 0: only REC or a full memory stops it
        uint8_t bars = 0;             // 0: as above. Else this many bars of the song, which plays (the two before have no say)
        uint8_t late = 0;             // samples from a bar line to what was played on it coming in: out through the DAC, and in again
        uint32_t rate = 44100;
    };

    // Main loop, with the audio held for the moment it takes. `buffer` holds `capacity` frames of mono.
    void start(int16_t* buffer, uint32_t capacity, const Config& c);
    void stop();              // Armed: back to Idle with nothing taken. Capturing: Done with what there is
    void clear();             // back to Idle
    // Done, in bars, about to be kept: turned to begin where a loop of its length comes round on SYNC (the song's bar 1, 3, 5 for two bars). It goes on
    // going round, but for the moment the turn takes (the audio is not held): there the song is heard alone.
    void fromTheTop();

    void setMonitor(float gain) { monitor_ = gain; }     // the line input goes on to the outputs at this level (0: not at all)
    void setListening(bool on) { listening_ = on; }      // the meter runs, and the input is looked at at all
    void setSource(uint8_t s) { source_ = s; }           // what the meter shows while nothing is being taken

    // Audio interrupt, after the block is rendered. `rx`: the codec's words, left then right, for `frames` frames. `left` and `right`: the block going out.
    void block(const uint32_t* rx, float* left, float* right, int frames, const BarNow& now = {});

    bool hears() const { return source_ == Line && (listening_ || state_ != Idle); }   // block() will read `rx`
    bool inBars() const { return c_.bars && state_ != Idle; }   // block() wants the bar line
    int bars() const { return c_.bars; }                       // of a take that is Done: 0 when it ended somewhere else
    int playing() const { return state_ == Done && playAt_ < used_ ? (int)playAt_ : -1; }   // the frame of the take that sounds
    State state() const { return (State)state_; }
    uint32_t frames() const { return used_; }
    uint32_t capacity() const { return capacity_; }
    const int16_t* data() const { return buffer_; }
    float peak() { const float p = peak_; peak_ = 0.0f; return p; }   // the highest level since the last look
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
    int due_ = -1;          // samples until the take in bars begins, or ends: -1 no line has said so
    int firstBar_ = 0, lastBar_ = 0;
    uint32_t top_ = 0;      // the frame of the take where such a loop comes round
    volatile bool turning_ = false;   // the main loop is turning the take
    volatile uint32_t turned_ = 0;    // ... and has: by so many frames, for the interrupt to go on from
    volatile uint32_t playAt_ = 0;
    float out_ = 0.0f, jump_ = 0.0f;   // what the take gave out last, and what is left of the step where it was cut
    bool cut_ = false, aside_ = false;
};

}  // namespace audio

#endif
