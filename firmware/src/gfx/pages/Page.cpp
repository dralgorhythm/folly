#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"

#include <string.h>

#include "app/LaneNotes.h"

namespace gfx::page {

StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp) {
    StepView v{};
    const LaneHead& h = g.lanes[lane];
    const int pos = stepPos(lane, i);
    v.c = stepAt(g, lane, i);
    v.ov = stepOn(v.c);
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    v.eu = h.source == SRC_EUCLID && h.len && euclidHit(h.len, k, h.euR, i % h.len);
    v.on = v.eu != v.ov;
    v.smpOwn = -1;
    if (!(g.locked[lane] >> i & 1)) return v;   // (most steps have no lock, and to look for one is seven searches: HOME and DECK draw every step of ten lanes)
    int first = 0;
    const int n = findLocks(g, pos, &first);
    const int slice = lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE;
    for (const StepLock *l = g.locks + first, *end = l + n; l < end; ++l) {   // (one walk over them: a search for each was a third of HOME in a song full of locks)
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
int slcMode(const Project& pj, int lane) { return pj.sounds[lane].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE]; }

// the notes a step plays, where a picture puts them (a synth: drawnNotes; a sampler: semitones)
ChordPlace chordPlace(const Ui& ui, const TransportView& tp) {
    if (!tp.playing || tp.shownStep < 0 || &ui.pattern() != &ui.project().grounds[tp.pat]) return {};
    const int now = tp.chordBar * cap::kStepsPerBar + tp.shownStep % cap::kStepsPerBar;
    return {now - (int)((uint32_t)tp.gstep + 24u * (uint32_t)ui.lane().len - liftOf(tp, ui.lane()).first), tp.chordBar, tp.chordDegree, tp.chordFlags, now};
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
            // the next word, with the spaces in front of it
            const char* q = p;
            while (*q == ' ') ++q;
            while (*q && *q != ' ') ++q;
            char word[64];
            int len = (int)(q - p) < 63 ? (int)(q - p) : 63;
            while (len > 0 && len < (int)(q - p) && ((uint8_t)p[len] & 0xC0) == 0x80) --len;   // never split a UTF-8 sequence
            q = p + len;
            for (int i = 0; i < len; ++i) word[i] = p[i];
            word[len] = 0;
            int w = Canvas::measure(*runs[r].f, word, runs[r].ls);
            if (px + w > x + width && px > x) {   // wrap: drop the leading spaces on the new line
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

// The words of `s` that go on one line no wider than w, into `line` (at least one: a single word can be wider). Returns where the next line starts.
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
// Words of `s` laid into lines no wider than w, at most `maxLines` (the last one cut with an ellipsis if the words run on). Returns lines drawn.
int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c, Align a) {
    int lines = 0;
    while (s && *s && lines < maxLines) {
        while (*s == ' ') ++s;
        Str<64> line;
        const char* const next = lineOf(f, w, s, line);
        if (line.empty()) break;
        const bool last = lines == maxLines - 1 && *next;
        cv.text(f, a == Align::Center ? x + w / 2 : x, y + lines * lineH, last ? s : line.c_str(), c, a, 0, w);   // (a single word can be wider than the line)
        ++lines;
        s = next;
    }
    return lines;
}
// A line in the list face; one that is wider than w in the narrower label face, and cut only when that is too wide as well. Returns its width.
int fitText(Canvas& cv, int x, int y, int w, const char* s, uint32_t c, Align a, int alpha) {
    if (Canvas::measure(F::kMono400_16, s) <= w) return cv.text(F::kMono400_16, x, y, s, c, a, 0, 0, alpha);
    return cv.text(F::kDisplay600_16, x, y + 1, s, c, a, 0, w, alpha);
}
int capX(int i) { return kKnobCx[i % 4] - kCapW / 2; }

// A capsule: a soft drop shadow, the translucent body, and a faint edge; `lit` (a colour, 0 none) tints it and draws its edge in that colour.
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

void caption(Canvas& cv, const char* s) {   // top right: the top left is the PART label
    cv.text(F::kDisplay600_16, kWidth - 24, kMainTop + textTopFromBaseline(F::kDisplay600_16, 28), s, kDim, Align::Right);
}

// What a page adds to the place the footer names (Screen.cpp drawPill), top left: which lanes a World plays, why a sound's picture stands still.
void note(Canvas& cv, const char* s) {
    if (!*s) return;
    cv.fill(15, 90, Canvas::measure(F::kDisplay600_16, s, kLs06) + 18, 27, 0x0c0e18, 170, 6);   // a painted sky under it may be pale
    cv.text(F::kDisplay600_16, 24, 95, s, kCapInk, Align::Left, kLs06);
}

void footer(Canvas& cv, const char* s) {
    const int y = kMainTop + textTopFromBaseline(F::kDisplay600_16, kFootBase);
    cv.fill(16, y - 3, Canvas::measure(F::kDisplay600_16, s) + 16, 25, 0x0c0e18, 170, 6);   // it may lie on a scene
    cv.text(F::kDisplay600_16, 24, y, s, kCapInk);
}

// ---- a set's big moments (gfx/Moments.h), as light: in steps an art pixel or more deep, each fainter than the last
constexpr uint32_t kLimelight = 0xffd68a;

// A Round's cards: they come in from the right one after the other, stand along the foot and sink into it.
static void drawDeal(Canvas& cv, uint32_t ms) {
    constexpr int kCards = 8, kW = 36, kH = 51, kBand = 12, kFrom = 60, kFoot = kSideY - 6;
    constexpr float kEach = 70.0f, kFly = 380.0f, kStay = 900.0f, kSink = 200.0f;
    static_assert(kEach * (kCards - 1) + kStay + kSink <= (float)Moments::kDealMs, "the last card is gone in time");
    for (int i = 0; i < kCards && ms < Moments::kDealMs; ++i) {
        const float t = (float)ms - kEach * (float)i;
        if (t < 0.0f || t >= kStay + kSink) continue;
        const float left = t < kFly ? 1.0f - t / kFly : 0.0f, out = left * left, gone = t > kStay ? (t - kStay) / kSink : 0.0f;
        const int x = kFrom + (kWidth - 2 * kFrom - kW) * i / (kCards - 1) + jr(out * (float)kWidth), h = kH - jr(gone * gone * kH);
        if (h <= 0 || x >= kWidth) continue;
        const int y = kFoot - h - jr(40.0f * left * (1.0f - left));
        cv.fill(x + 3, y + 3, kW, h, kDark, 120, 4);
        cv.fill(x, y, kW, h, kCardStock, 255, 4);
        cv.fill(x + 3, y + 3, kW - 6, h < kBand + 3 ? (h > 3 ? h - 3 : 0) : kBand, kPartHex[i], 255, 2);
    }
}

// Frost as a window has it, in art pixels: ferns of ice from the corners and the sides. A stem goes in, its side shoots come after it, all leaning the way it
// grows, and between them the glass is hazed at its very edge.
namespace {
using art::kPx;
constexpr uint32_t kIceShade = 0x3c6488;
struct Fern { uint8_t y, len, late; int8_t lean; };   // where on the side, how far in, how long it waits (of 100), and how it leans: px up (-) or down in 16 of its way
constexpr int kWideArt = kWidth / kPx, kTallArt = kHeight / kPx;
constexpr Fern kFerns[] = {{0, 27, 0, 14}, {9, 24, 12, 5}, {24, 17, 26, 3}, {38, 22, 8, -4}, {51, 12, 34, 2}, {63, 19, 18, 5}, {77, 14, 30, -3}, {89, 25, 6, 3},
                           {103, 13, 28, -5}, {115, 20, 15, 2}, {130, 15, 32, -3}, {143, 23, 10, -5}, {158, 16, 24, -4}, {170, 26, 12, -6}, {179, 29, 0, -14}};
}  // namespace
void drawFrost(Canvas& cv, float frost, FrostOver over) {
    if (frost <= 0.0f) return;
    constexpr int kUnderTop = (kCapTopY + kCapH + 10) / kPx, kFromFoot = kCapBotY / kPx, kMargin = 4;   // beside the knobs, and as far as a page's words leave free
    constexpr int kNote = (90 + 27) / kPx + 6, kFoot = (kMainTop + kFootBase - 24) / kPx - 6;   // beside a note() and a footer()
    for (int side = 0; side < 2; ++side) {
        const auto put = [&](int x, int y, int w, int h, uint32_t c, int a) {   // x from its own side
            if (x + w > 0 && y + h > 0 && y < kTallArt) cv.fill((side ? kWideArt - x - w : x) * kPx, y * kPx, w * kPx, h * kPx, c, a);
        };
        const auto room = [&](int y) {   // how far in a row may have ice
            const bool far = y < kUnderTop || y >= kFromFoot || over == FrostOver::Scene || (over == FrostOver::Sound && y > kNote && y < kFoot);
            return far ? 40 : kMargin;
        };
        for (int y = 0; y < kTallArt; y += 3) {   // the haze, deeper towards the corners
            const int mid = y < kTallArt / 2 ? kTallArt / 2 - y : y - kTallArt / 2, deep = 2 + mid * mid / 1400 + (y * 7 + side * 5) % 11 / 4;
            const int in = jr(frost * (float)(deep < room(y) ? deep : room(y)));
            if (in > 0) { put(0, y, in, 3, kFrost, 72); if (in > 1) put(0, y, in / 2, 3, kFrost, 88); }
        }
        for (int n = 0; n < (int)(sizeof kFerns / sizeof *kFerns); ++n) {
            const Fern& f = kFerns[n];
            const float late = (float)((f.late + side * 7) % 40) / 100.0f, t = (frost - late) / (1.0f - late);
            if (t <= 0.0f) continue;
            const int y0 = f.y + (f.y && f.y < kTallArt - 1 ? side * 5 - 2 : 0);
            const int whole = f.len - side * (n % 3), grown = jr(t * (float)whole);
            for (int x = 0; x < grown; ++x) {
                const int y = y0 + f.lean * x / 16;
                if (x >= room(y)) break;
                put(x, y + 1, 1, 1, kIceShade, 120);   // (or it is lost on a pale wall)
                put(x, y, 1, 1, x + 2 >= grown ? kWhite : kFrost, x + 2 >= grown ? 235 : 215);
                if (x % 3 != 1) continue;
                const int left = whole - x, most = left / 2 < 7 ? left / 2 : 7, out = (grown - x) * 2 / 3;
                for (int up = -1; up <= 1; up += 2)
                    for (int k = 1; k <= most - (up > 0 ? x / 3 % 2 : 0) && k <= out; ++k) {   // a side shoot, at 45 degrees to a level stem
                        const int bx = x + k, by = y + up * k + f.lean * k / 24;
                        if (by < 0 || by >= kTallArt || bx >= room(by)) break;
                        put(bx, by, 1, 1, kFrost, 175 - 12 * k);
                    }
            }
        }
    }
}

// A light or a shade as wide as the page is sent as whole rows of the screen's tiles, so each stays as it is while the edge goes on: a picture sends the few rows
// that changed, not all of them.
void drawMoments(Canvas& cv, const UiFrameState& f, bool scene) {
    constexpr int kRow = 20, kRows = kHeight / kRow, kBands = 5;   // board/Lcd.h's tiles
    const Moments& m = f.moments;
    if (m.shade > 0.0f) {   // the top row first, each in kSteps of its own depth
        constexpr float kSteps = 5.0f, kAfter = 1.2f;   // how long the last row waits, in a row's own time
        for (int r = 0; r < kRows; ++r) {
            const float in = m.shade * (1.0f + kAfter) - kAfter * (float)r / kRows, deep = in <= 0.0f ? 0.0f : in >= 1.0f ? 1.0f : (float)(int)(in * kSteps) / kSteps;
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
    // Up from the foot, and gone where the drop has been. Each row comes in on its own, the foot first, and the higher it is the less it gets, down to the least the
    // screen can show: so the light has no edge, on its way or when it is full. kStep: what Canvas tells apart, a smaller change would only send the row again.
    constexpr int kStep = 8, kLeast = 2 * kStep, kSwell = 9;   // kSwell: the rows PEAK's beat reaches
    constexpr uint32_t kFaint = 0xffb060;   // the least light: the panel has more greens than reds, and limelight this thin looks green on HOME's black
    const auto lit = [](float in, int up, int rows, int most) {   // `up`: rows from the foot
        constexpr float kAfter = 1.2f;   // how long the top row waits, in a row's own time
        const float far = (float)up / (float)(rows - 1), on = in * (1.0f + kAfter) - kAfter * far;
        const int a = on <= 0.0f || up >= rows ? 0 : (int)(((float)most - (float)(most - kLeast) * far) * (on < 1.0f ? on : 1.0f)) / kStep * kStep;
        return a < kLeast ? 0 : a;
    };
    for (int r = 0; r < kRows && r * kRow < foot; ++r) {
        const int climb = lit(m.climb, kRows - 1 - r, kRows, 110), swell = lit(m.swell, kRows - 1 - r, kSwell, 80), a = climb > swell ? climb : swell;
        if (a) cv.fill(0, r * kRow, kWidth, (r + 1) * kRow < foot ? kRow : foot - r * kRow, a == kLeast ? kFaint : kLimelight, a);
    }
    if (m.drop < Moments::kSweepMs)   // up and out at the top, its tail after it
        for (int k = 0; k < kBands; ++k) cv.fill(0, head + k * kEach, kWidth, kEach, kLimelight, 190 * (kBands - k) / kBands);
    if (m.song < Moments::kAcrossMs) {
        constexpr int kEach = 30;
        head = jr((float)m.song / Moments::kAcrossMs * (float)(kWidth + kBands * kEach));
        for (int k = 0; k < kBands; ++k) cv.fill(head - (k + 1) * kEach, 0, kEach, kHeight, kLimelight, 190 * (kBands - k) / kBands);
    }
    drawDeal(cv, m.deal);
}

}  // namespace gfx::page
