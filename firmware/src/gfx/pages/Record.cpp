#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// REC: the input's level with the threshold on it, and the take as it grows

void drawRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    static const char* const kState[4] = {"READY", "WAITING FOR SOUND", "RECORDING", "TAKE DONE"};   // count-ok: one word a recorder state
    cv.text(F::kDisplay700_22, 32, 99, kState[r.state > 3 ? 0 : r.state], r.state == REC_TAKING ? kWarn : acc, Align::Left, 35);
    {
        Text t;
        if (r.state == REC_TAKING || r.state == REC_DONE) t.fixed((double)r.frames / r.rate, 2).add(" s");
        cv.text(F::kMono600_18, kWidth - 32, 99, t.c_str(), kInk, Align::Right);
    }
    // the meter: -60 dB to 0 across the screen
    const int mx = 32, mw = kWidth - 64, my = 142;
    auto toX = [&](float db) { return mx + jr((db + 60.0f) / 60.0f * mw); };
    const float level = ui.recLevel(), db = level > 0.001f ? 20.0f * log10f(level) : -60.0f;
    cv.fill(mx, my, mw, 18, kStepOff, 255, 3);
    const int fw = toX(db) - mx;
    if (fw > 0) cv.fill(mx, my, fw, 18, db > -3.0f ? kWarn : kGood, 255, 3);
    if (s.autoCapture || s.stop) {
        const int tx = toX((float)s.thresholdDb);
        cv.fill(tx - 1, my - 6, 3, 30, kWhite);
    }
    // the take
    const int T = 180, H = 250, mid = T + H / 2;
    cv.fill(mx, mid, mw, 1, kLine);
    if ((r.state == REC_TAKING || r.state == REC_DONE) && r.data && r.frames > 1) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        const uint32_t span = r.frames > r.rate * 4 ? r.frames : r.rate * 4;   // four seconds, then the whole take
        for (int x = 0; x < mw; ++x) {
            const uint32_t a = (uint32_t)((uint64_t)x * span / mw), b = (uint32_t)((uint64_t)(x + 1) * span / mw);
            int mn = 0, mxv = 0;
            const uint32_t stride = (b - a) / 12 > 1 ? (b - a) / 12 : 1;
            for (uint32_t i = a; i < b && i < r.frames; i += stride) { const int v = r.data[i]; if (v < mn) mn = v; if (v > mxv) mxv = v; }
            lo[x] = (int16_t)(mid - mxv * (H / 2) / 32768);
            const int h = (mxv - mn) * (H / 2) / 32768;
            hi[x] = (int16_t)(lo[x] + (h > 1 ? h : 1));
            pick[x] = 0;
        }
        cv.columns(mx, lo, hi, pick, mw, acc, 0x3a3129);
    }
    if (r.state == REC_DONE) footer(cv, r.clipped ? "CLIPPED: LOWER THE GAIN AND GO AGAIN" : GLYPH_OK " KEEPS IT ON THIS LANE, " GLYPH_RING " DROPS IT, " GLYPH_REC " GOES AGAIN");
    else if (r.state == REC_IDLE) footer(cv, s.autoCapture ? GLYPH_REC " ARMS: IT STARTS WHEN THE SOUND PASSES THE LINE" : GLYPH_REC " STARTS");
}

}  // namespace gfx::page
