#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "app/PhraseBank.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

// SOURCE (F03): the lane's source in words; on a phrase lane, the phrase as a pixel roll, its neighbours in the scroll dim above and below (what
// the next click either way brings), and the step playing lit. A melodic phrase's hits sit at their notes; a rhythm phrase's on one line, as tall
// as they are loud. A held note runs as long as its gate. `twin`: STRAY, a dim note beside each; `onFill`: the lane's answer to FILL, over the
// roll, ACCENT a cap on every hit and ROLL three ticks on a bar's last step, lit while FILL lifts it.
// `lean`: the lane's LEAN, in ticks: every hit off its line, a tick on the line it left. `lift`: its LILT, a rhythm's hits as tall as they sound.
static void drawRoll(Canvas& cv, const Phrase& ph, int grid, int y, int w, int h, uint32_t col, int playing, bool melodic, int twin = 0, uint8_t onFill = ER_OFF,
                     bool lifted = false, int lean = 0, Lift lift = {}) {
    const int n = ph.len ? ph.len : 1;
    const int cw = w / n;
    int lo = 127, hi = -128;
    for (int i = 0; i < n; ++i)
        if (stepOn(ph.steps[i])) { lo = ph.steps[i].note < lo ? ph.steps[i].note : lo; hi = ph.steps[i].note > hi ? ph.steps[i].note : hi; }
    if (!melodic || lo > hi) lo = hi = 0;
    const int rows = hi - lo + 1, rh = rows > 1 ? (h - 8) / rows : h;
    cv.fill(grid, y, cw * n, h, kStepOff, 255, 3);
    for (int i = 0; i < n; ++i) {
        const StepCore& s = ph.steps[i];
        if (i && i % cap::kStepsPerBeat == 0) cv.fill(grid + i * cw, y, 1, h, kLine);
        if (!stepOn(s)) continue;
        const int len = clampi(cw * gateLen(s.gate) / kGatePerStep, 3, (n - i) * cw);
        const int line = grid + i * cw, off = lean * cw / cap::kTicksPerStep, x = line + off < grid ? grid - i * cw : grid + off;   // (the first hit, early: on the edge)
        if (off) cv.fill(line, y + h - 6, 2, 6, kOffText);
        const uint32_t c = i == playing ? kInk : col;
        if (melodic && rows > 1 && twin) cv.fill(x + i * cw + 1 + cw / 3, y + 4 + (hi - s.note) * rh + (s.note < hi ? -rh / 2 : rh / 2), len * 2 / 3, rh > 4 ? rh - 2 : 2, col, twin, 2);
        const uint32_t answer = lifted ? kInk : mix(col, kDark, 120);
        if (onFill & ER_ACCENT) cv.fill(x + i * cw + 1, y + h + 2, cw - 3, 2, answer);
        if ((onFill & ER_RATCHET) && (i + 1) % cap::kStepsPerBar == 0)
            for (int k = 0; k < kFillRatchets; ++k) cv.fill(x + i * cw + 1 + k * (cw - 2) / kFillRatchets, y + h + 6, (cw - 2) / kFillRatchets - 2, 5, answer, 255, 1);
        if (melodic && rows > 1) cv.fill(x + i * cw + 1, y + 4 + (hi - s.note) * rh, len - 1, rh > 4 ? rh - 2 : 2, c, 255, 2);
        else {   // a ratchet's hits side by side in its step
            const int th = (h - 8) * lift.of(i, s.vel) / 127, r = ratchet(s), bw = (cw - 2) / r;
            for (int k = 0; k < r; ++k) cv.fill(x + i * cw + 1 + k * bw, y + h - 4 - th, bw > 3 ? bw - 1 - (r > 1) : 2, th, c, 255, r > 1 ? 1 : 2);
        }
    }
    if (playing >= 0 && playing < n) cv.fill(grid + playing * cw, y - 4, cw, 3, kInk);
}

// STRAY as every picture here shows it: a dim twin beside a note, as bright as the note is likely to leave its place
static int strayAlpha(const LaneHead& ln, const Sound& s) {
    return ln.stray && Harmony::followOf(ln, s.role) != Follow::Free ? 50 + ln.stray * 3 / 2 : 0;
}

// SOURCE on a step lane (EUCLID or STEPS): the lane's bar as a ring, step 1 at the top and clockwise, each hit a dot in the lane's colour
// (what the sequencer plays: a Euclid rhythm with its tapped steps flipped, doubled under FILL), rests dim, every beat's rest a little
// brighter, the step playing now ringed. FILL's answer is on the ring too, dim until FILL lifts the lane: ROLL three ticks outside a bar's last
// hit, ACCENT a rim on every hit. STRAY puts a twin inside each hit. A thread joins each hit to the next, so a rhythm has a shape that HITS,
// ROTATE and LENGTH change; the one the lane is on its way along is lit. The source's name sits in the middle.
static void drawStepRing(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const int n = ln.len;
    constexpr int kCx = kWidth / 2, kCy = kMainTop + kMainH / 2, kR = 140;
    const char* const name = SourceMode::sourceName(SourceMode::sourcePlace(ln));
    if (n <= 0) { cv.text(F::kDisplay700_22, kCx, kCy - 14, name, acc, Align::Center, kLs04); return; }
    const bool smp = samplerOf(ui.project(), li);
    const int playing = f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep % n : -1;
    int hits = 0;
    const int step = (int)(2 * 3.14159265f * kR / n);                       // px between neighbours on the ring
    const int dot = step * 7 / 10 < 22 ? (step * 7 / 10 > 6 ? step * 7 / 10 : 6) : 22;
    const bool lifted = f.tp.fill || ui.transport().energy > g.rest;
    const uint32_t answer = lifted ? kInk : mix(kPartHex[li], kDark, 120);
    const int twin = strayAlpha(ln, ui.project().sounds[li]);
    const float lean = (float)leanOf(ui.project(), ln, li) / (float)cap::kTicksPerStep;   // of a step: every hit stands this far round from its place
    const Lift lift = liftOf(f.tp, ln);   // LILT: a lifted hit's dot is larger, the others' smaller
    auto at = [&](int i, int& x, int& y) {
        const float a = 2 * 3.14159265f * ((float)i + lean) / (float)n;
        x = kCx + (int)lroundf(kR * sinf(a));
        y = kCy - (int)lroundf(kR * cosf(a));
    };
    int first = -1, from = -1;
    auto thread = [&](int a, int b) {   // from hit a to hit b, past step 1 when b is not after it
        const bool now = playing >= 0 && (b > a ? playing >= a && playing < b : playing >= a || playing < b);
        int xa, ya, xb, yb;
        at(a, xa, ya);
        at(b, xb, yb);
        art::dots(cv, xa, ya, xb, yb, 9, now ? kInk : kPartHex[li], now ? 220 : 130);
    };
    for (int i = 0; i < n; ++i) {
        if (!stepView(g, li, i, f.tp.fill, smp).on) continue;
        if (from >= 0) thread(from, i);
        else first = i;
        from = i;
    }
    if (first != from) thread(from, first);
    const int tw = Canvas::measure(F::kDisplay700_22, name, kLs04) + 16;
    cv.fill(kCx - tw / 2, kCy - 18, tw, 52, kScreenBg, 255, 8);   // (a thread may cross the middle)
    cv.text(F::kDisplay700_22, kCx, kCy - 14, name, acc, Align::Center, kLs04);
    int last = -1;   // the last hit of the bar walked: ROLL's
    auto roll = [&](int i) {
        if (i < 0 || !(ln.energy & ER_RATCHET)) return;
        for (int k = 0; k < kFillRatchets; ++k) {
            const float a = 2 * 3.14159265f * ((float)i + lean + 0.3f * (float)(k - 1)) / (float)n;
            art::disc(cv, kCx + (int)lroundf((kR + 22) * sinf(a)), kCy - (int)lroundf((kR + 22) * cosf(a)), 3, answer);
        }
    };
    for (int i = 0; i < n; ++i) {
        if (i % cap::kStepsPerBar == 0) { roll(last); last = -1; }
        const StepView sv = stepView(g, li, i, f.tp.fill, smp);
        const bool on = sv.on;
        const float a = 2 * 3.14159265f * ((float)i + (on ? lean : 0)) / (float)n;
        const int x = kCx + (int)lroundf(kR * sinf(a)), y = kCy - (int)lroundf(kR * cosf(a));
        hits += on;
        if (on && lean != 0) {   // the place it left
            const float b = 2 * 3.14159265f * (float)i / (float)n;
            art::disc(cv, kCx + (int)lroundf(kR * sinf(b)), kCy - (int)lroundf(kR * cosf(b)), 3, kOffText);
        }
        const int own = sv.c.vel ? sv.c.vel : 1;
        const int d = on ? clampi(dot * lift.of(i, own) / own, dot * 5 / 8, dot * 3 / 2) : dot / 2 > 4 ? dot / 2 : 4;
        const uint32_t c = on ? kPartHex[li] : i % cap::kStepsPerBeat == 0 ? kOffText : kTabLine;
        cv.fill(x - d / 2, y - d / 2, d, d, c, 255, d / 2);
        if (on) {
            last = i;
            if (ln.energy & ER_ACCENT) cv.stroke(x - d / 2 - 2, y - d / 2 - 2, d + 4, d + 4, 1, answer, false, 255, d / 2 + 2);
            if (twin) art::disc(cv, kCx + (int)lroundf((kR - 24) * sinf(a)), kCy - (int)lroundf((kR - 24) * cosf(a)), 4, kPartHex[li], twin);
        }
        if (i == playing) cv.stroke(x - dot / 2 - 5, y - dot / 2 - 5, dot + 10, dot + 10, 2, kInk, false, 255, dot / 2 + 5);
    }
    roll(last);
    Str<16> line;
    line.num(hits).add(" IN ").num(n);
    cv.text(F::kMono400_16, kCx, kCy + 14, line.c_str(), kDim, Align::Center);
}

// A lane's last pass along the page, a mark a hit, as HOME draws it but large (app/LaneTrack.h): the pass before stays dim ahead of the playhead.
// `lean`: the lane's LEAN in px, each hit off its line, a tick on the line it left. `lift`: its LILT over its `len` steps, each hit as tall as it sounds
static void drawPass(Canvas& cv, const LaneTrack& tr, int y, int h, uint32_t c, int lean = 0, Lift lift = {}, int len = 1) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kBeats = LaneTrack::kPlaces / cap::kStepsPerBeat;
    cv.fill(kX, y, kW, h, kStepOff, 255, 3);
    for (int b = 1; b < kBeats / cap::kStepsPerBeat; ++b) cv.fill(kX + b * kW * cap::kStepsPerBeat / kBeats, y, 1, h, kLine);
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        const int bar = 8 + lift.of(k * len / LaneTrack::kPlaces, v & 0x7f) * (h - 16) / 127;
        const int line = kX + 2 + k * kW / LaneTrack::kPlaces, x = line + lean < kX ? kX : line + lean;
        if (lean) cv.fill(line, y + h - 4, 2, 4, kOffText);
        cv.fill(x, y + h - 4 - bar, 10, bar, v & LaneTrack::kBefore ? mix(c, kStepOff, 90) : c, 255, 2);
    }
}

// The same pass on a KEY or CHORD lane a world plays, each hit at its note: BASE the line through the middle, RANGE the band the hits spread over,
// REACH the paler band they climb into while Energy is up (lit then), STRAY a twin beside each. The newest hit flashes and the ones
// before it fade back through the pass (`playing`: the lane's step sounding, -1 stopped). The scale steps out as the bands grow.
static void drawLadder(Canvas& cv, const LaneTrack& tr, const LaneHead& ln, int y, int h, uint32_t c, int twin, bool raised, int playing, int lean = 0) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kBars = LaneTrack::kPlaces / cap::kStepsPerBar;
    constexpr int kSpans[] = {4, 7, 14, lim::kRange.hi + lim::kReach.hi};   // count-ok: notches the picture reaches either side of BASE
    const int wide = ln.range + ln.reach, mid = y + h / 2;
    int far = wide, span = 0;
    for (int k = 0; k < LaneTrack::kPlaces; ++k) if (tr.at[k]) far = tr.note[k] > far ? tr.note[k] : -tr.note[k] > far ? -tr.note[k] : far;
    for (int s : kSpans) if (!span && (far <= s || s == lim::kRange.hi + lim::kReach.hi)) span = s;
    auto at = [&](int notch) { return notch * (h / 2 - 5) / span; };
    cv.fill(kX, y, kW, h, kStepOff, 255, 3);
    if (ln.reach) cv.fill(kX, mid - at(wide) - 4, kW, 2 * at(wide) + 8, mix(c, kStepOff, raised ? 90 : 26), 255, 3);
    cv.fill(kX, mid - at(ln.range) - 4, kW, 2 * at(ln.range) + 8, mix(c, kStepOff, 60), 255, 3);
    for (int b = 1; b < kBars; ++b) cv.fill(kX + b * kW / kBars, y, 1, h, kLine);
    cv.fill(kX, mid, kW, 1, mix(c, kStepOff, 150));
    constexpr int kFlash = LaneTrack::kPlaces / cap::kStepsPerBar;   // places a hit stays lit: a step of a bar-long lane
    const int head = playing < 0 ? -1 : (playing + 1) * LaneTrack::kPlaces / (ln.len ? ln.len : 1) - 1;
    int newest = -1;
    for (int k = 0; k < LaneTrack::kPlaces; ++k) if (tr.at[k] && !(tr.at[k] & LaneTrack::kBefore)) newest = k;
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        const bool flash = k == newest && head >= 0 && head - k < kFlash;
        const int age = head < 0 ? 0 : mod(head - k, LaneTrack::kPlaces);
        const int notch = clampi(tr.note[k], -span, span), line = kX + 2 + k * kW / LaneTrack::kPlaces, x = line + lean < kX ? kX : line + lean, ny = mid - at(notch) - 3;
        if (lean) cv.fill(line, y + h - 4, 2, 4, kOffText);
        if (twin) cv.fill(x + 3, ny + (notch >= span ? 6 : -6), 8, 5, c, twin, 2);
        if (flash) cv.fill(x - 3, ny - 3, 18, 13, kInk, 255, 3);
        else cv.fill(x, ny, 12, 7, mix(c, kStepOff, 255 - age * 165 / LaneTrack::kPlaces), 255, 2);
    }
}

// SOURCE on a lane a world plays: the world itself by night (Screen.cpp), with what moves in it lit, its name and the lane's channel, and what the
// channel just played. WORLD chooses it.
static void drawWorldLane(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    constexpr int kX = 48, kY = kMainTop + 4, kPassY = kMainTop + 246, kPassH = 92;
    uint8_t channel = 0;
    const worlds::WorldDesc* const d = views::drawWorldScene(cv, ui, channel);
    const uint32_t lane = kPartHex[ui.sel()];
    Text t;
    t.add(d ? d->name : "NO WORLD YET");
    upper(t);
    Text key;
    key.add(keymap::capOf(Key::Osc1)).add(d ? "  CHANGES THE WORLD" : "  CHOOSES ONE");
    const char* const plays = d && channel < d->channels && d->channelName[channel] ? d->channelName[channel] : "";
    // the names in one line on a plate, as a page's label
    const int nameW = Canvas::measure(F::kDisplay700_22, t.c_str(), kLs04), playsW = *plays ? Canvas::measure(F::kDisplay600_16, plays, kLs04) + 18 : 0, keyW = Canvas::measure(F::kDisplay600_16, key.c_str(), kLs04) + 24;
    cv.fill(kX - 12, kY, nameW + playsW + keyW + 24, 33, 0x0c0e18, 190, 6);
    cv.text(F::kDisplay700_22, kX, kY + 4, t.c_str(), acc, Align::Left, kLs04);
    if (*plays) cv.text(F::kDisplay600_16, kX + nameW + 18, kY + 8, plays, lane, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, kX + nameW + playsW + 24, kY + 8, key.c_str(), kCapInk, Align::Left, kLs04);
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    const Sound& sound = ui.project().sounds[ui.sel()];
    const int lean = leanPx(ui.project(), ln, ui.sel(), (kWidth - 2 * kX) / (ln.len ? ln.len : 1));
    if (Harmony::followOf(ln, sound.role) == Follow::Free) drawPass(cv, f.track[ui.sel()], kPassY, kPassH, lane, lean, liftOf(f.tp, ln), ln.len);
    else drawLadder(cv, f.track[ui.sel()], ln, kPassY, kPassH, lane, strayAlpha(ln, sound), ui.transport().energy > ui.pattern().rest,
                    f.tp.playing && f.tp.shownStep >= 0 && ln.len ? f.tp.shownStep % ln.len : -1, lean);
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
        const LaneHead& ln = ui.pattern().lanes[lanes[k]];
        drawPass(cv, f.track[lanes[k]], y + 28, 116, kPartHex[lanes[k]], leanPx(ui.project(), ln, lanes[k], (kWidth - 2 * 48) / (ln.len ? ln.len : 1)), liftOf(f.tp, ln), ln.len);
    }
}

// The lane's own pass as it will play, for a lane no world or leader plays: its steps, or its phrase's
static void ownPass(const Ui& ui, const UiFrameState& f, LaneTrack& out) {
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const Phrase* ph = ln.source == SRC_PHRASE ? phraseAt(ui.project(), ln.phrase) : nullptr;
    const bool smp = samplerOf(ui.project(), li);
    for (int i = 0; i < ln.len; ++i) {
        StepCore c;
        if (ln.source == SRC_PHRASE) {
            if (!ph || !ph->len || (ln.rate == PR_HALF && (i & 1))) continue;
            c = ph->steps[(ln.rotate + (ln.rate == PR_HALF ? i / 2 : ln.rate == PR_DOUBLE ? 2 * i : i)) % ph->len];
            if (!stepOn(c)) continue;
        } else {
            const StepView v = stepView(g, li, i, f.tp.fill, smp);
            if (!v.on) continue;
            c = v.c;
        }
        const int k = i * LaneTrack::kPlaces / ln.len;
        out.at[k] = c.vel ? c.vel : 1;
        out.note[k] = c.note;
    }
}

// SOURCE's second face, NOTES: on top every hit of the lane's pass at its note, with RANGE, REACH and STRAY round it; under it the same hits by
// loudness, with the lane's answer to FILL over them, lit while FILL lifts it: ACCENT a taller cap on each, ROLL three ticks on each bar's last hit.
static void drawNotes(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kY = kMainTop + 14, kLadderH = 196, kHitsY = kY + kLadderH + 20, kHitsH = 104;
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const Sound& s = ui.project().sounds[li];
    const uint32_t lane = kPartHex[li];
    const bool own = ln.source != SRC_WORLD && ln.source != SRC_FOLLOW, up = ui.transport().energy > g.rest;
    const int step = f.tp.playing && f.tp.shownStep >= 0 && ln.len ? f.tp.shownStep % ln.len : -1;
    LaneTrack mine;
    if (own) ownPass(ui, f, mine);
    const LaneTrack& tr = own ? mine : f.track[li];
    LaneHead bands = ln;   // (RANGE and REACH spread a world's hits only)
    if (ln.source != SRC_WORLD || Harmony::followOf(ln, s.role) == Follow::Free) bands.range = bands.reach = 0;
    drawLadder(cv, tr, bands, kY, kLadderH, lane, strayAlpha(ln, s), up, step);
    drawPass(cv, tr, kHitsY, kHitsH, lane, 0, liftOf(f.tp, ln), ln.len);
    if (!own && (ln.source != SRC_WORLD || ln.combine != COMB_BOTH || !ln.len)) return;   // (then FILL answers the lane's own steps among the world's hits)
    const uint32_t answer = f.tp.fill || up ? kInk : mix(lane, kDark, 120);
    const int bar = ln.len ? cap::kStepsPerBar * LaneTrack::kPlaces / ln.len : LaneTrack::kPlaces;   // places a bar takes
    int last = -1;
    for (int k = 0; k <= LaneTrack::kPlaces; ++k) {
        if ((k == LaneTrack::kPlaces || k % (bar > 0 ? bar : 1) == 0) && last >= 0) {
            if (ln.energy & ER_RATCHET)
                for (int t = 0; t < kFillRatchets; ++t) cv.fill(kX + 2 + last * kW / LaneTrack::kPlaces + t * 12, kHitsY + kHitsH + 4, 9, 7, answer, 255, 2);
            last = -1;
        }
        if (k == LaneTrack::kPlaces || !tr.at[k] || (!own && !stepPlays(g, li, k * ln.len / LaneTrack::kPlaces, f.tp.fill))) continue;
        last = k;
        const int v = tr.at[k] & 0x7f, h = 8 + v * (kHitsH - 16) / 127, louder = v * 5 / 4 < 127 ? v * 5 / 4 : 127, top = 8 + louder * (kHitsH - 16) / 127;
        if (ln.energy & ER_ACCENT) cv.stroke(kX + 1 + k * kW / LaneTrack::kPlaces, kHitsY + kHitsH - 5 - top, 12, top - h + 4 > 5 ? top - h + 4 : 5, 1, answer, false, 255, 2);
    }
}

void drawSource(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    if (ui.face() == SourceMode::NOTES) { drawNotes(cv, ui, f); return; }
    if (ln.source == SRC_EUCLID || ln.source == SRC_STEPS) { drawStepRing(cv, ui, f, acc); return; }
    if (ln.source != SRC_PHRASE) {
        if (ln.source == SRC_WORLD) drawWorldLane(cv, ui, f, acc);
        else drawFollow(cv, ui, f);
        return;
    }
    const Phrase* ph = phraseAt(pj, ln.phrase);
    if (!ph) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "no phrase: turn PHRASE", kDim, Align::Center); return; }
    const bool melodic = isPhraseKind(ph->kind) && kRoles[ph->kind].group != RoleGroup::Floor && kRoles[ph->kind].group != RoleGroup::Motion;
    constexpr int kX = 48, kW = kWidth - 2 * kX, kRollH = 48, kMainRollH = 146;
    // the step of the phrase playing now (the sequencer's rule, F02): lane step i plays ROTATE + i, HALF every other, DOUBLE two at once
    int playing = -1;
    if (f.tp.playing && f.tp.shownStep >= 0 && ln.len) {
        const int i = f.tp.shownStep % ln.len;
        const int k = ln.rate == PR_HALF ? i / 2 : ln.rate == PR_DOUBLE ? 2 * i : i;
        playing = (ln.rotate + k) % ph->len;
    }
    const SourceMode& sm = ui.source();
    const PhraseShelf bank(ui.phrases(), pj);
    const int prev = sm.bankNeighbour(-1, ph->kind), next = sm.bankNeighbour(+1, ph->kind);
    if (prev >= 0) {
        drawRoll(cv, bank.at(prev), kX, kMainTop + 24, kW, kRollH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + 1, bank.at(prev).name, kDim, Align::Left);
    }
    const int twin = strayAlpha(ln, pj.sounds[ui.sel()]);
    drawRoll(cv, *ph, kX, kMainTop + 112, kW, kMainRollH, acc, playing, melodic, twin, ln.energy, f.tp.fill || ui.transport().energy > ui.pattern().rest,
             leanOf(pj, ln, ui.sel()), ln.rate == PR_NORMAL && !ln.rotate ? liftOf(f.tp, ln) : Lift{});
    cv.text(F::kDisplay700_22, kX, kMainTop + 77, ph->name, acc, Align::Left, kLs04);
    if (const PhraseChords* c = sm.chords()) {   // its file's chords, and the key that takes them
        Text t;
        t.add(app::keymap::capOf(Key::Ok)).add(" SETS");
        for (int i = 0; i < c->length; ++i) {
            const int scale = c->slots[i].flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale;
            int iv[kMaxChordNotes];
            const int n = diatonicChord(scale, c->slots[i].degree, kTriad, iv);
            t.ch(' ');
            chordName(t, chordRoot(pj.key, scale, c->slots[i].degree), iv, n);
        }
        cv.text(F::kMono400_16, kX + kW, kMainTop + 82, t.c_str(), kInk, Align::Right);
    }
    if (next >= 0) {
        constexpr int kNextY = kSideY - 9 - kRollH;
        drawRoll(cv, bank.at(next), kX, kNextY, kW, kRollH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kNextY - 23, bank.at(next).name, kDim, Align::Left);
    }
}

}  // namespace gfx::page
