#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "app/PhraseBank.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

struct Reach { int hi, rows; };   // a phrase's highest note, and how many from there to its lowest: 1 for a rhythm
static Reach reachOf(const Phrase& ph, bool melodic) {
    int lo = 127, hi = -128;
    for (int i = 0; i < ph.len; ++i)
        if (stepOn(ph.steps[i])) { lo = ph.steps[i].note < lo ? ph.steps[i].note : lo; hi = ph.steps[i].note > hi ? ph.steps[i].note : hi; }
    return melodic && lo < hi ? Reach{hi, hi - lo + 1} : Reach{0, 1};
}

// SOURCE (F03): the lane's source in words; on a phrase lane, the phrase itself, with its neighbours in the scroll dim above and below: what the next
// click either way brings. Here one of those two, its hits as tall as they are loud, or (`melodic`) at their notes.
static void drawNeighbour(Canvas& cv, const Phrase& ph, int x0, int y, int w, int h, bool melodic) {
    const int n = ph.len ? ph.len : 1, cw = w / n;
    const Reach r = reachOf(ph, melodic);
    const int rh = r.rows > 1 ? (h - 4) / r.rows : h;
    for (int i = 0; i < n; ++i) {
        const StepCore& s = ph.steps[i];
        if (!stepOn(s)) continue;
        const int len = clampi(cw * gateLen(s.gate) / kGatePerStep, 3, (n - i) * cw) - 1;
        if (r.rows > 1) cv.fill(x0 + i * cw + 1, y + (r.hi - s.note) * rh, len, rh > 4 ? rh - 1 : 3, kDim, 210);
        else {
            const int th = (h - 4) * s.vel / 127, k = ratchet(s), bw = (cw - 2) / k;
            for (int a = 0; a < k; ++a) cv.fill(x0 + i * cw + 1 + a * bw, y + h - th, bw > 3 ? bw - 1 - (k > 1) : 2, th, kDim, 190);
        }
    }
}

// STRAY as every picture here shows it: a dim twin beside a note, as bright as the note is likely to leave its place
static int strayAlpha(const LaneHead& ln, const Sound& s) {
    return ln.stray && Harmony::followOf(ln, s.role) != Follow::Free ? 50 + ln.stray * 3 / 2 : 0;
}

// The place a lane's own pattern is played in (tools/art/stone_circle.py): a meadow by night under the folly, and standing stones on it, one a hit,
// as tall as the hit is loud. The last hit's stone is alight; the next one fills with light from its foot and is full as it sounds.
constexpr uint32_t kPebble = 0x4c5e58, kPebbleBeat = 0x8c9a90;
struct Stones {
    uint32_t lane;
    int last = -1, next = -1;   // the hit that sounded, the one to come (-1: stopped, or no hits)
    float way = 0.0f;           // how far from the one to the other, 0..1
    float struck = 0.0f;        // the last one's light, 1 as it sounds and then down

    // From where the lane is, `at` steps into its pass of `n`; `hit(i)` says whether step i has one.
    template <typename Hit>
    void read(float at, int n, uint32_t hitAgeMs, Hit&& hit) {
        const int now = (int)floorf(at);
        for (int k = 0; k < n && last < 0; ++k) if (hit(mod(now - k, n))) { last = mod(now - k, n); way = (float)k + at - (float)now; }
        for (int k = 1; k <= n && next < 0; ++k) if (hit(mod(now + k, n))) { next = mod(now + k, n); way = way / (way + (float)k - at + (float)now); }
        struck = scenes::struckFor((float)hitAgeMs);
    }
    // One stone, its foot in the middle at (x, y).
    void draw(Canvas& cv, int i, int x, int y, int w, int h, bool capped = false, uint32_t cap = 0) const {
        const int px = art::kPx, left = x - w / 2, top = y - h;
        const float light = i == last ? struck > 0.45f * (1.0f - way) ? struck : 0.45f * (1.0f - way) : 0.0f;
        if (light > 0.0f) {   // what it lights: the air round it and the grass
            cv.fill(left - 4 * px, top - 4 * px, w + 8 * px, h + 4 * px, lane, (int)(120.0f * light), 4 * px);
            cv.fill(x - w * 3 / 2, y - 2 * px, 3 * w, 4 * px, lane, (int)(170.0f * light), 2 * px);
        }
        cv.fill(left - px, y - px, w + 3 * px, 2 * px, kDark, 150, px);
        const uint32_t body = mix(mix(kInk, lane, 200), kStone, (int)(255.0f * light));
        if (w < 5 * px) {   // a slab: many steps, narrow stones
            cv.fill(left, top, w, h, body);
            if (i == next) cv.fill(left, y - (int)(way * (float)h), w, (int)(way * (float)h), lane);
            else if (light < 0.2f) cv.fill(left, top + px, w, px, lane);
        } else {   // it leans in as it goes up, broken off at the top; the moon is on its left
            const int foot = h / 3 / px * px, slope = w / 3 / px * px, up = (int)(way * (float)h) / px * px;
            const struct { int x, y, w, h; } part[] = {{left, y - foot, w, foot}, {left + px, top + px, w - 2 * px, h - foot - px}, {left + px, top, slope, px}};
            for (const auto& b : part) {
                cv.fill(b.x, b.y, b.w, b.h, body);
                const int full = i == next ? clampi(up - (y - b.y - b.h), 0, b.h) : 0;
                if (full) cv.fill(b.x, b.y + b.h - full, b.w, full, lane);
                cv.fill(b.x + b.w - px, b.y, px, b.h, kDark, 110);
                cv.fill(b.x, b.y, px, b.h, kMoonlit, 110);
            }
            if (i != next && light < 0.3f) cv.fill(x - px, top + 4 * px, w >= 9 * px ? 2 * px : px, h - foot - 4 * px, lane);   // the lane's mark, cut in it
        }
        if (capped) cv.fill(left, top - 2 * px, w, px, cap);
    }
    // A melody's hit instead: a light `len` long at its note, its shine on the grass at `foot`.
    void hang(Canvas& cv, int i, int x, int y, int len, int thick, int foot) const {
        const int px = art::kPx;
        const float light = i == last ? struck > 0.45f * (1.0f - way) ? struck : 0.45f * (1.0f - way) : 0.0f;
        if (light > 0.0f) {
            cv.fill(x - 4 * px, y - 4 * px, len + 8 * px, thick + 8 * px, lane, (int)(110.0f * light), 4 * px);
            cv.fill(x - 4 * px, foot - px, len + 8 * px, 3 * px, lane, (int)(150.0f * light), px);
        }
        cv.fill(x + px, y + thick, px, foot - y - thick, lane, 60);   // the pole it hangs on
        cv.fill(x, y, len, thick, mix(mix(kInk, lane, 200), mix(lane, kStone, 215), (int)(255.0f * light)), 255, 2);
        if (i == next) { const int up = (int)(way * (float)(foot - y - thick)); cv.fill(x, foot - up, 3 * px, up, lane); }   // it climbs to its note
    }
    // Where the lane is: a light on the ground, and where it has just been.
    static void light(Canvas& cv, int x, int y, int step) {
        for (int k = 3; k >= 0; --k) art::disc(cv, x - k * step, y, k ? 6 : 9, k ? kDim : kInk, 255 - 60 * k, true);   // count-ok: itself and three behind it
    }
    static constexpr uint32_t kStone = 0x4a4a58, kMoonlit = 0xb8b8c0;
};

// Where the lane is in its pass, in steps and parts of one; its LEAN taken off, so a late hit is reached late.
static float whereIn(const UiFrameState& f, int step, float lean) { return (float)step + (float)f.tp.stepPart * (1.0f / 256.0f) - lean; }

// SOURCE on a step lane (EUCLID or STEPS): the lane's pass as a ring of stones, step 1 furthest off in the middle and clockwise, a stone a hit
// (what the sequencer plays: a Euclid rhythm with its tapped steps flipped, doubled under FILL), a pebble a rest, every beat's lighter. LILT is in
// how tall they stand, LEAN stands them off their pebbles. A light goes round with the lane. FILL's answer is there too, dim until FILL lifts the
// lane: ROLL three small stones outside a bar's last hit, ACCENT a cap on every hit. STRAY puts a dim twin inside each. A thread on the grass joins
// each hit to the next, so a rhythm has a shape that HITS, ROTATE and LENGTH change. The source's name lies in the middle.
static void drawStepRing(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const int n = ln.len;
    constexpr int kCx = kWidth / 2, kCy = kMainTop + 222, kRx = 345, kRy = 112, kTall = 84;
    const char* const name = SourceMode::sourceName(SourceMode::sourcePlace(ln));
    if (n <= 0) { cv.text(F::kDisplay700_22, kCx, kCy - 50, name, acc, Align::Center, kLs04); return; }
    const bool smp = samplerOf(ui.project(), li);
    const uint32_t lane = kPartHex[li];
    const bool lifted = f.tp.fill || ui.transport().energy > g.rest;
    const uint32_t answer = lifted ? kInk : mix(lane, kDark, 120);
    const int twin = strayAlpha(ln, ui.project().sounds[li]);
    const float lean = (float)leanOf(ui.project(), ln, li) / (float)cap::kTicksPerStep;   // of a step: every hit stands this far round from its place
    const Lift lift = liftOf(f.tp, ln);
    struct At { int x, y; float near; };   // near: 0 at the back, 1 in front
    auto at = [&](float i, float out = 1.0f) {
        const float a = 2 * scenes::kPi * i / (float)n;
        return At{kCx + (int)lroundf((float)kRx * out * sinf(a)), kCy - (int)lroundf((float)kRy * out * cosf(a)), 0.5f - 0.5f * cosf(a)};
    };
    auto hit = [&](int i) { return stepView(g, li, i, f.tp.fill, smp).on; };
    const bool plays = f.tp.playing && f.tp.shownStep >= 0;
    const float where = plays ? whereIn(f, f.tp.shownStep % n, 0.0f) : 0.0f;
    Stones stones{lane};
    if (plays) stones.read(where - lean, n, f.hitAgeMs, hit);
    int first = -1, from = -1, hits = 0;
    auto thread = [&](int a, int b) {
        const At p = at((float)a + lean), q = at((float)b + lean);
        art::dots(cv, p.x, p.y, q.x, q.y, 12, lane, 90);
    };
    for (int i = 0; i < n; ++i) {
        if (!hit(i)) continue;
        ++hits;
        if (from >= 0) thread(from, i);
        else first = i;
        from = i;
    }
    if (first != from) thread(from, first);
    Str<16> line;
    line.num(hits).add(" IN ").num(n);
    cv.text(F::kDisplay700_22, kCx, kCy - 50, name, acc, Align::Center, kLs04);
    cv.text(F::kMono400_16, kCx, kCy - 22, line.c_str(), kCapInk, Align::Center);
    const int room = 1850 / n, wide = clampi(room * 9 / 20, 6, 42);   // px from a step to the next on the ring, about, and a stone's breadth
    auto lastOfBar = [&](int i) {
        for (int k = i + 1; k < n && k % cap::kStepsPerBar; ++k) if (hit(k)) return false;
        return true;
    };
    auto step = [&](int i) {
        const StepView sv = stepView(g, li, i, f.tp.fill, smp);
        const At p = at((float)i);
        const int d = i % cap::kStepsPerBeat == 0 ? 9 : 6;
        if (!sv.on || lean != 0) cv.fill(p.x - d / 2, p.y - 3, d, 6, i % cap::kStepsPerBeat == 0 ? kPebbleBeat : kPebble, 255, 2);
        if (!sv.on) return;
        const At s = at((float)i + lean);
        const int size = 190 + (int)(66.0f * s.near), h = (24 + (kTall - 24) * lift.of(i, sv.c.vel ? sv.c.vel : 1) / 127) * size >> 8;   // of 256
        if (twin) { const At t = at((float)i + lean, 0.86f); cv.fill(t.x - 4, t.y - h / 2, 9, h / 2, lane, twin, 2); }
        if ((ln.energy & ER_RATCHET) && lastOfBar(i))
            for (int k = 0; k < kFillRatchets; ++k) { const At t = at((float)i + lean + 0.3f * (float)(k - 1), 1.12f); cv.fill(t.x - 4, t.y - 12, 9, 12, answer); }
        stones.draw(cv, i, s.x, s.y, wide * size >> 8, h, ln.energy & ER_ACCENT, answer);
    };
    // from the back to the front, the light where it is
    bool shown = !plays;
    const At light = at(where);
    auto glow = [&] {
        for (int k = 3; k >= 0; --k) { const At t = at(where - 0.22f * (float)k); art::disc(cv, t.x, t.y - 9, k ? 6 : 9, k ? lane : kInk, 255 - 60 * k, true); }   // count-ok: itself and three behind it
        shown = true;
    };
    for (int k = 0; k <= n / 2; ++k) {
        if (!shown && at((float)k).y > light.y) glow();
        step(k);
        if (k && n - k != k) step(n - k);
    }
    if (!shown) glow();
    if (const Backdrop* const cast = views::backdropOf(core::unit::Sampler + kCast)) scenes::fernSits(cv, *cast, 876, kCy + 160, f.turnMs, false);
}

// The phrase on the same meadow, in a row. A rhythm's hits are stones as tall as they are loud, a ratchet's side by side; a melody's are lights that
// hang at their notes, each as long as its gate. `twin`: STRAY, a dim light beside each. FILL's answer lies on the grass before them: ACCENT a bar,
// ROLL three on a bar's last step. LEAN moves a hit off the mark it leaves on the ground. `at`: where in the phrase it is playing, < 0 stopped.
static void drawRow(Canvas& cv, const Phrase& ph, const UiFrameState& f, int y, int h, uint32_t lane, float at, bool melodic, int twin, uint8_t onFill, bool lifted, int lean, Lift lift) {
    constexpr int kX = 48, kW = kWidth - 2 * kX, px = art::kPx;
    const int n = ph.len ? ph.len : 1, cw = kW / n, foot = y + h;
    const Reach r = reachOf(ph, melodic);
    const int rh = r.rows > 1 ? (h - 24) / r.rows : 0;
    Stones stones{lane};
    if (at >= 0.0f) stones.read(at - (float)lean / (float)cap::kTicksPerStep, n, f.hitAgeMs, [&](int i) { return stepOn(ph.steps[i]); });
    const uint32_t answer = lifted ? kInk : mix(lane, kDark, 120);
    for (int i = 0; i < n; ++i) {
        const StepCore& s = ph.steps[i];
        const int line = kX + i * cw, off = lean * cw / cap::kTicksPerStep, x = line + off < kX ? kX : line + off;   // (the first hit, early: on the edge)
        const bool on = stepOn(s);
        if (!on || off) cv.fill(line + cw / 2 - px, foot + px, i % cap::kStepsPerBeat ? px : 2 * px, px, i % cap::kStepsPerBeat ? kPebble : kPebbleBeat);
        if (!on) continue;
        if (onFill & ER_ACCENT) cv.fill(x + 1, foot + 4 * px, cw - px, px, answer);
        if ((onFill & ER_RATCHET) && (i + 1) % cap::kStepsPerBar == 0)
            for (int k = 0; k < kFillRatchets; ++k) cv.fill(x + 1 + k * (cw - 2) / kFillRatchets, foot + 6 * px, (cw - 2) / kFillRatchets - 2, 2 * px, answer);
        if (r.rows > 1) {
            const int len = clampi(cw * gateLen(s.gate) / kGatePerStep, 5 * px, (n - i) * cw) - 1, thick = clampi(rh - 2, 4 * px, 5 * px), top = y + (r.hi - s.note) * rh;
            if (twin) cv.fill(x + 1 + cw / 3, top + (s.note < r.hi ? -rh / 2 : rh / 2), len * 2 / 3, thick, lane, twin, 2);
            stones.hang(cv, i, x + 1, top, len, thick, foot);
        } else {
            const int k = ratchet(s), bw = cw / k, tall = 18 + (h - 18) * lift.of(i, s.vel) / 127;
            for (int a = 0; a < k; ++a) stones.draw(cv, i, x + a * bw + bw / 2, foot, bw * 3 / 4 < 45 ? bw * 3 / 4 : 45, tall);
        }
    }
    if (at >= 0.0f) stones.light(cv, kX + (int)(at * (float)cw), foot - px, cw / 4);
}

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
    constexpr int kX = 48, kW = kWidth - 2 * kX, kRollH = 48, kMainRollH = 137;
    // the step of the phrase playing now (the sequencer's rule, F02): lane step i plays ROTATE + i, HALF every other, DOUBLE two at once
    float at = -1.0f;
    if (f.tp.playing && f.tp.shownStep >= 0 && ln.len && ph->len) {
        const float i = whereIn(f, f.tp.shownStep % ln.len, 0.0f), k = ln.rate == PR_HALF ? i * 0.5f : ln.rate == PR_DOUBLE ? 2.0f * i : i;
        at = fmodf((float)ln.rotate + k, (float)ph->len);
    }
    const SourceMode& sm = ui.source();
    const PhraseShelf bank(ui.phrases(), pj);
    const int prev = sm.bankNeighbour(-1, ph->kind), next = sm.bankNeighbour(+1, ph->kind);
    if (prev >= 0) {
        drawNeighbour(cv, bank.at(prev), kX, kMainTop + 24, kW, kRollH, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + 1, bank.at(prev).name, kCapMute, Align::Left);
    }
    const int twin = strayAlpha(ln, pj.sounds[ui.sel()]);
    drawRow(cv, *ph, f, kMainTop + 112, kMainRollH, kPartHex[ui.sel()], at, melodic, twin, ln.energy, f.tp.fill || ui.transport().energy > ui.pattern().rest,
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
            chordName(t, chordRoot(pj.key, scale, c->slots[i].degree), iv, n, Spelling(pj));
        }
        cv.text(F::kMono400_16, kX + kW, kMainTop + 82, t.c_str(), kInk, Align::Right);
    }
    if (next >= 0) {
        constexpr int kNextY = kSideY - 9 - kRollH;
        drawNeighbour(cv, bank.at(next), kX, kNextY, kW, kRollH, melodic);
        cv.text(F::kMono400_16, kX, kNextY - 23, bank.at(next).name, kCapMute, Align::Left);
    }
}

}  // namespace gfx::page
