// SLICE: the sample as the pieces it is cut into, lying in a row on the beach. The piece that plays lights up and a light runs over it at its own
// pace, backwards when it plays the other way round. RANDOM shakes the pieces loose from the line, RND REV turns them round one after another,
// SLICE holds one of them to the light, FIT and BEATS leave the gap there is between them at the song's tempo, and SENS lowers the
// line a hit must reach to be cut at.
#include "gfx/pages/Page.h"
#include "gfx/pages/Slices.h"
#include "gfx/scenes/Shapes.h"

namespace gfx::page {
namespace {

constexpr int kLeft = 30, kWide = kWidth - 2 * kLeft, kLine = kMainTop + kMainH / 2 + 8, kTopY = kMainTop + 34, kTall = 290;
constexpr uint32_t kCut = 0xe2a44c, kMutedC = 0x5a5044, kAsleep = 0x6a6058;

// How much of its place a piece fills, gliding: BEATS and FIT are steps
struct Glide {
    float fills = 1.0f;
    uint32_t at = 0;
};
Glide gGlide;

float unit(int k, uint32_t salt) { uint32_t h = ((uint32_t)k + 1u) * 2654435761u ^ salt; h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13; return (float)(h & 1023u) / 1023.0f; }
float inUnit(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

}  // namespace

void drawSlices(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, const SampleItem& smp, const SliceMap& m, const int16_t* pg, float bpm) {
    const bool off = pg[SLC_MODE] == SLICE_OFF, edit = ui.sliceEdit();
    const int beats = kSliceBeats[clampi(pg[SLC_BEATS], 0, kSliceBeatChoices - 1)], grid = kSliceGrid[clampi(pg[SLC_GRID], 0, kSliceGridChoices - 1)];
    const float rate = smp.rate ? (float)smp.rate : 44100.0f, secs = (float)smp.length / rate, speed = secs * bpm / ((float)beats * 60.0f);   // (how much faster the song is than the loop)
    const bool pitched = pg[SLC_FIT] == FIT_PITCH;
    Glide& g = gGlide;
    const uint32_t gone = f.nowMs - g.at;
    const float to = off || pitched ? 1.0f : speed < 0.3f ? 0.3f : speed > 2.5f ? 2.5f : speed;
    g.fills = gone > 500 ? to : g.fills + (to - g.fills) * inUnit((float)gone / 110.0f);
    g.at = f.nowMs;

    const int struck = off || !f.tp.playing ? -1 : f.hitSlice & 0x7f, held = edit ? clampi(ui.sliceSel(), 0, m.count - 1) : pg[SLC_SLICE] > 0 && !off ? (pg[SLC_SLICE] - 1) % m.count : -1;
    const bool flipped = f.hitSlice & 0x80;
    const float random = off ? 0.0f : (float)pg[SLC_RANDOM] / 127.0f, turned = off ? 0.0f : (float)pg[SLC_REVRND] / 127.0f, lit = f.moves.heard;
    int16_t *const los = gColumns.a, *const his = gColumns.b;
    memset(gColumns.pick, 0, (size_t)kWide);
    const uint32_t n = smp.length;
    const auto reach = [&](uint32_t from, uint32_t to16, int& lo, int& hi) {   // the lowest and highest of a stretch
        const uint32_t step = (to16 - from) / 8 > 1 ? (to16 - from) / 8 : 1;
        for (uint32_t i = from; i < to16 && i < n; i += step) { const int v = smp.data[i]; if (v < lo) lo = v; if (v > hi) hi = v; }
    };
    for (int k = 0; k < m.count; ++k) {
        const uint32_t s0 = m.s[k].start, s1 = k + 1 < m.count ? m.s[k + 1].start : n;
        const int xa = (int)((float)s0 / (float)n * kWide), xb = k + 1 < m.count ? (int)((float)s1 / (float)n * kWide) : kWide, wide = xb - xa;
        if (wide < 1 || s1 <= s0) continue;
        const bool on = k == struck;
        const float glow = on ? lit : 0.0f;
        // loose from the line, each by its own way, and back in it as it plays
        const float loose = random * (1.0f - 0.8f * glow) * (18.0f + 44.0f * unit(k, 7)) * (unit(k, 3) < 0.5f ? -1.0f : 1.0f) * (0.85f + 0.15f * scenes::swaying(f.moves.runMs, 2600, 2.0f * (float)k));
        const int mid = kLine + scenes::nearest(loose);
        const float amp = (108.0f + 26.0f * glow) / 32767.0f, way = on && lit > 0.0f ? (flipped ? 1.0f : 0.0f) : inUnit((turned * 1.12f - unit(k, 11)) / 0.12f);
        const float per = (float)(s1 - s0) / ((float)wide * g.fills);
        const int seen = g.fills < 1.0f ? (int)((float)wide * g.fills + 0.5f) : wide;
        for (int x = 0; x < seen; ++x) {
            int lo = 0, hi = 0, lo2 = 0, hi2 = 0;
            const uint32_t a = s0 + (uint32_t)((float)x * per), b = s0 + (uint32_t)((float)(x + 1) * per) + 1;
            if (way < 1.0f) reach(a, b, lo, hi);
            if (way > 0.0f) reach(s1 - (b - s0) + 1 > s0 ? s1 - (b - s0) + 1 : s0, s1 - (a - s0), lo2, hi2);
            const float l = (float)lo + (float)(lo2 - lo) * way, h = (float)hi + (float)(hi2 - hi) * way;
            los[x] = (int16_t)(mid - scenes::nearest(h * amp));
            his[x] = (int16_t)(mid - scenes::nearest(l * amp) + 1);
        }
        const uint32_t own = off || m.s[k].flags & SLICE_MUTED ? kAsleep : held >= 0 && k != held && !on ? mix(kAsleep, acc, 150) : acc;
        if (glow > 0.0f || k == held) cv.fill(kLeft + xa, kTopY, wide, kTall, acc, scenes::nearest(70.0f * glow) + (k == held ? 26 : 0));
        cv.columns(kLeft + xa, los, his, gColumns.pick, seen > 1 ? seen - (seen > 6) : 1, mix(kWhite, own, scenes::nearest(170.0f * glow)), own);
        if (on && lit > 0.0f) {   // the light goes over it as the ear does
            const float p = (float)f.hitAgeMs * 0.001f * rate * (pitched ? speed : 1.0f) / (float)(s1 - s0);
            if (p < 1.0f) cv.fill(kLeft + xa + scenes::nearest((flipped ? 1.0f - p : p) * (float)seen) - 4, mid - 120, 8, 240, kWhite, scenes::nearest(170.0f * lit), 4);
        }
    }
    const bool soon = grid && m.count != grid;   // GRID's lines are there at once, the cuts when they are made
    const int count = soon ? grid : m.count;
    for (int k = 0; k < count; ++k) {
        const auto place = [&](int i) { return i >= count ? kLeft + kWide : kLeft + (soon ? i * kWide / grid : (int)((float)m.s[i].start / (float)n * kWide)); };
        const int x = place(k);
        const bool on = edit && k == held;
        cv.fill(x, kTopY, on ? 2 : 1, kTall, !soon && m.s[k].flags & SLICE_MUTED ? kMutedC : kCut, on ? 255 : off ? 60 : 170);
        Str<8> no;
        no.num(k + 1);
        if (on || (!off && count <= 16 && x + 6 + Canvas::measure(F::kDisplay600_16, no.c_str()) <= place(k + 1))) {   // (a slice too thin for its number has none)
            cv.text(F::kDisplay600_16, x + 3, kTopY - 3, no.c_str(), on || k == struck ? kWhite : kDim);
        }
    }
    if (!off && beats > 1) for (int i = 0; i < beats; ++i) cv.fill(kLeft + i * kWide / beats, kTopY + kTall - 10, 3, 10, kWhite, i % 4 ? 90 : 190);   // the beats it is said to last
    if (!grid && f.active == SLC_SENS) {   // SENS: what reaches over the two lines is cut at
        const int up = scenes::nearest(108.0f * (1.0f - 0.92f * (float)pg[SLC_SENS] / 127.0f));
        cv.fill(kLeft, kLine - up, kWide, 2, kWhite, 190);
        cv.fill(kLeft, kLine + up, kWide, 2, kWhite, 190);
    }
    Text t;
    t.add(smp.name).add("   ").num(m.count).add(" SLICES   ").num(beats).add(beats == 1 ? " BEAT = " : " BEATS = ").fixed(beats * 60.0 / secs, 1).add(" BPM");
    footer(cv, off ? "SLICING IS OFF: TURN MODE TO STEP OR SYNC" : t.c_str());
}

}  // namespace gfx::page
