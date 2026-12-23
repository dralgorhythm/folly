#include "app/ListenFrom.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// LISTEN (U05): a needle meter per listen point, centred under its DEPTH capsule and over its FROM capsule, with a cable down to what it listens to.
// The coloured arc is DEPTH's reach from the middle; the needle is what the point gets now. The source under it moves with what it
// reads: the bar's beads fill, the beat's drum swells, Energy's bars light, a hit's mark is as big as the hit, a value's bead climbs, a world's jar
// fills. With no source the cable hangs loose and the
// line under it says which knob plugs it in.
namespace {

constexpr int kMeterW = 208, kMeterH = 136, kMeterY = 96, kHubY = kMeterY + 122, kArcR = 88, kNeedleR = 82;
constexpr int kSrcY = 336;               // the middle of the source's picture
constexpr float kSwing = 0.9f;           // the needle's angle at full scale, either side of upright, in radians

struct Pt { int x, y; };
Pt onDial(int cx, float v, int r) {
    const float a = v * kSwing;
    return {cx + jr(sinf(a) * r), kHubY - jr(cosf(a) * r)};
}

void drawMeter(Canvas& cv, int cx, const char* name, int depth, float now, bool on, uint32_t acc) {
    const int x = cx - kMeterW / 2;
    const uint32_t paper = on ? kCardStock : mix(kCardShade, kScreenBg, kOpacityOff), ink = kCardInk;
    cv.fill(x + 4, kMeterY + 5, kMeterW, kMeterH, 0x000000, 110, 10);
    cv.fill(x, kMeterY, kMeterW, kMeterH, ink, 255, 10);
    cv.fill(x + 6, kMeterY + 6, kMeterW - 12, kMeterH - 12, paper, 255, 6);
    constexpr int kMarks = 20;           // along the arc; a longer one every fifth
    const uint32_t reach = mix(acc, ink, 170);
    for (int k = -kMarks; k <= kMarks; ++k) {
        const float v = k / (float)kMarks;
        const bool in = on && (depth > 0 ? k >= 0 && k * 1000 <= depth * kMarks : k <= 0 && k * 1000 >= depth * kMarks);
        const Pt p = onDial(cx, v, kArcR);
        const int s = in ? 6 : 3;
        cv.fill(p.x - s / 2, p.y - s / 2, s, s, in ? reach : on ? kCardLine : kCardInk);
        if (k % 10 == 0) {
            const Pt q = onDial(cx, v, kArcR + 9);
            cv.fill(q.x - 2, q.y - 2, 4, 4, ink);
        }
    }
    const Pt tip = onDial(cx, now, kNeedleR);
    art::dots(cv, cx, kHubY, tip.x, tip.y, 3, on ? kWarn : kCardInk);
    art::disc(cv, cx, kHubY, 9, ink);
    cv.text(F::kDisplay600_16, x + 16, kMeterY + 104, name, ink, Align::Left, kLs04);   // beside the hub: the needle never crosses it
}

// The cable from the meter to its source, plugged in; or hanging loose, its plug swung aside.
void drawCable(Canvas& cv, int cx, bool on, uint32_t c) {
    const int y0 = kMeterY + kMeterH, y1 = on ? kSrcY - 34 : kSrcY - 44;
    cv.fill(cx - 7, y0, 14, 8, kCardLine, 255, 2);
    constexpr int kLinks = 14;
    int px = cx, py = y0 + 8;
    for (int k = 1; k <= kLinks; ++k) {
        const float u = k / (float)kLinks;
        const int x = cx + jr(on ? sinf(u * 6.2832f) * 12.0f : u * u * 34.0f), y = y0 + 8 + jr(u * (y1 - y0 - 8));
        art::dots(cv, px, py, x, y, 3, c);
        px = x;
        py = y;
    }
    cv.fill(px - 5, py, 12, 12, on ? c : kCardLine, 255, 2);
    if (!on) cv.fill(px - 1, py + 12, 4, 7, kDim);
}

// The source, `r` what it reads now (0..1).
void drawSourceArt(Canvas& cv, int cx, uint8_t source, float r, uint32_t c) {
    constexpr uint32_t kOffArt = 0x2e2721;
    r = r < 0 ? 0 : r > 1 ? 1 : r;
    if (source >= MSRC_WORLD && source < MSRC_ZERO) {   // a world's reading: a jar, filled to it
        const int h = jr(r * 44);
        cv.fill(cx - 23, kSrcY - 26, 46, 54, 0x1b1713, 255, 8);
        if (h) cv.fill(cx - 19, kSrcY + 24 - h, 38, h, c, 255, 4);
        cv.stroke(cx - 23, kSrcY - 26, 46, 54, 2, kCardLine, false, 255, 8);
        cv.fill(cx - 17, kSrcY - 32, 34, 6, kCardLine, 255, 2);
        return;
    }
    switch (source) {
        case MSRC_ZERO: case MSRC_ZERO + 1: case MSRC_ZERO + 2:
            if (source == MSRC_ZERO) {          // the bar: eight beads, filling
                for (int k = 0; k < 8; ++k) art::disc(cv, cx - 63 + k * 18, kSrcY, 7, r * 8 > k ? c : kOffArt);   // count-ok: eight beads to a bar
            } else if (source == MSRC_ZERO + 1) {   // the beat: a drum's skin, struck
                art::disc(cv, cx, kSrcY, 27, kOffArt);
                art::disc(cv, cx, kSrcY, 6 + jr(r * 18), c);
            } else {                     // Energy: bars, each taller
                for (int k = 0; k < 3; ++k) {    // count-ok: Energy's three levels
                    const int h = 14 + k * 18;
                    cv.fill(cx - 32 + k * 24, kSrcY + 26 - h, 16, h, r * 3 > k ? c : kOffArt, 255, 3);
                }
            }
            return;
        case MSRC_VEL: {                 // the hit: as big as it was hard, with its rays
            const int d = 6 + jr(r * 14);
            for (int k = 0; k < 8; ++k) {   // count-ok: eight rays
                const float a = k * 0.7854f;
                const int x = cx + jr(cosf(a) * (d + 9)), y = kSrcY + jr(sinf(a) * (d + 9));
                cv.fill(x - 2, y - 2, 5, 5, c);
            }
            art::disc(cv, cx, kSrcY, d, c);
            return;
        }
        case MSRC_VALUE:                 // the hit's value: a bead on a ladder
            for (int k = 0; k < 5; ++k) cv.fill(cx - 24, kSrcY - 24 + k * 12, 48, 3, kOffArt);   // count-ok: the ladder's rungs
            art::disc(cv, cx, kSrcY + 24 - jr(r * 48), 8, c);
            return;
        default: cv.stroke(cx - 14, kSrcY - 6, 28, 28, 2, kOffText, true, 255, 14);   // an empty socket
    }
}

}  // namespace

void drawListen(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const ListenMode& lm = ui.listen();
    const Sound& s = ui.project().sounds[ui.part()];
    const int kColW = capX(1) - capX(0);   // a column is a knob column: it follows the capsules wherever they sit
    bool any = false;
    for (int i = 0; i < cap::kListenPoints; ++i) any = any || lm.point(i).name;
    if (!any) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "this sound has no listen points yet", kDim, Align::Center); return; }
    for (int i = 0; i < cap::kListenPoints; ++i) {
        const engines::ListenPoint& pt = lm.point(i);
        const int cx = capX(i) + kCapW / 2;   // under its DEPTH capsule and over its FROM capsule
        if (!pt.name) { cv.stroke(cx - kMeterW / 2, kMeterY, kMeterW, kMeterH, 2, kOffText, true, 255, 10); continue; }
        const app::Mover& l = s.movers[i];
        const bool wired = l.source != MSRC_OFF, on = wired && l.depth != 0;
        const float now = on ? f.listen[i] : 0.0f;
        const uint32_t c = on ? acc : kDim;
        drawCable(cv, cx, wired, c);
        drawMeter(cv, cx, pt.name, l.depth, now, on, acc);
        drawSourceArt(cv, cx, l.source, on ? now * 1000.0f / l.depth : 0.0f, c);
        Text from;
        lm.fromName(listenFrom(l.source), from);
        if (wired) from.add(GLYPH_DOT).add(ListenMode::modeName(app::moverFollow(l.follow, pt.modes)));
        cv.text(F::kMono400_16, cx, 390, wired ? from.c_str() : "TURN FROM TO PLUG IN", on ? kInk : kDim, Align::Center, 0, kColW - 12);
    }
}

}  // namespace gfx::page
