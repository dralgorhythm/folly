#include "gfx/pages/Page.h"

#include <string.h>

#include "app/Hears.h"
#include "app/LaneNotes.h"

namespace gfx::page {

StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp) {
    StepView v{};
    const LaneHead& h = g.lanes[lane];
    const int pos = stepPos(lane, i);
    v.c = stepAt(g, lane, i);
    v.on = stepPlays(g, lane, i, fill);
    v.wrote = v.on && h.under != SRC_EUCLID;
    v.smpOwn = -1;
    if (!(g.locked[lane] >> i & 1)) return v;
    int first = 0;
    const int n = findLocks(g, pos, &first);
    const int slice = lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE;
    // one walk: HOME draws a song full of locks
    for (const StepLock *l = g.locks + first, *end = l + n; l < end; ++l) {
        if (l->key < kLockStep) ++v.nLocks;
        if (l->key == lockKeyOfStep(LS_CHORD)) v.chord = clampi(l->value, 0, kChordCount - 1);
        else if (l->key == lockKeyOfStep(LS_INV)) v.inv = l->value;
        else if (l->key == lockKeyOfStep(LS_SPREAD)) v.spread = l->value;
        else if (l->key == lockKeyOfStep(LS_STRUM)) v.strum = l->value;
        else if (smp && l->key == Panel::kSampleKey) v.smpOwn = l->value;
        else if (smp && l->key == slice) v.slice = l->value;
    }
    return v;
}
bool samplerOf(const Project& pj, int lane) { return pj.sounds[lane].engine == core::unit::Sampler; }
int sampleOf(const Project& pj, int lane) { return pj.sounds[lane].params[Panel::kSampleKey]; }
void sampleName(Text& t, const Ui& ui, int lane) {
    const SampleLib& lib = ui.samples();
    t.add(lib.count ? lib.items[clampi(sampleOf(ui.project(), lane), 0, lib.count - 1)].name : "?");
    upper(t);
}
int slcMode(const Project& pj, int lane) {
    return pj.sounds[lane].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE];
}

ChordPlace chordPlace(const Ui& ui, const TransportView& tp) {
    if (!tp.playing || tp.shownStep < 0 || &ui.pattern() != &ui.project().grounds[tp.pat]) return {};
    const int now = tp.chordBar * cap::kStepsPerBar + tp.shownStep % cap::kStepsPerBar;
    return {now - (int)((uint32_t)tp.gstep + 24u * (uint32_t)ui.lane().len - liftOf(tp, ui.lane()).first), tp.chordBar,
            tp.chordDegree, tp.chordFlags, now};
}

int stepPitches(const Project& pj, const Ground& g, int lane, bool smp, const StepView& st, int* out) {
    if (!smp) return drawnNotes(pj, g, lane, st.note, st.chord, st.inv, st.spread, out);
    const int n = chordNotes(st.notch, st.chord, st.inv, st.spread, out);
    for (int i = 0; i < n; ++i) out[i] = clampi(out[i], -48, 48);
    return n;
}

int drawRuns(Canvas& cv, int x, int y, int width, int lineH, const Run* runs, int n) {
    int px = x, py = y;
    for (int r = 0; r < n; ++r) {
        const char* p = runs[r].s;
        while (*p) {
            const char* q = p;
            while (*q == ' ') ++q;
            while (*q && *q != ' ') ++q;
            char word[64];
            int len = (int)(q - p) < 63 ? (int)(q - p) : 63;
            // never split a UTF-8 sequence
            while (len > 0 && len < (int)(q - p) && ((uint8_t)p[len] & 0xC0) == 0x80) --len;
            q = p + len;
            for (int i = 0; i < len; ++i) word[i] = p[i];
            word[len] = 0;
            int w = Canvas::measure(*runs[r].f, word, runs[r].ls);
            if (px + w > x + width && px > x) {
                py += lineH;
                px = x;
                const char* t = word;
                while (*t == ' ') ++t;
                w = Canvas::measure(*runs[r].f, t, runs[r].ls);
                cv.text(*runs[r].f, px, py, t, runs[r].c, Align::Left, runs[r].ls);
            } else {
                cv.text(*runs[r].f, px, py, word, runs[r].c, Align::Left, runs[r].ls);
            }
            px += w;
            p = q;
        }
    }
    return py + lineH;
}

// No wider than w (but at least one word). Returns where the next line starts.
static const char* lineOf(const Font& f, int w, const char* s, Str<64>& line) {
    line.clear();
    while (*s == ' ') ++s;
    for (const char* p = s; *p;) {
        const char* e = p;
        while (*e && *e != ' ') ++e;
        Str<64> longer = line;
        if (!longer.empty()) longer.ch(' ');
        for (const char* q = p; q < e; ++q) longer.ch(*q);
        if (!line.empty() && Canvas::measure(f, longer.c_str()) > w) break;
        line = longer;
        s = e;
        p = *e ? e + 1 : e;
    }
    return s;
}
int wrapLines(const Font& f, int w, const char* s) {
    int lines = 0;
    for (Str<64> line; s && *s; ++lines) {
        s = lineOf(f, w, s, line);
        if (line.empty()) break;
    }
    return lines;
}
// The last line is cut with an ellipsis if the words run on. Returns lines drawn.
int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c,
             Align a) {
    int lines = 0;
    while (s && *s && lines < maxLines) {
        while (*s == ' ') ++s;
        Str<64> line;
        const char* const next = lineOf(f, w, s, line);
        if (line.empty()) break;
        const bool last = lines == maxLines - 1 && *next;
        cv.text(f, a == Align::Center ? x + w / 2 : x, y + lines * lineH, last ? s : line.c_str(), c, a, 0, w);
        ++lines;
        s = next;
    }
    return lines;
}
// In the narrower label face when wider than w, cut only when that is too wide as well. Returns its width.
int fitText(Canvas& cv, int x, int y, int w, const char* s, uint32_t c, Align a, int alpha) {
    if (Canvas::measure(F::kMono400_16, s) <= w) return cv.text(F::kMono400_16, x, y, s, c, a, 0, 0, alpha);
    return cv.text(F::kDisplay600_16, x, y + 1, s, c, a, 0, w, alpha);
}
int capX(int i) { return kKnobCx[i % 4] - kCapW / 2; }

void capsule(Canvas& cv, int x, int y, int w, int h, uint32_t lit, int r) {
    cv.fill(x + 2, y + 3, w, h, kScreenBg, kCapShadow, r);
    cv.fill(x, y, w, h, kCapFill, kCapAlpha, r);
    if (lit) {
        cv.fill(x, y, w, h, lit, kCapLitAlpha, r);
        cv.stroke(x, y, w, h, 2, lit, false, 255, r);
    } else {
        cv.stroke(x, y, w, h, 1, kCapEdge, false, kCapEdgeAlpha, r);
    }
}

int textTopFromBaseline(const Font& f, int baseline) { return baseline - f.ascent; }

void caption(Canvas& cv, const char* s) {   // top right: the top left is note()'s
    cv.text(F::kDisplay600_16, kWidth - 24, kMainTop + textTopFromBaseline(F::kDisplay600_16, 28), s, kDim,
            Align::Right);
}

static void noteOn(Canvas& cv, const char* s, uint32_t c, int alpha, Align side, float ls) {
    const int w = Canvas::measure(F::kDisplay600_16, s, ls) + 18, x = side == Align::Left ? 15 : kWidth - 15 - w;
    cv.fill(x, 90, w, 27, 0x0c0e18, alpha, 6);
    cv.text(F::kDisplay600_16, side == Align::Left ? x + 9 : x + w - 9, 95, s, c, side, ls);
}
void note(Canvas& cv, const char* s) {
    if (*s) noteOn(cv, s, kCapInk, 170, Align::Left, kLs06);
}
static int tagW(const char* s) { return Canvas::measure(F::kDisplay600_16, s, kLs06) + 20; }
void sleeveTag(Canvas& cv, int right, int y, const char* s, uint32_t c) {
    const int tw = tagW(s);
    cv.fill(right - tw, y, tw, 26, c, 255, 3);
    cv.text(F::kDisplay600_16, right - tw / 2, y + 2, s, kDark, Align::Center, kLs06);
}
constexpr char kOnTrial[] = GLYPH_OK " KEEPS IT";
void trialTag(Canvas& cv, int right, int y) { sleeveTag(cv, right, y, kOnTrial, kAmber); }
int trialTagW() { return tagW(kOnTrial); }
void drawNeeds(Canvas& cv, const char* what, uint32_t acc) {
    if (what) noteOn(cv, Text().add("NEEDS ").add(what).c_str(), acc, 235, Align::Right, 0);
}

bool hearsLive(Text& t, const Project& pj) {
    if (!hearsNothing(pj)) return false;
    sayHears(t, pj);
    t.add(" IS LIVE: TURN HEARS");
    return true;
}

void nothingFrom(Text& t, const Project& pj) {
    t.add("NOTHING FROM ");
    sayHears(t, pj);
    t.add(" YET");
}

void footer(Canvas& cv, const char* s) {
    const int y = kMainTop + textTopFromBaseline(F::kDisplay600_16, kFootBase);
    cv.fill(16, y - 3, Canvas::measure(F::kDisplay600_16, s) + 16, 25, 0x0c0e18, 170, 6);
    cv.text(F::kDisplay600_16, 24, y, s, kCapInk);
}

constexpr uint32_t kLimelight = 0xffd68a;

// In from the right one after the other, then into the foot.
static void drawDeal(Canvas& cv, uint32_t ms) {
    constexpr int kCards = 8, kW = 36, kH = 51, kBand = 12, kFrom = 60, kFoot = kSideY - 6;
    constexpr float kEach = 70.0f, kFly = 380.0f, kStay = 900.0f, kSink = 200.0f;
    static_assert(kEach * (kCards - 1) + kStay + kSink <= (float)Moments::kDealMs, "the last card is gone in time");
    for (int i = 0; i < kCards && ms < Moments::kDealMs; ++i) {
        const float t = (float)ms - kEach * (float)i;
        if (t < 0.0f || t >= kStay + kSink) continue;
        const float left = t < kFly ? 1.0f - t / kFly : 0.0f, out = left * left,
                    gone = t > kStay ? (t - kStay) / kSink : 0.0f;
        const int x = kFrom + (kWidth - 2 * kFrom - kW) * i / (kCards - 1) + jr(out * (float)kWidth),
                  h = kH - jr(gone * gone * kH);
        if (h <= 0 || x >= kWidth) continue;
        const int y = kFoot - h - jr(40.0f * left * (1.0f - left));
        cv.fill(x + 3, y + 3, kW, h, kDark, 120, 4);
        cv.fill(x, y, kW, h, kCardStock, 255, 4);
        cv.fill(x + 3, y + 3, kW - 6, h < kBand + 3 ? (h > 3 ? h - 3 : 0) : kBand, kPartHex[i], 255, 2);
    }
}

// In whole rows of the screen's tiles: a picture sends only the few rows that changed.
void drawMoments(Canvas& cv, const UiFrameState& f, bool scene) {
    constexpr int kRow = 20, kRows = kHeight / kRow, kBands = 5;   // board/Lcd.h's tiles
    const Moments& m = f.moments;
    if (m.shade > 0.0f) {
        constexpr float kSteps = 5.0f, kAfter = 1.2f;
        for (int r = 0; r < kRows; ++r) {
            const float in = m.shade * (1.0f + kAfter) - kAfter * (float)r / kRows,
                        deep = in <= 0.0f ? 0.0f
                : in >= 1.0f              ? 1.0f
                                          : (float)(int)(in * kSteps) / kSteps;
            const int a = jr(deep * (scene ? 115.0f : 55.0f) * (1.0f - (float)r / (kRows + 3)));
            if (a > 0) cv.fill(0, r * kRow, kWidth, kRow, kDark, a);
        }
    }
    constexpr int kEach = 18, kTail = kEach * kBands;
    int foot = kHeight, head = kHeight;
    if (m.drop < Moments::kSweepMs) {
        const float t = (float)m.drop / Moments::kSweepMs;
        head = kHeight - 2 * kEach - jr(t * (1.6f - 0.6f * t) * (float)(kHeight + kTail - 2 * kEach));
        foot = head + kTail < kHeight ? head + kTail : kHeight;
    }
    // The higher the row the less, down to the least the screen can show. kStep: what Canvas tells apart.
    constexpr int kStep = 8, kLeast = 2 * kStep, kSwell = 9;   // kSwell: the rows PEAK's beat reaches
    constexpr uint32_t kFaint = 0xffb060;
    const auto lit = [](float in, int up, int rows, int most) {   // `up`: rows from the foot
        constexpr float kAfter = 1.2f;
        const float far = (float)up / (float)(rows - 1), on = in * (1.0f + kAfter) - kAfter * far;
        const int a = on <= 0.0f || up >= rows
            ? 0
            : (int)(((float)most - (float)(most - kLeast) * far) * (on < 1.0f ? on : 1.0f)) / kStep * kStep;
        return a < kLeast ? 0 : a;
    };
    for (int r = 0; r < kRows && r * kRow < foot; ++r) {
        const int climb = lit(m.climb, kRows - 1 - r, kRows, 110), swell = lit(m.swell, kRows - 1 - r, kSwell, 80),
                  a = climb > swell ? climb : swell;
        if (a)
            cv.fill(0, r * kRow, kWidth, (r + 1) * kRow < foot ? kRow : foot - r * kRow,
                    a == kLeast ? kFaint : kLimelight, a);
    }
    if (m.drop < Moments::kSweepMs)
        for (int k = 0; k < kBands; ++k)
            cv.fill(0, head + k * kEach, kWidth, kEach, kLimelight, 190 * (kBands - k) / kBands);
    if (m.song < Moments::kAcrossMs) {
        constexpr int kEach = 30;
        head = jr((float)m.song / Moments::kAcrossMs * (float)(kWidth + kBands * kEach));
        for (int k = 0; k < kBands; ++k)
            cv.fill(head - (k + 1) * kEach, 0, kEach, kHeight, kLimelight, 190 * (kBands - k) / kBands);
    }
    drawDeal(cv, m.deal);
}

}   // namespace gfx::page
