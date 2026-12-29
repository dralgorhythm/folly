#include "gfx/Shelf.h"

#include <math.h>
#include <string.h>

#include "audio/Strip.h"

namespace gfx {
namespace {

constexpr float kLeast = 0.012f, kHolds = 0.35f;   // of full scale; of a sound's peak, while it is held
uint32_t doubling(uint32_t frames, uint32_t rate) {   // four seconds, and twice as many each time it is full
    uint32_t span = rate * 4;
    while (frames > span) span *= 2;
    return span;
}

}   // namespace

void Shelf::put(int place, float at, float loud, int band) {
    static constexpr float kMiddling[] = {0.18f, 0.44f, 0.11f}, kBig[] = {0.35f, 0.5f, 0.3f};
    if (place < 0 || place >= kPlaces) return;
    Bar& b = bar_[place];
    if (b.n == kMost) return;
    const int eighths = (int)(at * 8.0f + 0.5f);
    b.thing[b.n++] = {(uint8_t)(eighths < 0                    ? 0
                                    : eighths > 8 * kSteps - 1 ? 8 * kSteps - 1
                                                               : eighths),
                      0, (uint8_t)band,
                      (uint8_t)(loud > kBig[band]            ? 2
                                    : loud > kMiddling[band] ? 1
                                                             : 0)};
}

void Shelf::hear(const audio::Strip* s, bool playing) {
    n_ = nHeard_ = 0;
    audio::Strip::Last what;
    if (!s || !s->last(true, playing, what)) return;
    inBars_ = what.bars > 0;
    if (inBars_) {
        n_ = what.bars < kPlaces ? what.bars : kPlaces;
        for (int i = 0; i <= n_; ++i) line_[i] = what.line[what.bars - n_ + i];
    } else {
        const uint32_t long_ = what.line[1] - what.line[0], each = doubling(long_, s->rate()) / kPlaces;
        for (int i = 0; i <= kPlaces; ++i) line_[i] = what.line[0] + (uint32_t)i * each;
        n_ = (int)((long_ + each - 1) / each);
    }
    wide_ = line_[1] - line_[0];
    for (int i = s->marks() - 1; i >= 0; --i) {
        const audio::Strip::Mark& m = s->mark(i);
        if (m.band != audio::Strip::Unknown && m.at + s->rate() / 50 - line_[0] < line_[n_] - line_[0])
            heard_[nHeard_++] = {m.at, m.loud, m.band};
    }
}

void Shelf::read(const audio::Strip* s) {
    memset(bar_, 0, sizeof bar_);
    if (!s) return;
    const auto loudAt = [&](uint32_t at, uint32_t over) {
        float most = 0.0f;
        for (uint32_t i = 0; i < 12; ++i)
            if (const uint32_t p = at + over * i / 12 + (i * 7) % 5; s->holds(p))
                most = fmaxf(most, fabsf((float)s->ring()[s->index(p)]) * (1.0f / 32768.0f));
        return most;
    };
    int place = 0, last = -1;   // the thing before, of heard_
    const auto runsOn = [&](int upTo) {   // how long the one before was held, over the bar lines
        if (last < 0) return;
        const Heard& h = heard_[last];
        const uint32_t end = upTo < nHeard_ ? heard_[upTo].at : line_[n_];
        int p = place;
        Thing* t = bar_[p].n ? &bar_[p].thing[bar_[p].n - 1] : nullptr;
        while (t) {
            const uint32_t step = (line_[p + 1] - line_[p]) / kSteps, from = line_[p] + t->at * step / 8;
            int k = 0;
            for (; from + (uint32_t)(k + 1) * step - line_[0] <= end - line_[0]; ++k)
                if (t->at / 8 + k >= kSteps || loudAt(from + (uint32_t)k * step, step) < kHolds * h.loud) break;
            t->lasts = (uint8_t)(k > 2 ? k : 0);
            if (t->at / 8 + k < kSteps || ++p >= n_) break;
            put(p, 0.0f, h.loud, h.band);
            t = bar_[p].n ? &bar_[p].thing[bar_[p].n - 1] : nullptr;
        }
    };
    for (int i = 0; i < nHeard_; ++i) {
        const Heard& h = heard_[i];
        runsOn(i);
        // one that comes a little early belongs to the line
        const uint32_t early = s->rate() / 50;
        for (place = 0; place < n_ - 1 && h.at + early - line_[0] >= line_[place + 1] - line_[0];) ++place;
        const float wide = (float)(line_[place + 1] - line_[place]);
        put(place, wide > 0.0f ? (float)(int32_t)(h.at - line_[place]) * (float)kSteps / wide : 0.0f, h.loud, h.band);
        last = i;
    }
    runsOn(nHeard_);
}

void Shelf::read(const int16_t* data, uint32_t frames, uint32_t rate, uint32_t span, int places) {
    constexpr int kCells = 32;   // half a step
    memset(bar_, 0, sizeof bar_);
    inBars_ = places > 0;
    n_ = 0;
    if (!data || !frames) return;
    if (!places) places = kPlaces, span = doubling(frames, rate);
    const uint32_t cell = span / (uint32_t)(places * kCells);
    wide_ = span / (uint32_t)places;
    if (!cell) return;
    float before = 0.0f, loud = 0.0f;
    Thing* rings = nullptr;
    for (int i = 0; i < places * kCells && (uint32_t)(i + 1) * cell <= frames; ++i) {
        const uint32_t from = (uint32_t)i * cell;
        float peak = 0.0f;
        for (uint32_t k = 0; k < 16; ++k)
            peak = fmaxf(peak, fabsf((float)data[from + cell * k / 16]) * (1.0f / 32768.0f));
        const int place = i / kCells, at = i % kCells;
        n_ = place + 1;
        const bool begins = peak > kLeast && peak > 1.6f * before;
        if (begins || (!at && rings && peak > kHolds * loud)) {
            int turns = 0;   // how bright it is: how often it crosses 0 in 1.5 ms
            for (uint32_t k = from; k + 1 < from + 64 && k + 1 < frames; ++k)
                turns += (data[k] < 0) != (data[k + 1] < 0);
            if (begins) loud = peak;
            const int had = bar_[place].n;
            put(place, (float)at * 0.5f, loud, turns > 12 ? 2 : turns > 2 ? 1 : 0);
            rings = bar_[place].n > had ? &bar_[place].thing[had] : nullptr;
        } else if (rings) {
            if (peak < kHolds * loud) rings = nullptr;
            else if (const int k = at / 2 - rings->at / 8; k > 2) rings->lasts = (uint8_t)k;
        }
        before = peak;
    }
}

void Shelf::keepLast(int n) {
    const int over = n_ - n;
    if (over <= 0) return;
    memmove(bar_, bar_ + over, (size_t)n * sizeof *bar_);
    n_ = n;
}

}   // namespace gfx
