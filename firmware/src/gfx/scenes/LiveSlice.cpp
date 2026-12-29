#include "engines/Live.h"
#include "gfx/Bench.h"
#include "gfx/scenes/Bakery.h"
#include "gfx/scenes/Scene.h"

// LIVE: the slice of the bar that the lane plays stands up out of the cake, as high as the lane is loud: it comes and
// goes by ATTACK to RELEASE. A knife comes down where it begins and goes through it as it plays: faster and less deep
// as TUNE goes up, its edge the other way with REVERSE. WHEN says which slice. PLAYS: the lane's steps on the cake's
// board.
namespace gfx::scenes {
namespace {
using namespace bakery;
namespace lv = engines::live;

struct State {
    uint32_t hit = 0, was = 0;
    int number = -1;   // of the sound that plays
    float from = 0.0f;   // the bag's step at the hit
    float shownMs = 0.0f;   // since a knob that shapes the sound began to turn
    float deep = 0.0f, tune = 0.0f;   // the knife's point in the cake
    bool shows = false;
} gState;

float lightAt(const int16_t* v, float ms, float gateMs) {
    const float attack = (float)v[lv::ATTACK], decay = (float)v[lv::DECAY], sustain = (float)v[lv::SUSTAIN] * 0.001f;
    const auto held = [&](float at) {
        return at < attack ? at / attack : sustain + (1.0f - sustain) * expf(-kDb60 * (at - attack) / decay);
    };
    if (gateMs <= 0.0f || ms < gateMs) return held(ms);
    return held(gateMs) * expf(-kDb60 * (ms - gateMs) / (float)v[lv::RELEASE]);
}

// A sound's columns, from its beginning to the next one's or to silence
Slice soundAt(const Icing& bar, int from) {
    constexpr int kWhole = 3;   // columns, on the room's own pixels
    int to = from + 1;
    while (to < Icing::kCols && to - from < 4 * Icing::kStep && bar.h[to] > 5 && !(to - from > 8 && bar.begins(to)))
        ++to;
    if (to - from < Icing::kStep) to = from + Icing::kStep;
    return {from / kWhole * kWhole, (to + kWhole - 1) / kWhole * kWhole, 0};
}
}   // namespace

void sliceOfCake(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.live) return;
    State& s = gState;
    const LiveIn& h = *in.live;
    const Bench& b = *h.bench;
    const int16_t* const v = in.v;
    const float dt = fminf((float)(h.nowMs - s.was), 1000.0f), now = b.step();
    s.was = h.nowMs;
    const int when = v[lv::WHEN];
    const bool open = v[lv::PLAYS] == lv::ALWAYS && !h.shut, back = v[lv::REVERSE] != 0;
    const float speed = exp2f((float)v[lv::TUNE] * (0.1f / 12.0f));

    // the thing it plays, or would
    int thing = -1;
    if (when >= lv::HIT1) thing = b.last(when >= lv::LOW ? when - lv::LOW : -1, when >= lv::LOW ? 0 : when - lv::HIT1);
    const bool struck = h.hitAtMs != s.hit;
    if (struck) s.hit = h.hitAtMs, s.number = thing < 0 ? -1 : b[thing].number, s.from = now;
    const float ms = (float)in.ageMs, gone = ms / h.stepMs;
    if (in.sounding && s.number >= 0 && when >= lv::HIT1)
        for (int i = 0; i < b.count(); ++i)
            if (b[i].number == s.number) thing = i;

    // where on the bar
    constexpr float kAgo[] = {0.0f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f};   // steps
    static constexpr uint8_t kEmpty[] = {15, 14, 13, 12, 11, 10, 9, 8, 6, 4, 2};   // of HIT1 on: with no such sound
    static_assert(sizeof kEmpty == lv::kWhens - lv::HIT1, "a place each");
    constexpr int kAll = Icing::kCols;
    constexpr float kEach = (float)Icing::kStep;
    Slice slice;
    float at;
    if (when < lv::HIT1) {
        const float ago = kAgo[when], piece = fmaxf(ago, 1.0f);
        at = now - ago;
        if (back && (in.sounding || open)) {
            const float from = open ? floorf(now / piece) * piece : s.from, in_ = open ? now - from : gone;
            at = from - fmodf(in_, piece);
        } else if (back) at = now;
    } else {
        const float begins = thing < 0 ? (float)kEmpty[when - lv::HIT1] : b[thing].at;
        const int from = nearest(begins * kEach) % kAll;
        slice = soundAt(b.icing((float)from > now * kEach), from);
        if (slice.to > kAll) slice.from -= slice.to - kAll, slice.to = kAll;
        const float lasts = (float)(slice.to - slice.from) / kEach,
                    into = in.sounding ? fminf(gone * speed, lasts) : 0.0f;
        at = (float)slice.from / kEach + (back ? lasts - into : into);
    }
    if (when < lv::HIT1) {   // a slice as long as it plays back
        at -= floorf(at * (1.0f / 16.0f)) * 16.0f;
        const int wide = Icing::kStep * (kAgo[when] >= 4.0f ? 4 : kAgo[when] >= 2.0f ? 2 : 1);
        slice.from = (int)(at * kEach) / wide * wide, slice.to = slice.from + wide;
    }

    // how loud it is. A knob that shapes it shows it, over and over, with nothing playing
    constexpr float kShowMs = 1800.0f, kHoldsMs = 500.0f;
    if (in.sounding || (float)in.turnMs > kShowMs) s.shows = false;
    else if (h.active >= lv::ATTACK && h.active <= lv::RELEASE && !s.shows) s.shows = true, s.shownMs = 0.0f;
    else s.shownMs += dt;
    float on = 0.0f;
    if (open && when < lv::HIT1) on = 1.0f;
    else if (in.sounding) on = lightAt(v, ms, h.gateMs);
    else if (s.shows) {
        const float gate = (float)v[lv::ATTACK] + kHoldsMs, all = gate + fminf((float)v[lv::RELEASE], 2000.0f) + 200.0f;
        on = lightAt(v, fmodf(s.shownMs, all), gate);
    }
    // in two heights, or every picture would send it all again. Of NOW there is nothing to lift yet
    constexpr int kHeights = 2, kHigh = 2;
    slice.up = when == lv::NOW ? 0 : (int)ceilf(unit(on) * (float)kHeights - 0.1f) * kHigh;

    const float pace = 1.0f - expf(-dt * (1.0f / 60.0f));
    s.tune += ((float)v[lv::TUNE] * (4.0f / 240.0f) - s.tune) * pace;
    // it waits over the cake, chops at a hit and is drawn out when the sound is over
    constexpr float kWaits = -4.0f, kIn = 6.0f;
    const bool cuts = open || in.sounding;
    if (struck && cuts) s.deep = kWaits;
    s.deep += ((cuts ? kIn : kWaits) - s.deep) * (1.0f - expf(-dt * (cuts ? 1.0f / 22.0f : 1.0f / 90.0f)));

    if (open) art(cv, kLeft, 135, kRight, 137, lane);
    else
        for (int i = 0; i < Bench::kPlaces; ++i)
            if (h.steps >> i & 1) art(cv, kLeft + i * kApart, 135, kLeft + (i + 1) * kApart - 2, 137, lane);
    if (in.room && on > 0.02f) lifted(cv, *in.room, slice, lane);
    icing(cv, in.cast, b, h.stepMs, slice);
    if (when != lv::NOW)
        for (int k = 0; k < 2; ++k) {
            const int x = kLeft + (k ? slice.to : slice.from) * kApart / Icing::kStep - 1;
            art(cv, x, 89 - slice.up, x + 1, 133, kDark);
        }
    // of NOW it goes just behind the bag, from the cake's end on
    const float most = (float)slice.to - 2.0f,
                col = when == lv::NOW ? fmaxf(at * kEach - 27.0f, 0.0f) : fminf(at * kEach, most);
    if (in.cast) {
        bag(cv, *in.cast, b, h.stepMs, {});
        people(cv, *in.cast, b, h.stepMs, in.moves);
        scale(cv, b.tuner(), true);
    }
    // over the bag: of a bar ago both are at one place
    knife(
        cv, col,
        {slice.up, slice.over((int)col + (back ? -Knife::kCols : Knife::kCols)), nearest(s.deep - s.tune), back, lane});
}

}   // namespace gfx::scenes
