#include "gfx/pages/Stones.h"

#include <stdlib.h>
static int runeTake() { static const int t = getenv("RUNE") ? atoi(getenv("RUNE")) : 1; return t; }

#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "app/PhraseBank.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

// SOURCE on a lane that plays a pattern of its own: a meadow by night under the folly (tools/art/stone_circle.py) and standing stones on it
// (tools/art/standing_stones.py), one a hit. A light goes from stone to stone and lands on each as it sounds.
namespace gfx::page {

using scenes::nearest;

namespace {

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float around(float v, float n) { v = fmodf(v, n); return v < 0.0f ? v + n : v; }
float apart(float a, float b, float n) { return around(a - b + n * 0.5f, n) - n * 0.5f; }   // from b to a, the short way round
void ease(float& v, float to, float part) { v = fabsf(to - v) < 0.01f ? to : v + (to - v) * part; }

}  // namespace

void StonesSeen::follow(const Stone* hits, int n, int len, int onLane, int ofKind, uint32_t now) {
    constexpr uint32_t kAwayMs = 400;   // the page was not on show
    constexpr float kEaseMs = 70.0f, kSinkMs = 160.0f, kFar = 3.0f;   // a hit further off than kFar steps is another hit
    const float pass = (float)(len ? len : 1), ran = (float)(now - ms);
    const bool fresh = lane != onLane || kind != ofKind || steps != len || now - ms > kAwayMs;
    const float part = fresh ? 1.0f : 1.0f - expf(-ran / kEaseMs);
    ms = now; lane = onLane; kind = ofKind; steps = len;
    float close = pass, lo = 127.0f, hi = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float d = n > 1 ? around(hits[(i + 1) % n].at - hits[i].at, pass) : pass;
        close = d < close ? d : close;
        lo = hits[i].pitch < lo ? hits[i].pitch : lo;
        hi = hits[i].pitch > hi ? hits[i].pitch : hi;
    }
    ease(gap, close, part);
    if (n) { ease(low, lo, part); ease(high, hi, part); }
    if (fresh) count = 0;
    for (int i = 0; i < count; ++i) stone[i].here = false;
    bool found[cap::kMaxSteps] = {};
    for (float reach : {0.3f, kFar})   // first the hits that stayed, then those that went somewhere
        for (int i = 0; i < n; ++i) {
            if (found[i]) continue;
            int best = -1;
            float least = reach;
            for (int k = 0; k < count; ++k)
                if (const float d = fabsf(apart(hits[i].at, stone[k].at, pass)); !stone[k].here && d < least) { least = d; best = k; }
            if (best < 0) continue;
            Stone& s = stone[best];
            float way = 0.0f;
            ease(way, apart(hits[i].at, s.at, pass), part);
            s.at = around(s.at + way, pass);
            ease(s.loud, hits[i].loud, part);
            ease(s.pitch, hits[i].pitch, part);
            ease(s.up, 1.0f, part);
            s.holds = hits[i].holds; s.times = hits[i].times;
            s.here = found[i] = true;
        }
    for (int i = 0; i < n; ++i)
        if (!found[i] && count < kMost) { stone[count] = hits[i]; stone[count++].up = fresh ? 1.0f : 0.15f; }
    int kept = 0;
    for (int i = 0; i < count; ++i) {
        Stone s = stone[i];
        if (!s.here && (s.up -= ran / kSinkMs) <= 0.0f) continue;
        int k = kept++;   // in the order they are played
        for (; k > 0 && stone[k - 1].at > s.at; --k) stone[k] = stone[k - 1];
        stone[k] = s;
    }
    count = kept;
}

namespace {

constexpr uint32_t kWhite = 0xfff6e6, kPebble = 0x4c5e58, kPebbleBeat = 0x8c9a90;
constexpr int kLeft = 60, kWide = 840, kFoot = kMainTop + 296;                 // the row a phrase stands in
constexpr int kCx = kWidth / 2, kCy = kMainTop + 222, kRx = 345, kRy = 112;   // the ring: step 1 furthest off in the middle, and clockwise
constexpr int kBoulderW = 20, kBoulderH = 40, kTall = 62;                     // the sheet's stones, in its pixels

struct Spot { int x, y; float near; };   // near: 0 at the back of the ring, 1 in front, and in a row
enum class Shown : uint8_t { Ring, Row, Tune };   // steps; a phrase; a phrase with notes, its stones as tall as those are high

struct Meadow {
    Canvas& cv;
    const Backdrop* cast;   // the stones' sheet; none on the card: only what is lit shows
    StonesSeen& seen;
    Shown shown;
    uint32_t lane, answer;  // the lane's colour, and its answer to FILL in it: bright while FILL lifts the lane
    uint8_t onFill;         // ... ER_ACCENT, ER_RATCHET
    int twin;                // STRAY's
    int sky;                // the light goes no higher
    float where, stepMs, struck, hitMs;   // where the lane is (< 0: stopped), how long a step takes, the last hit's light and age
    int last = -1, next = -1;             // the stone that sounded and the one to come
    float ago = 0.0f, gap = 1.0f;         // steps since the one, and from it to the other

    float len() const { return (float)(seen.steps ? seen.steps : 1); }
    float room() const { return (shown == Shown::Ring ? 1850.0f : (float)kWide) / len(); }   // px from a step to the next (on the ring, about)
    Spot at(float step, float out = 1.0f) const {
        if (shown != Shown::Ring) return {kLeft + nearest((step + 0.4f) * room()), kFoot, 1.0f};
        const float a = 2.0f * scenes::kPi * step / len();
        return {kCx + nearest((float)kRx * out * sinf(a)), kCy - nearest((float)kRy * out * cosf(a)), 0.5f - 0.5f * cosf(a)};
    }
    void find() {
        if (where < 0.0f) return;
        float ahead = 1e9f;
        ago = 1e9f;
        for (int i = 0; i < seen.count; ++i) {
            if (!seen.stone[i].here) continue;
            const float d = around(where - seen.stone[i].at, len());
            if (d < ago) { ago = d; last = i; }
            if (len() - d < ahead) { ahead = len() - d; next = i; }
        }
        gap = ago + ahead > 0.01f ? ago + ahead : 0.01f;
    }
    // How large a stone is drawn, of 256, and how many of its rows stand out of the ground: as big as the closest two leave room for
    bool slim() const { return shown == Shown::Tune && room() * seen.gap < 44.0f; }
    int size(const StonesSeen::Stone& s, float near) const {
        if (shown == Shown::Tune) return slim() ? nearest(256.0f * clampf(room() * seen.gap / 26.0f, 0.5f, 1.0f)) : 256;
        const float wide = shown == Shown::Ring ? clampf(room() * 0.62f * seen.gap, 18.0f, 54.0f) : clampf(room() * 0.86f * clampf(seen.gap, 1.0f, 1.6f), 12.0f, 60.0f);
        return nearest(wide * (256.0f / (float)(kBoulderW * art::kPx)) * (0.78f + 0.3f * near) * (0.5f + 0.5f * s.loud));
    }
    int rows(const StonesSeen::Stone& s, int size) const {
        const float full = shown == Shown::Tune ? (26.0f + (s.pitch - seen.low) * 36.0f / (seen.high - seen.low > 1.0f ? seen.high - seen.low : 1.0f)) * 256.0f / (float)size : (float)kBoulderH;
        return clampi(nearest(full * s.up), 1, shown == Shown::Tune ? kTall : kBoulderH);
    }
    int top(const StonesSeen::Stone& s) const {
        const Spot p = at(s.at);
        const int z = size(s, p.near);
        return p.y - (rows(s, z) * z >> 8) * art::kPx;
    }
    void stand(const Figure& fig, int x, int y, uint32_t c, uint32_t lit, int size, int alpha = 255) const {
        if (cast) cv.figure(x - (fig.w * size >> 8) * art::kPx / 2, y - (fig.h * size >> 8) * art::kPx, fig.w, fig.h, *cast, fig.x, fig.y, c, lit, 0, alpha, 0, 0, size);
    }
    void glow(int x, int y, int r, int alpha) const {
        if (alpha < 6) return;
        art::disc(cv, x, y, r, lane, alpha / 3, true);
        art::disc(cv, x, y, r * 2 / 3, lane, alpha / 2, true);
    }
    // A rune on a stone, `x` its middle and `y` its foot: carved, and between `from` and `to` of its height (from the foot up) alight
    struct Lit { float from = 0.0f, to = 0.0f, bright = 0.0f; };
    void rune(const Figure& cut, int haloX, int haloY, int x, int y, int size, float awake, const Lit& lit) const {
        const int px = art::kPx, w = (cut.w * size >> 8) * px, h = (cut.h * size >> 8) * px;
        stand(cut, x, y, mix(lane, 0x32323e, nearest(255.0f * awake)), kWhite, size);
        const int a = nearest(clampf(lit.from, 0.0f, 1.0f) * (float)h), b = nearest(clampf(lit.to, 0.0f, 1.0f) * (float)h);
        if (b <= a || lit.bright < 0.03f) return;
        const Figure halo = {(int16_t)haloX, (int16_t)haloY, cut.w, cut.h};
        cv.pushClip(x - w, y - b, 2 * w, b - a);
        stand(halo, x, y, lane, kWhite, size, nearest(150.0f * lit.bright));
        stand(cut, x, y, mix(kWhite, lane, 150), kWhite, size, nearest(255.0f * lit.bright));
        cv.popClip();
        if (b < h && lit.from <= 0.0f) glow(x, y - b, 15, nearest(230.0f * lit.bright));   // where the light has got to
        if (a > 0) glow(x, y - a, 15, nearest(230.0f * lit.bright));
    }
    // One stone at its foot, its rune on it, and all of it alight for a moment as it sounds
    void draw(const StonesSeen::Stone& s, int x, int y, int size, float awake, const Lit& lit, float light, int marks, float done) const {
        const int px = art::kPx, n = rows(s, size);
        const int16_t k = s.shape & 3, h = (int16_t)n;
        const bool tune = shown == Shown::Tune;
        const Figure fig = !tune ? Figure{(int16_t)(4 + 22 * k), 4, kBoulderW, h} : slim() ? Figure{(int16_t)(146 + 10 * k), 50, 8, h} : Figure{(int16_t)(4 + 17 * k), 50, 15, h};
        const Figure full = {(int16_t)(fig.x + (!tune ? 90 : slim() ? 42 : 70)), fig.y, fig.w, h};
        const int w = (fig.w * size >> 8) * px, tall = (n * size >> 8) * px;
        cv.fill(x - w / 2 - px, y - 4, w + 3 * px, 3 * px, 0x080c10, 150, 4);
        if (light > 0.0f) glow(x, tune ? y - tall + 8 * px : y - tall * 3 / 5, tune ? 57 : tall * 3 / 4, nearest(190.0f * light));
        stand(fig, x, y, lane, kWhite, size);
        if (struck > 0.0f && light > 0.0f) stand(full, x, y, mix(kWhite, lane, nearest(120.0f * struck)), kWhite, size, nearest(200.0f * struck * struck));
        if (!tune) { if (n > 34) rune({(int16_t)(188 + 16 * k), 4, 15, 26}, 256 + 16 * k, 4, x, y - (6 * size >> 8) * px, size, awake, lit); }
        else if (marks) {   // one for each step it holds, as many as there is room for, the first at the top
            const int fits = (n - 8) / 9, m = marks < fits ? marks : fits;
            for (int q = 0; q < m; ++q) {
                const float t = clampf(done * (float)m - (float)q, 0.0f, 1.0f);
                const int g = (s.shape + q * 3) & 7;
                rune({270, (int16_t)(34 + 10 * g), 9, 9}, 286, 34 + 10 * g, x, y - tall + (((7 + 9 * (q + 1)) * size >> 8) * px), size, awake * 0.6f + 0.4f, {0.0f, 1.0f, lit.bright * t});
            }
        } else if (n > 14) {
            const int16_t rh = (int16_t)(n - 10 < 54 ? n - 10 : 54);
            const int y1 = y - tall + ((7 + rh) * size >> 8) * px;
            if (slim()) rune({(int16_t)(122 + 8 * k), 116, 7, rh}, 160 + 8 * k, 116, x, y1, size, awake, lit);
            else rune({(int16_t)(4 + 14 * k), 116, 12, rh}, 60 + 14 * k, 116, x, y1, size, awake, lit);
        }
        if (onFill & ER_ACCENT) cv.fill(x - w / 4, y - tall - 2 * px, w / 2, px, answer);
    }
    void stoneAt(int i) const {
        const StonesSeen::Stone& s = seen.stone[i];
        const Spot p = at(s.at);
        const float u = ago / gap;
        int order = 0;   // how many come before it
        if (next >= 0) for (int k = next; k != i; k = (k + 1) % seen.count) ++order;
        constexpr float kAwake[] = {0.75f, 0.6f, 0.45f, 0.3f};   // the next ones' runes wake in turn
        const float awake = next < 0 ? 0.6f : kAwake[order < 3 ? order : 3];
        if (twin) {
            const Spot t = shown == Shown::Ring ? at(s.at, 0.84f) : Spot{p.x + nearest(room() * 0.45f), p.y, 1.0f};
            const int h = (p.y - top(s)) / 2;
            cv.fill(t.x - 4, t.y - h, 9, h, lane, twin, 3);
        }
        Lit lit;
        const bool comes = i == next, sounded = i == last;
        if (comes && gap > 0.0f) lit = {0.0f, u, 0.35f + 0.65f * u};
        if (shown == Shown::Tune) {
            const int take = runeTake();
            const float held = clampf(s.holds, 0.25f, gap > 0.0f && sounded ? gap : len()), left = !sounded ? 0.0f : ago < held ? 1.0f : clampf(1.0f - (ago - held) * 0.7f, 0.0f, 1.0f), h = sounded ? clampf(ago / held, 0.0f, 1.0f) : 0.0f;
            if (take == 2 || take == 3) lit = {};
            if (sounded && !(comes && u > 0.5f)) lit = take == 1 ? Lit{0.0f, 1.0f, left} : take == 2 ? Lit{1.0f - h, 1.0f, left} : take == 3 ? Lit{0.0f, 1.0f, left} : Lit{0.0f, 1.0f - h, 1.0f};
            const int marks = take == 3 ? clampi(nearest(s.holds), 1, 8) : 0;
            draw(s, p.x, p.y, size(s, 1.0f), awake, lit, left > 0.0f ? 0.4f * left + 0.6f * struck * struck : 0.0f, marks, h);
            return;
        }
        const float light = sounded ? 0.25f * (1.0f - u) + 0.75f * struck * struck : 0.0f;
        if (sounded && !(comes && u > 0.5f)) lit = {0.0f, 1.0f, clampf(1.0f - u * 1.2f, 0.0f, 1.0f)};
        const int n = s.times ? s.times : 1, each = size(s, p.near) / (n > 2 ? 2 : 1);
        for (int a = 0; a < n; ++a) draw(s, p.x + (2 * a - n + 1) * nearest(room()) / (2 * n), p.y, each, awake, lit, light, 0, 0.0f);
    }
    // FILL's ROLL: three small stones after a bar's last hit, outside the ring or before the row
    void rolls() const {
        for (int i = 0; i < seen.count; ++i) {
            const StonesSeen::Stone& s = seen.stone[i];
            const int bar = (int)s.at / cap::kStepsPerBar;
            if (!s.here || (i + 1 < seen.count && (int)seen.stone[i + 1].at / cap::kStepsPerBar == bar)) continue;
            for (int k = 0; k < kFillRatchets; ++k) {
                Spot t = at(s.at + 0.3f * (float)(k - 1), 1.12f);
                if (shown != Shown::Ring) t = {t.x + (k - 1) * 9, t.y + 33, 1.0f};
                cv.fill(t.x - 4, t.y - 12, 9, 12, answer, 255, 3);
            }
        }
    }
    void pebbles() const {
        for (int i = 0; i < seen.steps; ++i) {
            const Spot p = at((float)i);
            const bool beat = i % cap::kStepsPerBeat == 0;
            cv.fill(p.x - (beat ? 5 : 3), p.y - (shown == Shown::Ring ? 3 : -6), beat ? 10 : 6, beat ? 6 : 5, beat ? kPebbleBeat : kPebble, 255, 2);
        }
    }
    void ripple() const {   // on the grass, from the stone that sounded
        constexpr float kRippleMs = 700.0f;
        if (last < 0 || hitMs > kRippleMs) return;
        const Spot p = at(seen.stone[last].at);
        const float u = hitMs / kRippleMs, w = 30.0f + 95.0f * sqrtf(u);
        const int n = nearest(w * 1.1f), alpha = nearest(230.0f * (1.0f - u) * (1.0f - u));
        for (int k = 0; k < n; ++k) {
            const float a = 2.0f * scenes::kPi * (float)k / (float)n;
            cv.fill(art::snap(p.x + nearest(w * cosf(a))), art::snap(p.y + nearest(w * 0.3f * sinf(a))), art::kPx, art::kPx, mix(kWhite, lane, 170), alpha);
        }
    }
    // The light: over in an arc, down on the next stone as it sounds. On a held note it rests until two steps before. Under a turning knob, where the
    // stones go away beneath it, it comes after them.
    void light(uint32_t turnMs) const {
        if (last < 0) return;
        const StonesSeen::Stone &a = seen.stone[last], &b = seen.stone[next];
        const Spot p = at(a.at), q = at(b.at);
        const float rest = shown == Shown::Tune ? clampf(a.holds, 0.0f, gap > 2.0f ? gap - 2.0f : gap * 0.2f) : 0.0f;
        const float u = clampf((ago - rest) / (gap - rest), 0.0f, 1.0f), ms = (gap - rest) * stepMs;
        float x0 = (float)p.x, y0 = (float)top(a), x1 = (float)q.x, y1 = (float)top(b);
        if (shown != Shown::Ring && q.x <= p.x) {   // round the end of the row: out on the right, in on the left
            constexpr float kOut = 160.0f;
            if (u < 0.5f) { x1 = x0 + kOut; y1 = y0 - 10.0f; } else { x0 = x1 - kOut; y0 = y1 - 10.0f; }
        }
        const float high = clampf(26.0f + 0.16f * (fabsf(x1 - x0) + fabsf(y1 - y0)) + 0.03f * ms, 24.0f, 96.0f);
        auto on = [&](float v) {
            v = v < 0.0f ? 0.0f : v;
            const float y = y0 + (y1 - y0) * v - 4.0f * high * v * (1.0f - v) - 9.0f;
            return Spot{nearest(x0 + (x1 - x0) * v), nearest(y < (float)sky ? (float)sky : y), 0.0f};
        };
        const Spot to = on(u);
        const float part = turnMs < 300 ? 0.28f : turnMs < 500 ? 0.6f : 1.0f;
        ease(seen.lightX, (float)to.x, part);
        ease(seen.lightY, (float)to.y, part);
        const int dx = nearest(seen.lightX) - to.x, dy = nearest(seen.lightY) - to.y;
        constexpr int kTrail = 5;
        for (int k = kTrail; k > 0; --k) {
            const Spot t = on(u - clampf(21.0f / (ms + 1.0f), 0.016f, 0.16f) * (float)k);
            art::disc(cv, t.x + dx, t.y + dy, 9 - k, mix(kWhite, lane, 255 - 45 * k), 220 - 34 * k, true);
        }
        glow(to.x + dx, to.y + dy, 27, 130);
        art::disc(cv, to.x + dx, to.y + dy, 9, kWhite, 255, true);
    }
    void drawAll(uint32_t turnMs) {
        find();
        pebbles();
        ripple();
        if (onFill & ER_RATCHET) rolls();
        // from the back to the front
        constexpr int kDeep = 24;
        for (int band = 0; band < (shown == Shown::Ring ? kDeep : 1); ++band)
            for (int i = 0; i < seen.count; ++i)
                if (shown != Shown::Ring || (int)(at(seen.stone[i].at).near * ((float)kDeep - 0.01f)) == band) stoneAt(i);
        light(turnMs);
    }
};

// The chords of the phrase's file, and the key that takes them
void chordsLine(Canvas& cv, const Project& pj, const PhraseChords& c, int x, int y) {
    Text t;
    t.add(keymap::capOf(Key::Ok)).add(" SETS");
    for (int i = 0; i < c.length; ++i) {
        const int scale = c.slots[i].flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale;
        int iv[kMaxChordNotes];
        const int n = diatonicChord(scale, c.slots[i].degree, kTriad, iv);
        t.ch(' ');
        chordName(t, chordRoot(pj.key, scale, c.slots[i].degree), iv, n);
    }
    cv.text(F::kMono400_16, x, y, t.c_str(), kInk, Align::Left);
}

}  // namespace

// Steps and EUCLID in a ring; a phrase in a row, with its neighbours' names under its own: what the next click either way brings. The light a hit
// makes is the lane's own (UiFrameState::hitAgeMs), so a muted lane's stones stay dark. LILT is in how loud they stand, LEAN moves them off their
// pebbles, STRAY puts a dim twin beside each, and FILL's answer is there too, dim until FILL lifts the lane.
void drawStones(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    constexpr int kX = 24, kY = kMainTop + 14;
    const Project& pj = ui.project();
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const Phrase* const ph = ln.source == SRC_PHRASE ? phraseAt(pj, ln.phrase) : nullptr;
    const float lean = (float)leanOf(pj, ln, li) / (float)cap::kTicksPerStep, rate = !ph ? 1.0f : ln.rate == PR_HALF ? 0.5f : ln.rate == PR_DOUBLE ? 2.0f : 1.0f;
    const Lift lift = !ph || (ln.rate == PR_NORMAL && !ln.rotate) ? liftOf(f.tp, ln) : Lift{};
    const int n = ph ? ph->len : ln.len;
    const RoleGroup group = ph && isPhraseKind(ph->kind) ? kRoles[ph->kind].group : RoleGroup::Floor;
    bool notes = group != RoleGroup::Floor && group != RoleGroup::Motion;
    StonesSeen::Stone hits[cap::kMaxSteps];
    int count = 0, first = -1;
    bool differ = false;
    const bool smp = samplerOf(pj, li);
    for (int i = 0; i < n; ++i) {
        const StepView v = ph ? StepView{} : stepView(g, li, i, f.tp.fill, smp);
        const StepCore& s = ph ? ph->steps[i] : v.c;
        if (ph ? !stepOn(s) : !v.on) continue;
        if (first < 0) first = s.note;
        differ = differ || s.note != first;
        hits[count++] = {around((float)i + lean, (float)n), (float)lift.of(i, s.vel ? s.vel : 1) / 127.0f, (float)s.note, (float)gateLen(s.gate) / (float)kGatePerStep, 1.0f,
                         (uint8_t)(ph ? ratchet(s) : 1), (uint8_t)(i + i / 4), true};
    }
    notes = notes && differ;
    StonesSeen& seen = ui.stonesSeen();
    seen.follow(hits, count, n, li, ph ? 1 + notes : 0, f.nowMs);

    const PhraseChords* const chords = ph ? ui.source().chords() : nullptr;
    const bool plays = f.tp.playing && f.tp.shownStep >= 0 && n > 0 && ln.len > 0;
    // the sequencer's rule (F02): lane step i plays a phrase's ROTATE + i, HALF every other, DOUBLE two at once
    const float at = plays ? (float)(f.tp.shownStep % ln.len) + (float)f.tp.stepPart * (1.0f / 256.0f) : 0.0f;
    const bool lifted = f.tp.fill || ui.transport().energy > g.rest;
    const uint32_t lane = kPartHex[li];
    Meadow m{cv, views::backdropOf(core::unit::Transport + kCast), seen, !ph ? Shown::Ring : notes ? Shown::Tune : Shown::Row, lane, lifted ? kInk : mix(lane, kDark, 120), lifted || (!ph && f.active == 3) ? ln.energy : (uint8_t)0,
             strayAlpha(ln, pj.sounds[li]), !ph ? 100 : chords ? 200 : 178, !plays ? -1.0f : ph ? fmodf((float)ln.rotate + at * rate, (float)n) : at, 15000.0f / ((float)(f.tp.bpm ? f.tp.bpm : 120) * rate),
             scenes::struckFor((float)f.hitAgeMs), (float)f.hitAgeMs};
    m.drawAll(f.turnMs);

    cv.text(F::kDisplay700_22, kX, kY, ph ? ph->name : SourceMode::sourceName(SourceMode::sourcePlace(ln)), acc, Align::Left, kLs04);
    Text t;
    if (ph) {
        const PhraseShelf bank(ui.phrases(), pj);
        const int prev = ui.source().bankNeighbour(-1, ph->kind), next = ui.source().bankNeighbour(+1, ph->kind);
        if (prev >= 0) t.add("< ").add(bank.at(prev).name);
        if (prev >= 0 && next >= 0) t.add("  ");
        if (next >= 0) t.add(bank.at(next).name).add(" >");
    } else if (n > 0) t.num(count).add(" IN ").num(n);
    cv.text(F::kMono400_16, kX, kY + 28, t.c_str(), kCapInk, Align::Left);
    if (chords) chordsLine(cv, pj, *chords, kX, kY + 52);
}

}  // namespace gfx::page
