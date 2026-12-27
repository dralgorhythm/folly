// MODAL's scene: a lake in autumn, and on the flat rock in its middle the struck body. Struck, it rings the water: a ring for each way it sounds.
//   MATERIAL  what stands there: a drum, a tabla, a wooden bar on trestles, a marimba bar over its pipes, a bell
//   TUNE      its size: the lower, the larger
//   STRETCH   how far apart the rings stand: a mode each, the lowest nearest
//   DECAY     how far over the lake they reach
//   DAMP      the fallen leaves that close in from the banks, and how thin the higher modes' rings are under them
//   POSITION  where the mallet comes down, the middle to the edge; the modes it misses there fade
//   HARDNESS  the core of the mallet's head: big and soft, to small and hard
//   VEL HARD  the wool round it: as thick as a soft stroke is softer than a hard one. A hit comes down with as much of the core as it is hard
//   BOUNCE    how often it falls again, each time lower and sooner; the flat rings on the water beside it are as a skimmed stone leaves them, as far apart and as small
//   RISE      how far the skin gives under it, and how slowly it comes down and leans in at a hit while the rings swell
//   SCATTER   the worn patch on the skin round POSITION: every hit lands inside it
//   NOISE     the leaves the stroke throws up, and BURST how far they go and how large
//   NOISE TONE   the leaves again: low and brown, to high and gold
//   BEND      the koi's leap, over the water or under it, and BEND TIME how far it carries
// A hit brings the mallet down, stirs the leaves and lights the rings from the rock outwards, each until its own mode is over. The koi leaps with some
// of them, and swims back under the water before it leaps again.
// A knob's turn makes the body jump; another MATERIAL grows out of the last one, and the rings slide to where its modes are. The place is painted by tools/art/autumn_pond.py, its figures too.
#include "engines/Modal.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace md = engines::modal;

constexpr int kMiddle = 480, kRock = 345, kRingY = 352, kShore = 192, kFishX = 690, kFishY = 402;
constexpr uint32_t kLit = 0xfff4dc, kWater = 0x20585c, kWool = 0xd0a878, kWoolDark = 0xa87850, kStain = 0x7c5438, kPale = 0x90b4a0, kBrown = 0x6a3a22, kRust = 0xd87838, kGold = 0xffe08a;
constexpr int kReeds = 6, kThrown = 14, kFallen = 40;
constexpr float kRingMs = 45.0f;
constexpr int kSkims = 6, kSkimY = 300;       // the skimmed stone's rings
constexpr float kHangs = 48.0f, kFalls = 70.0f;   // px the mallet waits over the skin, and how high a whole fall would take it

// The first six modes of each material, in octaves over the lowest (the engine's ratios), and the last of them: STRETCH spreads all by one reach.
struct Body { float octave[kReeds]; int n; };
constexpr Body kBodies[] = {
    {{0.0f, 0.672f, 1.094f, 1.199f, 1.408f, 1.545f}, 6},
    {{0.0f, 1.0f, 1.585f, 2.0f, 2.322f, 2.585f}, 6},
    {{0.0f, 1.463f, 2.434f, 3.159f, 3.738f, 4.220f}, 6},
    {{0.0f, 1.996f, 3.315f, 4.138f, 4.766f}, 5},
    {{0.0f, 1.0f, 1.263f, 1.585f, 2.0f, 2.331f}, 6},
};
static_assert(sizeof kBodies / sizeof kBodies[0] == md::kBell + 1, "a body per Material");
constexpr Figure kFigures[] = {{3, 4, 62, 47}, {71, 6, 46, 46}, {122, 19, 64, 33}, {190, 19, 64, 33}, {259, 0, 54, 51}};
constexpr int16_t kSkinRow[] = {6, 6, 2, 2, 7};   // the stored row the mallet lands on
constexpr Figure kHead = {3, 66, 18, 17}, kStick = {30, 67, 28, 28}, kKoi = {70, 66, 24, 9}, kLeaf[2] = {{100, 66, 7, 4}, {110, 66, 7, 4}};
constexpr int kTinted = 20;   // columns on: the same two in a colour they are given

uint32_t scatter(int i) { return (uint32_t)(i + 1) * 2654435761u >> 16; }

// A ring on the water, seen from a little above: glints, long where it runs across and short at its two ends.
void ring(Canvas& cv, int cx, float rx, int nth, int thick, uint32_t c, int alpha) {
    const int glints = 18 + nearest(rx * 0.045f);
    for (int i = 0; i < glints; ++i) {
        const float a = 2.0f * kPi * ((float)i + 0.38f * (float)nth) / (float)glints, s = sinf(a);   // (no two rings' in line)
        const int y = kRingY + nearest(0.31f * rx * s), n = 6 + nearest(fabsf(s) * rx * 4.4f / (float)glints);
        if (y > kShore) cv.fill(cx + nearest(rx * cosf(a)) - n / 2, y, n, thick, c, alpha);
    }
}

// The mallet, the middle of its head at (x, y): the core `hard`, in wool that is `soft`.
void mallet(Canvas& cv, const Backdrop& cast, int x, int y, float hard, float soft) {
    const auto sizeOf = [](float h) { return 400.0f - 270.0f * h; };
    const int size = nearest(sizeOf(hard)), r = kHead.w * kPx * size / 512;
    const float wool = (float)(kHead.w * kPx) * sizeOf(soft) / 512.0f;
    cv.figure(x, y - kStick.h * kPx, kStick.w, kStick.h, cast, kStick.x, kStick.y, 0, 0);
    if (wool > (float)r) {
        round(cv, x, y, wool, wool, kWoolDark);
        round(cv, x - r / 6, y - r / 6, 0.8f * wool, 0.8f * wool, kWool);
    }
    cv.figure(x - r, y - r, kHead.w, kHead.h, cast, kHead.x, kHead.y, 0, 0, 0, 255, 0, 0, size);
}

}  // namespace

void autumnPond(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const int material = v[md::MATERIAL] <= md::kBell ? v[md::MATERIAL] : 0;
    const Moves& m = in.moves;
    const float decay = (float)v[md::DECAY], hard = (float)v[md::HARDNESS] * 0.001f, damp = (float)v[md::DAMP] * 0.001f, pos = (float)v[md::POSITION] * 0.001f;
    const Turn turn{in.turnMs, in.turnWay};
    const uint32_t up = mix(lane, kLit, 130);
    const float rise = (float)v[md::RISE], leans = root4(rise * 0.001f);
    // the rings, the lowest mode's at the rock
    const float part = in.swap.part(md::MATERIAL);
    const int was = part < 1.0f ? in.swap.was : material;
    const Body &b = kBodies[material], &old = kBodies[was];
    const float stretch = (float)v[md::STRETCH] * 0.001f, last = between(old.octave[old.n - 1], b.octave[b.n - 1], part), reach = 0.25f + 0.085f * root4(decay);
    for (int i = kReeds - 1; i >= 0; --i) {
        const float there = between(i < old.n ? 1.0f : 0.0f, i < b.n ? 1.0f : 0.0f, part);   // (a mode only one of the two has)
        if (there <= 0.0f) continue;
        const float octave = between(old.octave[i < old.n ? i : old.n - 1], b.octave[i < b.n ? i : b.n - 1], part);
        const float ms = decay * exp2f(-4.0f * damp * octave * stretch);
        const float strong = root4(ms / decay) * (0.3f + 0.7f * fabsf(cosf(0.5f * kPi * pos * (float)i)));
        const float left = floorf(8.0f * ringing(m, 220.0f + rise, 160.0f + 0.16f * ms, kRingMs * (float)i) + 0.5f) * 0.125f;   // in eighths: a ring is sent again only at a step
        ring(cv, kMiddle, 162.0f + 9.0f * (float)i + 290.0f * reach * octave / last * stretch, i, i < 2 ? 2 * kPx : kPx, left > 0.0f ? mix(kLit, up, nearest(255.0f * left)) : up,
             nearest(there * (35.0f + 110.0f * strong + 80.0f * left)));
    }
    // the leaves on the water, from the banks in
    for (int i = 0; i < kFallen; ++i) {
        const int here = (v[md::DAMP] * 5 / 8 + (i * 9 + 16) % kFallen * 8 + 4) / kFallen - 7;   // each click grows a few
        if (here <= 0) continue;
        const uint32_t r = scatter(i);
        const float a = 2.0f * kPi * (float)(r & 1023) / 1024.0f, far = 1.0f - 0.35f * damp * (float)(r >> 10 & 15) / 15.0f;
        const int x = kMiddle + nearest(460.0f * far * cosf(a)), y = kRingY + 6 + nearest((sinf(a) < 0.0f ? 146.0f : 76.0f) * far * sinf(a));   // (the page's keys lie over the near water)
        const Figure& l = kLeaf[i & 1];
        if (y > kShore + 6) cv.figure(x, y, l.w, l.h, cast, l.x, l.y, lane, up, i & 2 ? Canvas::kMirror : 0, 230, 0, 0, 70 + here * 34);
    }
    // the koi: its way through the air (or under the water), and itself, at the top of it until a hit sends it over
    {
        const float time = (float)v[md::BEND_TIME], high = (v[md::BEND] < 0 ? 0.16f : 0.62f) * (float)v[md::BEND];   // (under it there is less room)
        const int wide = 45 + nearest(25.0f * root4(time) + time * 0.06f + (high < 0.0f ? -2.0f * high : 0.0f));
        auto yAt = [&](float u) { return kFishY - nearest(high * 4.0f * u * (1.0f - u)); };
        constexpr int kDots = 12;
        for (int i = 0; i <= kDots; ++i) cv.fill(kFishX + wide * i / kDots, yAt((float)i / (float)kDots) + 12, 2 * kPx, 2 * kPx, i & 1 ? kPale : kLit, high < 0.0f ? 110 : 200);
        const uint32_t leaps = time > 700.0f ? (uint32_t)time : 700u, over = m.slow.ms;
        const bool air = over < leaps, home = over >= (uint32_t)Moves::kSlowMs;
        const float u = air ? (float)over / (float)leaps : home ? 0.0f : 1.0f - strides((float)(over - leaps) / (float)(Moves::kSlowMs - leaps));
        const int x = kFishX + nearest(u * (float)wide), y = air ? yAt(u) + 6 : kFishY + 6;
        const float rises = high < 0.0f ? 0.0f : 3.0f * bout(over, 0, leaps), leaves = rises < 1.0f ? rises : 1.0f;   // how much of it is out of the water
        cv.figure(x - 46, y - nearest(12.0f * leaves), kKoi.w, kKoi.h, cast, kKoi.x, kKoi.y, lane, up, air || home ? 0 : Canvas::kMirror, 120 + nearest(135.0f * leaves), 0, 0, 330);
        if (const float fall = bout(over, leaps, leaps + 420); fall > 0.0f) for (int s = -2; s <= 2; ++s) cv.fill(kFishX + wide + s * 15, kFishY - nearest(fall * (float)(30 - 6 * s * s)), 6, 9, kLit);   // count-ok: its splash
        cv.fill(kFishX - 12, kFishY + 18, 24, kPx, kPale, 170);
        cv.fill(kFishX + wide - 15, kFishY + 18, 30, kPx, kPale, 170);
    }
    // the body, and where it is struck
    const int size = 268 - v[md::TUNE] * 140 / 1350 + nearest(26.0f * turn.spring() - 14.0f * ringing(m, 45.0f, 70.0f));
    struct Spot { float wide, y; };   // how wide the body is, and how high the mallet comes down
    auto stand = [&](int which, float grown) {
        const Figure& f = kFigures[which];
        const int big = nearest((float)size * grown), wide = (f.w * big >> 8) * kPx, tall = (f.h * big >> 8) * kPx, top = kRock - tall;
        if (wide > 0 && tall > 0) {
            cv.fill(kMiddle - wide / 2, kRock - kPx, wide, 2 * kPx, 0x2c2028, 120);
            cv.figure(kMiddle - wide / 2, top, f.w, f.h, cast, f.x, f.y, lane, up, 0, 255, 0, 0, big);
        }
        const int full = (f.h * size >> 8) * kPx;
        return Spot{(float)((f.w * size >> 8) * kPx), (float)(kRock - full + (kSkinRow[which] * size >> 8) * kPx) + (which == md::kBell ? pos * pos * 0.55f * (float)full : 0.0f)};
    };
    const Spot from = part < 1.0f ? stand(was, 1.0f - part) : Spot{}, to = stand(material, part);
    const float wear = (float)v[md::SCATTER] * 0.0005f, over = 0.44f * between(from.wide, to.wide, part);
    const auto skinAt = [&](float p) { return (float)kMiddle + over * (p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p); };
    const float skin = between(from.y, to.y, part);
    if (wear > 0.0f) {   // the worn patch, and its scuffs: each click makes one of them longer
        constexpr int kScuffs = 16, kLong = 8;
        const float a = skinAt(pos - wear), b = skinAt(pos + wear), half = 6.0f + 0.5f * (b - a), high = 4.0f + 9.0f * wear;
        const int mid = nearest(0.5f * (a + b));
        round(cv, mid, nearest(skin) + kPx, half, high, kWoolDark, 110);
        for (int i = 0; i < kScuffs; ++i) {
            const uint32_t r = scatter(i);
            const int w = (v[md::SCATTER] * kScuffs * kLong / 1000 + i) / kScuffs;
            const float dx = (float)(r & 255) / 128.0f - 1.0f, dy = ((float)(r >> 8 & 255) / 128.0f - 1.0f) * sqrtf(1.0f - dx * dx);
            if (w > 0) cv.fill(mid + nearest(0.8f * half * dx) - w / 2, nearest(skin + 0.8f * high * dy) + kPx, w, 2, kStain);
        }
    }
    const int sx = nearest(skinAt(pos + wear * m.place)), sy = nearest(skin);
    if (rise > 0.0f) {   // the skin gives under it, as far as its rim
        const int half = nearest(0.39f * between(from.wide, to.wide, part));
        round(cv, sx, sy + kPx, 9.0f + 81.0f * leans, 3.0f + 11.0f * leans, kWool, 40 + nearest(150.0f * leans), kMiddle - half, kMiddle + half);
    }
    if (const float r = ringing(m, 100.0f, 130.0f); r > 0.05f) round(cv, sx, sy, 15.0f + 45.0f * r, 4.0f + 7.0f * r, kLit);
    // the leaves over the stroke
    if (v[md::NOISE] > 0) {
        const float tone = (float)v[md::NOISE_TONE] * 0.001f, high = tone < 0.0f ? 1.0f + 0.65f * tone : 1.0f + 0.45f * tone;
        const uint32_t leaf = mix(tone < 0.0f ? kBrown : kGold, kRust, nearest(255.0f * fabsf(tone)));
        const float t = 0.86f + 0.17f * ringing(m, 160.0f, 500.0f);
        const float long_ = root4((float)v[md::BURST] * 0.002f), far = 45.0f + 150.0f * long_, spin = (float)v[md::BURST] * 0.003f;
        for (int i = 0; i < kThrown; ++i) {
            const int grown = (v[md::NOISE] / 7 + i) / kThrown;   // each click grows one of them
            if (grown == 0) continue;
            const float a = kPi * ((float)i + 0.5f) / (float)kThrown + 0.25f * sinf(spin + (float)i) + 0.05f * swaying(m.runMs, 3300, (float)i), d = far * t * (0.65f + 0.35f * (float)(i % 3) * 0.5f);
            const Figure& l = kLeaf[i & 1];
            const int x = sx - 9 + nearest(1.5f * d * cosf(a)), y = sy - 12 - nearest(high * d * sinf(a)), big = nearest((40.0f + 38.0f * long_) * (float)(grown + 1));
            if (tone == 0.0f) cv.figure(x, y, l.w, l.h, cast, l.x, l.y, lane, up, i & 2 ? Canvas::kMirror : 0, 255, 0, 0, big);
            else cv.figure(x, y, l.w, l.h, cast, l.x + kTinted, l.y, leaf, mix(leaf, kLit, 150), i & 2 ? Canvas::kMirror : 0, 255, 0, 0, big);
        }
    }
    // the mallet: it comes down for as long as RISE has it and leans in, falls again as often as BOUNCE has it, and goes back up
    const Hops hops(v[md::BOUNCE], m.force), all(v[md::BOUNCE]);
    const auto heightAt = [&](float since, float from) {   // over the skin; `from`: where the hit found it
        if (since < rise) return from * (1.0f - strides(since / (0.7f * rise)));
        if (since < rise + hops.overMs()) return kFalls * hops.lift(since - rise);
        const float back = since - (rise + hops.overMs()) - 80.0f;
        return back > 0.0f ? kHangs * (1.0f - expf(back * (-1.0f / 260.0f))) : 0.0f;
    };
    const float down = ringing(m, 80.0f + rise, 260.0f), high = heightAt((float)m.past[0], heightAt((float)(m.past[1] - m.past[0]), kHangs));
    const float soft = hard * (1.0f - 0.8f * (float)v[md::VEL_HARD] * 0.001f), struck = between(hard, between(soft, hard, m.force), down);
    if (all.keeps > 0.0f) {   // a skimmed stone's rings, away from the rock
        float x = 268.0f, far = 78.0f, size = 1.0f;
        for (int i = 0; i < kSkims && size > 0.08f; ++i, x -= far, far *= all.keeps, size *= all.keeps) {
            const float rx = 7.0f + 30.0f * size, ry = 3.0f + 7.5f * size;
            for (int k = -2; k <= 2; ++k) {   // count-ok: five strokes a side, the outer ones lower
                const float at = 0.38f * (float)k, h = ry * sqrtf(1.0f - at * at * 1.5f), wide = 0.4f * rx * (k == 0 ? 1.0f : 0.85f);
                for (int side = -1; side <= 1; side += 2) cv.fill(nearest(x + rx * at - 0.5f * wide), kSkimY + nearest((float)side * h), nearest(wide), kPx, side < 0 ? kPale : kLit, 210);
            }
        }
    }
    const int rests = nearest(36.0f - 21.0f * struck);
    mallet(cv, cast, sx, sy - rests - nearest(high + 12.0f * pos), struck, soft);
}

}  // namespace scenes
}  // namespace gfx
