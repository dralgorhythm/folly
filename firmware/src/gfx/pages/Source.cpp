#include "app/KeyMap.h"
#include "app/PhraseBank.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

// SOURCE (F03): the lane's source in words; on a phrase lane, the phrase as a pixel roll, its neighbours in the scroll dim above and below (what
// the next click either way brings), and the step playing lit. A melodic phrase's hits sit at their notes; a rhythm phrase's on one line, as tall
// as they are loud. A held note runs as long as its gate.
static void drawRoll(Canvas& cv, const Phrase& ph, int x, int y, int w, int h, uint32_t col, int playing, bool melodic) {
    const int n = ph.len ? ph.len : 1;
    const int cw = w / n;
    int lo = 127, hi = -128;
    for (int i = 0; i < n; ++i)
        if (stepOn(ph.steps[i])) { lo = ph.steps[i].note < lo ? ph.steps[i].note : lo; hi = ph.steps[i].note > hi ? ph.steps[i].note : hi; }
    if (!melodic || lo > hi) lo = hi = 0;
    const int rows = hi - lo + 1, rh = rows > 1 ? (h - 8) / rows : h;
    cv.fill(x, y, cw * n, h, kStepOff, 255, 3);
    for (int i = 0; i < n; ++i) {
        const StepCore& s = ph.steps[i];
        if (i && i % cap::kStepsPerBeat == 0) cv.fill(x + i * cw, y, 1, h, kLine);
        if (!stepOn(s)) continue;
        const int len = cw * s.gate / 32 > 3 ? cw * s.gate / 32 : 3;
        const uint32_t c = i == playing ? kInk : col;
        if (melodic && rows > 1) cv.fill(x + i * cw + 1, y + 4 + (hi - s.note) * rh, len - 1, rh > 4 ? rh - 2 : 2, c, 255, 2);
        else {   // a ratchet's hits side by side in its step
            const int th = (h - 8) * s.vel / 127, r = ratchet(s), bw = (cw - 2) / r;
            for (int k = 0; k < r; ++k) cv.fill(x + i * cw + 1 + k * bw, y + h - 4 - th, bw > 3 ? bw - 1 - (r > 1) : 2, th, c, 255, r > 1 ? 1 : 2);
        }
    }
    if (playing >= 0 && playing < n) cv.fill(x + playing * cw, y - 4, cw, 3, kInk);
}

// SOURCE on a step lane (EUCLID or STEPS): the lane's bar as a ring, step 1 at the top and clockwise, each hit a dot in the lane's colour
// (what the sequencer plays: a Euclid rhythm with its tapped steps flipped, doubled under FILL), rests dim, every beat's rest a little
// brighter, the step playing now ringed. The source's name sits in the middle; HITS, ROTATE and LENGTH turn the ring.
static void drawStepRing(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const int n = ln.len;
    constexpr int kCx = kWidth / 2, kCy = kMainTop + kMainH / 2, kR = 140;
    cv.text(F::kDisplay700_22, kCx, kCy - 14, SourceMode::sourceName(SourceMode::sourcePlace(ln)), acc, Align::Center, kLs04);
    if (n <= 0) return;
    const bool smp = samplerOf(ui.project(), li);
    const int playing = f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep % n : -1;
    int hits = 0;
    const int step = (int)(2 * 3.14159265f * kR / n);                       // px between neighbours on the ring
    const int dot = step * 7 / 10 < 22 ? (step * 7 / 10 > 6 ? step * 7 / 10 : 6) : 22;
    for (int i = 0; i < n; ++i) {
        const float a = 2 * 3.14159265f * i / n;
        const int x = kCx + (int)lroundf(kR * sinf(a)), y = kCy - (int)lroundf(kR * cosf(a));
        const bool on = stepView(g, li, i, f.tp.fill, smp).on;
        hits += on;
        const int d = on ? dot : dot / 2 > 4 ? dot / 2 : 4;
        const uint32_t c = on ? kPartHex[li] : i % cap::kStepsPerBeat == 0 ? kOffText : kTabLine;
        cv.fill(x - d / 2, y - d / 2, d, d, c, 255, d / 2);
        if (i == playing) cv.stroke(x - dot / 2 - 5, y - dot / 2 - 5, dot + 10, dot + 10, 2, kInk, false, 255, dot / 2 + 5);
    }
    Str<16> line;
    line.num(hits).add(" IN ").num(n);
    cv.text(F::kMono400_16, kCx, kCy + 14, line.c_str(), kDim, Align::Center);
}

// A lane's last pass along the page, a mark a hit, as HOME draws it but large (app/LaneTrack.h): the pass before stays dim ahead of the playhead
static void drawPass(Canvas& cv, const LaneTrack& tr, int y, int h, uint32_t c) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kBeats = LaneTrack::kPlaces / cap::kStepsPerBeat;
    cv.fill(kX, y, kW, h, kStepOff, 255, 3);
    for (int b = 1; b < kBeats / cap::kStepsPerBeat; ++b) cv.fill(kX + b * kW * cap::kStepsPerBeat / kBeats, y, 1, h, kLine);
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        const int bar = 8 + (v & 0x7f) * (h - 16) / 127;
        cv.fill(kX + 2 + k * kW / LaneTrack::kPlaces, y + h - 4 - bar, 10, bar, v & LaneTrack::kBefore ? mix(c, kStepOff, 90) : c, 255, 2);
    }
}

// SOURCE on a lane a world plays: the world small, its name and the lane's channel beside it, and what the channel just played. WORLD chooses it.
static void drawWorldLane(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    constexpr int kX = 48, kY = kMainTop + 12, kW = 420, kH = 222, kTextX = kX + kW + 32;
    worlds::SlotView v;
    int slot = 0;
    uint8_t channel = 0;
    views::worldOnShow(ui, v, slot, channel);
    const worlds::WorldDesc* d = v.desc;
    const uint32_t lane = kPartHex[ui.sel()];
    cv.fill(kX, kY, kW, kH, kDark, 255, 6);
    if (d && d->draw) {
        cv.pushClip(kX, kY, kW, kH);
        d->draw(v.state, cv, worlds::WorldRect{kX, kY, kW, kH}, acc);
        cv.popClip();
    }
    cv.stroke(kX, kY, kW, kH, 1, kLine, false, 255, 6);
    Text t;
    t.add(d ? d->name : "NO WORLD YET");
    upper(t);
    cv.text(F::kDisplay700_22, kTextX, kY + 60, t.c_str(), acc, Align::Left, kLs04);
    if (d && channel < d->channels && d->channelName[channel]) cv.text(F::kDisplay600_16, kTextX, kY + 96, d->channelName[channel], lane, Align::Left, kLs04);
    Text key;
    key.add(keymap::capOf(Key::Osc1)).add(d ? "  CHANGES THE WORLD" : "  CHOOSES ONE");
    cv.text(F::kDisplay600_16, kTextX, kY + 132, key.c_str(), kDim, Align::Left, kLs04);
    drawPass(cv, f.track[ui.sel()], kY + kH + 16, 92, lane);
}

// SOURCE on a lane that follows another: that lane's last pass, and this one's under it
static void drawFollow(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const int from = ui.pattern().lanes[ui.sel()].follow, lanes[] = {from, ui.sel()};
    if (from >= kLanes) return;
    for (int k = 0; k < 2; ++k) {   // count-ok: the lane followed, then the one that follows
        const int y = kMainTop + 14 + k * 170;
        Text t;
        t.add(k ? "LANE " : "FOLLOWS LANE ").num(lanes[k] + 1);
        cv.text(F::kDisplay600_16, 48, y, t.c_str(), kPartHex[lanes[k]], Align::Left, kLs04);
        drawPass(cv, f.track[lanes[k]], y + 28, 116, kPartHex[lanes[k]]);
    }
}

void drawSource(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    if (ln.source == SRC_EUCLID || ln.source == SRC_STEPS) { drawStepRing(cv, ui, f, acc); return; }
    if (ln.source != SRC_PHRASE) {
        if (ln.source == SRC_WORLD) drawWorldLane(cv, ui, f, acc);
        else drawFollow(cv, ui, f);
        return;
    }
    const Phrase* ph = phraseAt(pj, ln.phrase);
    if (!ph) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "no phrase: turn PHRASE", kDim, Align::Center); return; }
    const bool melodic = isPhraseKind(ph->kind) && kRoles[ph->kind].group != RoleGroup::Floor && kRoles[ph->kind].group != RoleGroup::Motion;
    constexpr int kX = 48, kW = kWidth - 2 * kX, kSideH = 52, kMainRollH = 150;
    // the step of the phrase playing now (the sequencer's rule, F02): lane step i plays ROTATE + i, HALF every other, DOUBLE two at once
    int playing = -1;
    if (f.tp.playing && f.tp.shownStep >= 0 && ln.len) {
        const int i = f.tp.shownStep % ln.len;
        const int k = ln.rate == PR_HALF ? i / 2 : ln.rate == PR_DOUBLE ? 2 * i : i;
        playing = (ln.rotate + k) % ph->len;
    }
    const SourceMode& sm = ui.source();
    const PhraseBank& bank = ui.phrases();
    const int prev = sm.bankNeighbour(-1, ph->kind), next = sm.bankNeighbour(+1, ph->kind);
    if (prev >= 0) {
        drawRoll(cv, bank.at(prev), kX, kMainTop + 22, kW, kSideH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + 6, bank.at(prev).name, kDim, Align::Left);
    }
    drawRoll(cv, *ph, kX, kMainTop + 108, kW, kMainRollH, acc, playing, melodic);
    cv.text(F::kDisplay700_22, kX, kMainTop + 78, ph->name, acc, Align::Left, kLs04);
    if (const PhraseChords* c = sm.chords()) {   // its file's chords, and the key that takes them
        Text t;
        t.add(app::keymap::capOf(Key::Ok)).add(" SETS");
        for (int i = 0; i < c->length; ++i) {
            const int scale = c->slots[i].flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale;
            int iv[kMaxChordNotes];
            const int n = diatonicChord(scale, c->slots[i].degree, kTriad, iv);
            t.ch(' ');
            chordName(t, degreeNote(pj.key, scaleSteps(scale) == 12 ? kScaleMajor : scale, c->slots[i].degree), chordType(iv, n));
        }
        cv.text(F::kMono400_16, kX + kW, kMainTop + 84, t.c_str(), kInk, Align::Right);
    }
    if (next >= 0) {
        drawRoll(cv, bank.at(next), kX, kMainTop + kMainH - kSideH - 8, kW, kSideH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + kMainH - kSideH - 26, bank.at(next).name, kDim, Align::Left);
    }
}

}  // namespace gfx::page
