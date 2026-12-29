#pragma once
#include <stdint.h>

// The line input's sound, clean, for whoever reads it. The converter runs while anybody wants it: it adds a little
// hiss, so it is off otherwise.
//
// On the board the codec's words come in some bits late: five on the one card measured, zeros above them, so that a
// quiet sample below 0 read as a sixteenth of full scale. The words show it themselves: a sample below 0 has its top
// bit set, so the zeros above every word since the input opened are the bits it is late by.
namespace audio {

class LineIn {
   public:
    enum User : uint8_t { Page = 1, Strip = 2 };   // REC's page, what is always heard; a bit each

    // Main loop. The host switches its converter to on() afterwards.
    void want(User u, bool yes) {
        if (yes && !users_) {   // off: the interrupt doesn't touch them
            history_ = history_ << 4 | (uint32_t)l_.late();
            l_ = r_ = Side();
        }
        users_ = (uint8_t)(yes ? users_ | u : users_ & ~u);
    }
    bool on() const { return users_ != 0; }
    // Main loop, the board's: the codec has settled. What came before counts for nothing, and the readers get silence
    // while the words' place is looked for.
    void opened(uint32_t overruns = 0) {
        overruns_ = overruns;
        opened_ = true;
    }

    // Audio interrupt, once a block and before its readers, while on(). `rx`: the codec's words, left then right.
    void block(const uint32_t* rx, int frames) {
        if (opened_) {
            opened_ = false;
            l_ = r_ = Side();
            hush_ = kSure + 1;
        }
        uint32_t l = 0, r = 0;
        for (int i = 0; i < frames; ++i) l |= rx[2 * i], r |= rx[2 * i + 1];
        const int lateL = l_.look(l, rx[0]), lateR = r_.look(r, rx[1]);
        for (int i = 0; i < frames; ++i) {
            left_[i] = l_.next(rx[2 * i] << lateL);
            right_[i] = r_.next(rx[2 * i + 1] << lateR);
        }
        if (hush_) {
            --hush_;
            for (int i = 0; i < frames; ++i) left_[i] = right_[i] = 0.0f;
        }
    }
    // This block's. Not to be read while off.
    const float* left() const { return left_; }
    const float* right() const { return right_; }

    static constexpr int kMost = 64;   // frames a block

    // For the diagnostics: all bits seen since it opened, a side's, and how late the left was found the eight times
    // before, a digit each, the last one lowest
    uint32_t seen(int side) const { return (side ? r_ : l_).seen; }
    int late(int side) const { return (side ? r_ : l_).late(); }
    uint32_t history() const { return history_; }
    uint32_t overruns() const { return overruns_; }   // the engine's, when it opened

   private:
    // a word has 24 bits of sound and 8 of nothing: later than that, some are gone
    static constexpr int kLatest = 8;
    // blocks (23 ms) the zeros must have stood: longer than a loud note takes to go below 0
    static constexpr int kSure = 1024 / 32;
    struct Side {
        uint32_t seen = 0;
        int zeros = 0, stood = 0;
        float in = 0.0f, out = 0.0f;
        int late() const { return stood >= kSure && zeros <= kLatest ? zeros : 0; }
        int look(uint32_t bits, uint32_t first) {
            const int was = late();
            seen |= bits;
            const int z = seen ? __builtin_clz(seen) : 32;
            stood = z != zeros ? 0 : stood < kSure ? stood + 1 : stood;
            zeros = z;
            const int now = late();
            if (now != was) in = value(first << now), out = 0.0f;   // not the thump of the wrong place
            return now;
        }
        static float value(uint32_t word) { return (float)(int32_t)word * (1.0f / 2147483648.0f); }
        float next(uint32_t word) {   // a high-pass at about 5 Hz, for the converter's DC
            const float x = value(word);
            out = x - in + 0.9993f * out;
            in = x;
            return out;
        }
    };
    float left_[kMost] = {}, right_[kMost] = {};
    Side l_, r_;
    uint32_t history_ = 0, overruns_ = 0;
    int hush_ = 0;
    volatile bool opened_ = false;
    volatile uint8_t users_ = 0;
};

}   // namespace audio
