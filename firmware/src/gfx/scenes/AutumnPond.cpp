// MODAL's scene: the struck body on a jetty in autumn, two mallets over it, and beside it in the water a reed for each way it rings.
//   MATERIAL  what stands there: a drum, a tabla, a wooden bar on trestles, a marimba bar over its pipes, a bell
//   TUNE      its size: the lower, the wider
//   POSITION  where the mallets come down: the middle, to the edge
//   HARDNESS  the mallet's head: big and woolly, to small and hard
//   VEL HARD  the second mallet is the same stroke played softly: the further off, the softer
//   NOISE     the leaves the stroke throws up, and BURST how far they go
//   STRETCH   how far apart the reeds stand: a mode each, the lowest at the left
//   DECAY     how high the reeds are, and DAMP how much shorter the higher modes' are, and how far they nod
//   BEND      where the ribbon on the post starts from, above or below, and BEND TIME how long it takes to come level
// A hit brings the mallet down, throws the leaves and lights the reeds, each until its own mode is over; a light runs along the ribbon.
#include "engines/Modal.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {
namespace {

namespace md = engines::modal;

// Where tools/art/autumn_pond.py paints the deck, the water the reeds stand in and the post, in page pixels.
constexpr int kDeck = 399, kWater = 432, kPostX = 102, kRibbonY = 222;
constexpr int kMiddle = 423, kWidest = 192, kNarrowest = 60, kReedX = 702, kReedSpread = 210;
constexpr uint32_t kLit = 0xfff4dc, kDark = 0x1c1a20, kWood = 0x6a4a34, kWoodLit = 0xb08a60, kSkin = 0xe8dcc0, kWool = 0xf0e4d0, kReed = 0x9aa878, kHill = 0x46645f, kLeaf = 0xe08a44;
constexpr int kReeds = 6, kLeaves = 8;
constexpr float kLeapMs = 260.0f, kThrowMs = 600.0f;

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

// What the body is drawn with: its half width, the y of its top, and its colours.
struct Look { int r, top; uint32_t c, lit, shade; };

// A solid standing on the deck between two profiles: `side(u)` gives its half width at u, 0 its top and 1 its foot.
template <class Side>
void turned(Canvas& cv, const Look& k, int foot, Side side) {
    constexpr int kStep = 6;
    for (int y = k.top; y < foot; y += kStep) {
        const int h = foot - y < kStep ? foot - y : kStep, w = nearest((float)k.r * side((float)(y - k.top) / (float)(foot - k.top)));
        cv.fill(kMiddle - w, y, 2 * w, h, k.c);
        cv.fill(kMiddle - w + w / 6, y, w / 5, h, k.lit);
        cv.fill(kMiddle + w - w / 3, y, w / 3, h, k.shade);
    }
}

void head(Canvas& cv, const Look& k, uint32_t skin) {   // a drum's skin, seen from a little above
    const float rx = (float)k.r, ry = rx * 0.15f;
    round(cv, kMiddle, k.top, rx, ry, k.shade);
    round(cv, kMiddle, k.top - kPx, rx - 6.0f, ry - 3.0f, skin);
}

int topOf(int material, int r) {
    switch (material) {
    case md::kMembrane: return kDeck - 50 - r / 2;
    case md::kTabla: return kDeck - 60 - r / 2;
    case md::kBell: return kDeck - 30 - r * 3 / 4;
    default: return kDeck - 96;
    }
}

// The y of the body's upper side at `x` from its middle, where a mallet lands.
int surface(int material, const Look& k, float x) {
    if (material != md::kBell) return k.top;
    const float u = fabsf(x) / (float)k.r;   // down the bell's shoulder
    return k.top + nearest((float)(kDeck - k.top) * u * u * 0.8f);
}

void body(Canvas& cv, int material, const Look& k) {
    const int r = k.r;
    switch (material) {
    case md::kMembrane:
        turned(cv, k, kDeck, [](float u) { return 0.9f + 0.32f * u * (1.0f - u) ; });
        cv.fill(kMiddle - r, k.top + 12, 2 * r, 6, kWood);
        cv.fill(kMiddle - r + 4, kDeck - 12, 2 * r - 8, 6, kWood);
        for (int i = -3; i <= 3; ++i) cv.fill(kMiddle + i * r * 2 / 7 - 1, k.top + 18, kPx, kDeck - 30 - k.top, k.lit);   // count-ok: its cords
        head(cv, k, kSkin);
        break;
    case md::kTabla:
        turned(cv, k, kDeck - 9, [](float u) { return sqrtf(1.0f - 0.8f * u * u); });
        cv.fill(kMiddle - r / 2 - 9, kDeck - 12, r + 18, 12, kWood);   // the ring it sits in
        cv.fill(kMiddle - r / 2 - 9, kDeck - 12, r + 18, kPx, kWoodLit);
        head(cv, k, kSkin);
        round(cv, kMiddle, k.top - kPx, (float)r * 0.42f, (float)r * 0.06f, kDark);
        break;
    case md::kBell:
        turned(cv, k, kDeck, [](float u) { return u < 0.8f ? 0.34f + 0.46f * sqrtf(u * 1.25f) : 0.8f + (u - 0.8f); });
        cv.fill(kMiddle - r, kDeck - 9, 2 * r, 9, k.shade);
        cv.fill(kMiddle - r * 3 / 4, kDeck - 24, r * 3 / 2, kPx, k.shade);
        round(cv, kMiddle, k.top, (float)r * 0.34f, 9.0f, k.c);
        break;
    default: {
        const bool pipes = material == md::kMarimba;
        for (int s = -1; s <= 1; s += 2) {   // count-ok: a trestle at each end
            const int x = kMiddle + s * r * 5 / 9;
            for (int i = 0; i < 4; ++i) for (int l = -1; l <= 1; l += 2) cv.fill(x + l * (4 + i * 5) - 3, k.top + 24 + i * 18, 6, 18, kWood);   // count-ok: two legs in four steps
            cv.fill(x - 9, k.top + 21, 18, 6, kWoodLit);
        }
        if (pipes) for (int i = -2; i <= 2; ++i) {   // count-ok: five pipes, the longest in the middle
            const int x = kMiddle + i * r / 6, w = r / 9 + 3, h = 66 - 9 * (i < 0 ? -i : i);
            cv.fill(x - w / 2, k.top + 27, w, h, 0xa8b0a0);
            cv.fill(x - w / 2, k.top + 27, kPx, h, kLit);
            cv.fill(x + w / 2 - kPx, k.top + 27, kPx, h, 0x5a645c);
        }
        cv.fill(kMiddle - r, k.top, 2 * r, 24, k.c);
        cv.fill(kMiddle - r, k.top, 2 * r, kPx, k.lit);
        cv.fill(kMiddle - r, k.top + 18, 2 * r, 6, k.shade);
        if (pipes) cv.fill(kMiddle - r / 2, k.top + 15, r, 9, k.shade);   // the arch cut under it
        else for (int i = 0; i < 3; ++i) cv.fill(kMiddle - r + 12 + i * r * 5 / 9, k.top + 9, r / 3, kPx, k.shade);   // count-ok: its grain
    }
    }
}

// A mallet with its head's middle at (x, y).
void mallet(Canvas& cv, int x, int y, float hard, uint32_t stick, float dim) {
    const float r = 21.0f - 12.0f * hard;
    for (int k = 0; k < 8; ++k) cv.fill(x + 9 * k, y - 9 * k - 6, 12, 6, stick);   // count-ok: the stick in eight steps
    const uint32_t c = mix(mix(kWool, kDark, 255 - nearest(200.0f * hard)), kHill, 255 - nearest(255.0f * dim));
    round(cv, x, y, r, r * 0.92f, c);
    round(cv, x - nearest(r * 0.3f), y - nearest(r * 0.35f), r * 0.4f, r * 0.3f, mix(kLit, c, 110));
}

}  // namespace

void autumnPond(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const int material = v[md::MATERIAL] <= md::kBell ? v[md::MATERIAL] : 0;
    const bool on = in.playing && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f, decay = (float)v[md::DECAY], hard = (float)v[md::HARDNESS] * 0.001f;
    const uint32_t hot = mix(lane, kLit, 200);
    // the ribbon: level once the bend is over
    {
        const int n = 24 + nearest(16.0f * root4((float)v[md::BEND_TIME])) + v[md::BEND_TIME] / 60;
        int16_t* const ys = gColumns.a;
        auto at = [&](int i) { return kRibbonY - nearest((float)v[md::BEND] * 0.15f * expf(-4.0f * (float)i / (float)n)) + (i / 9 & 1); };
        for (int i = 0; i < n; ++i) ys[i] = (int16_t)at(i / kPx * kPx);
        cv.curve(kPostX, ys, n, 9, mix(lane, kLit, 220));
        const float curl = 4.0f * turns((float)v[md::BEND_TIME]);   // its tail, wound further round by a longer one
        cv.fill(kPostX + n + nearest(8.0f * cosf(curl)) - 3, at(n) + nearest(8.0f * sinf(curl)) - 3, 9, 6, lane);
        if (on && age < (float)v[md::BEND_TIME]) {
            const int i = nearest((float)(n - 9) * age / (float)v[md::BEND_TIME]);
            cv.fill(kPostX + i, at(i) - 9, 9, 18, kLit);
        }
    }
    // the body, and where it is struck
    Look k;
    k.r = kWidest - v[md::TUNE] * (kWidest - kNarrowest) / 1350;
    k.top = topOf(material, k.r);
    k.c = mix(lane, kWood, 190), k.lit = mix(lane, kLit, 150), k.shade = mix(lane, kDark, 120);
    body(cv, material, k);
    const float reach = (float)k.r * (material == md::kBell ? 0.72f : 0.86f), strike = reach * (float)v[md::POSITION] * 0.001f;
    const int sx = kMiddle + nearest(strike), sy = surface(material, k, strike);
    const float ring = on ? expf(-kDb60 * age / decay) : 0.0f;
    if (ring > 0.02f) round(cv, sx, sy, 6.0f + 24.0f * ring, 3.0f + 3.0f * ring, hot);
    // the mallets: the second one waits, the first has just struck and goes back up
    const float up = on && age < kLeapMs ? sinf(0.5f * kPi * age / kLeapMs) : 1.0f, r = 21.0f - 12.0f * hard;
    const float soft = hard * (1.0f - 0.8f * (float)v[md::VEL_HARD] * 0.001f);
    const int apart = 48 + v[md::VEL_HARD] * 126 / 1000;
    mallet(cv, sx - apart, surface(material, k, strike - (float)apart) - 54, soft, kWood, 0.45f);
    mallet(cv, sx, sy - nearest(r) - nearest(up * 36.0f), hard, kWoodLit, 0.0f);
    // the leaves over the stroke
    if (v[md::NOISE] > 0) {
        const float t = on && age < kThrowMs ? 1.0f - (1.0f - age / kThrowMs) * (1.0f - age / kThrowMs) : 1.0f;
        const float far = 42.0f + 78.0f * root4((float)v[md::BURST] * 0.002f), turn = (float)v[md::BURST] * 0.003f;
        for (int i = 0; i < kLeaves; ++i) {
            const int size = (v[md::NOISE] / 8 + i) / kLeaves;   // each click grows one of them
            if (size == 0) continue;
            const float a = kPi * ((float)i + 0.5f) / (float)kLeaves + 0.25f * sinf(turn + (float)i), d = far * t * (0.7f + 0.3f * (float)(i % 3) * 0.5f);
            const int x = sx + nearest(d * cosf(a)), y = sy - 6 - nearest(d * sinf(a) * 0.9f);
            cv.fill(x - size / 2, y, size + 2, kPx, i & 1 ? kLeaf : hot);
            cv.fill(x - size / 2 + 2, y - size / 3, size > 3 ? size - 2 : 1, size / 3 + 1, i & 1 ? kLeaf : hot);
        }
    }
    // the reeds, the lowest mode's last so that it stands in front
    const Body& b = kBodies[material];
    const float stretch = (float)v[md::STRETCH] * 0.002f, last = b.octave[b.n - 1];
    for (int i = b.n - 1; i >= 0; --i) {
        const float oct = b.octave[i] * stretch, ms = decay * exp2f(-2.0f * (float)v[md::DAMP] * 0.001f * oct);
        const float left = on ? expf(-kDb60 * age / ms) : 0.0f;
        const int x = kReedX + nearest(0.5f * (float)kReedSpread * b.octave[i] / last * stretch), foot = kWater + 9 - 3 * (i & 1);
        const int tall = 42 + nearest(30.0f * root4(ms)), lean = nearest(9.0f * sinf(ms * 0.004f) + 0.03f * (float)v[md::DAMP] * b.octave[i] / last + 0.18f * (float)i), top = foot - tall;
        cv.fill(x, top + tall / 2, kPx, tall / 2, kReed);
        cv.fill(x + lean / 2, top, kPx, tall / 2, kReed);
        const uint32_t c = mix(kLit, mix(lane, kWood, 110), nearest(235.0f * (left > 0.4f ? 1.0f : 2.5f * left)));   // ringing, it is lighter than any tree
        cv.fill(x + lean / 2 - 5, top - 24, 13, 36, c);
        cv.fill(x + lean / 2 - 2, top - 30, 7, 48, c);
        cv.fill(x + lean, top - 42, kPx, 12, kReed);
    }
}

}  // namespace scenes
}  // namespace gfx
