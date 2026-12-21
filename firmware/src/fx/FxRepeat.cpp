#include "fx/FxRepeat.h"

#include <math.h>

namespace fx {

namespace {
constexpr int kDead = 10;    // the knob's rest at the centre, as COLOUR's FILTER (engines/Colour.cpp)
constexpr int kFull = 1000;  // the knob's end
constexpr int kBpmLo = 40, kBpmHi = 240;   // lim::kBpm (app/Model.h; fx does not include app)

// one multiply, a clamp (VMINNM/VMAXNM) and a truncating convert: lrintf is a library call on the M7 and tripled the recording's cost; the
// truncation's error is under one step (-78 dB at kStore)
inline int16_t store(float x) { return (int16_t)(int)fminf(fmaxf(x * FxRepeat::kStore, -32767.0f), 32767.0f); }
}  // namespace

void FxRepeat::prepare(float sampleRate) {
    sr_ = sampleRate;
    size_ = (int)(sr_ * kMaxSec) + 2 * kFade + 1;   // a whole slice plus its lead-in, never written over while it plays
    ring_.assign((size_t)size_ * 2, 0);
    reset();
}

void FxRepeat::reset() {
    for (auto& v : ring_) v = 0;
    w_ = 0;
    stop_ = OFF;
    xf_ = 0;
    p_ = 0;
    len_ = 0;
}

bool FxRepeat::tripletOf(int amount) { return amount < -kDead; }

int FxRepeat::stopOf(int amount) {
    if (amount < 0) amount = -amount;
    if (amount <= kDead) return OFF;
    const int s = QUARTER + (amount - kDead - 1) * (STOPS - QUARTER) / (kFull - kDead);
    return s >= STOPS ? STOPS - 1 : s;
}

void FxRepeat::set(int amount, int bpm) {
    want_ = stopOf(amount);
    wantT_ = tripletOf(amount);
    bpm_ = bpm < kBpmLo ? kBpmLo : bpm > kBpmHi ? kBpmHi : bpm;
}

int FxRepeat::sliceFor(int stop, bool triplet) const {
    const float quarter = sr_ * 60.0f / (float)bpm_ * (triplet ? 2.0f / 3.0f : 1.0f);
    const int len = (int)(quarter / (float)(1 << (stop - QUARTER)));
    const int most = size_ - 2 * kFade - 1;
    return len > most ? most : len < 2 * kFade ? 2 * kFade : len;
}

void FxRepeat::process(float* l, float* r, int n) {
    // block rate: the knob's stop and the tempo (a seam starts a crossfade from wherever the sound is now)
    if (stop_ == OFF && want_ != OFF) {   // grab the slice that just played
        len_ = sliceFor(want_, wantT_);
        g_ = at(w_ - len_);
        p_ = 0;
        xf_ = kFade;
        oldDry_ = true;
    } else if (stop_ != OFF && want_ == OFF) {   // let go: the loop out, the mix back
        oldPos_ = at(g_ + p_);
        xf_ = kFade;
        oldDry_ = false;
    } else if (stop_ != OFF) {
        const int len = sliceFor(want_, wantT_);
        if (len != len_) {
            int held = w_ - g_;   // what was recorded from the grab point to where recording stopped
            if (held <= 0) held += size_;
            if (len > held) {   // longer than what is held after it (a roll back up, or a slower tempo): the slice that ends where it stopped
                oldPos_ = at(g_ + p_);
                g_ = at(w_ - len);
                p_ = -kFade;
                xf_ = kFade;
                oldDry_ = false;
            } else if (p_ >= len - kFade) {   // shorter, and the head is already past it: restart the slice
                oldPos_ = at(g_ + p_);
                p_ = -kFade;
                xf_ = kFade;
                oldDry_ = false;
            }
            len_ = len;
        }
    }
    stop_ = want_;
    if (stop_ == OFF && xf_ == 0) {   // not looping: record, and the mix passes untouched
        for (int i = 0; i < n; ++i) {
            ring_[(size_t)w_ * 2] = store(l[i]);
            ring_[(size_t)w_ * 2 + 1] = store(r[i]);
            if (++w_ == size_) w_ = 0;
        }
        return;
    }
    constexpr float kInv = 1.0f / kStore;
    for (int i = 0; i < n; ++i) {
        float nl = l[i], nr = r[i];
        if (stop_ == OFF) {   // releasing: the mix is recorded again from here
            ring_[(size_t)w_ * 2] = store(l[i]);
            ring_[(size_t)w_ * 2 + 1] = store(r[i]);
            if (++w_ == size_) w_ = 0;
        } else {
            if (p_ >= len_ - kFade && xf_ == 0) {   // the wrap: the old head runs on to the slice's end while the new one leads back in
                oldPos_ = at(g_ + p_);
                p_ = -kFade;
                xf_ = kFade;
                oldDry_ = false;
            }
            const size_t k = (size_t)at(g_ + p_) * 2;
            nl = (float)ring_[k] * kInv;
            nr = (float)ring_[k + 1] * kInv;
            ++p_;
        }
        if (xf_ > 0) {
            float ol = l[i], or_ = r[i];
            if (!oldDry_) {
                const size_t k = (size_t)oldPos_ * 2;
                ol = (float)ring_[k] * kInv;
                or_ = (float)ring_[k + 1] * kInv;
                oldPos_ = at(oldPos_ + 1);
            }
            const float x = (float)xf_ * (1.0f / (float)kFade);   // the old source's weight
            nl += (ol - nl) * x;
            nr += (or_ - nr) * x;
            --xf_;
        }
        l[i] = nl;
        r[i] = nr;
    }
}

}  // namespace fx
