#pragma once
// What the MOD page remembers of the lane on show (W100): each mover's last second and a half, which its streamer hangs out, what each step of the bar
// got, which the lamps hang at, and how far its balloon is up. Filled on the panel's tick, only while the page is up.
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "core/Capacity.h"
#include "core/capacity/Movers.h"

namespace app {

class MoverTrail {
   public:
    static constexpr int kRows = 48;              // count-ok: a power of two over the streamer's 40 rows
    static constexpr uint32_t kRowMs = 33;        // count-ok: a picture a row
    static constexpr float kUpMs = 1250.0f;       // from the ice into the air
    static constexpr float kFull = 127.0f;
    static constexpr uint32_t kWaveMs = 1050;     // the flag's own time, once to and fro
    static constexpr float kWaveEase = 31.6f;     // count-ok: a cycle of a second waves it at that pace; four times as fast, twice (every RATE then shows, and none is a flicker)

    // `now4`: what each gives out, -1..1; `flies`: a bit a mover at work. `step`: the bar's step sounding, -1 stopped; `struck`: the lane was hit in it
    // `cycleMs`: how long the picked mover takes to come round, which its flag waves by
    void tick(uint32_t now, int lane, const float* now4, uint8_t flies, int step, bool struck, float cycleMs) {
        const uint32_t gone = now - ms_;
        const bool other = lane != lane_ || gone > 500;   // count-ok: ms; another lane, or the page was away
        lane_ = (int8_t)lane;
        if (other) { memset(steps_, 0, sizeof steps_); struck_ = 0; wave_ = (float)(now % kWaveMs); }
        else if ((wave_ += (float)(now - upMs_) * kWaveEase / sqrtf(cycleMs)) >= (float)kWaveMs) wave_ = fmodf(wave_, (float)kWaveMs);
        for (int i = 0; i < cap::kMovers; ++i) {
            const float to = flies >> i & 1 ? 1.0f : 0.0f, by = (float)(now - upMs_) / kUpMs;
            up_[i] = other ? to : up_[i] < to ? (up_[i] + by < to ? up_[i] + by : to) : (up_[i] - by > to ? up_[i] - by : to);
            const int8_t v = (int8_t)(now4[i] * kFull);
            if (other) memset(at_[i], v, kRows);
            if (step >= 0) steps_[i][step % cap::kStepsPerBar] = v;
        }
        upMs_ = now;
        if (step >= 0) struck_ = (uint16_t)(struck ? struck_ | 1u << step % cap::kStepsPerBar : step != step_ ? struck_ & ~(1u << step % cap::kStepsPerBar) : struck_);
        step_ = step;
        if (step < 0 && !other) { ms_ = now; return; }   // stopped: the streamer hangs as it was
        if (!other && gone < kRowMs) return;
        for (uint32_t n = other ? 1 : gone / kRowMs; n; --n) {
            head_ = (uint8_t)((head_ + 1) % kRows);
            for (int i = 0; i < cap::kMovers; ++i) at_[i][head_] = (int8_t)(now4[i] * kFull);
        }
        ms_ = other ? now : now - gone % kRowMs;
    }
    float at(int mover, int rows) const { return (float)at_[mover][(head_ + kRows - (rows < kRows ? rows : kRows - 1)) % kRows] / kFull; }   // `rows` rows ago
    float part(uint32_t now) const { const uint32_t g = now - ms_; return g < kRowMs ? (float)g / (float)kRowMs : 1.0f; }   // how far the newest row has come
    float step(int mover, int s) const { return (float)steps_[mover][s] / kFull; }
    uint32_t wave() const { return (uint32_t)wave_; }   // where its flag is, 0..kWaveMs: carried on, so that a turn of RATE is no jump
    uint16_t struck() const { return struck_; }
    float up(int mover) const { return up_[mover]; }
    bool still(uint8_t flies) const { for (int i = 0; i < cap::kMovers; ++i) if (up_[i] != (flies >> i & 1 ? 1.0f : 0.0f)) return false; return true; }

   private:
    int8_t at_[cap::kMovers][kRows] = {}, steps_[cap::kMovers][cap::kStepsPerBar] = {};
    float up_[cap::kMovers] = {}, wave_ = 0.0f;
    uint32_t ms_ = 0, upMs_ = 0;
    int step_ = -1;
    uint16_t struck_ = 0;
    uint8_t head_ = 0;
    int8_t lane_ = -1;
};

}  // namespace app
