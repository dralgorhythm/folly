#include "gfx/pages/Page.h"

namespace gfx::page {

StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp) {
    StepView v;
    const LaneHead& h = g.lanes[lane];
    const int pos = stepPos(lane, i);
    v.c = stepAt(g, lane, i);
    v.ov = stepOn(v.c);
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    v.eu = h.source == SRC_EUCLID && h.len && euclidHit(h.len, k, h.euR, i % h.len);
    v.on = v.eu != v.ov;
    int first = 0;
    const int n = findLocks(g, pos, &first);
    v.nLocks = 0;
    for (int j = 0; j < n; ++j) if (g.locks[first + j].key < kLockStep) ++v.nLocks;
    v.chord = clampi(lockValue(g, pos, lockKeyOfStep(LS_CHORD), 0), 0, kChordCount - 1);
    v.inv = lockValue(g, pos, lockKeyOfStep(LS_INV), 0);
    v.spread = lockValue(g, pos, lockKeyOfStep(LS_SPREAD), 0);
    v.strum = lockValue(g, pos, lockKeyOfStep(LS_STRUM), 0);
    v.smpOwn = smp ? lockValue(g, pos, Panel::kSampleKey, -1) : -1;
    v.slice = smp ? lockValue(g, pos, (uint8_t)(lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE), 0) : 0;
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

// the notes a step plays: its chord on the lane's root, in the project's scale (a sampler: semitones), as the sequencer works them out
int stepPitches(const Project& pj, const LaneHead& l, bool smp, const StepView& st, int* out) {
    const int n = chordNotes((smp ? 0 : l.root) + st.c.note, st.chord, st.inv, st.spread, out);
    for (int i = 0; i < n; ++i) out[i] = smp ? clampi(out[i], -48, 48) : clampi(scaleNote(out[i], pj.key, pj.scale), 0, 127);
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
    cv.fill(x + 2, y + 3, w, h, 0x14110e, kCapShadow, r);
    cv.fill(x, y, w, h, kCapFill, kCapAlpha, r);
    if (lit) {
        cv.fill(x, y, w, h, lit, kCapLitAlpha, r);
        cv.stroke(x, y, w, h, 2, lit, false, 255, r);
    } else {
        cv.stroke(x, y, w, h, 1, kCapEdge, false, kCapEdgeAlpha, r);
    }
}

void drawTabs(Canvas& cv, int right, int y, const char* const* names, int n, int on, uint32_t acc) {
    int w[8], total = 0;   // count-ok: the most tabs a page has
    for (int i = 0; i < n; ++i) { w[i] = Canvas::measure(F::kDisplay600_16, names[i], kLs10) + 22; total += w[i] + (i ? 4 : 0); }
    int x = right - total;
    for (int i = 0; i < n; ++i) {
        if (i == on) cv.fill(x, y, w[i], 29, acc, 255, 4);
        else cv.stroke(x, y, w[i], 29, 1, kTabLine, false, 255, 4);
        cv.text(F::kDisplay600_16, x + 11, y + 4, names[i], i == on ? kDark : kDim, Align::Left, kLs10);
        x += w[i] + 4;
    }
}

int tabsWidth(const char* const* names, int n) {
    int t = 0;
    for (int i = 0; i < n; ++i) t += Canvas::measure(F::kDisplay600_16, names[i], kLs10) + 22 + (i ? 4 : 0);
    return t;
}

int textTopFromBaseline(const Font& f, int baseline) { return baseline - f.ascent; }

void caption(Canvas& cv, const char* s) {   // top right: the top left is the PART label
    cv.text(F::kDisplay600_16, kWidth - 24, kMainTop + textTopFromBaseline(F::kDisplay600_16, 28), s, kDim, Align::Right);
}

void footer(Canvas& cv, const char* s) {
    const int y = kMainTop + textTopFromBaseline(F::kDisplay600_16, kFootBase);
    cv.fill(16, y - 3, Canvas::measure(F::kDisplay600_16, s) + 16, 25, 0x0c0e18, 170, 6);   // it may lie on a scene
    cv.text(F::kDisplay600_16, 24, y, s, kCapInk);
}

}  // namespace gfx::page
