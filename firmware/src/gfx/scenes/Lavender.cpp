#include "gfx/Spectrum.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// PHASER's place. The field is the backdrop; its shade is the backdrop once more in darker colours, laid over it in strips, so what moves is only a
// strip's edge. The clouds, the smoke and the front row are drawn.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kHorizon = 98, kFront = 148;   // the field's first row, and where the front row stands: under it the page has its line
constexpr int kNotches = 3, kWider = 5;                              // what six stages make; the half shade at a shadow's side
constexpr float kApart = 1.9f, kReach = 1.7f;                        // octaves: from one of them to the next, and a whole DEPTH's way from CENTRE

struct Glide { float wind, depth, centre, feedback, width, corner, wet, place, tall[Heard::kSpan / 4]; };
Glide gGlide;
enum { Dull, Bright, Half, Shade, DullHalf, DullShade, kLights };   // the field's other lights
Backdrop gLight[kLights];

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float columnAt(float hz) { return (float)kAcross * log2f(hz / spectrum::kFrom) / log2f(spectrum::kTo / spectrum::kFrom); }
uint16_t toward(uint16_t c, uint32_t to, float part) {
    const uint32_t rgb = (uint32_t)(c >> 11) * 255u / 31u << 16 | (uint32_t)(c >> 5 & 63) * 255u / 63u << 8 | (uint32_t)(c & 31) * 255u / 31u;
    return rgb565(mix(to, rgb, nearest(255.0f * part)));
}
// The field in other colours: each `part` of the way to `c`
void light(int which, const Backdrop& still, uint32_t c, float part) {
    Backdrop& b = gLight[which];
    b = still;
    b.hash = (still.hash ^ c) * 16777619u + (uint32_t)nearest(255.0f * part);
    for (uint16_t& p : b.pal) p = toward(p, c, part);
}
// What is in bloom, and the same in bud: as the painter has it (tools/art/lavender.py)
constexpr uint32_t kBloom[] = {0x5c449c, 0x7c58c0, 0x9c74dc, 0xbc94f0, 0xdcbcfc}, kBud[] = {0x3c7048, 0x4c8450, 0x649a5c, 0x80b06c, 0xa8d088};
void bud(int which, const Backdrop& still, uint32_t c, float part) {
    light(which, still, c, part);
    gLight[which].hash += 7u;   // count-ok: not the same in bloom
    for (int i = 0; i < kBackdropColours; ++i)
        for (int k = 0; k < 5; ++k) if (still.pal[i] == rgb565(kBloom[k])) gLight[which].pal[i] = toward(rgb565(kBud[k]), c, part);   // count-ok: the two lists above
}
// Columns [x0, x1) of it, from the horizon to the front row, to the screen's own pixel. In pieces a tile wide: one the edge is not in is the same as in the last picture,
// and is not sent again
void strip(Canvas& cv, int which, float x0, float x1, int y0 = kHorizon, int y1 = kFront) {
    constexpr int kTile = 32;
    const int from = nearest(fmaxf(x0, 0.0f) * kPx), to = nearest(fminf(x1, (float)kAcross) * kPx);
    for (int a = from; a < to;) {
        const int b = (a / kTile + 1) * kTile < to ? (a / kTile + 1) * kTile : to;
        cv.pushClip(a, y0 * kPx, b - a, (y1 - y0) * kPx);
        cv.picture(0, kHorizon * kPx, kAcross, kFront - kHorizon, gLight[which], 0, kHorizon, kPx);
        cv.popClip();
        a = b;
    }
}
void cloud(Canvas& cv, float x, float y, float s, uint32_t c, uint32_t under) {
    struct Lump { float x, y, r; };
    static constexpr Lump kLumps[] = {{-1.15f, 0.15f, 0.62f}, {-0.45f, -0.25f, 0.85f}, {0.35f, -0.35f, 0.95f}, {1.05f, 0.05f, 0.70f}};
    const float foot = y + 5.0f * s;
    for (int part = 0; part < 2; ++part) {   // count-ok: the cloud, then its underside
        const float from = part ? foot - 3.5f * s : 0.0f;
        cv.pushClip(0, nearest(from * kPx), kWidth, nearest((foot - from) * kPx));
        for (const Lump& l : kLumps) round(cv, nearest((x + 13.0f * s * l.x) * kPx), nearest((y + 9.0f * s * l.y) * kPx), 13.0f * s * l.r * kPx, 8.5f * s * l.r * kPx, part ? under : c);
        cv.popClip();
    }
}

}  // namespace

void lavender(Canvas& cv, const Backdrop& still, const Heard& heard, const Phaser& to, const Moves& moves) {
    Glide& g = gGlide;
    const float frames = heard.dtMs() * 0.03f;
    const auto part = [&](float left) { return heard.opened() ? 1.0f : 1.0f - powf(left, frames); };
    const float way = part(0.62f);
    const auto go = [&](float& v, float where) { v += (where - v) * way; };
    go(g.wind, unit(log2f(fmaxf(to.rateHz, 0.05f) * 20.0f) * (1.0f / 7.0f)));   // 0.05 to 6 Hz
    go(g.depth, to.depth);
    go(g.centre, columnAt(fmaxf(to.centreHz, 40.0f)));
    go(g.feedback, to.feedback);
    go(g.width, to.width);
    const float open = columnAt(700.0f);   // TONE's lowest; its highest is over what the field reaches
    go(g.corner, (float)kAcross - ((float)kAcross - open) * log2f(20000.0f / fmaxf(to.corner, 100.0f)) * (1.0f / 4.84f));
    go(g.wet, to.wet);
    g.place += (to.place - g.place) * part(0.3f);

    // the smoke of the house: up while there is no wind, and away with it
    const float puffs = (float)(moves.runMs % 1000000u) * 0.0012f, on = puffs - floorf(puffs), lean = g.wind * g.wind;
    for (int i = 0; i < 9; ++i) {   // count-ok: puffs
        const float age = (float)i + on, r = (1.6f + 0.42f * age) * unit((9.0f - age) * 0.7f) * unit(age * 1.5f + 0.2f);
        round(cv, nearest((221.0f + (0.8f + 8.5f * g.wind) * age + 1.5f * (1.0f - lean) * sinf(age * 1.1f)) * kPx), nearest((62.0f - (4.6f - 3.6f * g.wind) * age) * kPx), r * kPx, r * kPx, i & 1 ? 0xf8f4ec : 0xe4e8f0);
    }

    // where the notches are
    const float octave = (float)kAcross / log2f(spectrum::kTo / spectrum::kFrom), far_ = g.depth * kReach * octave;
    // No picture moves them further than the eye follows: the quicker the sweep, the shorter their way, and the softer the shade
    constexpr float kFollowed = 3.6f * 30.0f / (2.0f * kPi);   // art pixels a picture, at its quickest, as pixels times Hz
    const float followed = kFollowed / fmaxf(0.05f * exp2f(7.0f * g.wind), 0.05f), swept = (2.0f * g.place - 1.0f) * fminf(far_, followed), blurred = unit(1.0f - 1.3f * followed / fmaxf(g.depth * kReach * octave, 1.0f));
    float at[kNotches];
    for (int i = 0; i < kNotches; ++i) at[i] = g.centre + swept + (float)(i - 1) * kApart * octave;
    const float hard = g.feedback, half = (17.0f - 5.0f * hard) * (0.75f + 0.25f * g.depth) * unit(5.0f * g.wet), soft = (float)kWider * (1.0f - hard) + 7.0f * blurred;

    // the field, a strip a light
    bud(Dull, still, 0, 0.0f);
    light(Bright, still, 0xffc4ff, 0.42f * hard * g.wet);
    light(Half, still, 0x2c2c60, 0.32f * g.wet);
    light(Shade, still, 0x241c50, (0.52f + 0.16f * hard) * g.wet);
    bud(DullHalf, still, 0x2c2c60, 0.32f * g.wet);
    bud(DullShade, still, 0x241c50, (0.52f + 0.16f * hard) * g.wet);
    // in bud right of TONE: its edge is broken, a few rows of the field each
    static constexpr struct { int8_t rows, on; } kEdge[] = {{5, 7}, {7, 1}, {8, 11}, {9, 4}, {10, 13}, {11, 0}};   // count-ok: from the horizon on, 50 rows in all
    int y = kHorizon;
    for (const auto& e : kEdge) strip(cv, Dull, g.corner + (float)e.on, (float)kAcross, y, y + e.rows), y += e.rows;
    const float other = 44.0f * g.width, sun = 0.5f * kApart * octave, wide = (sun - half - 2.0f) * unit(2.0f * hard);
    for (int i = 0; i + 1 < kNotches && hard > 0.01f; ++i) strip(cv, Bright, at[i] + sun - wide, fminf(at[i] + sun + wide, g.corner + 7.0f));
    const auto shade = [&](int which, int inBud, float x0, float x1) {
        const float edge = g.corner + 7.0f;   // count-ok: the middle of the broken edge
        strip(cv, which, x0, fminf(x1, edge));
        strip(cv, inBud, fmaxf(x0, edge), x1);
    };
    for (const float x : at) {
        if (g.wet < 0.004f) break;
        if (soft > 0.3f) shade(Half, DullHalf, x - half - soft, x - half), shade(Half, DullHalf, x + half, x + half + soft);
        shade(Shade, DullShade, x - half, x + half);
    }
    // the clouds that make it
    for (int i = 0; i < kNotches; ++i) {
        const float s = (0.55f + 0.65f * g.depth + (i == 1 ? -0.12f : 0.06f)) * sqrtf(unit(3.0f * g.wet));
        if (s > 0.05f) cloud(cv, at[i], 47.0f + (i == 1 ? 7.0f : 0.0f), s, 0xffffff, mix(0x8c94bc, 0xc4d0e8, nearest(255.0f * hard)));
    }

    // the front row: each bush as tall as its pitches sound, and lower in the shade. It is the other ear: WIDTH takes its shade away from the field's
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    constexpr int kBushes = Heard::kSpan / 4, kEach = kAcross / kBushes;
    const auto shaded = [&](float x) { float d = 1000.0f; for (const float n : at) d = fminf(d, fabsf(x - n - other)); return d; };
    for (int k = 0; k < kBushes; ++k) {
        float db = -90.0f;
        for (int i = 8 * k; i < 8 * k + 8; ++i) db = fmaxf(db, fmaxf(heard.now(i), heard.rest(i)));
        const float x = ((float)k + 0.5f) * (float)kEach, dark = unit((half + 8.0f - shaded(x)) * (1.0f / 12.0f)) * g.wet, dull = unit((x - g.corner) * 0.035f + 0.5f);
        const float tall = (9.0f + 23.0f * unit((db + 62.0f) * (1.0f / 48.0f))) * (1.0f - 0.5f * dark) * (1.0f - 0.6f * dull);
        g.tall[k] += (tall - g.tall[k]) * part(tall > g.tall[k] ? 0.35f : 0.75f);
    }
    int budding = 0;   // the first bush without a flower
    while (budding < kBushes && ((float)budding + 0.5f) * (float)kEach < g.corner) ++budding;
    const auto toneAt = [&](int x) {   // 0..2: in the sun, half in the shade, in it; and 3 more in bud
        const float d = shaded((float)x + 0.5f);
        return (d < half - 2.0f ? 2 : d < half + 2.0f + soft ? 1 : 0) + (x / kEach < budding ? 0 : 3);   // count-ok: tones
    };
    for (int layer = 0; layer < 4; ++layer) {   // count-ok: the bushes, their shaded side, their tips, their leaves
        for (int x = 0; x < kAcross; ++x) {
            const int k = x / kEach;
            const float u = ((float)(x - k * kEach) + 0.5f) * (1.0f / (float)kEach), full = sqrtf(sinf(kPi * u)), h = g.tall[k] * full;
            const float top = (float)kFront - h + (float)((x * 5 + k) % 3) * 0.8f;   // spikes, no two alike
            const float from = layer == 1 ? fmaxf((float)kFront - 13.0f * full, top) : layer == 3 ? (float)kFront - 6.0f * full : top, end = layer == 2 ? fminf(top + 2.0f, (float)kFront) : (float)kFront;   // (only their tops move)
            const bool off = layer == 1 && ((x * 3 + k) & 3) == 0;
            lo[x] = (int16_t)nearest(from * kPx);
            hi[x] = (int16_t)(off ? lo[x] : nearest(fmaxf(from, end) * kPx));
            pick[x] = 0;
        }
        static constexpr uint32_t kColours[2][4] = {{0xa47ce0, 0x7c58c0, 0xe4c8ff, 0x3c6c48}, {0x6ca464, 0x4c8450, 0xa8d088, 0x3c6c48}};   // count-ok: in bloom and in bud, a layer each
        for (int x = 0; x < kAcross;) {   // a run of one tone at a time
            const int tone = toneAt(x), from = x;
            while (x < kAcross && toneAt(x) == tone) ++x;
            const uint32_t c = kColours[tone / 3][layer], lit = tone == 0 && layer != 3 ? mix(0xffc4ff, c, nearest(90.0f * hard * g.wet)) : c;
            const uint32_t seen = mix(0x241c50, lit, nearest(255.0f * 0.26f * (float)(tone % 3) * g.wet));   // (no darker than the field's shade is without FEEDBACK)
            cv.columns(from * kPx, lo + from, hi + from, pick, x - from, seen, seen, kPx);
        }
    }
}

}  // namespace gfx::scenes
