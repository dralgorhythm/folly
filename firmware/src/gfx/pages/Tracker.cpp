#include "app/StepNote.h"
#include "gfx/TrackerLayout.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// TRACKER: STEP's third view. A row is a step, a column a lane, and a page 16 rows that stay put: only the playhead moves (docs/TRACKER.md)

struct PopRow {
    Canvas& cv;
    int x, y;
    void line(int k, const char* label, const char* value, uint32_t col, const char* tag) const {
        const int ry = y + 36 + k * 25;
        cv.text(F::kDisplay600_16, x + 12, ry, label, kDim, Align::Left, kLs04);
        cv.text(F::kMono400_16, x + 100, ry, value, col, Align::Left, 0, kPopW - 112 - (tag ? 28 : 0));
        if (tag) cv.text(F::kDisplay600_16, x + kPopW - 12, ry, tag, kDim, Align::Right, kLs04);
    }
};

// What the knobs and the sequencer have: nothing is worked out twice. The notes come from stepPitches().
static void drawPopover(Canvas& cv, const Ui& ui, uint32_t acc, const Box& b) {
    const LaneHead& ln = ui.lane();
    const Project& pj = ui.project();
    const int li = ui.sel();
    const bool smp = samplerOf(pj, li);
    StepView st = stepView(ui.pattern(), li, ui.cursor(), false, smp);
    const bool on = st.on;
    st.c.note = (int8_t)ui.trackerNote();
    cv.fill(b.x, b.y, b.w, b.h, kStepOff, 255, 6);
    cv.stroke(b.x, b.y, b.w, b.h, 2, acc, false, 255, 6);
    Text head;
    head.add("STEP ").num(ui.cursor() + 1).add(GLYPH_DOT "LANE ").num(ui.sel() + 1);
    cv.text(F::kDisplay600_16, b.x + 12, b.y + 8, head.c_str(), acc, Align::Left, kLs04);
    Text side;
    if (!on) side.add("EMPTY");
    else if (ui.trackerRow() >= ln.len) side.add("REPEAT");
    if (st.nLocks) { if (!side.empty()) side.ch(' '); side.add("LK").num(st.nLocks); }
    cv.text(F::kDisplay600_16, b.x + b.w - 12, b.y + 8, side.c_str(), st.nLocks ? kLock : kDim, Align::Right, kLs04);
    const PopRow pr{cv, b.x, b.y};
    Text foot;
    uint32_t footCol = kDim;
    if (ui.trackerStop()) { foot.add("STOPPED: THE LIMIT IS ").sgn(ui.trackerStop() * 24); footCol = kWarn; }
    Text v;
    if (smp) {
        Text name, folder;
        bool pending = false;
        ui.trackerSample(name, folder, pending);
        const int slice = st.slice;
        pr.line(0, "SAMPLE", name.c_str(), pending ? kAmber : kInk, nullptr);
        pr.line(1, "FOLDER", folder.c_str(), kRoVal, nullptr);
        v.sgn(st.c.note).add(" st");
        pr.line(2, "PITCH", v.c_str(), kInk, nullptr);
        v.clear();
        v.sgn(st.c.note / 12);
        pr.line(3, "OCTAVE", v.c_str(), kInk, nullptr);
        v.clear();
        if (slcMode(pj, li) == SLICE_OFF) v.add("-");
        else if (slice > 0) v.num(slice);
        else v.add("AUTO");
        pr.line(4, "SLICE", v.c_str(), slice > 0 ? kLock : kRoVal, nullptr);
        if (foot.empty()) { if (st.chord) foot.add("PLAYS A CHORD: ").add(kChords[st.chord].name); else foot.add(GLYPH_KNOB).add(" + STEP SAMPLE: ANOTHER FOLDER"); }
    } else {
        int notes[kMaxChordNotes];
        const int n = stepPitches(pj, ui.pattern(), li, smp, st, notes);
        const int played = stepPitch(pj, ln, pj.sounds[li].role, st.c.note);   // (-1: a CHORD lane, it follows the chord)
        if (played >= 0) trackerNoteName(v, played, pj);
        v.add("  ");
        if (!stepDegree(pj, ln, pj.sounds[li].role, st.c.note, v)) v.sgn(st.c.note);
        pr.line(0, "NOTE", v.c_str(), kInk, nullptr);
        v.clear();
        if (played >= 0) v.num(floorDiv(played, 12) - 1); else v.add("-");
        pr.line(1, "OCTAVE", v.c_str(), kInk, nullptr);
        Str<16> name;
        stepChordName(pj, ui.pattern(), li, st.c.note, st.chord, name);
        pr.line(2, "CHORD", name.c_str(), kInk, nullptr);
        v.clear();
        if (st.chord) v.num(st.inv); else v.add("-");
        pr.line(3, "INVERT", v.c_str(), st.chord ? kInk : kRoVal, nullptr);
        v.clear();
        if (played < 0) v.add("-");
        else for (int i = 0; i < n; ++i) { if (i) v.ch(' '); noteName(v, notes[i], pj); }
        pr.line(4, "NOTES", v.c_str(), acc, nullptr);
        const int need = ln.arp.mode ? 1 : n, have = pj.sounds[li].voices;
        if (foot.empty() && need > have) { foot.add("CHORD ").num(need).add(" NOTES > ").num(have).add(" VOICES"); footCol = kWarn; }
        if (foot.empty() && ln.arp.mode) foot.add("ARP ").add(kArpModes[ln.arp.mode]).add(" x").num(kArpRates[ln.arp.rate]).add(" OCT").num(ln.arp.oct);
        if (foot.empty() && ui.inScale()) foot.add("STAYS IN ").add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name);
    }
    cv.text(F::kDisplay600_16, b.x + 12, b.y + b.h - 30, foot.c_str(), footCol, Align::Left, kLs02, b.w - 24);
}

// A CHORD lane's note in the four letters a cell has: R, 3 or 5, and the octave ("5-1")
static void chordTone(const Project& pj, const LaneHead& ln, uint8_t role, int note, Str<8>& out) {
    Text t;
    stepDegree(pj, ln, role, note, t);
    out.ch(t.c_str()[0]);
    const char* oct = t.c_str();
    while (*oct && *oct != ' ') ++oct;
    if (*oct) out.add(oct + 1);
}

void drawTracker(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& pat = ui.pattern();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const int rows = ui.trackerRows(), r0 = ui.trackerRow() / kTrackerRows * kTrackerRows, shown = rows - r0 < kTrackerRows ? rows - r0 : kTrackerRows;
    const int ph = tp.playing && tp.shownStep >= 0 && rows > 0 ? tp.shownStep % rows : -1;
    const int ty = (kTrackRowH - F::kMono400_16.lineHeight()) / 2 - 1;   // (a capital in the middle, and a line under it clear of the outline)
    // the lanes' heads: as on PLAY, number, part, root or sample
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& ln = pat.lanes[li];
        const bool mute = !ui.laneHeard(li);
        const uint32_t lc = kPartHex[li];
        const bool sel = li == ui.sel();
        const int x = kTrackX + li * kTrackColW;
        // its number on its colour, and its note or the first word of its sample
        constexpr int kChipW = 24;
        Str<4> no;
        no.num(li + 1);
        cv.fill(x + 3, 93, kChipW, 20, lc, mute ? 90 : 255, 3);
        cv.text(F::kDisplay600_16, x + 3 + kChipW / 2, 92, no.c_str(), mute ? kInk : kDark, Align::Center);
        Text nt;
        if (mute) nt.ch('M');
        else if (samplerOf(pj, li)) {
            sampleName(nt, ui, li);
            for (int k = 0; k < nt.n; ++k) if (nt.s[k] == ' ') { nt.s[nt.n = k] = 0; }
        } else noteName(nt, ln.root, pj);
        fitText(cv, x + kChipW + 8, 92, kTrackColW - kChipW - 12, nt.c_str(), mute ? kWarn : sel ? kWhite : kRoVal);
        if (sel) cv.fill(x + 2, 116, kTrackColW - 4, 2, acc);
    }
    if (rows > kTrackerRows) {
        Str<8> pg;
        pg.num(r0 / kTrackerRows + 1).ch('/').num((rows + kTrackerRows - 1) / kTrackerRows);
        cv.text(F::kMono400_16, kTrackX - 6, 92, pg.c_str(), kDim, Align::Right);
    }
    // the bar's beats, and the playhead: a row on the page, the only thing that moves while it plays
    for (int r = 0; r < shown; r += 4) cv.fill(0, kTrackY + r * kTrackRowH, kWidth, kTrackRowH, kStepB4);
    if (ph >= r0 && ph < r0 + kTrackerRows) cv.fill(0, kTrackY + (ph - r0) * kTrackRowH, kWidth, kTrackRowH, kRowNow);
    for (int r = 0; r < shown; ++r) {
        const int row = r0 + r;
        const int y = kTrackY + r * kTrackRowH;
        Str<4> no;
        no.num(row + 1);
        cv.text(F::kMono400_16, kTrackX - 6, y + ty, no.c_str(), row == ph ? kWhite : r % 4 == 0 ? kRoVal : kDim, Align::Right);
        for (int li = 0; li < kLanes; ++li) {
            const LaneHead& ln = pat.lanes[li];
            if (!ln.len) continue;
            const int i = row % ln.len, x = kTrackX + li * kTrackColW;
            const bool rep = row >= ln.len, smp = samplerOf(pj, li);
#if DBOY_RIDE
            const bool apart = ownRate(ln) != PR_NORMAL || rideOf(ln);
#else
            const bool apart = ownRate(ln) != PR_NORMAL;
#endif
            if (apart && ph >= 0) {   // at a RATE of its own: the playhead's light is where this lane is, not on the row the others play
                const bool here = i == (int)stepSounding(tp, ln);
                if (here != (row == ph)) cv.fill(x, y, kTrackColW, kTrackRowH, here ? kRowNow : r % 4 == 0 ? kStepB4 : kScreenBg);
            }
            const StepView st = stepView(pat, li, i, tp.fill, smp);
            const bool on = st.on;
            const int a = rep ? kOpacityOff : !ui.laneHeard(li) ? kOpacity60 : 255;
            if (!on) {
                cv.text(F::kMono400_16, x + 6, y + ty, "---  --", kOffText, Align::Left, 0, 0, rep ? kOpacityOff : 255);
                continue;
            }
            Str<8> note;
            if (smp) { note.ch(st.c.note < 0 ? '-' : '+'); note.pad(st.c.note < 0 ? -st.c.note : st.c.note, 2); }
            else if (stepPitch(pj, ln, pj.sounds[li].role, st.c.note) >= 0) trackerNoteName(note, stepPitch(pj, ln, pj.sounds[li].role, st.c.note), pj);
            else chordTone(pj, ln, pj.sounds[li].role, st.c.note, note);
            cv.text(F::kMono400_16, x + 5, y + ty, note.c_str(), mix(kPartHex[li], kWhite, 200), Align::Left, 0, 0, a);
            Str<4> vel;
            vel.num(st.c.vel);
            cv.text(F::kMono400_16, x + 74, y + ty, vel.c_str(), kCellText, Align::Right, 0, 0, a);
            // the marks: locks in the lock's colour, as PLAY has them; under them a chord, or a sample or slice of the step's own
            if (st.nLocks) cv.fill(x + 78, y + 4, 6, 5, kLock, a, 1);
            const bool own = smp ? st.smpOwn >= 0 || st.slice > 0 : st.chord != 0;
            if (own) cv.fill(x + 78, y + 11, 6, 5, kWhite, a, 1);
        }
    }
    // outlines on top, as in STEP: the cursor (white, solid) and an open lock (lime, dashed)
    const Box cur = trackerCell(ui.sel(), ui.trackerRow() - r0);
    cv.stroke(cur.x, cur.y, cur.w, cur.h, 2, kWhite, false, 255, 3);
    if (ui.lockOpen()) {
        const LaneHead& ln = pat.lanes[ui.lockLane()];
        for (int r = 0; r < shown; ++r)
            if (ln.len && (r0 + r) % ln.len == ui.lockIdx()) { const Box b = trackerCell(ui.lockLane(), r); cv.stroke(b.x + 1, b.y + 1, b.w - 2, b.h - 2, 2, kLock, true, 255, 3); }
    }
    // two pages: which one this is, and where the playhead is when it is on the other
    if (rows > kTrackerRows)
        for (int i = 0; i < rows; ++i) {
            const int x = kTrackX + i * 900 / rows, w = kTrackX + (i + 1) * 900 / rows - x - 1;
            cv.fill(x, kMainTop + 1, w, 4, i == ph ? kWhite : i >= r0 && i < r0 + kTrackerRows ? mix(acc, kScreenBg, 150) : kStepB4);
        }
    if (ui.popover()) drawPopover(cv, ui, acc, popoverBox(cur));
}

}  // namespace gfx::page
