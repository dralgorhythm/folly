#include "gfx/Shelf.h"

#include <string.h>

#include "audio/Strip.h"

namespace gfx {
namespace {
uint32_t doubling(uint32_t frames, uint32_t rate) {   // four seconds, and twice as many each time it is full
    uint32_t span = rate * 4;
    while (frames > span) span *= 2;
    return span;
}
}   // namespace

void Shelf::drop(int to, int from) {   // `from` -1: an empty one
    if (from < 0) memset(&bar_[to], 0, sizeof bar_[to]), cols_[to] = 0, held_[to] = Held{};
    else if (from != to)
        bar_[to] = bar_[from], cols_[to] = cols_[from], held_[to] = held_[from], begins_[to] = begins_[from];
}

void Shelf::hear(const audio::Strip* s, bool playing) {
    n_ = 0;
    audio::Strip::Last what;
    if (!s || !s->last(true, playing, what)) return;
    inBars_ = what.bars > 0;
    if (inBars_) {
        n_ = what.bars < kPlaces ? what.bars : kPlaces;
        for (int i = 0; i <= n_; ++i) line_[i] = what.line[what.bars - n_ + i];
        end_ = line_[n_] - line_[0];
    } else {
        end_ = what.line[1] - what.line[0];
        const uint32_t each = doubling(end_, s->rate()) / kPlaces;
        for (int i = 0; i <= kPlaces; ++i) line_[i] = what.line[0] + (uint32_t)i * each;
        n_ = (int)((end_ + each - 1) / each);
    }
    wide_ = line_[1] - line_[0];
}

template <class At, class Whole>
void Shelf::fill(uint32_t rate, uint32_t frames, At&& at, Whole&& whole) {
    constexpr uint32_t kReads = 256;   // of a column, at most
    int left = Icing::kCols / 3;
    for (int i = 0; i < n_; ++i) {
        const uint32_t from = line_[i] - line_[0], wide = line_[i + 1] - line_[i];
        const float ms = (float)wide * 1000.0f / (float)(Icing::kCols * rate);
        for (; cols_[i] < Icing::kCols && left > 0; ++cols_[i], --left) {
            const uint32_t a = from + wide / Icing::kCols * cols_[i], b = a + wide / Icing::kCols;
            if (b > frames) return;
            int top = 0;
            for (uint32_t k = a, by = (b - a + kReads - 1) / kReads; k < b; k += by)
                if (const int x = at(k); x > top || -x > top) top = x < 0 ? -x : x;
            const float full = (float)top * (1.0f / 32768.0f), peak = full * whole(a);
            bar_[i].h[cols_[i]] =
                full > Icing::kTooLoudPeak ? Icing::kTooLoud : Icing::of(fminf(held_[i].take(peak, ms), 0.84f));
        }
    }
}

void Shelf::read(const audio::Strip* s) {
    if (data_ || wide_ != was_)
        for (int i = 0; i < kPlaces; ++i) drop(i, -1);
    data_ = nullptr, was_ = wide_;
    for (int i = 0; i < kPlaces; ++i) {
        int had = -1;
        for (int k = i; i < n_ && k < kPlaces && had < 0; ++k)
            if (cols_[k] && begins_[k] == line_[i]) had = k;
        drop(i, had);
        begins_[i] = line_[i];
    }
    if (s)
        fill(
            s->rate(), end_,
            [&](uint32_t in) {
                const uint32_t p = line_[0] + in;
                return s->holds(p) ? s->ring()[s->index(p)] : (int16_t)0;
            },
            [&](uint32_t in) { return s->whole(line_[0] + in); });
}

void Shelf::read(const int16_t* data, uint32_t frames, uint32_t rate, uint32_t span, int places, float whole) {
    inBars_ = places > 0;
    if (!data || !frames) {
        n_ = 0, data_ = nullptr, was_ = 0;
        return;
    }
    if (!places) places = kPlaces, span = doubling(frames, rate);
    wide_ = span / (uint32_t)places;
    if (data != data_ || wide_ != was_ || frames < end_)
        for (int i = 0; i < kPlaces; ++i) drop(i, -1);
    data_ = data, was_ = wide_, end_ = frames;
    n_ = wide_ ? (int)((frames + wide_ - 1) / wide_) : 0;
    if (n_ > places) n_ = places;
    for (int i = 0; i <= n_; ++i) line_[i] = (uint32_t)i * wide_;
    fill(rate, frames, [&](uint32_t in) { return data[in]; }, [=](uint32_t) { return whole; });
}

void Shelf::keepLast(int n) {
    const int over = n_ - n;
    if (over <= 0) return;
    for (int i = 0; i < n; ++i) drop(i, i + over), line_[i] = line_[i + over];
    line_[n] = line_[n_];
    end_ = line_[n] - line_[0];
    n_ = n;
}

}   // namespace gfx
