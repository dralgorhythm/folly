#pragma once
#include <stdint.h>

#include "audio/AudioRenderer.h"

// The last seconds of a sound, and where the song's bars began in it. It rests: over silence it goes round the last
// quiet bar again (stopped: the last quiet second), so what was played waits there.
//
// A place on it is a count of samples. The count goes round, and goes back while it rests: always by whole bars while
// the song plays. What is older than the rest keeps its place. Whoever keeps a place across blocks asks holds() again.
namespace audio {

class Strip {
   public:
    struct Line {   // a bar's beginning
        uint32_t at;
        int bar;   // counted from PLAY
        bool loud;   // the bar that begins here had sound in it
    };
    enum Band : uint8_t { Low, Middle, High, Unknown };
    struct Mark {   // a sound's beginning. It lasts until the next one's
        uint32_t at;
        float loud;   // its peak
        float bright;   // for Marks: log2 of its middle frequency in Hz, 0: not known yet
        uint8_t number;   // 1 to 127 and round
        uint8_t band;   // Unknown for its first 30 ms
    };
    struct Turn {   // Folly heard something else from here on
        uint32_t at;
        float gain;   // what came before it went to the outputs with this
        int8_t lane;   // and was of this lane. -1: the line input
    };
    static constexpr int kTurns = 4;   // of more, the two oldest lanes beside each other are taken for one
    struct Last {   // what was played last, by places: `bars` bars, their lines and the end; or the one sound (0)
        static constexpr int kMost = 8;
        uint32_t line[kMost + 1];
        int bars, firstBar;   // counted as the song counts them now
        Turn turn[kTurns];   // all that the strip still holds, the oldest first
        int turns;
        uint32_t frames() const { return line[bars ? bars : 1] - line[0]; }
    };
    static constexpr int kMarks = 64;
    static constexpr int kLines = 10;   // eight whole bars, and the one that comes in
    static constexpr uint32_t kOwn = 4096;   // frames: enough for the sound of now
    // A lane is heard before its LEVEL and MAIN, so it may be far over full scale: the strip and a take hold it 12 dB
    // lower. Whoever plays or judges their samples gives that back by whole(), Recorder::whole() or levelParts()
    static constexpr float kLaneWhole = 4.0f;
    static constexpr float wholeOf(int lane) { return lane < 0 ? 1.0f : kLaneWhole; }   // -1: the line input

    // Main loop, with the audio held, both: they empty the strip. `own`: kOwn frames, its for good.
    void init(int16_t* own, uint32_t rate);
    void lend(int16_t* ring, uint32_t frames);   // null: back to its own
    // Main loop. On: nothing more comes in, and it may be read there.
    void freeze(bool on) { frozen_ = on; }
    // Main loop. On: no rest, so whoever copies from it has its places stand still
    void stay(bool on) { stays_ = on; }
    // Main loop. On: the input hisses, so it comes in silent while it holds no sound
    void gate(bool on) { gated_ = on; }
    // The line input's two sides are each other's opposite, so next to nothing of them is here. Hearing says it
    void cancel(bool on) { cancels_ = on; }
    // Main loop, with the audio held: another source feeds it from now on. `gain`, `lane`: the old one's
    void turn(float gain, int lane);
    void ofLane(bool on) { lane_ = on; }   // with turn(): what comes in now is a lane's. Hearing says it
    bool cancels() const { return cancels_; }
    // Main loop, with the audio held. In bars: the whole bars up to the last one with sound in it, in one row. Else, or
    // when the last sound came after STOP: from 50 ms before it began until it died away. False: there is nothing.
    bool last(bool inBars, bool playing, Last& out) const;
    bool blank() const { return !heard_; }   // no sound came in since it was lent

    // Audio interrupt. `late`: samples from a bar line to its sound.
    void block(const float* x, int frames, const BarNow& now, int late);

    // In the audio interrupt, or frozen.
    const int16_t* ring() const { return ring_; }   // of samples to be taken times whole()
    float whole(uint32_t at) const {   // how loud 32767 is at that place
        for (int i = 0; i < nTurns_; ++i)
            if ((int32_t)(turn_[i].at - at) > 0) return wholeOf(turn_[i].lane);
        return lane_ ? kLaneWhole : 1.0f;
    }
    float sane() const { return lane_ ? 4.0f * kLaneWhole : 4.0f; }   // no sample that comes in is that much
    uint32_t size() const { return size_; }
    uint32_t rate() const { return rate_; }
    uint32_t end() const { return end_; }   // the place of the next sample
    uint32_t held() const { return end_ - start_ < size_ ? end_ - start_ : size_; }
    bool holds(uint32_t at) const { return end_ - at - 1 < held(); }
    uint32_t index(uint32_t at) const {   // in ring(), of a place it holds
        const uint32_t ago = end_ - at;
        return to_ >= ago ? to_ - ago : to_ + size_ - ago;
    }
    // One row of bars of one length, the oldest first. Its first may lie off the strip (holds). A rest leaves out the
    // quiet bars it went over: the lines after it have the numbers the song has now
    int lines() const { return nLines_; }
    const Line& line(int i) const { return line_[i]; }
    // The marks it still holds; 0 is the newest
    int marks() const { return nMarks_; }
    const Mark& mark(int ago) const { return mark_[(newest_ - (uint32_t)ago) % kMarks]; }
    const Mark* numbered(int number) const;   // null: gone, or never there

    // For audio::Marks, which alone writes them, after block().
    bool sounded() const { return quiet_ == 0; }   // the last block had more in it than the input's noise
    Mark& markAt(int ago) { return mark_[(newest_ - (uint32_t)ago) % kMarks]; }
    Mark& addMark(uint32_t at);

   private:
    float gateTo(float peak, int frames) const;
    void put(float x);
    void noteLine();
    void dropTurn(int i = 0);
    float leastSound() const;
    void judge(float peak, int frames);
    void back(uint32_t frames);
    void keepWithin();

    int16_t *own_ = nullptr, *ring_ = nullptr;
    uint32_t size_ = 0, rate_ = 44100;
    // the count goes round a minute after power on, so whoever minds that shows it soon
    uint32_t to_ = 0, end_ = 0u - 60u * 44100u, start_ = end_;
    volatile bool frozen_ = false;
    Line line_[kLines] = {};
    Mark mark_[kMarks] = {};
    uint32_t newest_ = 0;
    int nMarks_ = 0;
    uint8_t number_ = 0;
    Turn turn_[kTurns] = {};
    int nTurns_ = 0;
    int nLines_ = 0, bar_ = 0, due_ = -1;
    bool playing_ = false, barLoud_ = false;
    volatile bool lane_ = false, heard_ = false, stays_ = false, gated_ = false, cancels_ = false;
    // the last sound with a second of silence before it
    uint32_t soundFrom_ = 0, soundTo_ = 0, hush_ = 0;
    bool fromStop_ = false;
    // the input's own noise: its quietest moment in the last 15 to 30 seconds
    float most_ = 0.0f, low_ = 1.0f, lowBefore_ = 1.0f;
    float open_ = 1.0f;   // the gate's gain
    uint32_t mostFor_ = 0, lowFor_ = 0;
    uint32_t quiet_ = 0;   // samples since the last sound
};

}   // namespace audio
