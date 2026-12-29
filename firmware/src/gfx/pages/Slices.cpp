#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"
#include "gfx/pages/Slices.h"
#include "gfx/scenes/Shapes.h"
#include "worlds/World.h"

namespace gfx::page {

void stretch(const int16_t* data, uint32_t from, uint32_t to, uint32_t length, int& lo, int& hi) {
    const uint32_t step = to > from + 24 ? (to - from) / 12 : 1;
    lo = hi = 0;
    for (uint32_t i = from; i < to && i < length; i += step) {
        const int v = data[i];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
}

void harbour(Canvas& cv) { cv.fill(266 * art::kPx, 41 * art::kPx, 4 * art::kPx, 4 * art::kPx, 0xf0c070); }

void reflect(Canvas& cv, int x, int mid, int16_t* lo, int16_t* hi, uint8_t* pick, int n, uint32_t c, uint32_t picked) {
    int16_t* const line = gColumns.a + kWidth / 2;
    for (int i = 0; i < n; ++i) {
        const int up = mid - lo[i], down = hi[i] - mid, most = up > down ? up : down;
        pick[i] &= 1;
        // ripples
        line[i] = (int16_t)mid, lo[i] = (int16_t)(mid - most),
        hi[i] = (int16_t)(mid + (i & 1 ? most * 3 / 4 / art::kPx * art::kPx : most));
    }
    cv.columns(x, line, hi, pick, n, mix(c, kStepOff, 95), mix(picked, kStepOff, 95), art::kPx);
    cutStraight(lo, pick, n);
    cv.columns(x, lo, line, pick, n, c, picked, art::kPx);
}
namespace {

constexpr int kStep = scenes::kPx, kLeft = 30, kWide = kWidth - 2 * kLeft,
              kRow = (kMainTop + kMainH / 2 + 8) / kStep * kStep, kTopY = kMainTop + 81, kTall = 207;
constexpr uint32_t kCut = 0xf0b89c, kMutedC = 0x5a5044, kAsleep = 0x6a6058;

// A step in the sound, and glides here: how much of its place a piece fills, how bright it is and how far turned round.
struct Glide {
    float fills = 1.0f;
    uint32_t at = 0;
    uint8_t lit[kSlices] = {}, round[kSlices] = {};
};
Glide gGlide;

uint8_t toward(uint8_t at, float to, float share) {
    const float d = to * 255.0f - (float)at, step = d * share;
    return (uint8_t)(fabsf(d) < 2.0f || share >= 1.0f
                         ? to * 255.0f
                         : (float)at + (fabsf(step) < 1.0f ? (d < 0.0f ? -1.0f : 1.0f) : step));
}
int onGrid(float x) { return scenes::nearest(x / (float)kStep) * kStep; }
float inUnit(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

}   // namespace

void drawSlices(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, const SampleItem& smp, const SliceMap& m,
                const int16_t* pg, float bpm) {
    const bool off = pg[SLC_MODE] == SLICE_OFF, edit = ui.sliceEdit();
    const int beats = kSliceBeats[clampi(pg[SLC_BEATS], 0, kSliceBeatChoices - 1)],
              grid = kSliceGrid[clampi(pg[SLC_GRID], 0, kSliceGridChoices - 1)];
    // speed: how much faster the song is than the loop
    const float rate = smp.rate ? (float)smp.rate : 44100.0f, secs = (float)smp.length / rate,
                speed = secs * bpm / ((float)beats * 60.0f);
    const bool pitched = pg[SLC_FIT] == FIT_PITCH;
    Glide& g = gGlide;
    const uint32_t gone = f.nowMs - g.at;
    const float to = off || pitched ? 1.0f : speed < 0.3f ? 0.3f : speed > 2.5f ? 2.5f : speed;
    g.fills = gone > 500 ? to : g.fills + (to - g.fills) * inUnit((float)gone / 110.0f);
    g.at = f.nowMs;
    const float up = gone > 500 ? 1.0f : inUnit((float)gone / 70.0f),
                down = gone > 500 ? 1.0f : inUnit((float)gone / 150.0f);

    const int struck = off || !f.plays ? -1 : f.hitSlice & 0x7f,
              held = edit           ? clampi(ui.sliceSel(), 0, m.count - 1)
        : pg[SLC_SLICE] > 0 && !off ? (pg[SLC_SLICE] - 1) % m.count
                                    : -1;
    const bool flipped = f.hitSlice & 0x80;
    const float random = off ? 0.0f : (float)pg[SLC_RANDOM] / 127.0f,
                turned = off ? 0.0f : (float)pg[SLC_REVRND] / 127.0f, lit = f.moves.heard;
    harbour(cv);
    int16_t *const los = gColumns.a, *const his = gColumns.b;
    memset(gColumns.pick, 0, (size_t)kWide);
    const uint32_t n = smp.length;
    float at = 0.0f;   // SYNC: where in the loop the song is, 0 to 1
    bool rides = false, back = false;
    if (f.tp.playing && f.tp.gstep >= 0) {
        const int steps = beats * 4;
        uint32_t step = (uint32_t)f.tp.gstep;
        float part = (float)f.tp.stepPart / 256.0f;
        const uint32_t asked = rideAsked(ui.lane(), f.tp.rideAway);
        rides = rideOf(ui.lane()) != 0 && pg[SLC_MODE] == SLICE_SYNC;
        back = asked & worlds::kRideBack;
        step = riddenPlace(step, asked & worlds::kRideStep, (uint32_t)steps);
        if (asked & worlds::kRideTwice) part = fmodf(part, 0.5f);
        if (back) part = 1.0f - part;
        at = ((float)(step % (uint32_t)steps) + part) / (float)steps;
    }
    const int hop = m.count % 5 ? 5 : 7;   // in an order that skips about
    for (int k = 0; k < m.count; ++k) {
        const uint32_t s0 = m.s[k].start, s1 = k + 1 < m.count ? m.s[k + 1].start : n;
        const int xa = onGrid((float)s0 / (float)n * kWide),
                  xb = k + 1 < m.count ? onGrid((float)s1 / (float)n * kWide) : kWide, wide = xb - xa;
        if (wide < 1 || s1 <= s0) continue;
        const bool on = k == struck;
        // SLICE EDIT's REVERSE and PITCH: higher is over sooner
        const float turnedRound = !off && m.s[k].flags & SLICE_REVERSE ? 1.0f : 0.0f,
                    quick = exp2f((float)m.s[k].pitch / 12.0f), fills = off ? 1.0f : g.fills / quick;
        const float goal = on ? lit : 0.0f,
                    turns = on && lit > 0.0f ? (flipped ? 1.0f : 0.0f)
                                             : turnedRound +
                (1.0f - 2.0f * turnedRound) *
                    inUnit(3.5f * turned - 2.5f * (float)(k * hop % m.count) / (float)(m.count > 1 ? m.count - 1 : 1));
        g.lit[k] = toward(g.lit[k], goal, goal * 255.0f > (float)g.lit[k] ? up : down);
        g.round[k] = toward(g.round[k], turns, up);
        const float glow = (float)g.lit[k] / 255.0f, way = (float)g.round[k] / 255.0f;
        const float loose = (0.65f * random + 0.35f * sqrtf(random)) * (1.0f - 0.8f * glow) *
                (26.0f + 0.18f * (float)(k * 98 & 255)) * (k % 2 ? -1.0f : 1.0f) +
            4.0f * lit * scenes::swaying(f.moves.runMs, 2200, 0.9f * (float)k);
        const int mid = kRow + scenes::nearest(loose);
        const float amp =
            (108.0f + 26.0f * glow) / 32767.0f * (off ? 1.0f : 0.15f + 0.85f * (float)m.s[k].level / 127.0f);
        const float per = (float)(s1 - s0) * (float)kStep / ((float)wide * fills);
        const int seen = onGrid(fills < 1.0f ? (float)wide * fills : (float)wide), cols = seen / kStep;
        for (int x = 0; x < cols; ++x) {
            int lo = 0, hi = 0, lo2 = 0, hi2 = 0;
            const uint32_t a = s0 + (uint32_t)((float)x * per), b = s0 + (uint32_t)((float)(x + 1) * per) + 1;
            if (way < 1.0f) stretch(smp.data, a, b, n, lo, hi);
            if (way > 0.0f)
                stretch(smp.data, s1 - (b - s0) + 1 > s0 ? s1 - (b - s0) + 1 : s0, s1 - (a - s0), n, lo2, hi2);
            const float l = (float)lo + (float)(lo2 - lo) * way, h = (float)hi + (float)(hi2 - hi) * way;
            los[x] = (int16_t)(mid - scenes::nearest(h * amp) - kStep);
            his[x] = (int16_t)(mid - scenes::nearest(l * amp));
        }
        const uint32_t own = off || m.s[k].flags & SLICE_MUTED ? kAsleep
            : held >= 0 && k != held && !on                    ? mix(kAsleep, acc, 150)
                                                               : acc;
        if (glow > 0.0f || k == held)
            cv.fill(kLeft + xa, kTopY, wide, kTall, acc, scenes::nearest(70.0f * glow) + (k == held ? 26 : 0));
        reflect(cv, kLeft + xa, mid, los, his, gColumns.pick, cols, mix(kWhite, own, scenes::nearest(170.0f * glow)),
                own);
        if (on && lit > 0.0f) {
            float p = (float)f.hitAgeMs * 0.001f * rate * quick * (pitched ? speed : 1.0f) / (float)(s1 - s0);
            const float here = (at * (float)n - (float)s0) / (float)(s1 - s0);
            // a loop that rides may start part-way into a slice, and leave it as early
            const bool ridden = rides && here >= 0.0f && here <= 1.0f;
            if (ridden) p = here;
            if (p < 1.0f)
                cv.fill(kLeft + xa + scenes::nearest((flipped != (ridden && back) ? 1.0f - p : p) * (float)seen) - 4,
                        mid - 120, 8, 240, kWhite, scenes::nearest(170.0f * lit), 4);
        }
    }
    const bool soon = grid && m.count != grid;
    const int count = soon ? grid : m.count;
    for (int k = 0; k < count; ++k) {
        const auto place = [&](int i) {
            return i >= count ? kLeft + kWide
                              : kLeft + (soon ? i * kWide / grid : onGrid((float)m.s[i].start / (float)n * kWide));
        };
        const int x = place(k);
        const bool on = edit && k == held;
        cv.fill(x, kTopY, on ? 2 * kStep : kStep, kTall, !soon && m.s[k].flags & SLICE_MUTED ? kMutedC : kCut,
                on        ? 255
                    : off ? 45
                          : 90);
        Str<8> no;
        no.num(k + 1);
        if (on || (!off && count <= 16 && x + 6 + Canvas::measure(F::kDisplay600_16, no.c_str()) <= place(k + 1))) {
            cv.text(F::kDisplay600_16, x + 3, kTopY - 3, no.c_str(), on || k == struck ? kWhite : kDim);
        }
    }
    if (!off && beats > 1)
        for (int i = 0; i < beats; ++i)
            cv.fill(kLeft + i * kWide / beats, kTopY + kTall - 10, 3, 10, kWhite, i % 4 ? 90 : 190);
    if (pg[SLC_MODE] == SLICE_SYNC) {
        cv.fill(kLeft + scenes::nearest(at * (float)kWide) - 7, kTopY + kTall - 13, 14, 14, kCut, 255, 7);
    }
    if (!grid && !off && !edit) {   // SENS: what reaches over the two lines is cut at
        const int far = 137 - pg[SLC_SENS];
        const bool turns = f.active == SLC_SENS;
        for (const int y : {kRow - far, kRow + far})
            cv.fill(0, y, turns ? kLeft + kWide : kLeft - kStep, kStep, kWhite, turns ? 190 : 130);
    }
    Text t;
    t.add(smp.name)
        .add("   ")
        .num(m.count)
        .add(" SLICES   ")
        .num(beats)
        .add(beats == 1 ? " BEAT = " : " BEATS = ")
        .fixed(beats * 60.0 / secs, 1)
        .add(" BPM");
    footer(cv, off ? "SLICING IS OFF: TURN MODE TO STEP OR SYNC" : t.c_str());
}

}   // namespace gfx::page
