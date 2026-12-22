#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

// STRAY as every picture here shows it: a dim twin beside a note, as bright as the note is likely to leave its place
int strayAlpha(const LaneHead& ln, const Sound& s) {
    return ln.stray && Harmony::followOf(ln, s.role) != Follow::Free ? 50 + ln.stray * 3 / 2 : 0;
}

constexpr uint32_t kPebble = 0x4c5e58;

// A lane's last pass along the page, a mark a hit, as HOME draws it but large (app/LaneTrack.h): the pass before stays dim ahead of the playhead.
// `lean`: the lane's LEAN in px, each hit off its line, a tick on the line it left. `lift`: its LILT over its `len` steps, each hit as tall as it sounds
static void drawPass(Canvas& cv, const LaneTrack& tr, int y, int h, uint32_t c, int lean, Lift lift, int len, bool plate = true) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kBeats = LaneTrack::kPlaces / cap::kStepsPerBeat;
    if (plate) cv.fill(kX, y, kW, h, kStepOff, 255, 3);
    else cv.fill(kX, y + h - 3, kW, 3, kPebble);   // the ground they stand on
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
        drawPass(cv, f.track[lanes[k]], y + 28, 116, kPartHex[lanes[k]], leanPx(ui.project(), ln, lanes[k], (kWidth - 2 * 48) / (ln.len ? ln.len : 1)), liftOf(f.tp, ln), ln.len, false);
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
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    if (ui.face() == SourceMode::NOTES) { drawNotes(cv, ui, f); return; }
    if (ln.source == SRC_WORLD) drawWorldLane(cv, ui, f, acc);
    else if (ln.source == SRC_FOLLOW) drawFollow(cv, ui, f);
    else if (ln.source == SRC_PHRASE && !phraseAt(ui.project(), ln.phrase)) cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "no phrase: turn PHRASE", kDim, Align::Center);
    else drawStones(cv, ui, f, acc);
}

}  // namespace gfx::page
