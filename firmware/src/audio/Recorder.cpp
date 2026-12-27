#include "audio/Recorder.h"

#include <math.h>

#include <atomic>

namespace audio {

static constexpr int kAboveFor = 8;   // samples over the threshold: one tick of noise is not a sound
static constexpr float kCutKeep = 0.97f;   // a cut in the looping take is gone in 3 ms
static constexpr float kFullScale = 1.0f / 2147483648.0f;

void Recorder::start(int16_t* buffer, uint32_t capacity, const Config& c) {
    buffer_ = buffer;
    capacity_ = capacity;
    used_ = 0;
    c_ = c;
    source_ = c.source;
    preAt_ = 0;
    preFull_ = false;
    env_ = 0.0f;
    above_ = 0;
    quiet_ = 0;
    clipped_ = false;
    decay_ = expf(-1.0f / (0.02f * (float)c.rate));   // the level falls in 20 ms
    quietNeed_ = c.bars ? 0 : (uint32_t)(c.stopSeconds * (float)c.rate);
    due_ = -1;
    top_ = playAt_ = turned_ = 0;
    turning_ = false;
    out_ = jump_ = 0.0f;
    cut_ = false;
    state_ = c.autoCapture || c.bars ? Armed : Capturing;
}

void Recorder::stop() {
    if (state_ == Armed) state_ = Idle;
    else if (state_ == Capturing) {
        c_.bars = 0;
        state_ = Done;
    }
}

void Recorder::clear() {
    state_ = Idle;
    used_ = 0;
}

static void turnRound(int16_t* a, int16_t* b) {
    while (a < b) {
        const int16_t v = *a;
        *a++ = *--b;
        *b = v;
    }
}

void Recorder::fromTheTop() {
    if (state_ != Done || !c_.bars || !top_ || top_ >= used_) return;
    turning_ = true;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    int16_t* const end = buffer_ + used_;
    // its end and beginning now meet inside it: smooth the step, as goRound does
    const float step = (float)end[-1] - buffer_[0];
    turnRound(buffer_, buffer_ + top_);
    turnRound(buffer_ + top_, end);
    turnRound(buffer_, end);
    int16_t* at = end - top_;
    for (float left = step; at < end && fabsf(left) >= 1.0f; left *= kCutKeep, ++at) {
        const float v = *at + left;
        *at = (int16_t)(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
    }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    turned_ = top_;
    top_ = 0;
}

inline void Recorder::take(float x) {
    const float mag = fabsf(x);
    env_ = mag > env_ ? mag : env_ * decay_;
    const int16_t v = (int16_t)(x >= 1.0f ? 32767 : x <= -1.0f ? -32768 : (int32_t)(x * 32767.0f));
    if (state_ == Armed) {
        above_ = mag >= c_.threshold ? above_ + 1 : (above_ > 0 ? above_ - 1 : 0);
        if (above_ < kAboveFor) {
            pre_[preAt_] = v;
            if (++preAt_ >= kPreRoll) {
                preAt_ = 0;
                preFull_ = true;
            }
            return;
        }
        // what led up to the sound first, oldest first
        const uint32_t n = preFull_ ? kPreRoll : preAt_;
        uint32_t at = preFull_ ? preAt_ : 0, out = 0;
        for (uint32_t i = 0; i < n && out < capacity_; ++i) {
            buffer_[out++] = pre_[at];
            if (++at >= kPreRoll) at = 0;
        }
        used_ = out;
        quiet_ = 0;
        state_ = Capturing;
    }
    if (state_ != Capturing) return;
    if (used_ >= capacity_) {
        c_.bars = 0;
        state_ = Done;
        return;
    }
    buffer_[used_] = v;
    used_ = used_ + 1;
    if (quietNeed_) {
        quiet_ = env_ < c_.threshold * 0.5f ? quiet_ + 1 : 0;
        // leave the silence out, all but 20 ms
        if (quiet_ >= quietNeed_) {
            used_ = used_ - quiet_ + (uint32_t)(0.02f * (float)c_.rate);
            state_ = Done;
        }
    }
}

void Recorder::follow(const BarNow& now) {
    if (state_ == Armed) {
        if (!now.playing) due_ = -1;   // STOP: wait for the next PLAY
        else if (now.at >= 0) {
            due_ = now.at + c_.late;
            firstBar_ = lastBar_ = now.bar;
        }
    } else if (state_ == Capturing) {
        // STOP, or the song went elsewhere: keep what there is, in no bars
        const bool lost = !now.playing || (now.at >= 0 && now.bar != lastBar_ + 1);
        if (lost) {
            c_.bars = 0;
            state_ = Done;
            return;
        }
        if (now.at < 0) return;
        lastBar_ = now.bar;
        if (now.bar == firstBar_ + c_.bars) due_ = now.at + c_.late;
        else if (now.bar % c_.bars == 0) top_ = used_ + (uint32_t)(now.at + c_.late);
    }
}

// Plays the take round and round from the line where it began
void Recorder::goRound(float* left, float* right, int from, int frames, const BarNow& now) {
    if (turned_) {   // fromTheTop() turned it: go on from the same place
        if (playAt_ < used_ || now.playing) playAt_ = playAt_ < turned_ ? playAt_ + used_ - turned_ : playAt_ - turned_;
        firstBar_ = 0;
        turned_ = 0;
        turning_ = false;
        cut_ = true;
    }
    const bool instead = c_.source == Output && now.playing, aside = turning_;
    const int line = now.playing && now.at >= from && (now.bar - firstBar_) % c_.bars == 0 ? now.at : -1;
    uint32_t at = playAt_;
    if (!now.playing && at < used_) {
        at = used_;
        cut_ = true;
    }
    for (int i = from; i < frames; ++i) {
        if (i == line && at) {
            at = 0;
            cut_ = true;
        }
        const float v = aside ? (instead ? (left[i] + right[i]) * 0.5f : 0.0f)
            : at < used_      ? (float)buffer_[at] * (1.0f / 32767.0f)
                              : 0.0f;
        if (cut_ || (aside && !aside_)) {
            jump_ = out_ - v;
            cut_ = false;
            aside_ = aside;
        }
        if (at < used_ && ++at == used_) cut_ = true;
        out_ = v + jump_;
        jump_ *= kCutKeep;
        if (instead) left[i] = right[i] = out_;
        else {
            left[i] += out_;
            right[i] += out_;
        }
    }
    playAt_ = at;
}

void Recorder::block(const uint32_t* rx, float* left, float* right, int frames, const BarNow& now) {
    if (!listening_ && state_ == Idle) return;
    if (c_.bars) follow(now);
    int round = state_ == Done && c_.bars ? 0 : -1;   // the frame from which the take goes round
    const bool line = source_ == Line;
    const float mon = line ? monitor_ : 0.0f;
    const bool taking = state_ == Armed || state_ == Capturing;
    const uint8_t channel = c_.channel;
    float pk = peak_;
    for (int i = 0; i < frames; ++i) {
        float l, r;
        if (line) {
            // the ADC has a little DC: a high-pass at about 5 Hz
            const float a = (float)(int32_t)rx[2 * i] * kFullScale, b = (float)(int32_t)rx[2 * i + 1] * kFullScale;
            l = a - dcInL_ + 0.9993f * dcOutL_;
            dcInL_ = a;
            dcOutL_ = l;
            r = b - dcInR_ + 0.9993f * dcOutR_;
            dcInR_ = b;
            dcOutR_ = r;
            if (mon > 0.0f) {
                left[i] += l * mon;
                right[i] += r * mon;
            }
        } else {
            l = left[i];
            r = right[i];
        }
        float x = channel == Left ? l : channel == Right ? r : (l + r) * 0.5f;
        if (!(x > -4.0f && x < 4.0f)) x = 0.0f;   // not a sane number (the output path can hand one over)
        const float m = fabsf(x);
        if (m > pk) pk = m;
        // each side: L+R of one loud side would read half
        if ((fabsf(l) >= 0.999f || fabsf(r) >= 0.999f) && state_ != Idle) clipped_ = true;
        if (taking && due_ >= 0 && due_-- == 0) {
            if (state_ == Armed) state_ = Capturing;
            else if (state_ == Capturing) {
                state_ = Done;
                playAt_ = c_.late;
                round = i;
            }
        }
        if (taking && (!c_.bars || state_ != Armed)) take(x);
    }
    peak_ = pk;
    if (round >= 0) goRound(left, right, round, frames, now);
}

}   // namespace audio
