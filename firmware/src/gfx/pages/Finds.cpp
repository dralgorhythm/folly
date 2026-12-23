#include "gfx/pages/Page.h"

#if DBOY_FINDS
// FINDS, INFO's third face (app/Finds.h, app/modes/FindsMode.h): a place at dusk, and in it what the player has turned up. What has not turned up yet is
// there as a shape a step darker than what is behind it; the one FIND has picked has an outline, and the plate beside the knobs says how to find it.
//   PLACE   the place
//   FIND    the thing: its hint, or the song it was found in
//   1 to 8  the things, in the order of the lamps: a press moves one
// The place and the things are painted and lit by tools/art/finds_beach.py, which prints the table below; a place is one more table.
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

using namespace scenes;

constexpr uint32_t kHalo = 0x8fd0c0;    // the picked one's edge
constexpr uint32_t kUnfound = 0x382848, kShade = 0x5c4450;   // what is not there yet; a shadow on the sand
constexpr int kUnfoundA = 66, kPickedA = 26, kShadeA = 87, kMirroredA = 87;   // of 255
constexpr uint32_t kRed = 0xb04c48, kPaleBow = 0xc8b0b4, kString = 0xc8a8a0, kGlow = 0x90e8d8, kBeam = 0xffe0a8, kTrack = 0x6c5850;

struct Pose { Figure ink, flat; int16_t x, y; };   // as painted, and its bare shape; its place in the picture. In art pixels
struct Part { Figure f; int16_t x, y; };
struct Look {
    const Pose* poses;
    Part outline, shadow;     // of its first pose, or of the one it rests in (a shadow of no width: none)
    uint32_t own, ownLit;     // its two colours beside the sheet's twelve
};

constexpr Pose kLighthouse[] = {{{6, 1, 17, 35}, {24, 1, 17, 35}, 280, 33}};
constexpr Pose kKite[] = {{{60, 1, 23, 33}, {84, 1, 23, 33}, 185, 31}};
constexpr Pose kSailboat[] = {{{132, 1, 18, 13}, {151, 1, 18, 13}, 62, 75}};
constexpr Pose kTurtle[] = {{{189, 1, 25, 11}, {215, 1, 25, 11}, 64, 115}, {{241, 1, 25, 9}, {267, 1, 25, 9}, 64, 117}, {{293, 1, 25, 12}, {1, 37, 25, 12}, 64, 114}};
constexpr Pose kBuoy[] = {{{79, 37, 15, 22}, {95, 37, 15, 22}, 249, 79}, {{111, 37, 15, 21}, {127, 37, 15, 21}, 249, 79}, {{143, 37, 15, 21}, {159, 37, 15, 21}, 249, 79}, {{175, 37, 15, 21}, {191, 37, 15, 21}, 249, 79}, {{207, 37, 15, 22}, {223, 37, 15, 22}, 249, 79}};
constexpr Pose kJellyfish[] = {{{255, 37, 19, 6}, {275, 37, 19, 6}, 40, 109}};
constexpr Pose kCastle[] = {{{1, 60, 44, 32}, {46, 60, 44, 32}, 86, 116}, {{91, 60, 44, 32}, {136, 60, 44, 32}, 86, 116}, {{181, 60, 44, 32}, {226, 60, 44, 32}, 86, 116}};
constexpr Pose kFern[] = {{{36, 93, 25, 30}, {62, 93, 25, 30}, 143, 117}, {{88, 93, 25, 30}, {114, 93, 25, 30}, 143, 117}};
enum { LIGHTHOUSE, KITE, SAILBOAT, TURTLE, BUOY, JELLYFISH, SANDCASTLE, FERN };
constexpr Look kLooks[kFinds] = {   // in the order of kFindRows
    {kLighthouse, {{42, 1, 17, 35}, 280, 33}, {{0, 0, 0, 0}, 0, 0}, 0xffefbd, 0xc8977d},
    {kKite, {{108, 1, 23, 33}, 185, 31}, {{0, 0, 0, 0}, 0, 0}, 0xcead94, 0xddc3be},
    {kSailboat, {{170, 1, 18, 13}, 62, 75}, {{0, 0, 0, 0}, 0, 0}, 0xe1beb5, 0xe19b79},
    {kTurtle, {{27, 37, 25, 11}, 64, 115}, {{53, 37, 25, 4}, 61, 126}, 0x949969, 0x455635},
    {kBuoy, {{239, 37, 15, 21}, 249, 79}, {{0, 0, 0, 0}, 0, 0}, 0xad483f, 0xd98969},
    {kJellyfish, {{295, 37, 19, 6}, 40, 109}, {{0, 0, 0, 0}, 0, 0}, 0x71b6b5, 0xd6f3e6},
    {kCastle, {{271, 60, 44, 32}, 86, 116}, {{1, 93, 34, 10}, 90, 148}, 0xa6764e, 0xc89368},
    {kFern, {{140, 93, 25, 30}, 143, 117}, {{166, 93, 36, 11}, 145, 147}, 0x6e2c15, 0x9a3f1c},
};
constexpr uint8_t kBackToFront[kFinds] = {LIGHTHOUSE, SAILBOAT, JELLYFISH, BUOY, TURTLE, KITE, SANDCASTLE, FERN};

struct Spot { int x, y; };   // how far a thing is from where it was painted, in screen pixels
struct Seen {
    Pose pose;
    Spot off;
    int flip;
};

// There and back again at one pace: 0..far..0; `back`: on its way back
int wanders(float at, float far, bool& back) {
    const float u = at - floorf(at / (2.0f * far)) * 2.0f * far;
    back = u > far;
    return nearest(back ? 2.0f * far - u : u);
}

Seen seen(int row, float t) {
    const Look& l = kLooks[row];
    Seen s{l.poses[0], {0, 0}, 0};
    bool back = false;
    switch (row) {
        case SAILBOAT: s.off = {wanders(t * 2.2f, 180.0f, back), nearest(1.6f * sinf(t * 1.1f))}; break;
        case TURTLE: {
            constexpr uint8_t kSteps[] = {0, 1, 2, 1};
            s.pose = l.poses[kSteps[(int)(t * 1.4f) & 3]];
            s.off.x = wanders(t * 1.5f, 300.0f, back);
            break;
        }
        case BUOY: s.pose = l.poses[2 + nearest(2.0f * sinf(t * 1.4f))]; s.off.y = nearest(1.5f * sinf(t * 1.4f + 1.0f)); break;   // count-ok: five poses, upright the middle one
        case KITE: s.off = {nearest(15.0f * sinf(t * 0.8f)), nearest(7.8f * sinf(t * 1.3f + 1.0f))}; break;
        case SANDCASTLE: s.pose = l.poses[1 + nearest(sinf(t * 3.0f))]; break;
        case FERN: s.pose = l.poses[sinf(t * 5.0f) > 0.2f]; break;
        default: break;
    }
    if (back) s.flip = Canvas::kMirror;
    return s;
}

// A soft round light, in art pixels: three rounds, each in the one before
void glow(Canvas& cv, float cx, float cy, float rx, float ry, uint32_t c, float strong) {
    for (const float q : {1.0f, 0.62f, 0.32f}) {
        const float h = ry * q;
        for (int y = (int)floorf(cy - h); y <= (int)(cy + h); ++y) {
            const float dy = ((float)y + 0.5f - cy) / h, in = 1.0f - dy * dy;
            if (in <= 0.0f) continue;
            const int w = nearest(rx * q * sqrtf(in));
            if (w > 0) cv.fill((nearest(cx) - w) * kPx, y * kPx, 2 * w * kPx, kPx, c, nearest(strong * 0.36f * 255.0f));
        }
    }
}

// The lighthouse's beam: out over the sea to one side, then the other
void beam(Canvas& cv, float t, float g) {
    constexpr int kLampX = 292, kLampY = 118, kPart = 5;   // the lamp: its column in art pixels, its row on the screen; art pixels a part of the beam
    const float q = sinf(t * 0.6f), full = fabsf(q), reach = 20.0f + 70.0f * full;
    for (int u = 3; (float)u < reach; u += kPart) {
        const int x = (q > 0.0f ? kLampX - u - kPart : kLampX + u) * kPx, half = 3 + u * kPx / 20, a = nearest((1.0f - (float)u / reach) * 0.34f * full * g * 255.0f);
        cv.fill(x, kLampY - half, kPart * kPx, 2 * half, kBeam, a / 2);
        cv.fill(x, kLampY - half + 2, kPart * kPx, 2 * half - 4, kBeam, a / 2);
    }
}

// The kite's string, down to its stake, and the bows of its tail; `flat`: as a shape that is not there yet
void kiteLine(Canvas& cv, Spot off, float t, uint32_t flat, int alpha) {
    constexpr int kKnots = 26, kStakeX = 162 * kPx, kStakeY = 131 * kPx, kFromX = 196 * kPx, kFromY = 63 * kPx, kBows = 5;
    const int x0 = kFromX + off.x, y0 = kFromY + off.y;
    for (int i = 1; i <= kKnots; ++i) {
        const float u = (float)i / (float)kKnots;
        cv.fill(x0 + nearest((float)(kStakeX - x0) * u), y0 + nearest((float)(kStakeY - y0) * u + 39.0f * sinf(kPi * u) * (1.0f - 0.3f * u)), kPx, kPx, flat ? flat : kString, alpha);
    }
    for (int k = 0; k < kBows; ++k)
        cv.fill(x0 + 6 + nearest(1.8f * (float)(k + 1) * sinf(t * 2.6f - 0.9f * (float)k) + 4.8f * (float)k), y0 + 9 + k * 12, 4 * kPx, 2 * kPx, flat ? flat : k & 1 ? kPaleBow : kRed, alpha);
}

struct Jelly { float x, y; int size; };   // the middle of each, in art pixels; how big, of 256
constexpr Jelly kJellies[] = {{56, 112, 256}, {34, 107, 205}, {80, 105, 154}};

void put(Canvas& cv, const Backdrop& sheet, const Figure& f, int x, int y, uint32_t c, int alpha, int flip = 0) { cv.figure(x, y, f.w, f.h, sheet, f.x, f.y, c, c, flip, alpha); }

void jellies(Canvas& cv, const Backdrop& sheet, const Look& l, float t, float g, bool found, bool picked) {
    const Figure& ink = l.poses[0].ink, &flat = l.poses[0].flat;
    float k = 0.0f;
    for (const Jelly& j : kJellies) {
        const float q = found ? 0.5f + 0.5f * sinf(t * 1.5f + k * 2.1f) : 0.5f, x = j.x + (found ? 2.0f * sinf(t * 0.4f + k) : 0.0f);
        const int size = nearest((float)j.size * (0.85f + 0.15f * q)), w = (ink.w * size >> 8) * kPx, h = (ink.h * size >> 8) * kPx, px = nearest(x * kPx) - w / 2, py = nearest(j.y * kPx) - h / 2;
        k += 1.0f;
        if (found) {
            glow(cv, x, j.y, (float)size * 0.07f, (float)size * 0.024f, kGlow, (0.5f + 0.35f * q) * g);
            if (picked) for (const int d : {-kPx, kPx}) { cv.figure(px + d, py, flat.w, flat.h, sheet, flat.x, flat.y, kHalo, kHalo, 0, 255, 0, 0, size); cv.figure(px, py + d, flat.w, flat.h, sheet, flat.x, flat.y, kHalo, kHalo, 0, 255, 0, 0, size); }
            cv.figure(px, py, ink.w, ink.h, sheet, ink.x, ink.y, l.own, l.ownLit, 0, nearest(255.0f * g), 0, 0, size);
        } else {
            cv.figure(px, py, flat.w, flat.h, sheet, flat.x, flat.y, picked ? kHalo : kUnfound, 0, 0, picked ? 130 : kUnfoundA, 0, 0, size);   // (too small for an outline)
        }
    }
}

// Not there yet: its shape, a step from what is behind it. Only the picked one has a line round it.
void missing(Canvas& cv, const Backdrop& sheet, int row, bool picked) {
    const Look& l = kLooks[row];
    if (row == JELLYFISH) { jellies(cv, sheet, l, 0.0f, 1.0f, false, picked); return; }
    if (row == KITE) kiteLine(cv, {0, 0}, 0.0f, picked ? kHalo : kUnfound, picked ? 130 : kUnfoundA);
    const Pose& p = l.poses[row == BUOY ? 2 : row == SANDCASTLE ? 1 : 0];   // count-ok: the pose its outline was made from
    put(cv, sheet, p.flat, p.x * kPx, p.y * kPx, kUnfound, kUnfoundA);
    if (!picked) return;
    put(cv, sheet, p.flat, p.x * kPx, p.y * kPx, 0xd0d8e8, kPickedA);
    put(cv, sheet, l.outline.f, l.outline.x * kPx, l.outline.y * kPx, kHalo, 235);
}

// What a thing does to the place: its light, its shadow, its likeness in the water
void around(Canvas& cv, const Backdrop& sheet, int row, const Seen& s, float t, float g) {
    const Look& l = kLooks[row];
    if (row == LIGHTHOUSE) { beam(cv, t, g); glow(cv, 292.0f, 39.0f, 7.0f, 6.0f, 0xffe0a0, 0.6f * g); }
    if (l.shadow.f.w) put(cv, sheet, l.shadow.f, l.shadow.x * kPx + s.off.x, l.shadow.y * kPx, kShade, nearest(kShadeA * g), s.flip);
    if (row == TURTLE)
        for (int k = 1; k <= 4; ++k) {   // count-ok: its last tracks
            const int x = s.pose.x * kPx + s.off.x + (s.flip ? s.pose.ink.w * kPx + k * 15 : -k * 15);
            if (x > (s.pose.x - 12) * kPx) cv.fill(x, (126 + (k & 1)) * kPx, 2 * kPx, kPx, kTrack, nearest(255.0f * g));
        }
    if (row != SAILBOAT && row != BUOY) return;
    const Figure& f = s.pose.ink;
    const int rows = f.h * 5 / 8, foot = row == SAILBOAT ? 88 : 99;   // the water shows it shorter than it stands; the row it floats at
    cv.figure(s.pose.x * kPx + s.off.x, foot * kPx, f.w, rows, sheet, f.x, f.y + f.h - rows, l.own, l.ownLit, s.flip | Canvas::kUpset, nearest(kMirroredA * g), kPx, (int)(t * 11.0f) & 63);
}

void there(Canvas& cv, const Backdrop& sheet, int row, const Seen& s, float t, float g, bool picked) {
    const Look& l = kLooks[row];
    const int x = s.pose.x * kPx + s.off.x, y = s.pose.y * kPx + s.off.y, alpha = nearest(255.0f * g);
    if (row == JELLYFISH) { jellies(cv, sheet, l, t, g, true, picked); return; }
    if (row == KITE) kiteLine(cv, s.off, t, 0, alpha);
    if (picked && g >= 1.0f)
        for (const int d : {-kPx, kPx}) { put(cv, sheet, s.pose.flat, x + d, y, kHalo, 255, s.flip); put(cv, sheet, s.pose.flat, x, y + d, kHalo, 255, s.flip); }
    cv.figure(x, y, s.pose.ink.w, s.pose.ink.h, sheet, s.pose.ink.x, s.pose.ink.y, l.own, l.ownLit, s.flip, alpha);
}

}  // namespace

const Backdrop* findsBackdrop() { return views::backdropOf(core::unit::FindsBeach); }

void drawFinds(Canvas& cv, const Ui& ui, uint32_t acc) {
    const FindsMode& page = ui.findsPage();
    const int picked = page.picked();
    const uint32_t now = ui.nowMs();
    if (const Backdrop* const sheet = views::backdropOf(core::unit::FindsBeach + kCast)) {
        const Finds& finds = ui.finds();
        for (const uint8_t r : kBackToFront)
            if (finds.found(r)) { const float t = page.clockOf(r, now); around(cv, *sheet, r, seen(r, t), t, page.shown(r, now)); }
            else missing(cv, *sheet, r, r == picked);
        for (const uint8_t r : kBackToFront)
            if (finds.found(r)) { const float t = page.clockOf(r, now); there(cv, *sheet, r, seen(r, t), t, page.shown(r, now), r == picked); }
    }
    // the plate: how to find it, and where; or the song it turned up in
    const FindRow& row = kFindRows[picked];
    const int x = capX(2), w = capX(3) + kCapW - x;   // count-ok: where the third and fourth knobs' capsules would be
    capsule(cv, x, kCapTopY, w, kCapH);
    cv.text(F::kMono400_16, x + 12, kCapTopY + 6, row.hint, kCapInk);
    Text where;
    const bool got = ui.finds().found(picked);
    if (got) where.add("FOUND IN ").add(ui.finds().song(picked));
    else if (row.page) where.add("ON ").add(row.page);
    else where.add("ANY PAGE");
    cv.text(F::kDisplay600_16, x + 12, kCapTopY + 26, where.c_str(), got ? kHalo : kCapMute, Align::Left, kLs04, w - 24);
    (void)acc;
}

void findLamp(Canvas& cv, const Ui& ui, int i, int cx, int cy, uint32_t acc) {
    constexpr int kSize = 12, kLit = 26;
    if (i == ui.findsPage().picked()) cv.fill(cx - kLit / 2, kPillY + 3, kLit, kPillH - 6, mix(acc, 0x100d0a, 60), 255, 4);
    if (ui.finds().found(i)) cv.fill(cx - kSize / 2, cy - kSize / 2, kSize, kSize, kHalo, 255, kSize / 2);
    else cv.stroke(cx - kSize / 2, cy - kSize / 2, kSize, kSize, 2, kCapMute, false, 150, kSize / 2);
}

}  // namespace gfx::page
#endif
