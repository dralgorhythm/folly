#include "gfx/Spectrum.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// PHASER's place. The field is the backdrop, and what is in bud is the backdrop once more in other colours, laid over it in strips. The clouds, their
// shade on the ground, the sun between them, the smoke and Fern are figures of its cast; the front row is drawn.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kHorizon = 98, kFront = 148;   // the field's first row, and where the front row stands: under it the page has its line
constexpr int kNotches = 3;                                          // what six stages make
constexpr float kApart[] = {1.9f, 1.27f, 1.9f}, kReach = 1.6f;                        // octaves: how far the outer two of one, two and three stand from the middle, and a whole DEPTH's way from CENTRE

struct Glide { float wind, depth, centre, feedback, width, corner, wet, apart, there[2], turn, told, tall[Heard::kSpan / 4]; float shade[2]; uint32_t ranMs, pictures; };   // count-ok: the first cloud's and the others'. there: 0..1, whether it is in the sky. turn: where the sweep is, in cycles; told: what the effect last said of it, -1..1; shade: the way the clouds had gone when their shade was last moved
Glide gGlide;
Backdrop gBud;   // the field in bud

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float columnAt(float hz) { return (float)kAcross * log2f(hz / spectrum::kFrom) / log2f(spectrum::kTo / spectrum::kFrom); }
// What is in bloom, and the same in bud: as the painter has it (tools/art/lavender.py)
constexpr uint32_t kBloom[] = {0x34286c, 0x4c3c8c, 0x7054b0, 0xa47cd4, 0xf0b8d8}, kBud[] = {0x243c48, 0x2c5450, 0x40705c, 0x6c9870, 0xd8d098};
void bud(const Backdrop& still) {
    gBud = still;
    gBud.hash = still.hash * 16777619u + 7u;   // count-ok: not the same in bloom
    for (uint16_t& p : gBud.pal)
        for (int k = 0; k < 5; ++k) if (p == rgb565(kBloom[k])) { p = rgb565(kBud[k]); break; }   // count-ok: the two lists above
}
// Columns [x0, x1) of it, from the horizon to the front row, to the screen's own pixel. In pieces a tile wide: one the edge is not in is the same as in the last picture,
// and is not sent again
void strip(Canvas& cv, float x0, float x1, int y0, int y1) {
    constexpr int kTile = 32;
    const int from = nearest(fmaxf(x0, 0.0f) * kPx), to = nearest(fminf(x1, (float)kAcross) * kPx);
    for (int a = from; a < to;) {
        const int b = (a / kTile + 1) * kTile < to ? (a / kTile + 1) * kTile : to;
        cv.pushClip(a, y0 * kPx, b - a, (y1 - y0) * kPx);
        cv.picture(0, kHorizon * kPx, kAcross, kFront - kHorizon, gBud, 0, kHorizon, kPx);
        cv.popClip();
        a = b;
    }
}
// The clouds, as the painter lays them on the sheet: each one's front, and the tower that DEPTH brings up from behind it, `foot` the row it lies on
constexpr struct { Figure front, tower; int foot, shade; } kClouds[] = {{{12, 13, 56, 21}, {9, 64, 48, 40}, 72, 104}, {{78, 8, 87, 32}, {73, 59, 65, 59}, 68, 112}, {{174, 11, 80, 23}, {151, 66, 54, 38}, 71, 107}};
// ... its shade on the field, the sun between two of them, and the smoke
constexpr Figure kShade[] = {{0, 118, 74, 20}, {78, 118, 90, 24}, {12, 146, 86, 22}}, kSun = {106, 146, 48, 20}, kSmoke[] = {{211, 57, 9, 7}, {221, 56, 14, 9}, {235, 55, 15, 11}};
constexpr Figure kFern[] = {{213, 130, 25, 30}, {253, 130, 25, 30}};   // her tail down, and up
void figure(Canvas& cv, const Backdrop& cast, const Figure& f, float x, int y, int rows, int alpha = 255, int flip = 0, int size = 256) {
    if (rows > 0) cv.figure(nearest(x * kPx), y * kPx, f.w, rows < f.h ? rows : f.h, cast, f.x, f.y, 0xf4a8e4, 0x2c2454, flip, alpha, 0, 0, size);
}

}  // namespace

void lavender(Canvas& cv, const Backdrop& still, const Backdrop* cast, const Heard& heard, const Phaser& to, const Moves& moves) {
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
    go(g.apart, kApart[to.notches - 1]);
    go(g.there[0], to.notches == 2 ? 0.0f : 1.0f);   // count-ok: the middle one goes where two are left, and they close up
    go(g.there[1], to.notches == 1 ? 0.0f : 1.0f);
    const auto there = [&](int i) { return g.there[i != 1]; };

    // the smoke of the house: up while there is no wind, and away with it
    const float puffs = (float)(moves.runMs % 1000000u) * 0.0004f, on = puffs - floorf(puffs);
    constexpr int kPuffs = 5;
    for (int i = 0; i < kPuffs && cast; ++i) {
        const float age = (float)i + on;
        const Figure& puff = kSmoke[i < 2 ? i : 2];   // count-ok: they grow, and stay as they are
        figure(cv, *cast, puff, 212.0f + (1.0f + 24.0f * g.wind) * age, nearest(66.0f - (10.0f - 7.5f * g.wind) * age), puff.h, nearest(255.0f * unit(age * 4.0f) * unit((float)kPuffs - age)));
    }

    // where the notches are
    const float octave = (float)kAcross / log2f(spectrum::kTo / spectrum::kFrom), far_ = g.depth * kReach * octave;
    // No picture moves them further than the eye follows: the quicker the sweep, the shorter their way, and the softer the shade
    constexpr float kFollowed = 3.6f * 30.0f / (2.0f * kPi);   // art pixels a picture, at its quickest, as pixels times Hz
    const float followed = kFollowed / fmaxf(0.05f * exp2f(7.0f * g.wind), 0.05f), goes = fminf(far_, followed), blurred = unit(1.0f - 1.3f * followed / fmaxf(g.depth * kReach * octave, 1.0f));
    // The effect sleeps in a lane's rests, and what it tells then is old. So the sweep goes on here at RATE as long as the lane plays, and once the effect tells again it
    // draws level with that by going a little quicker or slower: a cloud never stops for it, or turns back
    const float told = 2.0f * unit(to.place) - 1.0f;
    const uint32_t ms = moves.runMs - g.ranMs;
    const float on_ = ms < 1000u ? (float)ms * 0.001f * to.rateHz : 0.0f;
    g.turn += on_;
    g.ranMs = moves.runMs;
    if (told != g.told || heard.opened()) {
        const float a = fabsf(told), side = 0.25f - sqrtf(1.0f - a) * (0.25f - 0.0326f * a), up = told < 0.0f ? -side : side, off = (told < g.told ? 0.5f - up : up) - g.turn, most = on_ > 0.0f ? 0.6f * on_ : 0.02f * frames;
        const float way_ = (off - floorf(off + 0.5f)) * part(0.8f);
        g.turn += heard.opened() ? way_ : fmaxf(-most, fminf(most, way_));
        g.told = told;
    }
    g.turn -= floorf(g.turn);
    const float swept = goes * sinf(2.0f * kPi * g.turn);
    float at[kNotches];
    for (int i = 0; i < kNotches; ++i) at[i] = g.centre + swept + (float)(i - 1) * g.apart * octave;
    // Their shade is as wide as the field, and soft: the first cloud's moves in one picture, the other two's in the next, which costs about the same
    g.shade[++g.pictures % 2u] = at[1];
    if (heard.opened()) g.shade[0] = g.shade[1] = at[1];
    const float hard = g.feedback, half = (22.0f + 9.0f * hard) * unit(5.0f * g.wet), soft = 5.0f * (1.0f - hard) + 7.0f * blurred;

    // the field: in bud right of TONE, and that edge is broken
    bud(still);
    static constexpr int8_t kOn[] = {0, 4, 7, 12, 15}, kRows[] = {6, 8, 10, 12, 14};   // count-ok: from the horizon on, 50 rows in all
    for (int i = 0, y = kHorizon; i < 5; y += kRows[i++]) strip(cv, g.corner + (float)kOn[i], (float)kAcross, y, y + kRows[i]);   // count-ok: the lists above
    // on it the sun between two clouds, which FEEDBACK brings out, and each cloud's shade, the larger the more FEEDBACK. The rows are
    // seen through both. The clouds are one ear and the ground the
    // other: WIDTH slides the shade away from under its cloud
    float under[kNotches];   // where on the field it lies
    for (int i = 0; i < kNotches; ++i) under[i] = 46.0f * g.width + g.shade[i == 0 ? 1 : 0] + at[i] - at[1];
    const float halfway = 0.5f * g.apart * octave, grown = 0.85f + 0.35f * hard;
    const auto patch = [&](const Figure& f, float x, int y, float alpha) {   // (its middle is the sheet's)
        if (cast && alpha > 0.01f) figure(cv, *cast, f, x - 0.5f * grown * (float)f.w, y, f.h, nearest(255.0f * alpha), 0, nearest(256.0f * grown)); };
    for (int i = -1; i < kNotches; ++i) patch(kSun, under[i < 0 ? 0 : i] + (i < 0 ? -halfway : halfway), i & 1 ? 110 : 118, 0.36f * hard * g.wet * (i < 0 ? there(0) : i == 1 ? there(2) : 1.0f));   // count-ok: what stands beside a cloud that has gone
    for (int i = 0; i < kNotches; ++i) {
        patch(kShade[i], under[i], kClouds[i].shade, (0.46f + 0.10f * hard) * (1.0f - 0.35f * blurred) * g.wet * there(i));
    }
    // the clouds that make it. With WET they thin out, their towers first
    const float rises = g.depth * unit(2.0f * g.wet - 0.4f);
    for (int i = 0; i < kNotches && cast && g.wet > 0.01f; ++i) {
        if (there(i) < 0.02f) continue;
        const auto& c = kClouds[i];
        const float x = at[i] - 0.5f * (float)c.front.w;
        const int tall = c.foot - c.front.h - nearest(rises * (float)(c.tower.h - c.front.h - 3)), clear = nearest(34.0f - 13.0f * g.there[1]), top = tall > clear ? tall : clear;   // (all of it is behind the front at DEPTH 0, its foot always; one on its own stays clear of the names)
        if (rises > 0.01f) figure(cv, *cast, c.tower, at[i] - 0.5f * (float)c.tower.w, top, c.foot - 3 - top, nearest(255.0f * there(i)));
        figure(cv, *cast, c.front, x, c.foot - c.front.h, c.front.h, nearest(255.0f * unit(3.0f * g.wet) * there(i)));
    }

    // the front row: each bush as tall as its pitches sound, and lower in the shade. Its shade is the field's
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    constexpr int kBushes = Heard::kSpan / 4, kEach = kAcross / kBushes;
    const auto shaded = [&](float x) { float d = 1000.0f; for (int i = 0; i < kNotches; ++i) d = fminf(d, fabsf(x - under[i]) + 60.0f * (1.0f - there(i))); return d; };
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
    static constexpr uint8_t kSpikes[] = {44, 44, 12, 72, 72, 20, 88, 88, 16, 100, 100, 24, 80, 80, 14, 56, 56};   // count-ok: percent of its height, a bunch: two wide, and a gap
    for (int layer = 0; layer < 4; ++layer) {   // count-ok: the spikes, their shaded side, their tips, their leaves
        for (int x = 0; x < kAcross; ++x) {
            const int k = x / kEach, in = x - k * kEach;
            const float h = g.tall[k] * (float)kSpikes[in % (int)sizeof kSpikes] * 0.01f, top = (float)kFront - h - (float)((k * 5 + in / 3) % 3);   // no two bunches alike
            const float from = layer == 3 ? (float)kFront - 2.0f - (float)(in * (kEach - 1 - in)) * 0.07f : top, end = layer == 2 ? fminf(top + 2.0f, (float)kFront) : (float)kFront;   // (only their tops move)
            const bool off = (layer == 1 && in % 3 != 1) || (layer == 2 && in % 3 == 2);   // (the sun is at the left)
            lo[x] = (int16_t)(nearest(from) * kPx);   // a flower's own pixels, as the field's: a small move of the sound moves none
            hi[x] = (int16_t)(off ? lo[x] : nearest(fmaxf(from, end)) * kPx);
            pick[x] = 0;
        }
        static constexpr uint32_t kColours[2][4] = {{0x7c5cbc, 0x4c3c8c, 0xf0b8d8, 0x1c1838}, {0x4c7c64, 0x2c5450, 0xd8d098, 0x1c1838}};   // count-ok: in bloom and in bud, a layer each
        for (int x = 0; x < kAcross;) {   // a run of one tone at a time
            const int tone = toneAt(x), from = x;
            while (x < kAcross && toneAt(x) == tone) ++x;
            const uint32_t c = kColours[tone / 3][layer], lit = tone == 0 && layer != 3 ? mix(0xffb8c8, c, nearest(90.0f * hard * g.wet)) : c;
            const uint32_t seen = mix(0x100c28, lit, nearest(255.0f * 0.31f * (float)(tone % 3) * g.wet));   // (about as dark as the field's shade)
            cv.columns(from * kPx, lo + from, hi + from, pick, x - from, seen, seen, kPx);
        }
    }
    if (cast) figure(cv, *cast, kFern[ringing(moves, 60.0f, 160.0f) > 0.5f], 266.0f, kFront - kFern[0].h - 2, kFern[0].h, 255, Canvas::kMirror);   // she watches them, and her tail minds the hits
}

}  // namespace gfx::scenes
