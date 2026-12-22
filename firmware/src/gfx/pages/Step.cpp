#include "app/StepNote.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// STEP: one lane, 8 steps per page, five rows

// one cell's contents: a column of items (CSS: flex column, centred, gap 7, line-height 1)
struct Item {
    enum Kind : uint8_t { Big, Small, Note, Badges, Bar } kind;
    Text text;           // Big / Small / Note; Badges: up to three badges separated by '\n'
    float bar = 0;
    bool lockBadge = false;   // the first badge is a lock count
};

static int itemH(const Item& it) {
    switch (it.kind) {
        case Item::Big: return 22;
        case Item::Small: case Item::Note: return 16;
        case Item::Badges: return 21;
        case Item::Bar: return 4;
    }
    return 0;
}

static void drawStep(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const LaneHead& ln = ui.lane();
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const SampleLib& lib = ui.samples();
    const uint32_t lc = kPartHex[li];
    const bool smp = samplerOf(pj, li);
    const int pages = (ln.len + 7) / 8, s0 = ui.stepPage() * 8, ph = tp.playing && tp.shownStep >= 0 ? tp.shownStep % ln.len : -1;
    const StepView cur = stepView(g, li, ui.cursor(), false, smp);
    // header
    Str<16> lane;
    lane.add("LANE ").num(ui.sel() + 1);
    int x = 24 + cv.text(F::kDisplay700_22, 24, 101, lane.c_str(), acc, Align::Left, 13) + 14;
    Str<16> part;
    part.add(smp ? "SAMPLER" : "SYNTH");
    x += cv.text(F::kDisplay600_16, x, 105, part.c_str(), kDim, Align::Left, kLs04) + 14;
    Text t;
    if (smp) { if (ui.stepSub() == 1) t.add("EDITING STEP ").num(ui.cursor() + 1); }
    else if (ln.arp.mode) t.add("ARP ").add(kArpModes[ln.arp.mode]).add(" x").num(kArpRates[ln.arp.rate]).add(" OCT").num(ln.arp.oct);
    else t.add("ARP OFF");
    x += cv.text(F::kDisplay600_16, x, 105, t.c_str(), kDim, Align::Left, kLs04) + 14;
    static const char* const kTabsSynth[] = {"STEPS", "TRACKER", "CHORD + ARP"};   // the faces, in the arrows' order (Views.cpp)
    static const char* const kTabsSmp[] = {"STEPS", "TRACKER", "SAMPLES"};
    const char* const* tabs = smp ? kTabsSmp : kTabsSynth;
    Str<16> pg;
    pg.add("PAGE ").num(ui.stepPage() + 1).ch('/').num(pages);
    const int pageX = 936 - tabsWidth(tabs, 3) - 14;
    if (!smp) {
        const int need = ln.arp.mode ? 1 : kChords[cur.chord].count, have = pj.sounds[li].voices;
        if (need > have) {
            Text w;
            w.add("CHORD ").num(need).add(" NOTES > ").num(have).add(" VOICES");
            x += cv.text(F::kDisplay600_16, x, 105, w.c_str(), kWarn, Align::Left, kLs04) + 14;
        }
        if (pj.scale > 0) {
            Text k;
            k.add("KEY ").add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name);
            if (x + Canvas::measure(F::kDisplay600_16, k.c_str(), kLs04) + 14 <= pageX - Canvas::measure(F::kDisplay600_16, pg.c_str(), kLs04))   // (with a warning there may be no room left: PROJECT has it)
                cv.text(F::kDisplay600_16, x, 105, k.c_str(), kDim, Align::Left, kLs04);
        }
    }
    drawTabs(cv, 936, 101, tabs, 3, ui.face(), acc);
    cv.text(F::kDisplay600_16, pageX, 105, pg.c_str(), kDim, Align::Right, kLs04);

    // the rows
    enum Row : uint8_t { RStep, RNote, RVel, RGate, RProb, RSample, RChord, RInv, RVoicing };
    constexpr int kRows = 5, kCols = 8;   // eight steps a page
    Row rows[kRows];
    if (ui.stepSub() == 1 && smp) { Row r[kRows] = {RStep, RSample, RNote, RVel, RProb}; for (int i = 0; i < kRows; ++i) rows[i] = r[i]; }
    else if (ui.stepSub() == 1) { Row r[kRows] = {RStep, RNote, RChord, RInv, RVoicing}; for (int i = 0; i < kRows; ++i) rows[i] = r[i]; }
    else { Row r[kRows] = {RStep, RNote, RVel, RGate, RProb}; for (int i = 0; i < kRows; ++i) rows[i] = r[i]; }
    static const char* const kRowNames[] = {"STEP", "NOTE", "VEL", "GATE", "PROB", "SAMPLE", "CHORD", "INV", "VOICING"};
    int ry = 138;
    for (int r = 0; r < kRows; ++r) {
        bool tall = false;
        for (int c = 0; c < kCols; ++c) {
            const int i = s0 + c;
            if (i >= ln.len) continue;
            const StepView sv = stepView(g, li, i, tp.fill, smp);
            if (sv.on && !(!sv.chord && (rows[r] == RInv || rows[r] == RVoicing))) tall = true;
        }
        const int rowH = tall ? 56 : 48;
        cv.text(F::kDisplay600_16, 24, ry + (rowH - 21) / 2, rows[r] == RNote && smp ? "PITCH" : kRowNames[rows[r]], kDim, Align::Left, kLs02);
        for (int c = 0; c < kCols; ++c) {
            const int i = s0 + c, cx = 110 + c * 104;
            const bool exists = i < ln.len;
            const StepView st = stepView(g, li, exists ? i : 0, tp.fill, smp);
            const bool on0 = exists && st.on, ov0 = exists && st.ov;
            const bool na = exists && !st.chord && (rows[r] == RInv || rows[r] == RVoicing);
            const bool sm = rows[r] == RSample || rows[r] == RChord || rows[r] == RVoicing;
            const int smpOwn = exists ? st.smpOwn : -1;
            const bool own = rows[r] == RSample && smpOwn >= 0;
            const int h = on0 && !na ? 56 : 48, y = ry + (rowH - h) / 2;
            uint32_t bg = na ? 0x18140f : on0 ? lc : kStepOff;
            uint32_t fg = na ? kOffText : !exists ? kOffText : on0 ? kDark : kCellText;
            if (own && !on0) fg = kWhite;
            cv.fill(cx, y, 98, h, bg, 255, 4);
            // one box-shadow paints (CSS: the last matching rule): own sample, else the playhead underline, else tapped-on
            if (own) cv.stroke(cx, y, 98, h, 2, on0 ? kWhite : lc, false, on0 ? 170 : 255, 4);
            else if (exists && i == ph) cv.fill(cx, y + h - 5, 98, 5, kWhite, 255, 4);
            else if (!na && ov0) cv.stroke(cx, y, 98, h, 3, kWhite, false, 119, 4);
            // the items
            Item it[3];   // count-ok: the most a cell stacks
            int ni = 0;
            const Font* big = on0 && !na ? &F::kMono600_18 : &F::kMono400_16;
            const Font* small = on0 && !na ? &F::kMono600_18 : &F::kMono400_16;
            switch (rows[r]) {
                case RStep:
                    it[ni].kind = Item::Big;
                    if (exists) it[ni].text.num(i + 1); else it[ni].text.add(GLYPH_MIDDOT);
                    ++ni;
                    if (exists && (st.nLocks || st.chord || (smp && smpOwn >= 0))) {
                        it[ni].kind = Item::Badges;
                        if (st.nLocks) { it[ni].text.add("LK").num(st.nLocks); it[ni].lockBadge = true; }
                        if (st.chord) { if (!it[ni].text.empty()) it[ni].text.ch('\n'); it[ni].text.add(kChords[st.chord].name); }
                        if (smp && smpOwn >= 0 && smpOwn < lib.count) {
                            if (!it[ni].text.empty()) it[ni].text.ch('\n');
                            Str<24> w;
                            for (const char* p = lib.items[smpOwn].name; *p && *p != ' '; ++p) w.ch(*p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p);
                            it[ni].text.add(w.c_str());
                        }
                        ++ni;
                    }
                    break;
                case RNote:
                    if (!exists) break;
                    it[ni].kind = Item::Big;
                    if (smp || !stepDegree(pj, ln, st.c.note, it[ni].text)) it[ni].text.sgn(st.c.note);   // a KEY or CHORD lane: its degree (H04c)
                    ++ni;
                    if (!smp && stepPitch(pj, ln, st.c.note) >= 0) { it[ni].kind = Item::Note; noteName(it[ni].text, stepPitch(pj, ln, st.c.note)); ++ni; }
                    break;
                case RVel:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.c.vel); ++ni;
                    it[ni].kind = Item::Bar; it[ni].bar = st.c.vel / 127.0f; ++ni;
                    break;
                case RGate:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.fixed(st.c.gate / 32.0, 2); ++ni;
                    it[ni].kind = Item::Bar; it[ni].bar = st.c.gate / 127.0f; ++ni;
                    break;
                case RProb:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.c.prob); ++ni;
                    break;
                case RSample:
                    if (!exists) break;
                    it[ni].kind = Item::Small;
                    it[ni].text.add(own && smpOwn < lib.count ? lib.items[smpOwn].name : "lane");
                    ++ni;
                    break;
                case RChord:
                    if (!exists) break;
                    it[ni].kind = Item::Small; it[ni].text.add(st.chord ? kChords[st.chord].name : "-"); ++ni;
                    break;
                case RInv:
                    if (na) { it[ni].kind = Item::Big; it[ni].text.add(GLYPH_ENDASH); ++ni; break; }
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.inv); ++ni;
                    break;
                case RVoicing:
                    if (na) { it[ni].kind = Item::Big; it[ni].text.add(GLYPH_ENDASH); ++ni; break; }
                    if (!exists) break;
                    it[ni].kind = Item::Small;
                    it[ni].text.add(st.spread ? "OPEN" : "CLOSE");
                    if (st.strum && !ln.arp.mode) it[ni].text.ch(' ').num(st.strum).add("ms");
                    ++ni;
                    break;
            }
            (void)sm;
            // a small text that does not fit wraps at its space (the sample names): two lines
            int lines[3] = {1, 1, 1};   // count-ok: a line count an item
            for (int k = 0; k < ni; ++k)
                if (it[k].kind == Item::Small && Canvas::measure(*small, it[k].text.c_str()) > 98) lines[k] = 2;
            int total = 0;
            for (int k = 0; k < ni; ++k) total += itemH(it[k]) * lines[k] + (k ? 7 : 0);
            int iy = y + (h - total) / 2;
            for (int k = 0; k < ni; ++k) {
                const Item& m = it[k];
                const int ccx = cx + 49;
                switch (m.kind) {
                    case Item::Big: cv.text(*big, ccx, iy - (big->lineHeight() - 22) / 2, m.text.c_str(), fg, Align::Center); break;
                    case Item::Note:
                        cv.text(F::kMono600_18, ccx, iy - (F::kMono600_18.lineHeight() - 16) / 2, m.text.c_str(), fg, Align::Center, 0, 0, kOpacity75);
                        break;
                    case Item::Small: {
                        const int oy = iy - (small->lineHeight() - 16) / 2;
                        if (lines[k] == 2) {
                            Text a, b;
                            const char* sp = m.text.c_str();
                            while (*sp && *sp != ' ') a.ch(*sp++);
                            if (*sp) ++sp;
                            b.add(sp);
                            cv.text(*small, ccx, oy, a.c_str(), fg, Align::Center);
                            cv.text(*small, ccx, oy + 16, b.c_str(), fg, Align::Center);
                        } else {
                            cv.text(*small, ccx, oy, m.text.c_str(), fg, Align::Center);
                        }
                        break;
                    }
                    case Item::Badges: {
                        // badges side by side, gap 8; a lock count is lime (on a lit step: a lime chip)
                        const char* parts[3];
                        char buf[3][24];
                        int np = 0;
                        const char* p = m.text.c_str();
                        while (*p && np < 3) {   // count-ok: the three badges
                            int l = 0;
                            while (*p && *p != '\n' && l < 23) buf[np][l++] = *p++;   // count-ok: a badge of 23 letters and its end
                            buf[np][l] = 0;
                            parts[np] = buf[np];
                            ++np;
                            if (*p == '\n') ++p;
                        }
                        int bw[3], tw = 0;   // count-ok: the same three badges
                        for (int q = 0; q < np; ++q) { bw[q] = Canvas::measure(F::kDisplay600_16, parts[q]) + (q == 0 && m.lockBadge && on0 ? 6 : 0); tw += bw[q] + (q ? 8 : 0); }
                        int bx = ccx - tw / 2;
                        for (int q = 0; q < np; ++q) {
                            if (q == 0 && m.lockBadge) {
                                if (on0) {
                                    cv.fill(bx, iy, bw[q], 21, kLock, 255, 2);
                                    cv.text(F::kDisplay600_16, bx + 3, iy, parts[q], 0x1e1c0c);
                                } else {
                                    cv.text(F::kDisplay600_16, bx, iy, parts[q], kLock);
                                }
                            } else {
                                cv.text(F::kDisplay600_16, bx, iy, parts[q], fg, Align::Left, 0, 0, kOpacity85);
                            }
                            bx += bw[q] + 8;
                        }
                        break;
                    }
                    case Item::Bar: {
                        cv.fill(cx + 10, iy, 78, 4, 0x14110e, 102, 2);
                        cv.fill(cx + 10, iy, jr(78 * (m.bar > 1 ? 1 : m.bar)), 4, fg, kOpacity75);
                        break;
                    }
                }
                iy += itemH(m) * lines[k] + 7;
            }
            // outlines on top: the cursor (white, solid) and an open lock (lime, dashed)
            if (exists && i == ui.cursor()) cv.stroke(cx - 4, y - 4, 106, h + 8, 3, kWhite, false, 255, 8);
            if (exists && ui.lockOpen() && ui.lockLane() == ui.sel() && ui.lockIdx() == i) cv.stroke(cx - 5, y - 5, 108, h + 10, 3, kLock, true, 255, 9);
        }
        ry += rowH + 6;
    }
    // the whole lane under the grid, the page on screen marked: only when the rows leave room for it (the CSS flex column shrinks
    // it to nothing otherwise)
    const int stripY = ry - 6 + 8 + 4, room = kMainTop + kMainH - 14 - stripY;
    if (room >= 14) {
        const float sw = (912.0f - 2.0f * (ln.len - 1)) / ln.len;
        for (int i = 0; i < ln.len; ++i) {
            const int x = jr(24 + i * (sw + 2)), w = jr(24 + i * (sw + 2) + sw) - x;
            const bool on = stepPlays(g, li, i, tp.fill), pg = i >= s0 && i < s0 + 8;
            cv.fill(x, stripY, w, 14, i == ph ? kWhite : on ? lc : 0x1d1814, on && i != ph ? 204 : 255, 1);
            if (pg) cv.fill(x, stripY - 3, w, 3, acc);
        }
    }
}

void drawStepMode(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.tracker()) drawTracker(cv, ui, f, acc); else drawStep(cv, ui, f, acc);
}

}  // namespace gfx::page
