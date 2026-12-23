#include <string.h>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// CRUSH's place. The hill is built from the front up: a level of paddies, then the one over it, and of each only what the nearer ones leave free. The
// walls between them are the hill itself, one curve, so a level costs a bar of water and a bank for each run of paddies at one height.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kDown = kHeight / kPx;
constexpr int kFoot = 186;                                      // the row the hill stands on, under the screen
constexpr float kMeadow = 124.0f, kShore = 150.0f;              // the row it is worn down to at the most, and the one where the page begins to lie over it
constexpr float kLeast = 7.0f, kNarrowest = 20.0f;              // art pixels: a step to be seen as one, and a paddy
constexpr uint32_t kBank = 0x54403c, kLee = 0x302c3c, kShine = 0xfff0d4, kShade = 0x2c3860, kShadow = 0x244848;

struct Glide {
    float coarse, octaves, drive, corner, wet;   // octaves of samples held, columns
    float lowCut;                       // octaves over its least
    float tall[Heard::kSpan];           // the hill, 0..1 of the sound's share of it, and under 0 where LOW CUT has worn it away
    float stands;                       // the egret's row
    float peak;                         // the hill's highest row, as it has been for some time: WET counts up to it
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// The hill's height over its round foot at column x, and that foot
float roundFoot(float x) { return (float)kFoot - 16.0f * cosf(fminf(fabsf(x - 150.0f) * (1.0f / 210.0f), 1.0f) * 0.5f * kPi) - 3.0f * sinf(x * (1.0f / 23.0f)); }
float heightAt(float x) {
    const float at = fmaxf(0.0f, fminf(x * ((float)Heard::kSpan / (float)kAcross) - 0.5f, (float)Heard::kSpan - 1.001f));
    const int i = (int)at;
    const float heard = between(gGlide.tall[i], gGlide.tall[i + 1], at - (float)i);
    const float still = 114.0f - 12.0f * sinf(x * (1.0f / 52.0f) + 0.6f);   // its row when nothing is heard
    return roundFoot(x) - (heard < 0.0f ? between(still, kMeadow + 0.15f * (still - 114.0f), unit(-heard)) : still - 58.0f * heard);
}

// The sky in the water: warm on the hill, cool at its foot
uint32_t skyIn(float up) {
    static constexpr uint32_t kSky[] = {0x5464a4, 0x8470ac, 0xc8809c, 0xf4a888, 0xffe0b0};
    const float at = unit(up) * 3.999f;
    return mix(kSky[(int)at + 1], kSky[(int)at], nearest(255.0f * (at - floorf(at))));
}

// A size that doubles by pairs: of every two steps, or paddies, one gives way to the other. So nothing slides across the hill as a knob goes through its
// range: each edge moves by one size at most. It goes over the hill from the top down, so a picture has a part of it to paint and not all.
struct Doubling {
    float size, gone;   // the size now, and how far every second one has given way, 0..1
    int twice;          // how often it has doubled
    explicit Doubling(float least, float octaves) {
        const float o = fmaxf(octaves, 0.0f);
        twice = (int)o;
        gone = o - (float)twice;
        size = least * (float)(1 << twice);
    }
    float goneAt(float near) const { return unit(2.5f * gone - 1.5f * (1.0f - unit(near))); }   // on a level, 0..1 up the hill
};
// The middle of the paddy column x is in. `shift`: each level begins somewhere else
float middleOf(int x, const Doubling& d, float gone, float shift) {
    const float u = ((float)x - 160.0f + shift) / d.size, pair = 2.0f * floorf(0.5f * u), split = 1.0f - gone;
    return (pair + (u - pair < split ? 0.5f * split : 0.5f * (split + 2.0f))) * d.size + 160.0f - shift;
}

void egret(Canvas& cv, int x, int y) {
    struct Bit { int8_t x, y, w, h; uint32_t c; };
    static constexpr Bit kBits[] = {{2, 0, 2, 1, 0xfffaf0}, {1, 1, 1, 1, 0xfffaf0}, {2, 1, 1, 1, 0x443c50}, {0, 2, 1, 1, 0xf09040}, {2, 2, 1, 1, 0xfffaf0}, {3, 3, 2, 1, 0xfffaf0},
                                    {3, 4, 4, 1, 0xfffaf0}, {4, 5, 4, 1, 0xfffaf0}, {4, 6, 2, 1, 0xfffaf0}, {7, 5, 1, 1, 0xa8b0c8}, {6, 6, 1, 1, 0xa8b0c8}, {5, 7, 1, 3, 0x443c50}};
    for (const Bit& b : kBits) cv.fill((x + b.x) * kPx, y + b.y * kPx, b.w * kPx, b.h * kPx, b.c);
}

}  // namespace

void riceHill(Canvas& cv, const Heard& heard, const Crush& to, const Moves& moves) {
    Glide& g = gGlide;
    const float way = heard.opened() ? 1.0f : 1.0f - powf(0.62f, heard.dtMs() * 0.03f), up = heard.opened() ? 1.0f : 1.0f - powf(0.45f, heard.dtMs() * 0.03f),
                sink = heard.opened() ? 1.0f : 1.0f - powf(0.78f, heard.dtMs() * 0.03f);   // up with a hit at once, and down over 400 ms
    const auto go = [&](float& v, float where) { v += (where - v) * way; };
    go(g.coarse, to.coarse);
    go(g.drive, to.drive);
    go(g.octaves, log2f(fmaxf(to.held, 1.0f)));
    const float shut = log2f(20000.0f / fmaxf(to.corner, 100.0f)) * (1.0f / 4.8f);
    go(g.corner, 312.0f - 220.0f * shut - 16.0f * unit(24.0f * shut));   // (its first steps are where the hill is low)
    go(g.wet, to.wet);
    go(g.lowCut, log2f(fmaxf(to.lowCut, Crush().lowCut) / Crush().lowCut));

    // the hill as it is heard: a pitch and its neighbours
    float loud[Heard::kSpan];
    for (int i = 0; i < Heard::kSpan; ++i) {
        const float a = fmaxf(heard.now(2 * i), heard.rest(2 * i)), b = fmaxf(heard.now(2 * i + 1), heard.rest(2 * i + 1));
        loud[i] = unit(((a > b ? a : b) + 60.0f) * (1.0f / 46.0f));
    }
    for (int i = 0; i < Heard::kSpan; ++i) {
        constexpr int kReach = 4;
        float sum = 0.0f, all = 0.0f;
        for (int k = -kReach; k <= kReach; ++k) {
            const float w = (float)(kReach + 1 - abs(k));
            const int j = i + k < 0 ? 0 : i + k < Heard::kSpan ? i + k : Heard::kSpan - 1;
            sum += w * loud[j];
            all += w;
        }
        const float heard = sum / all * (1.0f + 0.9f * g.drive), roof = 1.1f - 0.42f * g.drive;   // DRIVE: up against a roof, and flat there
        // LOW CUT: its one pole's own curve, from the left
        const float over = Crush().lowCut * exp2f(g.lowCut) / spectrum::pitchAt(2.0f * (float)i), worn = g.lowCut < 0.01f ? 0.0f : 1.25f * unit(g.lowCut * 2.0f) * (1.0f - 1.0f / sqrtf(1.0f + over * over));
        const float where = (heard < roof ? heard : roof) * (1.0f - unit(worn)) - worn;
        g.tall[i] += (where - g.tall[i]) * (where > g.tall[i] ? up : sink);
    }
    float peak = 0.0f;
    for (int x = 2; x < kAcross; x += 4) peak = fmaxf(peak, (float)kFoot - 16.0f - roundFoot((float)x) + heightAt((float)x));
    g.peak += (peak - g.peak) * (heard.opened() ? 1.0f : 1.0f - powf(0.9f, heard.dtMs() * 0.03f));

    // how far it is from a smooth hill, and its steps
    const float fromBits = unit(g.coarse * 1.8f), fromRate = unit(g.octaves), rough = 1.0f - (1.0f - fromBits) * (1.0f - fromRate);
    const float doubled = 2.4f * g.coarse * (0.3f + 0.7f * sqrtf(g.coarse));
    const Doubling step(kLeast, doubled), paddy(kNarrowest, 0.43f * g.octaves + 0.6f * fmaxf(doubled - 1.0f, 0.0f));
    const float tall = step.size;
    // how high the water has come: what the page lies over fills at once, and from there WET is a share of the hill one sees
    const float under = (float)kFoot - 16.0f - kShore, filled = under * unit(20.0f * g.wet) + g.wet * (g.peak - under) + 0.6f * tall * g.wet * g.wet * g.wet * g.wet;
    const bool dry = rough * g.wet < 0.01f;
    const int levels = dry ? 0 : (int)(filled / tall) + 2;
    // How much water level `n` has. WET lets it in from the foot up; what BITS and RATE do begins at the top of the hill as it stands: at 11 bits a few steps, at 9 half the
    // hill, at 7 all of it. In eighths, so a step is not painted anew in every picture of a turn.
    const float line = 0.80f - 0.35f * rough - 0.7f * rough * rough * rough * rough;
    const float ofHill = 0.8f / fmaxf(g.peak, 20.0f);
    const auto fullAt = [&](int n) { return (float)nearest(8.0f * unit(filled / tall - (float)n + 1.0f) * unit(((float)n * tall * ofHill - line) * 4.0f)) * 0.125f; };
    constexpr float kSeen = 0.02f;
    // What LOW CUT takes away there is nothing left of to step: no paddies there, but grass
    const float ends = log2f(1200.0f / Crush().lowCut);
    const float meadow = g.lowCut < 0.01f ? 0.0f : g.lowCut / ends * 260.0f + 20.0f * unit(4.0f * g.lowCut);
    // TONE's shade: it lies on the hill from the right, and its edge leans. With the last of WET it draws back off the hill
    const float off = 1.0f - unit(5.0f * g.wet), corner = g.corner + ((float)kAcross + 20.0f - g.corner) * off * off;
    const auto shadeAt = [&](float row) { return corner + ((float)kFoot - row) * 0.5f; };

    const int sere = nearest(32.0f * g.drive) * 13 / 2;   // in steps, so that a click paints the hill once
    const uint32_t grassy = mix(0xd07830, 0x448450, sere), deep = mix(0xa8542c, 0x285c4c, sere), tips = mix(0xffc44c, 0xc0dc70, sere);
    int16_t *const top = gColumns.a, *const foot = gColumns.b, *const lo = gColumns.a + kAcross;   // (they hold a value a screen pixel, three times what a hill needs)
    for (int pass = 0; pass < 2; ++pass) {   // count-ok: the hill's outline is known when all its levels are, and it lies under them
        for (int x = 0; x < kAcross; ++x) top[x] = kDown;
        for (int n = 0; n < levels; ++n) {
            if (fullAt(n) < kSeen) continue;
            const bool odd = n & 1;
            const float high = (float)n * tall * ofHill * 1.25f, gone = step.goneAt(high), stands = (float)n - (odd ? gone : 0.0f), from0 = (float)n - 0.5f - (odd ? 0.0f : 0.5f * gone);   // in steps
            const float near = stands * tall * (1.0f / 140.0f), full = fullAt(n), shift = (float)(((n << step.twice) * 47) % 80) - 40.0f;
            const float seen = tall * (1.0f + gone);
            const uint32_t grass = near > 0.55f ? grassy : deep, c = mix(skyIn(near), grass, nearest(255.0f * full)), dull = mix(kShade, c, nearest(150.0f * full)), edge = mix(kBank, grass, nearest(255.0f * full)), lee = mix(kLee, grass, nearest(255.0f * full)), light = mix(kShine, c, nearest(190.0f * full * (odd ? 1.0f - gone : 1.0f) * unit((seen - 7.5f) * 0.2f)));
            const int water = nearest(fmaxf(2.0f, fminf(0.55f * seen, 12.0f))), bank = seen < 8.0f ? 1 : 2;
            float middle = -1000.0f;
            int y = kDown, from = 0, was = kDown, end = 0;
            bool dark = false;
            const auto lay = [&](int x, bool falls) {   // the run of paddies [from, x); at its right the wall of a step down is away from the light
                if (!pass || was >= end) return;
                const int w = (x - from) * kPx, left = from * kPx, rows = end - was, wet = rows < water ? rows : water;
                cv.fill(left, was * kPx, w, wet * kPx, dark ? dull : c);
                if (seen > 7.6f) cv.fill(left, was * kPx, w, kPx, dark ? c : light);
                if (rows > wet) cv.fill(left, (was + wet) * kPx, w, (rows - wet) * kPx, edge);
                if (falls && x - from > 3) cv.fill((x - 1) * kPx, was * kPx, kPx, rows * kPx, lee);
                if (wet < 4 || x - from < 14) return;
                const uint32_t of = (uint32_t)(n * 7 + (int)middle) * 2654435761u;   // a glint a paddy: it opens, drifts and closes, each in its own time
                const float t = (float)((moves.runMs + (of >> 20)) % 2400u) * (1.0f / 2400.0f), open = sinf(t * kPi);
                const int wide = nearest(9.0f * open * open), gx = from + 2 + (int)((of >> 8) % (uint32_t)(x - from - 12)) + nearest(3.0f * t);
                if (wide > 1) cv.fill((gx + (9 - wide) / 2) * kPx, (was + 1 + (int)((of >> 4) % 2u)) * kPx, wide * kPx, kPx, mix(kShine, c, nearest(200.0f * full)));
            };
            for (int x = 0; x <= kAcross; ++x) {
                int now = kDown, till = 0;
                if (x < kAcross) {
                    const float at = middleOf(x, paddy, paddy.goneAt(high), shift);
                    if (at != middle) {
                        middle = at;
                        const float in = fmaxf(0.0f, fminf(at, (float)kAcross - 1.0f));
                        const auto over = [&](float x) { return heightAt(fmaxf(0.0f, fminf(x, (float)kAcross - 1.0f))) / tall - from0; };
                        const float h = n ? fminf(over(in), fmaxf(over(in - paddy.size), over(in + paddy.size))) : 1.0f;   // over 0: it stands; the sound lifts it there, never alone
                        y = h <= 0.0f ? kDown : nearest(roundFoot(in) - tall * (stands - 1.0f + unit(3.0f * h)));
                    }
                    now = (float)x < meadow - 0.4f * (float)(kFoot - y) ? kDown : y;
                    till = now + water + bank < top[x] ? now + water + bank : top[x];
                }
                if (now != was || till != end || ((float)x > shadeAt((float)now)) != dark || x == kAcross) {
                    lay(x, x < kAcross && now > was);
                    from = x;
                    was = now;
                    end = till;
                    dark = (float)x > shadeAt((float)now);
                }
                if (x < kAcross && now < top[x]) top[x] = (int16_t)now;
            }
        }
        if (pass) break;
        for (int x = 0; x < kAcross; ++x) {   // where no water is it is still round
            const float h = heightAt((float)x);
            const int smooth = nearest(roundFoot((float)x) - h);
            if (dry || fullAt((int)(h / tall + 0.5f)) < kSeen || top[x] == kDown) top[x] = (int16_t)(smooth < top[x] ? smooth : top[x]);
            gColumns.pick[x] = 0;
            foot[x] = (int16_t)(kDown * kPx);
        }
        const float stands = (float)top[181];
        g.stands += heard.opened() ? stands - g.stands : (stands - g.stands) * (stands < g.stands ? 0.6f : 0.75f);
        for (int x = 0; x < kAcross; ++x) top[x] = (int16_t)(top[x] * kPx);
        cv.columns(0, top, foot, gColumns.pick, kAcross, grassy, grassy, kPx);
        for (int x = 0; x < kAcross; ++x) {   // the light is low and from the left: deep on a side that faces it, a rim on the other
            const float rise = heightAt((float)x + 5.0f) - roundFoot((float)x + 5.0f) - heightAt((float)x - 5.0f) + roundFoot((float)x - 5.0f);
            const int low = top[x] + nearest(fmaxf(4.0f, fminf(18.0f + 1.8f * rise, 44.0f))) * kPx;
            lo[x] = (int16_t)(low < kHeight ? low : kHeight);
        }
        cv.columns(0, lo, foot, gColumns.pick, kAcross, deep, deep, kPx);
        for (int i = 0; i < 40; ++i) {   // count-ok: tufts, the wind goes over them
            const int x = (i * 83 + 11) % (kAcross - 4) + 2 + nearest(1.2f * sinf((float)(moves.runMs % 3142u) * 0.002f + (float)i * 2.4f)), y = 70 + i * 47 % 107;
            if (y * kPx > top[x] + 6 * kPx) cv.fill(x * kPx, y * kPx, 2 * kPx, kPx, tips, 150);
        }
        for (int x = 0; x < kAcross; ++x) foot[x] = (int16_t)(top[x] + 2 * kPx);
        cv.columns(0, top, foot, gColumns.pick, kAcross, tips, tips, kPx);
        if (corner < (float)kAcross - 1.0f) {
            const int first = nearest(fmaxf(corner, 0.0f));
            for (int x = first; x < kAcross; ++x) {
                const int y = kPx * nearest((float)kFoot - ((float)x - corner) * 2.0f);
                top[x] = (int16_t)(y > top[x] ? y < kHeight ? y : kHeight : top[x]);
                foot[x] = (int16_t)kHeight;
            }
            cv.columns(first * kPx, top + first, foot + first, gColumns.pick, kAcross - first, kShadow, kShadow, kPx);
        }
    }
    egret(cv, 176, nearest(g.stands * (float)kPx) - 10 * kPx - nearest(6.0f * ringing(moves, 110.0f, 190.0f)));
}

}  // namespace gfx::scenes
