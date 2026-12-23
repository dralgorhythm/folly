#include "fx/lane/LaneScope.h"

#include <math.h>
#include <string.h>

namespace fx {
namespace lane {

void LaneScope::ask() {
    asked_.store(true, std::memory_order_relaxed);
    if (on_.load(std::memory_order_acquire) || !ring_) return;
    memset(ring_, 0, sizeof(int16_t) * kRings * kSamples);   // (the interrupt keeps off it until on_)
    for (int i = 0; i < kRings; ++i) loud_[i] = 0.0f, gain_[i] = 1.0f, quiet_[i] = kSamples;
    left_ = 0;
    on_.store(true, std::memory_order_release);
}

bool LaneScope::running(int n) {
    if (!on_.load(std::memory_order_acquire)) return false;
    if (asked_.exchange(false, std::memory_order_relaxed)) left_ = (int)(kRest * sr_);
    else if ((left_ -= n) <= 0) { on_.store(false, std::memory_order_release); return false; }
    keep_ = 1.0f - (float)n / (kFall * sr_);
    return true;
}

void LaneScope::take(int i, const float* l, const float* r, int n) {
    // two samples to one: what lies over 11 kHz comes back, 3 dB down at the edge and less under it. The head moves by the same stretch as a rule, so a
    // stretch seldom wraps: the inner loop has no wrap in it
    const float gain = 0.25f * gain_[i];
    int at = head_;
    float peak = 0.0f;
    for (int left = n / 2; left > 0;) {
        int16_t* out = ring_[i] + at;
        const int run = left < kSamples - at ? left : kSamples - at;
        for (int k = 0; k < run; ++k, l += 2, r += 2) {
            const float v = gain * ((l[0] + r[0]) + (l[1] + r[1]));
            peak = fmaxf(peak, fabsf(v));
            out[k] = (int16_t)(32767.0f * fminf(fmaxf(v, -1.0f), 1.0f));   // (one instruction each on the M7)
        }
        left -= run;
        at = 0;
    }
    const float fell = loud_[i] * keep_;
    loud_[i] = peak > fell ? peak : fell < 1e-5f ? 0.0f : fell;
    quiet_[i] = 0;
    taken_ |= 1u << i;
}

void LaneScope::close(int n) {
    const int half = n / 2, head = head_;
    for (int i = 0; i < kRings; ++i) {
        if ((taken_ >> i) & 1u || quiet_[i] >= kSamples) continue;
        for (int k = 0; k < half; ++k) ring_[i][(head + k) & (kSamples - 1)] = 0;
        quiet_[i] = (uint16_t)(quiet_[i] + half);
        const float fell = loud_[i] * keep_;
        loud_[i] = quiet_[i] >= kSamples || fell < 1e-5f ? 0.0f : fell;
    }
    taken_ = 0;
    head_ = (head + half) & (kSamples - 1);
}

}  // namespace lane
}  // namespace fx
