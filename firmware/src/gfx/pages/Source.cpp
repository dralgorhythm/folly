#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

// STRAY as every picture here shows it: a dim twin beside a note, as bright as the note is likely to leave its place
int strayAlpha(const LaneHead& ln, const Sound& s) {
    return ln.stray && Harmony::followOf(ln, s.role) != Follow::Free ? 50 + ln.stray * 3 / 2 : 0;
}

constexpr uint32_t kPebble = 0x4c5e58;

// The place of the hit that sounds, -1 none: the newest of this pass, for a step of a bar-long lane
static int newestLit(const LaneTrack& tr, int playing, int len) {
    constexpr int kFlash = LaneTrack::kPlaces / cap::kStepsPerBar;
    if (playing < 0) return -1;
    int newest = -1;
    for (int k = 0; k < LaneTrack::kPlaces; ++k) if (tr.at[k] && !(tr.at[k] & LaneTrack::kBefore)) newest = k;
    return (playing + 1) * LaneTrack::kPlaces / (len ? len : 1) - 1 - newest < kFlash ? newest : -1;
}

// A lane's last pass along the page, a mark a hit, as HOME draws it but large (app/LaneTrack.h): the pass before stays dim ahead of the playhead.
// They stand on the ground of the place, in art pixels, their light on the left; the newest is bright while it sounds (`playing`: the lane's step
// sounding, -1 stopped). `lean`: the lane's LEAN in px, each hit off its line, a tick on the line it left. `lift`: its LILT over its `len` steps, each hit as tall as it sounds
static void drawPass(Canvas& cv, const LaneTrack& tr, int y, int h, uint32_t c, int lean, Lift lift, int len, int playing) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, kBeats = LaneTrack::kPlaces / cap::kStepsPerBeat;
    constexpr int kPx = art::kPx, kWide = 3 * kPx;
    cv.fill(kX, y + h - kPx, kW, kPx, kPebble);   // the ground they stand on
    for (int b = 0; b <= kBeats / cap::kStepsPerBeat; ++b) cv.fill(kX + b * (kW - 2 * kPx) * cap::kStepsPerBeat / kBeats, y + h - 3 * kPx, 2 * kPx, 2 * kPx, kPebble);   // a stone a bar
    const int lit = newestLit(tr, playing, len);
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        const int bar = 8 + lift.of(k * len / LaneTrack::kPlaces, v & 0x7f) * (h - 16) / 127;
        const int line = kX + 2 + k * kW / LaneTrack::kPlaces, x = line + lean < kX ? kX : line + lean;
        if (lean) cv.fill(line, y + h - 4, 2, 4, kOffText);
        const uint32_t ink = v & LaneTrack::kBefore ? mix(c, kScreenBg, 105) : k == lit ? mix(kWhite, c, 150) : c;
        const int tall = bar / kPx * kPx, top = y + h - kPx - tall;
        cv.fill(x, top, kWide, tall, ink);
        cv.fill(x, top, kPx, tall, mix(kWhite, ink, 60));
        cv.fill(x + kWide - kPx, top + kPx, kPx, tall - kPx, mix(kScreenBg, ink, 90));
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
    constexpr int kPx = art::kPx;
    const auto rung = [&](int ry, uint32_t ink, int gap, int alpha) { for (int x = kX; x < kX + kW; x += gap * kPx) cv.fill(x, ry / kPx * kPx, 2 * kPx, kPx, ink, alpha); };
    for (int way = -1; way <= 1; way += 2) {   // RANGE: a dotted line over and under BASE; REACH: a thinner one beyond it
        rung(mid + way * (at(ln.range) + 6), c, 5, 170);
        if (ln.reach) rung(mid + way * (at(wide) + 6), c, 10, raised ? 170 : 90);
    }
    cv.fill(kX, mid, kW, kPx, mix(c, kStepOff, 110));
    for (int b = 0; b <= kBars; ++b) cv.fill(kX + b * (kW - 2 * kPx) / kBars, mid - kPx, 2 * kPx, 3 * kPx, kPebble);
    const int head = playing < 0 ? -1 : (playing + 1) * LaneTrack::kPlaces / (ln.len ? ln.len : 1) - 1;
    const int lit = newestLit(tr, playing, ln.len);
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        const bool flash = k == lit;
        const int age = head < 0 ? 0 : mod(head - k, LaneTrack::kPlaces);
        const int notch = clampi(tr.note[k], -span, span), line = kX + 2 + k * kW / LaneTrack::kPlaces, x = line + lean < kX ? kX : line + lean, ny = mid - at(notch) - 3;
        if (lean) cv.fill(line, y + h - 4, 2, 4, kOffText);
        if (twin) cv.fill(x + 3, ny + (notch >= span ? 6 : -6), 8, 5, c, twin, 2);
        if (flash) cv.fill(x - 3, ny - 3, 18, 13, kInk, 255, 3);
        else cv.fill(x, ny, 12, 7, mix(c, kStepOff, 255 - age * 165 / LaneTrack::kPlaces), 255, 2);
    }
}

static int stepOf(const TransportView& tp, const LaneHead& ln) { return tp.playing && tp.shownStep >= 0 && ln.len ? tp.shownStep % ln.len : -1; }

// SOURCE on a lane a world plays: the world itself by night (Screen.cpp), with what moves in it lit, its name and the lane's channel, and what the
// channel just played. WORLD chooses it.
static void drawWorldLane(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    constexpr int kX = 48, kY = kMainTop + 34, kPassY = kMainTop + 246, kPassH = 92;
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
    const int step = stepOf(f.tp, ln);
    if (Harmony::followOf(ln, sound.role) == Follow::Free) drawPass(cv, f.track[ui.sel()], kPassY + 32, kPassH - 32, lane, lean, liftOf(f.tp, ln), ln.len, step);
    else drawLadder(cv, f.track[ui.sel()], ln, kPassY, kPassH, lane, strayAlpha(ln, sound), ui.transport().energy > ui.pattern().rest, step, lean);
}

// SOURCE on a lane that follows another: that lane's last pass, and this one's under it
static void drawFollow(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const int from = ui.pattern().lanes[ui.sel()].follow, lanes[] = {from, ui.sel()};
    if (from >= kLanes) return;
    for (int k = 0; k < 2; ++k) {   // count-ok: the lane followed, then the one that follows
        const int y = kMainTop + 34 + k * 166;
        Text t;
        t.add(k ? "LANE " : "FOLLOWS LANE ").num(lanes[k] + 1);
        cv.text(F::kDisplay600_16, 48, y, t.c_str(), kPartHex[lanes[k]], Align::Left, kLs04);
        const LaneHead& ln = ui.pattern().lanes[lanes[k]];
        drawPass(cv, f.track[lanes[k]], y + 28, 116, kPartHex[lanes[k]], leanPx(ui.project(), ln, lanes[k], (kWidth - 2 * 48) / (ln.len ? ln.len : 1)), liftOf(f.tp, ln, PR_NORMAL), ln.len, stepOf(f.tp, ln));
    }
}

void drawSource(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    if (ui.face() == SourceMode::NOTES) { drawStones(cv, ui, f, acc, true); return; }
    if (heardFrom(ln) == SRC_WORLD) drawWorldLane(cv, ui, f, acc);
    else if (heardFrom(ln) == SRC_FOLLOW) drawFollow(cv, ui, f);
    else if (heardFrom(ln) == SRC_PHRASE && !phraseAt(ui.project(), ln.phrase)) cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "no phrase: turn PHRASE", kDim, Align::Center);
    else drawStones(cv, ui, f, acc);
}

}  // namespace gfx::page
