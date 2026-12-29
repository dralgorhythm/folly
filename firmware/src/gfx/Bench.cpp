#include "gfx/Bench.h"

#include <math.h>
#include <string.h>

#include "audio/Strip.h"

namespace gfx {

void Bench::hear(const audio::Strip* s) {
    nFresh_ = 0;
    if (!s) return;
    end_ = s->end();
    const int all = s->marks();
    for (int i = 0; i < all && nFresh_ < kMost; ++i) {
        const audio::Strip::Mark& m = s->mark(i);
        if (m.number == told_) {
            if (!i) newestLoud_ = m.loud;
            break;
        }
        if (m.band == audio::Strip::Unknown) continue;   // in the next picture
        fresh_[nFresh_++] = {end_ - m.at, m.loud, m.number, m.band};
    }
}

void Bench::add(float ago, float loud, int number, int band, float at) {
    if (n_ == kMost) memmove(thing_, thing_ + 1, (size_t)--n_ * sizeof *thing_);
    at -= floorf(at / (float)kPlaces) * (float)kPlaces;
    const float on = floorf(at + 0.5f);
    if (fabsf(at - on) < 0.3f) at = on < (float)kPlaces ? on : 0.0f;
    thing_[n_++] = {at, ago, ago, loud, 0.0f, 0.0f, (uint8_t)number, (uint8_t)band, 0};
}

void Bench::look(const audio::Strip* s, uint32_t ms, float stepMs, bool playing, float step) {
    constexpr float kPlaysOutMs = 2500.0f, kNoise = 0.004f, kHeld = 0.35f;
    constexpr uint32_t kLongest = 11025, kEvery = 8;   // samples: read at a time, and of those
    if (replays_) n_ = 0, replays_ = rings_ = false;
    const float dt = begun_ ? fminf((float)(ms - was_), 4000.0f) : 0.0f, gone = dt / stepMs;
    was_ = ms;
    const float before = step_;
    if (playing) step_ = step;
    else if (goes_) step_ = fmodf(step_ + gone, (float)kPlaces);
    float moved = step_ - before;
    if (moved < 0.0f) moved += (float)kPlaces;
    if (!goes_ || moved > (float)kPlaces / 2) moved = begun_ && goes_ ? fminf(gone, (float)kPlaces) : 0.0f;

    float peak = 0.0f;
    if (s) {
        uint32_t n = end_ - seen_;   // it rests by going back
        if (!begun_ || n > kLongest) n = 1024;
        if (n > s->held()) n = s->held();
        for (uint32_t back = n; back > 0; back = back > kEvery ? back - kEvery : 0) {
            if (!s->holds(end_ - back)) continue;
            const float x = fabsf((float)s->ring()[s->index(end_ - back)]) * (1.0f / 32768.0f);
            if (x > peak) peak = x;
        }
        seen_ = end_;
    }
    const float fall = dt * (1.0f / 300.0f) * fmaxf(0.25f, level_);
    level_ = fmaxf(peak > kNoise ? peak : 0.0f, level_ > fall ? level_ - fall : 0.0f);

    for (int i = 0; i < n_; ++i) thing_[i].ago += gone, thing_[i].passed += moved;
    if (n_ && thing_[n_ - 1].number == told_) {
        Thing& t = thing_[n_ - 1];
        t.loud = newestLoud_;
        rings_ = rings_ && !nFresh_ && peak > kHeld * t.loud && t.ago < (float)kPlaces;
        if (rings_) t.lasts = t.ago;
    }
    for (int i = nFresh_ - 1; i >= 0 && s; --i) {
        const Fresh& f = fresh_[i];
        const float ago = (float)f.back * 1000.0f / ((float)s->rate() * stepMs);
        told_ = f.number;
        add(ago, f.loud, f.number, f.band, step_ - ago);
        if (ago * stepMs < quietMs_) quietMs_ = ago * stepMs;
        newestLoud_ = f.loud, rings_ = true;
    }
    if (nFresh_ || peak > kNoise) quietMs_ = fminf(quietMs_, 0.0f);
    else quietMs_ += dt;
    goes_ = playing || quietMs_ < kPlaysOutMs;

    // what a bar has gone over, but for the last of each kind
    int newest[kBands] = {-1, -1, -1}, kept = 0;
    float most[kBands] = {0.1f, 0.1f, 0.1f};
    for (int i = 0; i < n_; ++i) newest[thing_[i].band] = i;
    for (int i = 0; i < n_; ++i) {
        Thing& t = thing_[i];
        const float over = newest[t.band] == i ? -1.0f : t.passed - (float)kPlaces;
        if (over >= -0.4f && over >= t.lasts - 1.0f) continue;
        t.eaten = fmaxf(over, 0.0f);
        most[thing_[i].band] = fmaxf(most[thing_[i].band], thing_[i].loud);
        thing_[kept++] = thing_[i];
    }
    n_ = kept;
    for (int i = 0; i < n_; ++i) {
        const float part = thing_[i].loud / most[thing_[i].band];
        thing_[i].size = part > 0.7f ? 2 : part > 0.35f ? 1 : 0;
    }

    const int half = (int)(step_ * 2.0f) % kHalves;
    if (goes_ && half != atHalf_) half_[half] = 0.0f, atHalf_ = half;
    if (goes_ && peak > half_[half]) half_[half] = peak;
    begun_ = true;
}

void Bench::replay(const Shelf::Bar& bar, uint32_t ms, float stepMs, float step) {
    const float gone = begun_ && replays_ ? fminf((float)(ms - was_), 4000.0f) / stepMs : 0.0f;
    was_ = ms;
    replays_ = begun_ = true;
    goes_ = step >= 0.0f;
    if (goes_) step_ = step;
    level_ = 0.0f;
    const int had = n_;
    n_ = bar.n;
    for (int i = 0; i < n_; ++i) {
        const Shelf::Thing& t = bar.thing[i];
        const float at = (float)t.at * 0.125f, before = i < had ? thing_[i].ago : (float)kPlaces;
        float ago = goes_ ? step_ - at : before + gone;
        if (ago < 0.0f) ago += (float)kPlaces;
        thing_[i] = {at,   ago, ago,    0.5f,  goes_ && step_ > at ? fminf((float)t.lasts, ago) : (float)t.lasts,
                     0.0f, 0,   t.band, t.size};
    }
    for (float& h : half_) h = 0.5f;
    quietMs_ = 1e6f;
}

int Bench::last(int band, int ago) const {
    for (int i = n_ - 1; i >= 0; --i)
        if (thing_[i].ago >= 0.5f && (band < 0 || thing_[i].band == band) && ago-- == 0) return i;
    return -1;
}

}   // namespace gfx
