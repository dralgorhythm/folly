#include "gfx/Moves.h"

#include <math.h>

namespace gfx {
namespace {
// a gap between two notes shorter than kGoesOnMs is no rest
constexpr uint32_t kFreshMs = 200, kGoesOnMs = 2500;
// of its pace, a millisecond: half a second to come up, one and a half to settle
constexpr int kFull = 3072, kUp = 6, kDown = 2, kHeard = 3000, kComes = 22, kGoes = 10;   // of `heard`: 140 ms, 300 ms
}   // namespace

// The swing is way * exp(-9 t) * cos(24 t), t in seconds, and what is seen follows it: y' = (swing - y) / 0.06 from y =
// `from`. Solved here, so that no picture rate changes it.
float tiltOf(uint32_t ms, const TurnWay& t) {
    if (ms >= 600) return 0.0f;
    constexpr float kEase = 1.0f / 0.06f, kDies = 9.0f, kTurns = 24.0f, kBelow = kEase - kDies,
                    kOf = kEase / (kBelow * kBelow + kTurns * kTurns);
    constexpr float kCos = kOf * kBelow, kSin = kOf * kTurns;
    const float s = (float)ms * 0.001f;
    return (float)t.way * expf(-kDies * s) * (kCos * cosf(kTurns * s) + kSin * sinf(kTurns * s)) +
        (t.from - (float)t.way * kCos) * expf(-kEase * s);
}

void MoveClock::tick(uint32_t now, int lane, uint32_t hitAt, bool sounding, uint8_t vel, float place) {
    const uint32_t gone = now - seen_ < 250 ? now - seen_ : 0;
    seen_ = now;
    if (sounding) soundedAt_ = now;
    if (lane != lane_) {
        lane_ = (int8_t)lane;
        for (uint32_t& h : hits_) h = 0;
        quick_.at = slow_.at = 0;
        vel_ = kFullVel;
        landed_ = place_ = 0.0f;
    } else if (hitAt != hits_[0]) {
        for (int i = Moves::kPast - 1; i > 0; --i) hits_[i] = hits_[i - 1];
        hits_[0] = hitAt;
        vel_ = vel;
        landed_ = place;
        way_ = (int8_t)-way_;
        const bool fresh = now - hitAt < kFreshMs;   // a lane just picked may have been struck long ago
        if (fresh && (!quick_.at || now - quick_.at >= Moves::kQuickMs)) quick_ = {now, quick_.n + 1};
        if (fresh && (!slow_.at || now - slow_.at >= Moves::kSlowMs)) slow_ = {now, slow_.n + 1};
    }
    const bool on = soundedAt_ && now - soundedAt_ < kGoesOnMs;
    const int pace = pace_ + (int)gone * (on ? kUp : -kDown);
    pace_ = (int16_t)(pace < 0 ? 0 : pace > kFull ? kFull : pace);
    const int heard = heard_ + (int)gone * (sounding ? kComes : -kGoes);
    heard_ = (int16_t)(heard < 0 ? 0 : heard > kHeard ? kHeard : heard);
    constexpr float kLands = 30.0f;   // ms
    // ms: a stroke turns round over three or four pictures, and has half of its way behind it after kStroke. Then it
    // slows, down to kLeast a ms
    constexpr float kEases = 50.0f, kStroke = 220.0f, kLeast = 0.00038f;
    const float ms = (float)gone;
    place_ += (landed_ - place_) * ms / (ms + kLands);
    const float room = speed_ > 0.0f ? 1.0f - stroke_ : 1.0f + stroke_,
                slowing = room / (kStroke + (float)(now - hits_[0]));
    speed_ += ((float)(way_ * heard_) / (float)kHeard - speed_) * ms / (ms + kEases);
    stroke_ += speed_ * ms * (slowing > kLeast ? slowing : kLeast);
    // a note longer than the bow: it turns by itself
    if (stroke_ * (float)way_ >= 1.0f) {
        stroke_ = (float)way_;
        way_ = (int8_t)-way_;
    }
    part_ += gone * (uint32_t)pace_;
    runMs_ += part_ / kFull;
    part_ %= kFull;
}

Moves MoveClock::at(uint32_t now) const {
    Moves m;
    m.runMs = runMs_;
    m.running = pace_ > 0;
    m.heard = (float)heard_ / (float)kHeard;
    m.stroke = stroke_;
    m.place = place_;
    m.force = (float)vel_ / (float)kFullVel;
    for (int i = 0; i < Moves::kPast; ++i)
        if (hits_[i]) m.past[i] = now - hits_[i];
    if (quick_.at) m.quick = {now - quick_.at, quick_.n};
    if (slow_.at) m.slow = {now - slow_.at, slow_.n};
    return m;
}

}   // namespace gfx
