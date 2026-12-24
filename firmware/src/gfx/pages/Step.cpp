#include "app/ChordSound.h"
#include "app/Slides.h"
#include "app/StepNote.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

#if !DBOY_HOUSE
// STEP: one lane, 8 steps a page. The first face draws them as notes; the last (CHORD + ARP, SAMPLES) is five rows of values.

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

// The whole lane in a line, the page on screen marked.
static void drawLaneStrip(Canvas& cv, const Ui& ui, const TransportView& tp, int y, uint32_t lc, uint32_t acc, int ph) {
    const LaneHead& ln = ui.lane();
    const int s0 = ui.stepPage() * 8;
    const float sw = (912.0f - 2.0f * (ln.len - 1)) / ln.len;
    for (int i = 0; i < ln.len; ++i) {
        const int x = jr(24 + i * (sw + 2)), w = jr(24 + i * (sw + 2) + sw) - x;
        const bool on = playsOwnSteps(ln) && stepPlays(ui.pattern(), ui.sel(), i, tp.fill), pg = i >= s0 && i < s0 + 8;
        cv.fill(x, y, w, 14, i == ph ? kWhite : on ? lc : 0x1d1814, on && i != ph ? 204 : 255, 1);
        if (pg) cv.fill(x, y - 3, w, 3, acc);
    }
}

// The glides of the eight steps on screen (SLIDE), and how far each picture of one has come: a knob that takes hold of the next note, or lets it go, does
// it over a few pictures.
struct Slides {
    static constexpr int kCols = 8, kWhole = 1000;   // eight steps a page
    NoteSlide note[kCols][kMaxChordNotes];
    int16_t eased[2 * kCols];   // of each step: how much of its glide there is, of kWhole; then how long it takes, ms
    bool any = false;           // the lane can glide
    float stepMs;
    Slides(const Ui& ui, const TransportView& tp, int energy) {
        const Ground& g = ui.pattern();
        const Project& pj = ui.project();
        const int li = ui.sel(), s0 = ui.stepPage() * kCols;
        stepMs = app::stepMs(pj, g, li);
        any = laneSlides(pj, g, li);
        const int left = ui.lane().len - s0, n = left < kCols ? left : kCols;   // (the length is read once: a song can land between)
        ChordPlace chords;
        if (tp.playing && tp.shownStep >= 0 && &g == &pj.grounds[tp.pat]) {
            const int now = tp.chordBar * cap::kStepsPerBar + tp.shownStep % cap::kStepsPerBar;
            chords = {now - (int)((uint32_t)tp.gstep + 24u * (uint32_t)ui.lane().len - liftOf(tp, ui.lane()).first), tp.chordBar, tp.chordDegree, tp.chordFlags};
        }
        slidesOf(pj, g, ui.samples(), li, chords, tp.fill, energy, s0, n, note);
        for (int c = 0; c < kCols; ++c) {
            eased[c] = 0;
            for (const NoteSlide& k : note[c]) if (k.on) eased[c] = kWhole;
            eased[kCols + c] = c < n ? (int16_t)slideOn(g, pj, li, s0 + c) : (int16_t)0;
        }
        ui.easedSlides(eased, 2 * kCols);
        // one that lets go goes back over the way it had: from where, and to where, is kept until it is gone
        static NoteSlide kept[kCols][kMaxChordNotes];
        static const void* whose = nullptr;
        static int page = -1;
        const bool same = whose == &stepAt(g, li, 0) && page == s0;
        whose = &stepAt(g, li, 0);
        page = s0;
        for (int c = 0; c < kCols; ++c) {
            bool on = false;
            for (const NoteSlide& k : note[c]) on |= k.on;
            for (int k = 0; k < kMaxChordNotes; ++k) {
                NoteSlide &now = note[c][k], &was = kept[c][k];
                if (!same) was = NoteSlide();
                if (!on && eased[c] > 0) { now.on = was.on; now.from = was.from; }
                if (now.until < 0 && was.until >= 0 && part(intoOf(c, was.until)) > 0.0f) now.until = was.until;
                was = now;
            }
        }
    }
    // The step, on this page or after it, that a note of step c goes on into
    static int intoOf(int c, int until) { return c + (until + kSlideUnits / 2) / kSlideUnits; }
    float part(int c) const { return c < kCols ? (float)eased[c] / kWhole : 1.0f; }   // (on another page: all of it)
    int across(int c, int pitch) const { return jr((float)eased[kCols + c] / stepMs * (float)pitch); }   // px, on steps `pitch` apart
};

// The way into a note: a band `h` thick from height `from` at x to height `to`, `run` px later, and level to x + w. `glow`: its light over and under it, in
// two layers, and down to `floor` (0: none)
static void drawBend(Canvas& cv, int x, int w, float from, float to, int run, int h, uint32_t col, uint32_t light, int alpha, int glow, int floor, bool dashed) {
    constexpr int kPx = 2, kMost = kWidth / kPx, kLayers = 2;
    int16_t *const top = gColumns.a, *const foot = gColumns.b, *const lo = gColumns.a + kMost, *const hi = gColumns.b + kMost;   // (at two px a column each half has room)
    uint8_t* const pick = gColumns.pick;
    const int n = (w + kPx - 1) / kPx < kMost ? (w + kPx - 1) / kPx : kMost;
    const float r = 0.5f * (float)h;
    const auto at = [&](int px) { return from + (to - from) * (run > 0 ? slidePart((float)px / (float)run) : px >= 0 ? 1.0f : 0.0f); };
    for (int i = 0; i < n; ++i) {   // a round brush of the band's thickness led along the way: as thick on a steep bend as on a level
        float a = 1e6f, b = -1e6f;
        for (int d = -(int)r; d <= (int)r; d += kPx) {
            const float y = at(i * kPx + d), reach = i * kPx > run + (int)r ? r : sqrtf(r * r - (float)(d * d));
            a = fminf(a, y - reach);
            b = fmaxf(b, y + reach);
        }
        top[i] = (int16_t)jr(a);
        foot[i] = (int16_t)jr(b);
        pick[i] = 0;
    }
    if (floor) {
        for (int i = 0; i < n; ++i) { lo[i] = (int16_t)((top[i] + foot[i]) / 2); hi[i] = (int16_t)floor; }
        cv.columns(x, lo, hi, pick, n, light, light, kPx, alpha / 5);
    }
    for (int far = 1; glow && far <= kLayers; ++far) {
        for (int i = 0; i < n; ++i) { lo[i] = (int16_t)(top[i] - far * glow); hi[i] = (int16_t)(foot[i] + far * glow); }
        cv.columns(x, lo, hi, pick, n, light, light, kPx, alpha / 5);
    }
    cv.columns(x, top, foot, pick, n, col, col, kPx, alpha);
    if (!dashed) return;
    for (const int16_t* edge : {(const int16_t*)top, (const int16_t*)foot}) {   // a note that may not play: its outline in dashes
        for (int i = 0; i < n; ++i) { const bool ink = i / 3 % 2 == 0; lo[i] = (int16_t)(edge[i] - (edge == foot ? 2 : 0)); hi[i] = (int16_t)(lo[i] + (ink ? 2 : 0)); }
        cv.columns(x, lo, hi, pick, n, light, light, kPx);
    }
}

// The steps as notes on a field, a column each: a block as high up as its note, as long as its gate (past its column when the note rings on) and
// as thick and bright as it is loud, in a light that stands above and below it as far as it is loud. A chord is a block per note, a ratchet a block per hit. A nudged note stands off its line, tied to it.
// A chance under 100% or a condition makes the block see-through in a dashed outline, with the words over it; a step its ENERGY window or PLAYS
// leaves out right now is nearly gone. The window's levels are four bars in the step's key. A step that is off keeps a thin mark where its note would be (the picked one, a dashed block), and a
// keyboard on its side at the left holds the picked step's notes down. The knobs have the picked step's numbers.
static void addChord(Text& t, const Ui& ui, const StepView& st) {   // the chord you hear, by name
    Str<16> name;
    stepChordName(ui.project(), ui.pattern(), ui.sel(), st.c.note, st.chord, name);
    t.add(name.c_str());
}

static void drawNotes(Canvas& cv, const Ui& ui, const TransportView& tp, const Slides& slides, int energy, uint32_t lc, uint32_t acc, int ph) {
    constexpr int kCols = 8, kColX = 110, kPitch = 104, kColW = 98;   // eight steps a page
    constexpr int kChipY = 134, kChipH = 28, kTop = 166, kBot = 384, kFootY = 386, kKeyX = 60, kKeyW = 42, kFootW = kColW - 8;
    const LaneHead& ln = ui.lane();
    const Ground& g = ui.pattern();
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    const int li = ui.sel(), s0 = ui.stepPage() * 8;
    const uint8_t role = pj.sounds[li].role;
    const bool smp = samplerOf(pj, li), heard = playsOwnSteps(ln);   // (a lane that plays something else: its steps are outlines)
    // a step's notes, in semitones over the lane's root; returns how many
    auto notesOf = [&](const StepView& st, int* out) {
        if (smp) { out[0] = st.c.note; return 1; }
        const int n = stepPitches(pj, g, li, smp, st, out);
        for (int k = 0; k < n; ++k) out[k] -= ln.root;
        return n;
    };
    // the field's reach: two octaves up from the octave of the page's lowest note (a sampler: one either side of its own pitch), or as many as it takes
    int lo = 0, hi = 0, notes[kMaxChordNotes];
    bool any = false;
    for (int c = 0; c < kCols && s0 + c < ln.len; ++c) {
        const StepView st = stepView(g, li, s0 + c, tp.fill, smp);
        if (!st.on && s0 + c != ui.cursor()) continue;
        const int n = notesOf(st, notes);
        for (int k = 0; k < n; ++k) {
            lo = any && lo < notes[k] ? lo : notes[k];
            hi = any && hi > notes[k] ? hi : notes[k];
            any = true;
        }
    }
    constexpr int kOctave = 12, kReach = 2 * kOctave;   // semitones
    int base = floorDiv(lo, kOctave) * kOctave;
    if (smp && lo >= -kOctave && hi <= kOctave) base = -kOctave;
    const int span = hi - base > kReach ? hi - base + 2 : kReach;   // (a row or two over a line that takes more: its highest note, loud, is drawn whole)
    --base;   // a row to spare under the lowest octave: a loud note at its foot is drawn whole
    const int rows = span + 2;
    auto rowTop = [&](int semis) { return kBot - (kBot - kTop) * (clampi(semis, base, base + rows - 1) - base + 1) / rows; };
    auto noteY = [&](int semis) { return (rowTop(semis) + rowTop(semis - 1)) / 2 - (semis <= base ? (rowTop(base) - kBot) / 2 : 0); };
    // the field: a row a semitone, the ones out of the scale darker (no scale: the black keys), and in the gutter a keyboard on its side
    // that holds the picked step's notes down
    const StepView picked = stepView(g, li, ui.cursor(), tp.fill, smp);
    const int nPicked = notesOf(picked, notes);
    for (int r = 0; r < rows; ++r) {
        const int semis = base + r, pc = mod(ln.root + semis, kOctave), y = rowTop(semis), h = (r ? rowTop(semis - 1) : kBot) - y;
        const bool black = scaleHas(kScaleMajor, pc) == false, in = pj.scale > 0 ? scaleHas(pj.scale, mod(pc - pj.key, kOctave)) : !black;
        if (smp ? r % 2 == 0 : in) cv.fill(kColX, y, kCols * kPitch - 6, h - 1, kStepOff);
        bool down = false;
        for (int k = 0; k < nPicked; ++k) down = down || notes[k] == semis;
        if (smp) { if (down) cv.fill(kKeyX, y, kKeyW, h - 1, lc, 255, 2); }
        else cv.fill(kKeyX, y, black ? kKeyW * 3 / 5 : kKeyW, h - 1, down ? lc : black ? kCardInk : kCardShade, 255, 2);
        if (mod(semis, kOctave) == 0) {
            cv.fill(kColX, y + h - 1, kCols * kPitch - 6, 1, kTabLine);
            Text t;
            if (smp) t.sgn(semis); else if (Harmony::followOf(ln, role) != Follow::Chord) noteName(t, ln.root + semis, pj);   // (there a name would be one chord's)
            cv.text(F::kMono400_16, 20, clampi(y + h / 2 - 11, kTop, kBot - 21), t.c_str(), kDim);
        }
    }
    for (int c = 0; c < kCols; ++c) {
        const int i = s0 + c, x = kColX + c * kPitch;
        if (i >= ln.len) { cv.text(F::kMono400_16, x + kColW / 2, kChipY + 3, GLYPH_MIDDOT, kOffText, Align::Center); continue; }
        const StepView st = stepView(g, li, i, tp.fill, smp);
        // the step's key: its number, lit when it plays, and its locks
        const bool lit = st.on && heard;
        cv.fill(x, kChipY, kColW, kChipH, lit ? lc : kStepOff, 255, 4);
        if (st.on && !heard) cv.stroke(x, kChipY, kColW, kChipH, 2, mix(lc, kScreenBg, 110), true, 255, 4);
        if (st.ov) cv.stroke(x, kChipY, kColW, kChipH, 3, kWhite, false, 119, 4);
        if (st.on || i == ui.cursor()) cv.fill(x + 4, kChipY + kChipH - 6, (kColW - 8) * st.c.vel / 127, 3, lit ? kDark : kDim, 170);   // how loud, to the click
        if (i == ph) cv.fill(x, kChipY + kChipH - 4, kColW, 4, kWhite, 255, 2);
        Text t;
        t.num(i + 1);
        cv.text(lit ? F::kMono600_18 : F::kMono400_16, x + 10, kChipY + 3, t.c_str(), lit ? kDark : kDim);
        if ((st.on || i == ui.cursor()) && (energyLo(st.c) != EN_BREAK || energyHi(st.c) != EN_PEAK))
            for (int e = EN_BREAK; e <= EN_PEAK; ++e) {
                const int h = 5 + 3 * e;
                cv.fill(x + 36 + 4 * e, kChipY + 19 - h, 3, h, lit ? kDark : kDim, belowWindow(st.c, e) || aboveWindow(st.c, e) ? 60 : 255);
            }
        if (st.nLocks) {
            t.clear();
            t.add("LK").num(st.nLocks);
            const int w = Canvas::measure(F::kDisplay600_16, t.c_str());
            if (st.on) cv.fill(x + kColW - w - 12, kChipY + 4, w + 6, 20, kLock, 255, 2);
            cv.text(F::kDisplay600_16, x + kColW - w - 9, kChipY + 4, t.c_str(), st.on ? 0x1e1c0c : kLock);
        }
    }
    // the notes, over every column so a long one rings across them
    cv.pushClip(kColX, kTop, kCols * kPitch - 6, kBot - kTop);
    for (int c = 0; c < kCols && s0 + c < ln.len; ++c) {
        const int line = kColX + c * kPitch;
        const StepView st = stepView(g, li, s0 + c, tp.fill, smp);
        const int n = notesOf(st, notes);
        if (!st.on && s0 + c != ui.cursor()) { cv.fill(line + 6, noteY(notes[0]) - 1, 26, 3, kOffText, 255, 1); continue; }
        const int hits = ln.arp.mode ? 1 : ratchet(st.c), each = kPitch / hits, gate = gateLen(st.c.gate) * kPitch / kGatePerStep;
        const float joins = slides.part(c);
        const int own = hits > 1 ? clampi(gate, 6, each) - 3 : clampi(gate, 10, kCols * kPitch) - 6;   // (a ratchet's hit is no longer than its share)
        const int off = st.c.micro + leanOf(pj, ln, li), nudged = line + off * kPitch / cap::kTicksPerStep, seen = kColX - own / 2, x = nudged < seen ? seen : nudged;   // (the first step, early: half of it stays on the field)
        const int loud = 6 + liftOf(tp, ln).of(s0 + c, st.c.vel) * 18 / 127, h = n > 1 ? loud * 2 / 3 : loud, top = noteY(notes[n - 1]) - h / 2;
        const uint32_t col = s0 + c == ph ? mix(kWhite, lc, 150) : mix(lc, kScreenBg, 90 + st.c.vel * 165 / 127);   // sounding: it lights up
        const float down = (float)(kBot - kTop) / (float)rows;   // px a semitone
        const auto startOf = [&](int k) {   // the height a note comes from: its own, or, bending, the one before's
            const NoteSlide& s = slides.note[c][k];
            return (float)noteY(notes[k]) + (s.on ? ((float)(ln.root + notes[k]) - s.from) * down * joins : 0.0f);
        };
        if (off) {   // off its line (its NUDGE, the lane's LEAN): the line it left, and how far
            const int bent = jr((float)(startOf(0) - noteY(notes[0]))), y = noteY(notes[0]) + bent, over = top + bent - 6;   // (where the band is when it starts)
            cv.fill(line, over, 2, y + h / 2 + 6 - over, kInk, 150);
            cv.fill(x < line ? x : line, y, x < line ? line - x : x - line, 2, kInk, 150);
        }
        if (!st.on) {   // the picked step, off: the block it would be, so its knobs are seen to turn
            for (int r = 0; r < hits; ++r)
                for (int k = 0; k < n; ++k) cv.stroke(x + r * each, noteY(notes[k]) - h / 2, own, h, 2, mix(lc, kScreenBg, 60 + st.c.prob), true, 255, 3);
            continue;
        }
        const bool out = !heard || belowWindow(st.c, energy) || aboveWindow(st.c, energy) || !condPlays(st.c.cond, energy), always = st.c.prob >= 100 && st.c.cond == COND_ALWAYS;
        const int sure = out ? 26 : st.c.prob < 100 ? 40 + st.c.prob * 3 / 2 : always ? 255 : 190;
        constexpr int kLayers = 2;
        const int glow = 2 + st.c.vel * 18 / 127;   // a layer of the light, px
        // a note that goes on into another ends where that one begins, with no gap; one that is gone into begins at the height it comes from
        const auto endOf = [&](int k, int w) {
            const int until = slides.note[c][k].until;
            if (until < 0) return w;
            const float part = slides.part(Slides::intoOf(c, until));
            return w + jr((float)(until * kPitch / kSlideUnits - w) * part);
        };
        const auto bends = [&](int k) { return slides.note[c][k].on && joins > 0.0f; };
        for (int r = 0; r < hits; ++r) {
            const int hx = x + r * each, w = r == hits - 1 ? endOf(0, own) : own;
            if (r == 0 && bends(0)) {   // (its light goes with it)
                for (int k = 0; k < n; ++k) {
                    const int y = noteY(notes[k]), wide = hits == 1 ? endOf(k, own) : own;
                    drawBend(cv, hx, wide, startOf(k), (float)y, jr((float)slides.across(c, kPitch) * joins), h, col, lc, sure, glow, k == 0 ? kBot : 0, !always);
                }
                continue;
            }
            cv.fill(hx, noteY(notes[0]), w, kBot - noteY(notes[0]), lc, sure / 5);   // its light, down to the floor
            for (int k = 0; !out && k < n; ++k)   // and round it, as far as it is loud: its VELOCITY, seen across the room
                for (int far = 1; far <= kLayers; ++far) cv.fill(hx, noteY(notes[k]) - h / 2 - far * glow, w, h + 2 * far * glow, lc, sure / 5, 3);
            for (int k = 0; k < n; ++k) {
                const int y = noteY(notes[k]) - h / 2;
                cv.fill(hx, y, w, h, col, sure, 3);
                if (out || !always) cv.stroke(hx, y, w, h, 2, out ? mix(lc, kScreenBg, 110) : lc, true, 255, 3);
            }
        }
    }
    // why a step may not sound: when it plays and its chance, a line each over the note (under it where there is no room), on a plate inside its own
    // column, over any note that rings across
    for (int c = 0; c < kCols && s0 + c < ln.len; ++c) {
        const StepView st = stepView(g, li, s0 + c, tp.fill, smp);
        const bool when = st.c.cond != COND_ALWAYS, may = st.c.prob < 100;
        if (!st.on || (!when && !may)) continue;
        constexpr int kLineH = 18, kPlate = 4;
        const int n = notesOf(st, notes), loud = 6 + st.c.vel * 18 / 127, h = n > 1 ? loud * 2 / 3 : loud, top = noteY(notes[n - 1]) - h / 2, foot = noteY(notes[0]) + h / 2;
        const int tall = (when + may) * kLineH + 2, over = top - 3 - tall, under = foot + 3;
        int y = over >= kTop ? over : under + tall <= kBot ? under : kBot - tall;
        const bool out = !heard || belowWindow(st.c, energy) || aboveWindow(st.c, energy) || !condPlays(st.c.cond, energy);
        Text says[2];   // count-ok: when, and how likely
        if (when) condName(says[0], st.c.cond);
        if (may) says[1].num(st.c.prob).ch('%');
        const int x = kColX + c * kPitch + 8, w0 = Canvas::measure(F::kMono400_16, says[0].c_str()), w1 = Canvas::measure(F::kMono400_16, says[1].c_str());
        cv.fill(x - kPlate, y, (w0 > w1 ? w0 : w1) + 2 * kPlate, tall, kScreenBg, 210, 3);
        for (const Text& t : says) {
            if (t.empty()) continue;
            cv.text(F::kMono400_16, x, y - 1, t.c_str(), out ? kDim : kInk);
            y += kLineH;
        }
    }
    cv.popClip();
    // the foot: what each step that plays is called
    for (int c = 0; c < kCols && s0 + c < ln.len; ++c) {
        const int i = s0 + c, x = kColX + c * kPitch;
        const StepView st = stepView(g, li, i, tp.fill, smp);
        Text t;
        if (st.on) {
            if (smp && st.smpOwn >= 0 && st.smpOwn < lib.count) t.add(lib.items[st.smpOwn].name);
            else if (smp) t.sgn(st.c.note);
            else {
                Text note, chord;
                if (stepPitch(pj, ln, role, st.c.note) >= 0) noteName(note, stepPitch(pj, ln, role, st.c.note), pj);   // (a CHORD lane: its tone is its name)
                if (st.chord) { chord.ch(' '); addChord(chord, ui, st); }
                const auto fits = [&](const Text& more) { return Canvas::measure(F::kDisplay600_16, t.c_str()) + Canvas::measure(F::kDisplay600_16, more.c_str()) <= kFootW; };
                if (!stepDegree(pj, ln, role, st.c.note, t)) t.clear(); else if (!note.empty()) t.ch(' ');
                if (!fits(note)) t.clear();   // what there is room for, its note first
                t.add(note.c_str());
                if (fits(chord)) t.add(chord.c_str());
            }
            fitText(cv, x + kColW / 2, kFootY, kFootW, t.c_str(), i == ui.cursor() ? kInk : kCellText, Align::Center);
        }
        if (i == ui.cursor()) cv.stroke(x - 4, kChipY - 4, kColW + 8, kFootY + 21 - kChipY + 6, 3, kWhite, false, 255, 8);
        if (ui.lockOpen() && ui.lockLane() == li && ui.lockIdx() == i) cv.stroke(x - 5, kChipY - 5, kColW + 10, kFootY + 21 - kChipY + 8, 3, kLock, true, 255, 9);
    }
    drawLaneStrip(cv, ui, tp, 424, lc, acc, ph);
}

// What the ARP makes of step `i`, in its cell: a mark a note, as high as it is in the chord over OCT's octaves and as long as its GATE. `part`: how
// much of the step has sounded, of 256, or -1. `slide`: SLIDE, in steps: with a GATE that reaches the next note each goes on into it.
static void drawArp(Canvas& cv, const Arp& arp, int notes, int i, int x, int y, int h, int part, float slide) {
    constexpr int kIn = 7, kW = 84, kH = 6;
    const int count = kArpRates[arp.rate], pool = notes * arp.oct, turn = pool > 1 ? 2 * pool - 2 : 1, now = part < 0 ? -1 : part * count / 256;
    Text t;
    t.num(i + 1);
    cv.text(F::kDisplay600_16, x + kIn, y + 3, t.c_str(), kDark, Align::Left, 0, 0, kOpacity75);
    float was = -1.0f;   // the height the last one had come to
    for (int k = 0; k < count; ++k) {
        const int up = k % turn;
        const int at = arp.mode == 1 ? k % pool : arp.mode == 2 ? pool - 1 - k % pool : arp.mode == 3 ? (up < pool ? up : turn - up) : (int)((uint32_t)(i * 8 + k + 1) * 2654435761u >> 16) % pool;   // count-ok: kArpModes in turn
        const int w = kW * arp.gate / (100 * count);
        const int left = x + kIn + kW * k / count, top = y + h - 9 - (pool > 1 ? at * (h - 30) / (pool - 1) : (h - 20) / 3);
        const uint32_t ink = k == now ? kWhite : kDark;
        const float to = (float)(top + kH / 2);
        if (slide > 0.0f && arp.gate >= 100 && was >= 0.0f && was != to) {   // count-ok: the whole of its share
            const float run = slide * (float)kW;
            drawBend(cv, left, w, was, to, jr(run), kH, ink, ink, 255, 0, 0, false);
            was += (to - was) * slidePart((float)w / run);
        } else {
            cv.fill(left, top, w < 3 ? 3 : w, kH, ink, 255, 2);
            was = to;
        }
    }
}

// SLIDE on the CHORD face: along the STEP row, the line the page's notes make, each as long as its GATE, and how one goes on into the next
static void drawSlideLine(Canvas& cv, const Ui& ui, const TransportView& tp, const Slides& slides, int energy, uint32_t lc, int top, int h) {
    constexpr int kCols = Slides::kCols, kX = 110, kPitch = 104, kColW = 98, kThick = 6, kOver = 26, kUnder = 9;
    const LaneHead& ln = ui.lane();
    const Ground& g = ui.pattern();
    const int s0 = ui.stepPage() * kCols;
    int lo = 127, hi = 0, note[kCols];
    bool lit[kCols];
    for (int c = 0; c < kCols; ++c) {
        note[c] = -1;
        lit[c] = false;
        if (s0 + c >= ln.len) continue;
        const StepView st = stepView(g, ui.sel(), s0 + c, tp.fill, false);
        lit[c] = st.on;
        if (!st.on || belowWindow(st.c, energy) || aboveWindow(st.c, energy) || !condPlays(st.c.cond, energy)) continue;
        int all[kMaxChordNotes];
        stepPitches(ui.project(), g, ui.sel(), false, st, all);
        note[c] = all[0];
        lo = note[c] < lo ? note[c] : lo;
        hi = note[c] > hi ? note[c] : hi;
    }
    const float each = (float)(h - kOver - kUnder) / (float)(hi - lo > 12 ? hi - lo : 12);   // count-ok: an octave, or as much as it takes
    const auto yOf = [&](float midi) { return (float)(top + h - kUnder) - (midi - (float)lo) * each; };
    const auto line = [&](uint32_t ink) {
        for (int c = 0; c < kCols; ++c) {
            if (note[c] < 0) continue;
            const NoteSlide& s = slides.note[c][0];
            const StepCore& st = stepAt(g, ui.sel(), s0 + c);
            const int gate = gateLen(st.gate) * kPitch / kGatePerStep - 6, w = s.until >= 0 ? s.until * kPitch / kSlideUnits : gate, x = kX + c * kPitch + st.micro * kPitch / cap::kTicksPerStep;
            const float to = yOf((float)note[c]), part = slides.part(c);
            drawBend(cv, x, w > 4 ? w : 4, s.on ? to + (yOf(s.from) - to) * part : to, to, s.on ? jr((float)slides.across(c, kPitch) * part) : 0, kThick, ink, ink, 255, 0, 0, false);
        }
    };
    cv.pushClip(kX, top, kCols * kPitch - 6, h);
    line(lc);
    for (int c = 0; c < kCols; ++c) {   // dark on the steps that are lit
        if (!lit[c]) continue;
        cv.pushClip(kX + c * kPitch, top, kColW, h);
        line(kDark);
        cv.popClip();
    }
    cv.popClip();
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
    const int pages = (ln.len + 7) / 8, s0 = ui.stepPage() * 8, ph = (int)stepSounding(tp, ln);
    const StepView cur = stepView(g, li, ui.cursor(), false, smp);
    // header
    Str<16> lane;
    lane.add("LANE ").num(ui.sel() + 1);
    int x = 24 + cv.text(F::kDisplay700_22, 24, 101, lane.c_str(), acc, Align::Left, 13) + 14;
    Str<16> part;
    part.add(smp ? "SAMPLER" : "SYNTH");
    x += cv.text(F::kDisplay600_16, x, 105, part.c_str(), kDim, Align::Left, kLs04) + 14;
    Text t;
    if (!playsOwnSteps(ln)) {
        if (ln.source == SRC_FOLLOW) t.add("PLAYS LANE ").num(ln.follow + 1);
        else t.add(ln.source == SRC_PHRASE ? "PLAYS A PHRASE" : "PLAYS A WORLD");
        t.add(", NOT THESE STEPS");
    }
    else if (smp) { if (ui.stepSub() == 1) t.add("EDITING STEP ").num(ui.cursor() + 1); }
    else if (ln.arp.mode) t.add("ARP ").add(kArpModes[ln.arp.mode]).add(" x").num(kArpRates[ln.arp.rate]).add(" OCT").num(ln.arp.oct);
    else t.add("ARP OFF");
    const Slides slides(ui, tp, f.energy);
    const uint8_t role = pj.sounds[li].role;
    static const char* const kTabsSynth[] = {"STEPS", "TRACKER", "CHORD + ARP"};   // the faces, in the arrows' order (Views.cpp)
    static const char* const kTabsSmp[] = {"STEPS", "TRACKER", "SAMPLES"};
    const char* const* tabs = smp ? kTabsSmp : kTabsSynth;
    Str<16> pg;
    pg.add("PAGE ").num(ui.stepPage() + 1).ch('/').num(pages);
    const int pageX = 936 - tabsWidth(tabs, 3) - 14;
    const int need = smp || ln.arp.mode ? 1 : stepChordSize(pj, g, li, cur.chord), have = pj.sounds[li].voices;
    Text w;
    int first = 0;
    const int locks = findLocks(g, stepPos(li, ui.cursor()), &first);
    const bool taken = need > 1 && takesChord(pj.sounds[li], &g.locks[first], locks);   // (one FM voice plays the step's chord: nothing to warn of)
    const RootOnly root = need > 1 && !taken ? rootOnly(pj.sounds[li], lib, &g.locks[first], locks) : RootOnly::No;   // (a chord step that plays one note says so)
    if (root != RootOnly::No) w.add("ROOT ONLY: ").add(root == RootOnly::ChordSound ? "THE SOUND IS A CHORD" : "1 VOICE");
    else if (need > have && !taken) w.add("CHORD ").num(need).add(" NOTES > ").num(have).add(" VOICES");
    const auto wide = [](const char* s) { return Canvas::measure(F::kDisplay600_16, s, kLs04) + 14; };
    if (w.empty() || x + wide(t.c_str()) + wide(w.c_str()) <= pageX - wide(pg.c_str()) + 14)   // (the warning comes first)
        x += cv.text(F::kDisplay600_16, x, 105, t.c_str(), kDim, Align::Left, kLs04) + 14;
    if (const int ms = slides.any && playsOwnSteps(ln) ? slideOn(g, pj, li, ui.cursor()) : 0; ms > 0 && w.empty()) {
        t.clear();
        t.add("SLIDE ").num(ms).add(" ms");
        x += cv.text(F::kDisplay600_16, x, 105, t.c_str(), lc, Align::Left, kLs04) + 14;
    }
    if (!w.empty()) x += cv.text(F::kDisplay600_16, x, 105, w.c_str(), kWarn, Align::Left, kLs04) + 14;
    if (!smp) {
        if (pj.scale > 0) {
            Text k;
            k.add("KEY ").add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name);
            if (x + Canvas::measure(F::kDisplay600_16, k.c_str(), kLs04) + 14 <= pageX - Canvas::measure(F::kDisplay600_16, pg.c_str(), kLs04))   // (with a warning there may be no room left: PROJECT has it)
                cv.text(F::kDisplay600_16, x, 105, k.c_str(), kDim, Align::Left, kLs04);
        }
    }
    drawTabs(cv, 936, 101, tabs, 3, ui.face(), acc);
    cv.text(F::kDisplay600_16, pageX, 105, pg.c_str(), kDim, Align::Right, kLs04);

    if (ui.stepSub() == 0) { drawNotes(cv, ui, tp, slides, f.energy, lc, acc, ph); return; }

    // the rows
    enum Row : uint8_t { RStep, RNote, RVel, RProb, RSample, RChord, RInv, RVoicing };
    constexpr int kRows = 5, kCols = 8;   // eight steps a page
    Row rows[kRows];
    if (smp) { Row r[kRows] = {RStep, RSample, RNote, RVel, RProb}; for (int i = 0; i < kRows; ++i) rows[i] = r[i]; }
    else { Row r[kRows] = {RStep, RNote, RChord, RInv, RVoicing}; for (int i = 0; i < kRows; ++i) rows[i] = r[i]; }
    static const char* const kRowNames[] = {"STEP", "NOTE", "VEL", "PROB", "SAMPLE", "CHORD", "INV", "VOICING"};
    constexpr int kRowGap = 5;
    int ry = 136, stepTop = 0, stepH = 0;
    const bool line = slides.any && !ln.arp.mode && playsOwnSteps(ln);   // SLIDE: the STEP row has the notes' line in it
    for (int r = 0; r < kRows; ++r) {
        bool tall = false;
        for (int c = 0; c < kCols; ++c) {
            const int i = s0 + c;
            if (i >= ln.len) continue;
            const StepView sv = stepView(g, li, i, tp.fill, smp);
            if (sv.on && !(!sv.chord && (rows[r] == RInv || rows[r] == RVoicing))) tall = true;
        }
        const int rowH = tall ? 56 : 48;
        if (rows[r] == RStep) { stepTop = ry; stepH = rowH; }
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
                    if (on0 && !smp && ln.arp.mode) { drawArp(cv, ln.arp, st.chord ? stepChordSize(pj, g, li, st.chord) : 1, i, cx, y, h, i == ph ? tp.stepPart : -1, slides.any ? (float)slideOn(g, pj, li, i) / slides.stepMs : 0.0f); break; }
                    if (line && exists) {   // its number and its locks in the corners, the line under them
                        Text t;
                        t.num(i + 1);
                        cv.text(F::kDisplay600_16, cx + 7, y + 3, t.c_str(), fg, Align::Left, 0, 0, kOpacity75);
                        if (!st.nLocks) break;
                        t.clear();
                        t.add("LK").num(st.nLocks);
                        const int w = Canvas::measure(F::kDisplay600_16, t.c_str());
                        if (on0) cv.fill(cx + 98 - w - 11, y + 4, w + 6, 20, kLock, 255, 2);
                        cv.text(F::kDisplay600_16, cx + 98 - w - 8, y + 4, t.c_str(), on0 ? 0x1e1c0c : kLock);
                        break;
                    }
                    it[ni].kind = Item::Big;
                    if (exists) it[ni].text.num(i + 1); else it[ni].text.add(GLYPH_MIDDOT);
                    ++ni;
                    if (exists && (st.nLocks || st.chord || (smp && smpOwn >= 0))) {
                        it[ni].kind = Item::Badges;
                        if (st.nLocks) { it[ni].text.add("LK").num(st.nLocks); it[ni].lockBadge = true; }
                        if (st.chord) { if (!it[ni].text.empty()) it[ni].text.ch('\n'); addChord(it[ni].text, ui, st); }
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
                    if (smp || !stepDegree(pj, ln, role, st.c.note, it[ni].text)) it[ni].text.sgn(st.c.note);   // a KEY or CHORD lane: its degree (H04c)
                    ++ni;
                    if (!smp && stepPitch(pj, ln, role, st.c.note) >= 0) { it[ni].kind = Item::Note; noteName(it[ni].text, stepPitch(pj, ln, role, st.c.note), pj); ++ni; }
                    break;
                case RVel:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.c.vel); ++ni;
                    it[ni].kind = Item::Bar; it[ni].bar = st.c.vel / 127.0f; ++ni;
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
                    it[ni].kind = Item::Small; if (st.chord) addChord(it[ni].text, ui, st); else it[ni].text.ch('-'); ++ni;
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
            constexpr int kInCell = 88, kLineH = 18;   // the room a cell's 98 px leave, and from one of the two lines to the other
            int lines[3] = {1, 1, 1};   // count-ok: a line count an item
            for (int k = 0; k < ni; ++k)
                if (it[k].kind == Item::Small && Canvas::measure(*small, it[k].text.c_str()) > kInCell) lines[k] = 2;
            int total = 0;
            for (int k = 0; k < ni; ++k) total += itemH(it[k]) * lines[k] + (k ? 7 : 0);
            int iy = y + (h - total) / 2;
            for (int k = 0; k < ni; ++k) {
                const Item& m = it[k];
                const int ccx = cx + 49;
                switch (m.kind) {
                    case Item::Big: {
                        const Font& face = Canvas::measure(*big, m.text.c_str()) <= kInCell ? *big : F::kDisplay600_16;
                        cv.text(face, ccx, iy - (face.lineHeight() - 22) / 2, m.text.c_str(), fg, Align::Center, 0, kInCell);
                        break;
                    }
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
                            fitText(cv, ccx, oy - 1, kInCell, a.c_str(), fg, Align::Center);
                            fitText(cv, ccx, oy - 1 + kLineH, kInCell, b.c_str(), fg, Align::Center);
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
                        while (np > 1 && tw > kInCell) tw -= bw[--np] + 8;   // (its chord or sample has a row of its own)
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
        ry += rowH + kRowGap;
    }
    if (line) drawSlideLine(cv, ui, tp, slides, f.energy, lc, stepTop, stepH);
    // the whole lane under the grid, only when the rows leave room for it
    const int stripY = ry - kRowGap + 8 + 4;
    if (kMainTop + kMainH - 14 - stripY >= 14) drawLaneStrip(cv, ui, tp, stripY, lc, acc, ph);
}

#endif

void drawStepMode(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.tracker()) drawTracker(cv, ui, f, acc);
#if DBOY_HOUSE
    else drawHouse(cv, ui, f, acc);
#else
    else drawStep(cv, ui, f, acc);
#endif
}

}  // namespace gfx::page
