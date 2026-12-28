#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Shapes.h"

namespace gfx::page {

// REC: the input's level is light on the far edge of the sea with the threshold as a post in it, and the take grows out
// of the water.

static constexpr int kPx = art::kPx;

void stretch(const int16_t* data, uint32_t from, uint32_t to, uint32_t length, int& lo, int& hi) {
    const uint32_t step = to > from + 24 ? (to - from) / 12 : 1;
    lo = hi = 0;
    for (uint32_t i = from; i < to && i < length; i += step) {
        const int v = data[i];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
}

void harbour(Canvas& cv) { cv.fill(266 * kPx, 41 * kPx, 4 * kPx, 4 * kPx, 0xf0c070); }

void reflect(Canvas& cv, int x, int mid, int16_t* lo, int16_t* hi, uint8_t* pick, int n, uint32_t c, uint32_t picked) {
    int16_t* const line = gColumns.a + kWidth / 2;
    for (int i = 0; i < n; ++i) {   // the louder side stands over the water: cuts and loops are set by it
        const int up = mid - lo[i], down = hi[i] - mid, most = up > down ? up : down;
        pick[i] &= 1;
        // ripples
        line[i] = (int16_t)mid, lo[i] = (int16_t)(mid - most),
        hi[i] = (int16_t)(mid + (i & 1 ? most * 3 / 4 / kPx * kPx : most));
    }
    cv.columns(x, line, hi, pick, n, mix(c, kStepOff, 95), mix(picked, kStepOff, 95), kPx);
    cutStraight(lo, pick, n);
    cv.columns(x, lo, line, pick, n, c, picked, kPx);
}

void drawRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    static const char* const kState[4] = {"READY", "WAITING FOR SOUND", "RECORDING", "TAKE DONE"};
    harbour(cv);
    Text head;
    if (r.state == REC_ARMED && r.bars) {
        const int beats =
            (cap::kStepsPerBar - (f.tp.gstep < 0 ? 0 : f.tp.gstep % cap::kStepsPerBar) + cap::kStepsPerBeat - 1) /
            cap::kStepsPerBeat;
        if (f.tp.playing) head.add("STARTS IN ").num(beats).add(beats > 1 ? " BEATS" : " BEAT");
        else head.add("PLAY STARTS IT");
    } else head.add(kState[r.state > 3 ? 0 : r.state]);
    cv.text(F::kDisplay700_22, 32, 99, head.c_str(), r.state == REC_TAKING ? kWarn : acc, Align::Left, 35);
    {
        Text t;
        const bool inBars = r.state == REC_TAKING && r.bars && s.need;
        if (inBars)
            t.add("BAR ")
                .num(1 + (int)((uint64_t)(r.frames < s.need ? r.frames : s.need - 1) * r.bars / s.need))
                .add(" OF ")
                .num(r.bars);
        else if (r.state == REC_TAKING || r.state == REC_DONE) t.fixed((double)r.frames / r.rate, 2).add(" s");
        // seconds the memory still has
        const uint32_t left =
            r.state == REC_TAKING && !inBars && r.capacity > r.frames ? (r.capacity - r.frames) / r.rate : 99;
        if (left < 10) {
            t = Text{};
            t.num((int)left).add(" s LEFT");
        }
        cv.text(F::kMono600_18, kWidth - 32, 99, t.c_str(), left < 10 ? kWarn : kInk, Align::Right);
    }
    // the level: light from the left up to the headland; too hot, and the lighthouse shows it
    const int mx = 32, mw = kWidth - 64, far = 690, hy = 222;
    auto toX = [&](float db) { return mx + scenes::nearest((db + 60.0f) / 60.0f * far) / kPx * kPx; };
    const float level = ui.recLevel(), db = level > 0.001f ? 20.0f * log10f(level) : -60.0f;
    cv.fill(mx, hy, far, kPx, kStepB4);
    static constexpr int8_t kGlint[] = {4, 2, 6, 1, 3, 5, 2, 4, 1, 5, 3, 2};
    for (int x = mx, end = toX(db), k = 0; x < end; x += 4 * kPx, ++k) {
        const int w = end - x < 4 * kPx ? end - x : 4 * kPx;
        const uint32_t c = x >= toX(-12.0f) ? 0xffb050 : 0xe8c070;
        cv.fill(x, hy - kPx, w, 2 * kPx, x + w >= end ? kWhite : c);
        for (int r = 1; r <= kGlint[k % 12]; r += 1)
            cv.fill(x + (r * 5 + k) % 3 * kPx, hy + r * 2 * kPx, 2 * kPx, kPx, c, 200 - 28 * r);
    }
    if (db > -3.0f) {
        cv.fill(795, 120, 18, 12, kWarn);
        cv.fill(777, 123, 54, 6, kWarn, 90);
    }
    if (!s.need && (s.autoCapture || s.stop)) {   // THRESHOLD: a post in the water
        const int tx = toX((float)s.thresholdDb);
        cv.fill(tx - kPx, hy - 7 * kPx, 2 * kPx, 12 * kPx, 0x14122c);
        cv.fill(tx - kPx, hy - 7 * kPx, kPx, 9 * kPx, kInk);
        cv.fill(tx - 2 * kPx, hy - 8 * kPx, 4 * kPx, kPx, kInk);
    }
    const int T = 180, H = 250, mid = T + H / 2;
    const int bars = r.state == REC_IDLE ? (s.need ? kRecBars[s.bars] : 0) : r.bars;   // the bars it will fill, or has
    constexpr int kBeats = cap::kStepsPerBar / cap::kStepsPerBeat;
    for (int beat = 0; beat < bars * kBeats; ++beat) {
        const bool bar = beat % kBeats == 0;
        if (!bar && bars > 4) continue;
        const int x = mx + mw * beat / (bars * kBeats) / kPx * kPx;
        cv.fill(x, T, kPx, bar ? H : H / 6, bar ? kInk : 0x8088a0, bar ? 150 : 110);
        if (bar) {
            Text n;
            n.num(beat / kBeats + 1);
            cv.text(F::kMono600_18, x + 8, T + 18, n.c_str(), kInk, Align::Left);
        }
    }
    if ((r.state == REC_TAKING || r.state == REC_DONE) && r.data && r.frames > 1) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        // four seconds, and twice as many each time it is full; the whole take once it is done
        uint32_t span = r.rate * 4;
        while (r.state == REC_TAKING && r.frames > span) span *= 2;
        if (r.state == REC_DONE && (r.bars || r.frames > span)) span = r.frames;
        if (r.state == REC_TAKING && r.bars && s.need) span = r.frames > s.need ? r.frames : s.need;
        const int cols = mw / kPx, wrote = (int)((uint64_t)r.frames * (uint32_t)cols / span);
        for (int x = 0; x < cols; ++x) {
            const uint32_t a = (uint32_t)((uint64_t)x * span / (uint32_t)cols),
                           b = (uint32_t)((uint64_t)(x + 1) * span / (uint32_t)cols);
            int mn, mxv;
            stretch(r.data, a, b, r.frames, mn, mxv);
            const int up = mxv * (H / 2) / 32768, down = -mn * (H / 2) / 32768;
            lo[x] = (int16_t)(mid - (x < wrote && up < kPx ? kPx : up));
            hi[x] = (int16_t)(mid + down);
            pick[x] = r.state == REC_TAKING && x + 2 >= wrote;
        }
        reflect(cv, mx, mid, lo, hi, pick, cols, acc, mix(kWhite, acc, 170));
        if (r.playing >= 0)
            cv.fill(mx + (int)((uint64_t)(uint32_t)r.playing * (uint32_t)cols / span) * kPx, mid - 30 * kPx, kPx,
                    40 * kPx, kWhite);
    }
    if (r.state == REC_DONE && r.bars && !r.clipped) {
        Text t;
        t.add(GLYPH_OK " PUTS IT IN PLACE OF LANE ").num(ui.curLaneIndex() + 1).add(", " GLYPH_RING " DROPS IT");
        footer(cv, t.c_str());
    } else if (r.state == REC_DONE)
        footer(cv,
               r.clipped ? "CLIPPED: LOWER THE GAIN AND GO AGAIN"
                         : GLYPH_OK " KEEPS IT ON THIS LANE, " GLYPH_RING " DROPS IT, " GLYPH_REC " GOES AGAIN");
    else if (r.state == REC_IDLE && s.need) {
        Text t;
        t.add(GLYPH_REC " TAKES THE NEXT ");
        if (kRecBars[s.bars] > 1) t.num(kRecBars[s.bars]).add(" BARS");
        else t.add("BAR");
        footer(cv, t.c_str());
    } else if (r.state == REC_IDLE)
        footer(cv, s.autoCapture ? GLYPH_REC " WAITS FOR THE FIRST SOUND" : GLYPH_REC " STARTS");
}

}   // namespace gfx::page
