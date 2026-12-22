#include "gfx/Moves.h"

namespace gfx {
namespace {
constexpr uint32_t kFreshMs = 200, kGoesOnMs = 2500;                 // a gap between two notes shorter than this is no rest
constexpr int kFull = 3072, kUp = 6, kDown = 2,      // of its pace, a millisecond: half a second to come up, one and a half to settle
              kHeard = 3000, kComes = 22, kGoes = 10;      // of `heard`: 140 ms, 300 ms
}  // namespace

void MoveClock::tick(uint32_t now, int lane, uint32_t hitAt, bool sounding) {
    const uint32_t gone = now - seen_ < 250 ? now - seen_ : 0;
    seen_ = now;
    if (sounding) soundedAt_ = now;
    if (lane != lane_) {
        lane_ = (int8_t)lane;
        for (uint32_t& h : hits_) h = 0;
        quick_.at = slow_.at = 0;
    } else if (hitAt != hits_[0]) {
        for (int i = Moves::kPast - 1; i > 0; --i) hits_[i] = hits_[i - 1];
        hits_[0] = hitAt;
        const bool fresh = now - hitAt < kFreshMs;   // (a lane just picked may have been struck long ago)
        if (fresh && (!quick_.at || now - quick_.at >= Moves::kQuickMs)) quick_ = {now, quick_.n + 1};
        if (fresh && (!slow_.at || now - slow_.at >= Moves::kSlowMs)) slow_ = {now, slow_.n + 1};
    }
    const bool on = soundedAt_ && now - soundedAt_ < kGoesOnMs;
    const int pace = pace_ + (int)gone * (on ? kUp : -kDown);
    pace_ = (int16_t)(pace < 0 ? 0 : pace > kFull ? kFull : pace);
    const int heard = heard_ + (int)gone * (sounding ? kComes : -kGoes);
    heard_ = (int16_t)(heard < 0 ? 0 : heard > kHeard ? kHeard : heard);
    part_ += gone * (uint32_t)pace_;
    runMs_ += part_ / kFull;
    part_ %= kFull;
}

Moves MoveClock::at(uint32_t now) const {
    Moves m;
    m.runMs = runMs_;
    m.running = pace_ > 0;
    m.heard = (float)heard_ / (float)kHeard;
    for (int i = 0; i < Moves::kPast; ++i) if (hits_[i]) m.past[i] = now - hits_[i];
    if (quick_.at) m.quick = {now - quick_.at, quick_.n};
    if (slow_.at) m.slow = {now - slow_.at, slow_.n};
    return m;
}

}  // namespace gfx
