#include "audio/Recorder.h"

#include <math.h>
#include <string.h>

#include <atomic>

#include "audio/TurnRound.h"

namespace audio {

static constexpr int kAboveFor = 8;   // samples over the threshold: one tick of noise is not a sound
static constexpr float kCutKeep = 0.97f;   // a cut in the looping take is gone in 3 ms

void Recorder::start(int16_t* buffer, uint32_t capacity, const Config& c) {
    buffer_ = buffer;
    capacity_ = capacity;
    used_ = 0;
    c_ = c;
    source_ = c.source;
    whole_ = c.source == Lane && !(c.gain > 0.0f) ? Strip::kLaneWhole : 1.0f;
    preAt_ = 0;
    preFull_ = false;
    env_ = 0.0f;
    above_ = 0;
    quiet_ = 0;
    clipped_ = false;
    decay_ = expf(-1.0f / (0.02f * (float)c.rate));
    quietNeed_ = c.bars ? 0 : (uint32_t)(c.stopSeconds * (float)c.rate);
    due_ = -1;
    top_ = playAt_ = turned_ = 0;
    turning_ = false;
    out_ = jump_ = 0.0f;
    cut_ = waits_ = false;
    kept_ = Kept();
    from_ = 0;
    state_ = c.autoCapture || c.bars ? Armed : Capturing;
}

void Recorder::begin(uint32_t capacity, const Config& c, const Kept& k) {
    start(k.at, capacity, c);
    kept_ = k;
    c_.bars = (uint8_t)k.bars;
    if (k.bars) window(0, k.bars);
    else used_ = k.line[1] - k.line[0];
    playAt_ = used_;
    waits_ = k.bars != 0;
    state_ = Done;
}

void Recorder::window(int from, int bars) {
    const uint32_t* const was = &kept_.line[from_];
    const uint32_t* const now = &kept_.line[from];
    int bar = 0;   // of the old ones, the one that sounds
    while (bar + 1 < c_.bars && was[bar + 1] - was[0] <= playAt_) ++bar;
    const uint32_t into = playAt_ - (was[bar] - was[0]);
    from_ = from;
    c_.bars = (uint8_t)bars;
    firstBar_ = kept_.firstBar + from;
    buffer_ = kept_.at + now[0];
    used_ = now[bars] - now[0];
    top_ = 0;
    for (int i = 1; i < bars; ++i)
        if ((firstBar_ + i) % bars == 0) top_ = now[i] - now[0];
    if (waits_) playAt_ = used_;
    else {
        const int b = ((songBar_ - firstBar_) % bars + bars) % bars;
        const uint32_t at = now[b] - now[0] + into;
        playAt_ = at < used_ ? at : used_;
        cut_ = true;
    }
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

// What a take that holds a lane can be raised by, up to what a lane was lowered by
float Recorder::room() const {
    if (whole_ <= 1.0f && !(c_.gain > 0.0f)) return 1.0f;
    int top = 1;
    for (uint32_t i = 0; i < used_; ++i) {
        const int v = buffer_[i] < 0 ? -buffer_[i] : buffer_[i];
        if (v > top) top = v;
    }
    const float by = 32767.0f / (float)top;
    return by > Strip::kLaneWhole ? Strip::kLaneWhole : by > 1.0f ? by : 1.0f;
}

void Recorder::fromTheTop(int16_t* base) {
    if (state_ != Done) return;
    const float by = room();
    const bool turns = c_.bars && top_ && top_ < used_;
    if (!turns && buffer_ == base && by == 1.0f) return;
    turning_ = c_.bars != 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    if (buffer_ != base) memmove(base, buffer_, used_ * sizeof *base);
    buffer_ = base;
    if (by > 1.0f) {
        for (uint32_t i = 0; i < used_; ++i) base[i] = (int16_t)((float)base[i] * by);
        if (c_.gain > 0.0f) c_.gain /= by;
        whole_ /= by;
    }
    if (kept_.bars) {   // its window is all there is now, from the bar where the loop comes round
        const Kept was = kept_;
        const uint32_t* const line = &was.line[from_];
        const int n = c_.bars;
        int t = 0;
        while (turns && line[t] - line[0] != top_) ++t;
        for (int i = 0; i <= n; ++i)
            kept_.line[i] = i <= n - t ? line[i + t] - line[t] : line[n] - line[t] + line[i + t - n] - line[0];
        kept_.at = base;
        kept_.bars = n;
        kept_.firstBar = 0;
        from_ = 0;
    }
    if (!turns) {
        std::atomic_signal_fence(std::memory_order_seq_cst);
        turned_ = c_.bars ? used_ : 0;   // once round: it goes on from the same place
        return;
    }
    int16_t* const end = buffer_ + used_;
    // smooth the step where its end and beginning now meet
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
    const float fits = c_.source == Lane ? x * (1.0f / Strip::kLaneWhole) : x;
    const int16_t v = (int16_t)(fits >= 1.0f ? 32767 : fits <= -1.0f ? -32768 : (int32_t)(fits * 32767.0f));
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
        // what led up to the sound, oldest first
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
        if (!now.playing) due_ = -1;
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

// A take that was there already comes in. Where in the block; -1: not yet
int Recorder::comeIn(const BarNow& now) {
    if (!now.playing || now.at < 0 || (turning_ && !turned_)) return -1;
    if (turned_) {
        firstBar_ = 0;
        turned_ = 0;
        turning_ = false;
    }
    const int n = c_.bars, bar = ((now.bar - firstBar_) % n + n) % n;
    playAt_ = kept_.line[from_ + bar] - kept_.line[from_];
    waits_ = false;
    cut_ = true;
    return now.at;
}

// Plays the take round and round from the line where it began
void Recorder::goRound(float* left, float* right, int from, int frames, const BarNow& now, float gain) {
    if (turned_) {   // fromTheTop() turned it: go on from the same place
        if (playAt_ < used_ || now.playing) playAt_ = playAt_ < turned_ ? playAt_ + used_ - turned_ : playAt_ - turned_;
        firstBar_ = 0;
        turned_ = 0;
        turning_ = false;
        cut_ = true;
    }
    const bool instead = c_.source == Output && now.playing, aside = turning_;
    const int line = now.playing && now.at >= from && (now.bar - firstBar_) % c_.bars == 0 ? now.at : -1;
    gain *= 1.0f / 32767.0f;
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
            : at < used_      ? (float)buffer_[at] * gain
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

void Recorder::inMix(float* left, float* right, int frames, const BarNow& now, float gain, float main) {
    if (c_.source != Lane || state_ != Done || !c_.bars) return;
    if (now.at >= 0) songBar_ = now.bar;
    if (c_.gain > 0.0f) gain = main > 1e-3f ? c_.gain / main : 0.0f;
    else gain *= whole_;
    const int round = waits_ ? comeIn(now) : 0;
    if (round >= 0) goRound(left, right, round, frames, now, gain);
}

void Recorder::block(const LineIn& in, float* left, float* right, int frames, const BarNow& now, const float* lane) {
    if (!listening_ && state_ == Idle) return;
    if (c_.bars) follow(now);
    const bool there = c_.source != Lane;   // else inMix() has played it
    int round = there && state_ == Done && c_.bars ? 0 : -1;
    const bool line = source_ == Line, silent = line ? !in.on() : source_ == Lane && !lane;
    const float mon = line && !silent ? monitor_ : 0.0f;
    const float *const inL = line ? in.left()
        : source_ == Lane         ? lane
                                  : left,
                       *const inR = line ? in.right()
        : source_ == Lane                ? lane
                                         : right;
    const bool taking = state_ == Armed || state_ == Capturing;
    const uint8_t channel = c_.channel;
    const float whole = Strip::wholeOf(source_ == Lane ? 0 : -1), full = 0.999f * whole, sane = 4.0f * whole;
    float pk = peak_;
    for (int i = 0; i < frames; ++i) {
        const float l = silent ? 0.0f : inL[i], r = silent ? 0.0f : inR[i];
        if (mon > 0.0f) {
            left[i] += l * mon;
            right[i] += r * mon;
        }
        float x = channel == Left ? l : channel == Right ? r : (l + r) * 0.5f;
        if (!(x > -sane && x < sane)) x = 0.0f;   // no sane number
        const float m = fabsf(x) * (1.0f / whole);
        if (m > pk) pk = m;
        // each side: L+R of one loud side would read half
        if ((fabsf(l) >= full || fabsf(r) >= full) && state_ != Idle) clipped_ = true;
        if (taking && due_ >= 0 && due_-- == 0) {
            if (state_ == Armed) state_ = Capturing;
            else if (state_ == Capturing) {
                state_ = Done;
                playAt_ = c_.late + (there ? 0 : (uint32_t)(frames - i));
                if (there) round = i;
            }
        }
        if (taking && (!c_.bars || state_ != Armed)) take(x);
    }
    peak_ = pk;
    if (now.at >= 0) songBar_ = now.bar;
    if (waits_ && round >= 0) round = comeIn(now);
    if (round >= 0) goRound(left, right, round, frames, now, c_.gain > 0.0f ? c_.gain : 1.0f);
}

}   // namespace audio
