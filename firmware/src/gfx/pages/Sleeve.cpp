#include "gfx/pages/Sleeve.h"

#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

namespace gfx::page {

uint32_t roleColour(int role) {
    switch (roleDesc((uint8_t)role).group) {
        case RoleGroup::Floor: return 0xd9773f;
        case RoleGroup::Motion: return 0x5cb8b0;
        case RoleGroup::Harmony: return 0xddb24a;
        case RoleGroup::Air: return 0x9a87c8;
        default: return kDim;
    }
}

static uint32_t seedHash(uint32_t s) {
    uint32_t h = 2166136261u ^ s;
    for (int k = 0; k < 3; ++k) h = (h ^ (h >> 13)) * 16777619u;   // count-ok: hash mixing rounds
    return h;
}

// The role's picture, in art pixels of `p`, centred on (cx, cy), about 12 p across.
static void roleGlyph(Canvas& cv, int cx, int cy, int p, int role, uint32_t c, uint32_t bg) {
    namespace A = art;
    switch ((Role)role) {
        case Role::Kick:   // a drum head and its beater
            A::disc(cv, cx, cy, 6 * p, c); A::disc(cv, cx, cy, 4 * p, bg); A::disc(cv, cx, cy, p, c);
            cv.fill(cx + 4 * p, cy - 7 * p, p, 4 * p, c); break;
        case Role::Snare:   // a shell and its wires
            cv.fill(cx - 6 * p, cy - 3 * p, 12 * p, 6 * p, c, 255, p);
            for (int k = 0; k < 3; ++k) cv.fill(cx - 5 * p + k * 4 * p, cy + 4 * p, 2 * p, p, c);   // count-ok: the three wire marks
            cv.fill(cx - 5 * p, cy - 2 * p, 10 * p, p, bg); break;
        case Role::Hat: case Role::Ride: {   // cymbals on a stand (a ride: one, wide)
            const bool ride = (Role)role == Role::Ride;
            cv.fill(cx - p / 2, cy - 4 * p, p, 10 * p, c);
            cv.fill(cx - (ride ? 7 : 5) * p, cy - 3 * p, (ride ? 14 : 10) * p, p, c);
            cv.fill(cx - 2 * p, cy - 4 * p, 4 * p, p, c);
            if (!ride) cv.fill(cx - 5 * p, cy - p, 10 * p, p, c);
            break;
        }
        case Role::Perc: case Role::Tom:   // a stepped triangle (a tom: a small head on top)
            for (int k = 0; k < 6; ++k) cv.fill(cx - k * p, cy - 3 * p + k * p, (2 * k + 1) * p, p, c);   // count-ok: the triangle's six rows
            if ((Role)role == Role::Tom) A::disc(cv, cx, cy - 6 * p, 2 * p, c);
            break;
        case Role::Bass: case Role::Lead: case Role::Arp: {   // a wave: bass slow and thick, lead a saw, arp a stair
            int prev = (Role)role == Role::Bass ? 0 : (Role)role == Role::Lead ? 3 : 2;
            for (int x = -6; x < 6; ++x) {   // count-ok: twelve art pixels across
                int y = 0;
                static constexpr int8_t kSine[12] = {0, -2, -3, -3, -3, -2, 0, 2, 3, 3, 3, 2};   // count-ok: one cycle over twelve art pixels
                if ((Role)role == Role::Bass) y = kSine[x + 6];
                else if ((Role)role == Role::Lead) y = 3 - ((x + 6) % 6);
                else y = 2 - ((x + 6) / 3) % 4;
                const int t = 1, top = (y < prev ? y : prev) - t, bot = (y > prev ? y : prev) + t;   // joined to the last column
                cv.fill(cx + x * p, cy + top * p, p, (bot - top) * p, c);
                prev = y;
            }
            break;
        }
        case Role::Chord:   // three stacked notes
            for (int k = 0; k < 3; ++k) cv.fill(cx - 5 * p + k * p, cy - 4 * p + k * 3 * p, 8 * p, 2 * p, c, 255, p / 2);   // count-ok: a triad
            break;
        case Role::Pad:   // a soft cloud
            A::disc(cv, cx - 3 * p, cy + p, 3 * p, c); A::disc(cv, cx + 2 * p, cy, 4 * p, c); A::disc(cv, cx + 5 * p, cy + 2 * p, 2 * p, c);
            cv.fill(cx - 6 * p, cy + 2 * p, 13 * p, 2 * p, c); break;
        default: A::disc(cv, cx, cy, 2 * p, c); break;
    }
}

// A sample's picture: a waveform from its seed. A kit's: its ten lanes' colours in two rows.
static void sleeveArt(Canvas& cv, const Sleeve& s, int cx, int cy, int p, uint32_t ink, uint32_t bg) {
    if (s.kind == 0) { roleGlyph(cv, cx, cy, p, s.role, ink, bg); return; }
    uint32_t h = seedHash(s.seed);
    if (s.kind == 1) {   // the waveform, cut straight from column to column: each one's peak, from a few dozen frames of its stretch (cheap at any length)
        constexpr int kTaps = 32;
        const int cols = p >= 6 ? 24 : 12, cw = 12 * p / cols;   // a big sleeve: finer columns over the same width
        for (int c = 0; c < cols; ++c, h = seedHash(h)) {
            int amp;   // px each way, up to 6 art pixels, square-root scaled so a tail still shows
            if (s.data && s.len) {
                const uint32_t a = (uint32_t)((uint64_t)s.len * c / cols), b = (uint32_t)((uint64_t)s.len * (c + 1) / cols);
                const uint32_t step = b > a + kTaps ? (b - a) / kTaps : 1;
                int pk = 0;
                for (uint32_t i = a; i < b; i += step) { const int v = s.data[i] < 0 ? -s.data[i] : s.data[i]; if (v > pk) pk = v; }
                amp = p + (int)((float)(5 * p) * sqrtf((float)pk / 32768.0f));
            } else {
                const int mid = cols / 2, off = c < mid ? mid - c : c - mid;   // not read yet: one from its seed
                amp = p + (int)(h % 5) * p * (mid - off) / mid;
            }
            gColumns.a[c] = (int16_t)(cy - amp);
            gColumns.b[c] = (int16_t)(cy + amp);
            gColumns.pick[c] = 0;
        }
        cutStraight(gColumns.a, gColumns.pick, cols);
        cv.columns(cx - cols / 2 * cw, gColumns.a, gColumns.b, gColumns.pick, cols, ink, ink, cw);
        return;
    }
    for (int i = 0; i < kSounds; ++i)
        cv.fill(cx - kSounds / 4 * 2 * p - p + (i % (kSounds / 2)) * 2 * p + p / 2, cy - 2 * p + (i / (kSounds / 2)) * 3 * p, 2 * p - 2, 2 * p, kPartHex[i], 255, p / 3);
}

// One sleeve, w x w at (x, y): ink edge, the colour's stock, one of four prints from its seed, its picture in cream. `dim` 0..255 darkens it.
void drawSleeve(Canvas& cv, int x, int y, int w, const Sleeve& s, int dim) {
    const uint32_t stock = mix(s.col, kScreenBg, dim), deep = mix(mix(s.col, 0x000000, 150), kScreenBg, dim), cream = mix(kCardStock, kScreenBg, dim);
    const uint32_t h = seedHash(s.seed * 7u + 1u);
    cv.fill(x + 4, y + 5, w, w, 0x000000, 110, 3);            // its shadow
    cv.fill(x, y, w, w, mix(kCardInk, kScreenBg, dim), 255, 3);
    cv.fill(x + 2, y + 2, w - 4, w - 4, stock, 255, 2);
    const int u = w / 12;
    cv.pushClip(x + 2, y + 2, w - 4, w - 4);
    switch (h & 3) {
        case 0: for (int k = 0; k < 4; ++k) cv.fill(x + 2, y + 2 + (2 * k + 1) * (w - 4) / 8, w - 4, u, deep); break;   // count-ok: four bands
        case 1: art::disc(cv, x + w * (4 + (int)(h >> 4) % 5) / 12, y + w * (3 + (int)(h >> 8) % 4) / 12, w * 5 / 12, deep); break;
        case 2: for (int r = 1; r < 6; ++r) for (int c = 1; c < 6; ++c) cv.fill(x + c * w / 6 - u / 3, y + r * w / 6 - u / 3, u * 2 / 3, u * 2 / 3, deep); break;   // count-ok: a 5 x 5 halftone
        default: for (int k = 0; k < 5; ++k) cv.fill(x + 2, y + w - 2 - (k + 1) * (w - 4) / 5, (k + 1) * (w - 4) / 5, (w - 4) / 5, deep); break;   // count-ok: five steps
    }
    sleeveArt(cv, s, x + w / 2, y + w / 2, w / 24 > 2 ? w / 24 : 2, cream, stock);
    cv.popClip();
    cv.fill(x + 2, y + w - 2 - u / 2, w - 4, u / 2, mix(deep, 0x000000, 200));   // the worn foot
}

// The record half out of the big sleeve, its label the sleeve's colour, printed with two bars; `turn`: in rounds. It turns while a lane has it and the transport runs.
void drawDisc(Canvas& cv, int cx, int cy, int r, uint32_t col, float turn) {
    art::disc(cv, cx, cy, r, 0x0b0907);
    for (int k = 1; k < 4; ++k) {   // count-ok: three grooves
        art::disc(cv, cx, cy, r - k * r / 5, 0x1d1915);
        art::disc(cv, cx, cy, r - k * r / 5 - 3, 0x0b0907);
    }
    art::disc(cv, cx, cy, r / 3, col);
    const float dx = sinf(6.2831853f * turn), dy = cosf(6.2831853f * turn);
    for (int k = 9; k < r / 3 - 3; k += 3)   // the bars, from its middle out: with two, one is always clear of the sleeve
        for (int s = -1; s <= 1; s += 2) cv.fill(cx + s * scenes::nearest((float)k * dx) - 3, cy - s * scenes::nearest((float)k * dy) - 3, 6, 6, kCardInk);
    art::disc(cv, cx, cy, 3, 0x0b0907);
}

}  // namespace gfx::page
