// FM's scene: jellyfish in a tank (tools/art/aquarium.py). The slow wave round a hem is the note, the quick one that
// shakes it the modulator.
//   RATIO     how many frills
//   FINE      the bell inside and its spots: off the middle as it is off the note
//   INDEX     how hard the hem is shaken
//   FEEDBACK  the frills lean over; bubbles curl back into the bell
//   VEL IDX   the pale one behind is a soft hit's
//   IDX DECAY, IDX HOLD   its arms: how long the shaking lasts, and what stays
//   KEY IDX   the small ones go dark and small
//   TUNE      how big it is
//   BEND, BEND TIME   where it comes from at a hit, how the way winds
//   ATTACK, DECAY, SUSTAIN, RELEASE   the reef, a fish over each corner
//   CHORD     the small ones, a note each
#include "engines/Fm.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Envelope.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace f = engines::fm;

constexpr int kX = 372, kY = 210, kFloor = 384, kReefX = 620, kReefTop = 279, kBench = 432;
constexpr uint32_t kSea = 0x10284c, kLit = 0xf4f8ff, kSoft = 0x8ca0d0, kReef = 0x2e4a7a, kReefShade = 0x1c3258,
                   kReefLit = 0x6a90b8;
// looking ahead or aside, the tail down or up
constexpr Figure kCats[][4] = {{{12, 4, 22, 33}, {46, 4, 22, 33}, {80, 4, 22, 33}, {114, 4, 22, 33}},
                               {{11, 42, 24, 34}, {45, 42, 24, 34}, {79, 42, 24, 34}, {113, 42, 24, 34}}};
constexpr Figure kFish = {140, 8, 16, 8};

// the modulator's cycles for one of the hem's, how far it shakes that, its feedback, how far round the wave has run
struct Hem {
    float ratio, shaken, lean, run;
};
constexpr float kWaves = 2.0f;

float hemAt(const Hem& h, float u) {   // -1..1, `u` -1..1 across
    const float p = kWaves * kPi * u + h.run, m = h.ratio * p;
    return sinf(p + h.shaken * sinf(m + h.lean * sinf(m)));
}

// The middle of its hem at (x, y): `r` px to each side, `shut` 0..1 how far the bell is drawn in, `glow` 0..1.
void jelly(Canvas& cv, int x, int y, float r, float shut, const Hem& hem, float arms, float curl, float glow,
           uint32_t c, uint32_t ms, float off = 0.0f) {
    const float w = r * (1.0f - 0.16f * shut), tall = r * (0.86f + 0.2f * shut), frill = 6.0f + 0.19f * r;
    const int half = nearest(w) / kPx * kPx, n = 2 * half / kPx;
    const uint32_t lit = mix(c, kLit, 130),
                   body = mix(mix(lit, c, nearest(150.0f * glow)), kSea, 120 + nearest(85.0f * glow)),
                   core = mix(lit, body, 70 + nearest(110.0f * glow));
    constexpr int kArms = 5;
    const int links = 1 + (int)(arms / (float)(2 * kPx));   // so that every length shows
    for (int k = 0; k < kArms; ++k) {
        const float from = ((float)k - 0.5f * (float)(kArms - 1)) * 0.3f * w;
        for (int i = 0; i < links - (k & 1) * links / 4; ++i) {   // every other one a quarter shorter
            const float down = (float)i / (float)links;
            const int ax = x +
                nearest(from * (1.0f - 0.25f * down) +
                        (3.0f + 15.0f * down) * swaying(ms, 2900, 0.7f * (float)k - (4.2f + curl) * down));
            cv.fill(ax, y + nearest(arms * down), k & 1 ? kPx : 2 * kPx, 2 * kPx, k & 1 ? lit : body,
                    nearest(225.0f - 170.0f * down));
        }
    }
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const float inner[] = {1.0f, 0.62f};
    for (const float part : inner) {   // the bell, and the brighter one inside it
        for (int i = 0; i < n; ++i) {
            const float u = ((float)i + 0.5f) * 2.0f / (float)n - 1.0f, in = (part < 1.0f ? u - off : u) / part,
                        round_ = in * in < 1.0f ? sqrtf(1.0f - in * in) : 0.0f;
            const int foot = y + nearest(frill * hemAt(hem, u)) - nearest(0.12f * r * u * u);
            lo[i] = (int16_t)(part < 1.0f ? y - nearest(0.1f * r) - nearest(0.6f * tall * round_)
                                          : y - nearest(tall * root4(round_ * round_ * round_)));
            hi[i] = (int16_t)(part < 1.0f ? y - nearest(0.1f * r) : foot);
            if (hi[i] < lo[i]) hi[i] = lo[i];
            pick[i] = 0;
        }
        cv.columns(x - half, lo, hi, pick, n, part < 1.0f ? core : body, body, kPx);
        if (part < 1.0f) continue;
        for (int i = 0; i < n; ++i) lo[i] = (int16_t)(hi[i] - 2 * kPx);   // the hem
        cv.columns(x - half, lo, hi, pick, n, mix(kLit, lit, 60 + nearest(195.0f * glow)), body, kPx);
    }
}

}   // namespace

void aquarium(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const Moves& m = in.moves;
    const uint32_t ms = m.runMs;
    const Turn turn{in.turnMs, in.turnWay};
    const float idxMs = (float)v[f::IDX_DECAY], ratio = f::ratioOf(v[f::RATIO]);
    const Envelope env{v[f::ATTACK], v[f::DECAY], v[f::SUSTAIN], v[f::RELEASE]};
    const EnvelopeLine reef(env, kReefX, kReefTop, kFloor, 8.0f, 24);
    reef.draw(cv, kReefLit, kReef, kReefShade);
    for (int k = 0; k < 3; ++k) {
        const float round_ = 4.0f * turns(reef.ms[k]) + 1.1f * swaying(ms, 8000, 2.0f * (float)k) +
            (k == 1 ? (float)v[f::SUSTAIN] * 0.007f : 0.0f);
        cv.figure(reef.x[k == 2 ? 4 : k + 1] - 24 + nearest(27.0f * cosf(round_)),
                  reef.y[k == 2 ? 4 : k + 1] - 42 + nearest(18.0f * sinf(round_)), kFish.w, kFish.h, cast, kFish.x,
                  kFish.y, lane, kLit, swaying(ms, 8000, 2.0f * (float)k + 0.5f * kPi) < 0.0f ? Canvas::kMirror : 0,
                  255, 0, 0, 200);
    }
    const float key = (float)v[f::KEY_IDX] * 0.001f;
    const uint32_t high = mix(kSea, lane, nearest(130.0f * key));
    const float loud = ringing(m, 60.0f + 0.3f * (float)v[f::ATTACK], 220.0f + 0.15f * (float)v[f::DECAY]);
    {
        int n = 0;
        const int8_t* semis = f::chordNotes(v[f::CHORD], &n);
        for (int i = 0; i < n; ++i) {
            const Hem plain{1.0f, 0.0f, 0.0f, 2.0f * kPi * (float)((ms + 500u * (uint32_t)i) % 2400u) / 2400.0f};
            jelly(cv, 640 + 72 * i + nearest(6.0f * swaying(ms, 6100, 1.7f * (float)i)),
                  212 - 5 * semis[i] - nearest(6.0f * swaying(ms, 3100, 1.1f * (float)i) + 9.0f * loud),
                  24.0f - 0.4f * (float)semis[i] - 5.0f * key, 0.5f + 0.5f * swaying(ms, 3100, 1.1f * (float)i + 1.5f),
                  plain, 42.0f - 14.0f * key, 2.5f * key, loud, high, ms + 700u * (uint32_t)i);
        }
    }
    const float hold = (float)v[f::IDX_HOLD] * 0.001f,
                shake = hold + (1.0f - hold) * ringing(m, 50.0f, 60.0f + 0.22f * idxMs);
    // where a hit puts it, and what is left of that
    const float bend = (float)v[f::BEND] / 480.0f,
                bent = bend *
        (ringing(m, 50.0f, 90.0f + 0.5f * (float)v[f::BEND_TIME]) + 0.4f * turn.spring() * turn.spring());
    const float size = (1.0f - 0.25f * bent) * (104.0f - 46.0f * (float)v[f::TUNE] / 1350.0f + 9.0f * turn.spring()),
                beat = ringing(m, 110.0f, 420.0f);
    // of the arms: a longer or a stronger shake bends them further
    const float curl = 3.0f * turns(idxMs) + 0.007f * (float)v[f::INDEX] + 2.5f * (float)v[f::IDX_HOLD] * 0.001f;
    const float index =
        3.4f * powf((float)v[f::INDEX] * 0.001f, 0.7f) * (0.5f + 0.5f * shake) + 0.5f * turn.spring() * turn.spring();
    Hem hem{ratio, index, 0.9f * (float)v[f::FEEDBACK] * 0.001f, 2.0f * kPi * (float)(ms % 5200u) / 5200.0f};
    const Hem soft{ratio, index * (1.0f - (float)v[f::VEL_IDX] * 0.001f), hem.lean, hem.run + 1.0f};
    const int drift = nearest(27.0f * swaying(ms, 13000)), arms = nearest(24.0f + 15.0f * root4(idxMs) + 30.0f * hold);
    jelly(cv, kX - 152 - v[f::VEL_IDX] / 8 + drift / 2,
          kY + 12 + v[f::VEL_IDX] / 20 + nearest(9.0f * swaying(ms, 3700, 1.0f)),
          (0.6f - 0.00014f * (float)v[f::VEL_IDX]) * size, 0.5f + 0.5f * swaying(ms, 3700, 2.5f), soft,
          0.5f * (float)arms, curl, 0.35f * beat, kSoft, ms + 900u);
    const int x = kX + drift, y = kY + 18 - nearest(10.0f * swaying(ms, 3300) + 24.0f * beat + 40.0f * bent);
    const float shut = 0.35f + 0.35f * swaying(ms, 3300, 1.6f) + 0.3f * beat;
    const float off = 0.0029f * (float)v[f::FINE];
    jelly(cv, x, y, size, shut, hem, (float)arms, curl, beat, lane, ms, off);
    for (int k = 0; k < 6; ++k) {   // the spots, faint at the back of the bell
        const float a = kPi * (float)k / 3.0f + 0.012f * (float)v[f::FINE] +
            2.0f * kPi * (float)(ms % 21000u) / 21000.0f,
                    far = sinf(a);
        cv.fill(x + nearest(size * (0.44f * cosf(a) + 0.8f * off)) - 3,
                y - nearest(0.44f * size - 0.09f * size * far) - 3, far > 0.0f ? 9 : 6, far > 0.0f ? 9 : 6, kLit,
                far > 0.0f ? 230 : 110);
    }
    // BEND's bubbles
    constexpr int kWay = 5;
    for (int k = 1; k <= kWay && v[f::BEND]; ++k) {
        const float far = (12.0f + 44.0f * fabsf(bend)) * (float)k / (float)kWay;
        const int s = 14 - 2 * k,
                  bx = kX + drift + nearest(15.0f * sinf(2.0f * turns((float)v[f::BEND_TIME]) + 0.8f * (float)k)),
                  by = kY + 18 + nearest(bend > 0.0f ? -0.9f * size - far : (arms < 110 ? (float)arms : 110.0f) + far);
        cv.fill(bx - s / 2, by - s / 2, s, s, mix(lane, kLit, 150), 200, s / 2);
    }
    // FEEDBACK's bubbles
    constexpr int kBubbles = 9;
    for (int k = 0; k < kBubbles && v[f::FEEDBACK] > 0; ++k) {
        const float a = (float)v[f::FEEDBACK] * 0.0042f * (float)(k + 1) / (float)kBubbles,
                    far = 1.12f + 0.05f * swaying(ms, 2300, 1.4f * (float)k);
        const int s = 5 + (k * 5 & 7);
        cv.stroke(x + nearest(far * size * cosf(a)) - s / 2, y - 12 - nearest(far * size * sinf(a)) - s / 2, s + 4,
                  s + 4, 2, mix(lane, kLit, 90), false, 210, (s + 4) / 2);
    }
    for (int c = 0; c < 2; ++c) {   // Milo, Tiny
        const int at = c ? 520 : 216, way = x - at, aside = way > 120 + 24 * c || way < -120;
        const Figure& g = kCats[c][2 * aside + (swaying(ms, 5300u + 1200u * (uint32_t)c, (float)c) > 0.55f)];
        cv.figure(at - g.w * kPx / 2, kBench - g.h * kPx, g.w, g.h, cast, g.x, g.y, lane, kLit,
                  way < 0 ? Canvas::kMirror : 0);
    }
}

}   // namespace scenes
}   // namespace gfx
