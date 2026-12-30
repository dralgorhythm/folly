#include "gfx/Bench.h"

#include <math.h>
#include <string.h>

#include "audio/Strip.h"

namespace gfx {

void Bench::hear(const audio::Strip* s) {
    nFresh_ = 0;
    cancels_ = s && s->cancels();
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
    thing_[n_++] = {at, ago, ago, loud, 0.0f, (uint8_t)number, (uint8_t)band};
}

// The `n` samples up to the end_ go on the cake up to step_, the bar line between them too.
float Bench::pipe(const audio::Strip* s, uint32_t n, float before, float stepMs) {
    const float to = step_ * (float)Icing::kStep, colMs = stepMs * (1.0f / (float)Icing::kStep),
                wide = colMs * 0.001f * (float)s->rate(), from = to - (float)n / wide;   // samples a column
    int col = (int)(before * (float)Icing::kStep) + 1;
    if (step_ < before) {   // a bar of silence leaves the one before where it lies
        if (icing(0).most()) now_ ^= 1;
        memset(&bar_[now_], 0, sizeof bar_[now_]);
        lineMs_ = 0.0f;
        col -= Icing::kCols;
    }
    const int last = (int)to < Icing::kCols ? (int)to : Icing::kCols - 1, first = (int)floorf(from);
    for (; col <= last; ++col)
        if (col >= 0)
            bar_[now_].h[col] = goes_ && col < first ? Icing::of(held_.peak) : 0;   // the clocks are a little apart
    float most = 0.0f;
    for (int c = first; c <= last; ++c) {
        const float a = ((float)c - from) * wide, b = a + wide;
        const uint32_t i0 = a > 0.0f ? (uint32_t)a : 0, i1 = b < (float)n && c < last ? (uint32_t)b : n;
        int top = 0;
        float whole = 1.0f;
        if (i0 < i1 && s->holds(end_ - n + i0)) {
            uint32_t at = s->index(end_ - n + i0);
            whole = s->whole(end_ - n + i0);
            const int16_t* const ring = s->ring();
            for (uint32_t k = i0; k < i1; ++k) {
                const int x = ring[at] < 0 ? -ring[at] : ring[at];
                if (x > top) top = x;
                if (++at == s->size()) at = 0;
            }
        }
        const float full = (float)top * (1.0f / 32768.0f), peak = full * whole;
        if (peak > most) most = peak;
        const uint8_t v =
            full > Icing::kTooLoudPeak ? Icing::kTooLoud : Icing::of(fminf(held_.take(peak, colMs), 0.84f));
        if (!goes_ || c < -Icing::kCols) continue;
        Icing& bar = bar_[c < 0 ? now_ ^ 1 : now_];
        // what begins a hair before the line belongs to it
        const bool early = c < 0 && c >= -3 && v > bar.h[Icing::kCols - 4] + 24;
        uint8_t& h = early ? bar_[now_].h[0] : bar.h[c < 0 ? c + Icing::kCols : c];
        if (v > h) h = v;
        if (((c >= 0 && bar.begins(c)) || early) && hitMs_ > 3.0f * colMs) hitMs_ = 0.0f;
    }
    return most;
}

void Bench::look(const audio::Strip* s, uint32_t ms, float stepMs, bool playing, float step) {
    constexpr float kPlaysOutMs = 2500.0f, kNoise = 0.004f, kHeld = 0.35f;
    constexpr uint32_t kLongest = 11025;   // samples read at a time
    if (replays_) n_ = 0, replays_ = rings_ = false, memset(bar_, 0, sizeof bar_);
    const float dt = begun_ ? fminf((float)(ms - was_), 4000.0f) : 0.0f, gone = dt / stepMs;
    was_ = ms;
    const float before = step_;
    if (playing) step_ = step;
    else if (goes_) step_ = fmodf(step_ + gone, (float)kPlaces);
    float moved = step_ - before;
    if (moved < 0.0f) moved += (float)kPlaces;
    if (!goes_ || moved > (float)kPlaces / 2) moved = begun_ && goes_ ? fminf(gone, (float)kPlaces) : 0.0f;

    lineMs_ += dt, hitMs_ += dt;
    float peak = 0.0f;
    if (s) {
        uint32_t n = end_ - seen_;   // it rests by going back
        if (!begun_ || n > kLongest) n = 1024;
        if (n > s->held()) n = s->held();
        peak = pipe(s, n, before, stepMs);
        seen_ = end_;
    }
    tuner_.look(s, ms);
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
    for (int i = 0; i < n_; ++i) newest[thing_[i].band] = i;
    for (int i = 0; i < n_; ++i) {
        const Thing& t = thing_[i];
        const float over = newest[t.band] == i ? -1.0f : t.passed - (float)kPlaces;
        if (over >= -0.4f && over >= t.lasts - 1.0f) continue;
        thing_[kept++] = t;
    }
    n_ = kept;
    begun_ = true;
}

void Bench::replay(const Icing& bar, uint32_t ms, float step) {
    was_ = ms;
    replays_ = begun_ = true;
    goes_ = step >= 0.0f;
    if (goes_) step_ = step;
    level_ = 0.0f, n_ = 0;
    bar_[now_] = bar;
    memset(&bar_[now_ ^ 1], 0, sizeof bar_[0]);
    quietMs_ = lineMs_ = hitMs_ = 1e6f;
    tuner_.look(nullptr, ms);
}

int Bench::last(int band, int ago) const {
    for (int i = n_ - 1; i >= 0; --i)
        if (thing_[i].ago >= 0.5f && (band < 0 || thing_[i].band == band) && ago-- == 0) return i;
    return -1;
}

}   // namespace gfx
