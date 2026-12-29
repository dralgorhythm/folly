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
    static constexpr int kLines = 10;   // eight whole bars, and the one that comes in
    static constexpr uint32_t kOwn = 4096;   // frames: enough for the sound of now

    // Main loop, with the audio held, both: they empty the strip. `own`: kOwn frames, its for good.
    void init(int16_t* own, uint32_t rate);
    void lend(int16_t* ring, uint32_t frames);   // null: back to its own
    // Main loop. On: nothing more comes in, and it may be read there.
    void freeze(bool on) { frozen_ = on; }

    // Audio interrupt. `late`: samples from a bar line to its sound.
    void block(const float* x, int frames, const BarNow& now, int late);

    // In the audio interrupt, or frozen.
    const int16_t* ring() const { return ring_; }
    uint32_t size() const { return size_; }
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

   private:
    void put(float x);
    void noteLine();
    void judge(int frames);
    void back(uint32_t frames);
    void keepWithin();

    int16_t *own_ = nullptr, *ring_ = nullptr;
    uint32_t size_ = 0, rate_ = 44100;
    // the count goes round a minute after power on, so whoever minds that shows it soon
    uint32_t to_ = 0, end_ = 0u - 60u * 44100u, start_ = end_;
    volatile bool frozen_ = false;
    Line line_[kLines] = {};
    int nLines_ = 0, bar_ = 0, due_ = -1;
    bool playing_ = false, barLoud_ = false;
    // the input's own noise: its quietest moment in the last 15 to 30 seconds
    float peak_ = 0.0f, most_ = 0.0f, low_ = 1.0f, lowBefore_ = 1.0f;
    uint32_t mostFor_ = 0, lowFor_ = 0;
    uint32_t quiet_ = 0;   // samples since the last sound
};

}   // namespace audio
