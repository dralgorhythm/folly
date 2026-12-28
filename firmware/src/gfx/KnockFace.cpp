#include "gfx/KnockFace.h"

#include <math.h>

#include <initializer_list>

#include "core/PictureId.h"
#include "gfx/Cast.h"
#include "gfx/Splash.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx {

namespace {

constexpr int P = art::kPx;
constexpr uint32_t kFlame = 0xfff4c4, kGlow = 0xffb050, kRoad = 0xffc870, kRing = 0xffe0a8;
// tools/art/evening.py's windows
constexpr Figure kYou{6, 4, 44, 42}, kFern{4, 50, 34, 36}, kDrum{240, 8, 14, 9}, kBoathouse{280, 8, 12, 9};
constexpr int kYouStep = 46, kYouBetween = 92, kFernStep = 36, kFernWags = 4, kDrumStep = 20;
struct Stand {
    int16_t x, y;
    Figure at;
};
struct Spot {
    int16_t x, y;
};
struct Pane {
    int16_t x, y, w, h;
};
// In the picture's own pixels: a new painting changes only this and kLights. The light's road, the rings and the
// jetty's boards run to column `far.x`.
struct Shore {
    int16_t horizon = 88, boards = 142;   // the water's far row, and the jetty's first
    Spot far{150, 85};
    Pane farPane{149, 83, 3, 4};
    Spot lamp{97, 118};
    Pane lampPane{96, 115, 3, 6};
    static constexpr int kChimneys = 2;
    Spot chimney[kChimneys] = {{154, 74}, {298, 44}};
    Spot words{150, 28};
    static constexpr int kShimmers = 12;
    Glint glint[kShimmers] = {{79, 114, 7}, {114, 94, 7},  {244, 106, 6}, {193, 97, 4},  {69, 141, 8}, {202, 109, 6},
                              {96, 106, 3}, {264, 125, 7}, {81, 117, 3},  {259, 136, 6}, {67, 97, 3},  {178, 95, 4}};
    Stand boathouse{207, 84, kBoathouse}, drum{134, 137, kDrum}, you{106, 107, kYou}, fern{164, 110, kFern};
};
constexpr Shore kShore;
enum class Lit : uint8_t { Lamp, Window, Fire, Firefly, Star };
struct ShoreLight {
    int16_t x, y;
    uint8_t w, h, halo;
    Lit kind;
};   // halo: how far it reaches as it comes on
constexpr ShoreLight kLights[kShoreLights] = {
    {312, 97, 3, 4, 19, Lit::Lamp},   {294, 94, 3, 4, 15, Lit::Lamp},   {278, 93, 2, 3, 12, Lit::Lamp},
    {262, 91, 2, 3, 10, Lit::Lamp},   {248, 92, 1, 2, 9, Lit::Lamp},    {234, 90, 1, 2, 8, Lit::Lamp},
    {221, 89, 1, 2, 7, Lit::Lamp},    {199, 62, 3, 3, 12, Lit::Window}, {225, 88, 2, 2, 8, Lit::Window},
    {228, 88, 2, 2, 8, Lit::Window},  {236, 85, 2, 2, 8, Lit::Window},  {247, 73, 2, 4, 8, Lit::Window},
    {247, 82, 2, 2, 8, Lit::Window},  {259, 86, 2, 2, 8, Lit::Window},  {263, 86, 2, 2, 8, Lit::Window},
    {271, 82, 2, 2, 8, Lit::Window},  {275, 74, 3, 2, 9, Lit::Fire},    {269, 72, 1, 1, 6, Lit::Firefly},
    {280, 76, 1, 1, 6, Lit::Firefly}, {256, 73, 1, 1, 6, Lit::Firefly}, {286, 72, 1, 1, 6, Lit::Firefly},
    {299, 66, 1, 1, 6, Lit::Firefly}, {309, 70, 1, 1, 6, Lit::Firefly}, {293, 78, 1, 1, 6, Lit::Firefly},
    {291, 52, 2, 2, 8, Lit::Window},  {294, 52, 2, 2, 8, Lit::Window},  {297, 52, 2, 2, 8, Lit::Window},
    {238, 22, 1, 1, 7, Lit::Star},    {258, 30, 1, 1, 7, Lit::Star},    {302, 23, 1, 1, 7, Lit::Star},
    {312, 30, 1, 1, 7, Lit::Star},    {214, 26, 1, 1, 7, Lit::Star}};
// As evening.py paints them.
enum : int { Resting, Lifting, Lifted, Struck, Looking, Between, Rising = Between, Lowering, Settling, HalfLooking };
struct Beat {
    uint32_t until;
    int pose;
};   // ms after a knock
constexpr Beat kKnock[] = {{80, Struck},    {120, Rising},  {200, Lifted},
                           {260, Lowering}, {330, Lifting}, {400, Settling}};

// noinline: called from many places
__attribute__((noinline)) int nearest(float v) { return scenes::nearest(v); }
__attribute__((noinline)) float clamp1(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

__attribute__((noinline)) void box(Canvas& cv, float x, float y, float w, float h, uint32_t c, float a = 1.0f) {
    cv.fill(nearest(x * (float)P), nearest(y * (float)P), nearest(w * (float)P), nearest(h * (float)P), c,
            nearest(255.0f * clamp1(a)));
}
void pane(Canvas& cv, const Pane& p, float a) { box(cv, p.x, p.y, p.w, p.h, kFlame, a); }
__attribute__((noinline)) void stand(Canvas& cv, const Backdrop* cast, const Stand& s, int along) {
    if (cast) cv.figure(s.x * P, s.y * P, s.at.w, s.at.h, *cast, s.at.x + along, s.at.y, 0, 0);
}
__attribute__((noinline)) void glow(Canvas& cv, float x, float y, float r, float a, uint32_t c = kGlow) {
    if (a < 0.04f) return;
    const int cx = nearest((x + 0.5f) * (float)P), cy = nearest((y + 0.5f) * (float)P);
    art::disc(cv, cx, cy, nearest(r * (float)P), c, nearest(102.0f * a));
    art::disc(cv, cx, cy, nearest(r * 0.55f * (float)P), c, nearest(191.0f * a));
}
void road(Canvas& cv, float a, float t) {
    for (int y = kShore.horizon + 1; y < kShore.boards; ++y) {
        const float d = (float)(y - kShore.horizon);
        const int k = (y * 7 + (int)(t * 6.0f)) % 5;
        if (d > 14.0f && !k) continue;
        const float w = (1.2f + d * 0.105f) * (0.6f + 0.1f * (float)k);
        box(cv, (float)kShore.far.x + 0.5f - w + sinf((float)y * 1.9f + t * 2.0f) * d * 0.03f, (float)y, 2.0f * w, 1.0f,
            kRoad, a * (0.95f - d * 0.006f));
    }
}
void ring(Canvas& cv, uint32_t ageMs) {
    // from 50 rows off the horizon to 3: e^-2.8134 of it
    constexpr float kCrossMs = 2400.0f, kNear = 50.0f, kShrink = 2.8134f;
    const float u = (float)ageMs / kCrossMs;
    if (u >= 1.0f) return;
    const float d = kNear * expf(-kShrink * u), wide = d * 0.3f * clamp1(0.4f + u * 8.0f),
                w = wide > 1.5f ? wide : 1.5f;
    const int h = nearest(w * 0.24f);
    const auto half = [w, h](int r) {
        const float t = (float)r / ((float)h + 0.5f);
        return t * t < 1.0f ? w * sqrtf(1.0f - t * t) : 0.0f;
    };
    for (int row = -h; row <= h; ++row) {
        const float y = (float)kShore.horizon + d + (float)row, out = half(row), in = half(row + (row < 0 ? -1 : 1)),
                    e = out - in > 1.0f ? out - in : 1.0f;
        if (y >= (float)kShore.boards) return;
        for (const float at : {-out, out - e})
            box(cv, (float)kShore.far.x + 0.5f + at, y, e, 1.0f, kRing, 0.75f * clamp1((1.0f - u) * 6.0f + 0.3f));
    }
}
void quiet(Canvas& cv, float t) {
    constexpr int kPuffs = 4;
    for (int c = 0; c < Shore::kChimneys; ++c)
        for (int i = 0; i < kPuffs; ++i) {
            const float turn = t * 0.16f + (float)c * 0.48f + (float)i / (float)kPuffs, u = turn - (float)(int)turn;
            box(cv, (float)kShore.chimney[c].x + 5.0f * u + 1.4f * sinf(u * 7.0f + (float)i),
                (float)kShore.chimney[c].y - 13.0f * u, 2.0f, 1.0f, c ? 0x7078a8 : 0x8c7094,
                0.5f * clamp1(u * 8.0f) * (1.0f - u));
        }
    glints(cv, kShore.glint, Shore::kShimmers, t, 104, 0xc47888, 0x4c68a0);
}
// `fresh`: 1 as it comes on, 0 a second later.
void light(Canvas& cv, const ShoreLight& l, float fresh, float t, float i) {
    // rest: the small halo it keeps
    static constexpr struct {
        uint32_t c, halo;
        float rest;
    } kLook[] = {{0xffecb0, kGlow, 0.5f},
                 {0xffcc70, kGlow, 0.0f},
                 {0xff9440, 0xff8c40, 0.5f},
                 {0xe8f890, 0xc8f080, 0.4f},
                 {0xffffff, 0xe8e0ff, 0.0f}};
    const auto& k = kLook[(int)l.kind];
    float x = l.x, y = l.y;
    if (l.kind == Lit::Firefly) {
        x += 1.6f * sinf(t * 0.6f + i * 2.1f);
        y += 1.2f * sinf(t * 0.43f + i);
    }
    const float cx = x + 0.5f * (float)(l.w - 1), cy = y + 0.5f * (float)(l.h - 1);
    glow(cv, cx, cy, l.halo, 0.55f * fresh, k.halo);
    glow(cv, cx, cy, l.kind == Lit::Firefly ? 2.2f : 1.2f + 0.3f * (float)l.halo, k.rest, k.halo);
    box(cv, x, y, l.w, l.h, k.c);
    if (l.kind == Lit::Star) {
        const float a = 0.5f + 0.3f * sinf(t * 1.2f + i * 2.3f) + 0.3f * fresh;
        box(cv, x - 1.0f, y, 3.0f, 1.0f, 0xb4c0e0, a);
        box(cv, x, y - 1.0f, 1.0f, 3.0f, 0xb4c0e0, a);
    }
    if (l.kind == Lit::Fire)
        box(cv, x + 0.5f + 0.7f * sinf(t * 7.0f), y - 1.5f + 0.5f * sinf(t * 9.0f), 1.5f, 2.0f, 0xffe898);
}
void lantern(Canvas& cv, float us, float lamp) {
    glow(cv, kShore.lamp.x, kShore.lamp.y, 17.0f + 5.0f * us, 0.5f * lamp);
    pane(cv, kShore.lampPane, 1.8f * lamp);
    constexpr int kRows = 11, kReach = 34;
    constexpr float kEdge = 58.0f / 54.0f;
    for (int row = 0; row < kRows; ++row) {
        const float y = (float)(kShore.boards + row), v = (y - 150.0f) / ((float)kReach * 0.3f),
                    half = (float)kReach * sqrtf(clamp1(1.0f - v * v)),
                    edge = (float)kShore.far.x + 1.0f - kEdge * (y - (float)kShore.horizon);
        const float left = 100.0f - half > edge ? 100.0f - half : edge;
        if (half > 1.0f) box(cv, left, y, 100.0f + half - left, 1.0f, kGlow, 0.13f * lamp);
    }
}

void say(Canvas& cv, const char* what, float a01) {
    if (a01 <= 0.0f) return;
    constexpr int kLs = 15, kPad = 14;
    const int a = nearest(255.0f * clamp1(a01)), x = kShore.words.x * P, y = kShore.words.y * P,
              w = Canvas::measure(fonts::kDisplay600_16, what, kLs) + 2 * kPad;
    cv.fill(x - w / 2, y - 7, w, 32, 0x141a40, a * 200 / 255, 10);
    cv.text(fonts::kDisplay600_16, x, y, what, 0xfff4dc, Align::Center, kLs, 0, a);
}

}   // namespace

void glints(Canvas& cv, const Glint* g, int n, float t, int split, uint32_t far, uint32_t near) {
    for (int i = 0; i < n; ++i, ++g) {
        const float a = sinf(t * 0.9f + (float)i * 2.4f) - 0.2f;
        if (a > 0.0f)
            box(cv, (float)g->x + 2.0f * sinf(t * 0.3f + (float)i), g->y, g->w, 1.0f, g->y < split ? far : near,
                2.0f * (a < 0.25f ? a : 0.25f));
    }
}

void drawKnock(Canvas& cv, const KnockScene& s) {
    const float t = (float)(s.ms % 628319u) * 0.001f;
    quiet(cv, t);
    stand(cv, s.cast, kShore.boathouse, 0);
    const int all = s.hits > s.lit ? s.hits : s.lit, lit = all < kShoreLights ? all : kShoreLights;
    for (int i = 0; i < lit; ++i) {
        const int ago = i < s.lit ? kKnockRings : s.hits - 1 - i;
        light(cv, kLights[i], ago < kKnockRings ? clamp1(1.0f - (float)s.ringMs[ago] / 900.0f) : 0.0f, t, (float)i);
    }
    const float far = s.farStays ? 1.0f : scenes::struckFor((float)s.farMs * (s.farLong ? 0.28f : 0.7f));
    if (far > 0.0f) {
        glow(cv, kShore.far.x, kShore.far.y, 13.0f + 7.0f * far, 0.65f * far);
        pane(cv, kShore.farPane, 1.6f * far);
        road(cv, far, t);
    }
    for (uint32_t age : s.ringMs) ring(cv, age);
    const float us = scenes::struckFor((float)s.ringMs[0] * 0.7f);
    if (all) lantern(cv, us, us > 0.42f ? us : 0.42f);
    const uint32_t ago = s.ringMs[0];
    int k = Resting;
    for (const Beat& b : kKnock)
        if (ago < b.until) {
            k = b.pose;
            break;
        }
    if (k == Resting && s.farMs > 180 && s.farMs < 1760) k = s.farMs < 240 || s.farMs > 1700 ? HalfLooking : Looking;
    stand(cv, s.cast,
          {kShore.you.x, kShore.you.y, {kYou.x, (int16_t)(kYou.y + (k < Between ? 0 : kYouBetween)), kYou.w, kYou.h}},
          (k < Between ? k : k - Between) * kYouStep);
    stand(cv, s.cast, kShore.drum, ago < 130 ? kDrumStep : 0);
    const uint32_t heard = ago < s.farMs ? ago : s.farMs;
    const float wag =
        heard < 2600 ? (1.0f - (float)heard / 2600.0f) * (0.5f - 0.5f * cosf((float)heard * 0.0132f)) : 0.0f;
    stand(cv, s.cast, kShore.fern,
          (nearest((float)(kFernWags - 1) * wag) + (k == Looking || k == HalfLooking ? kFernWags : 0)) * kFernStep);
    say(cv, "KNOCK BACK", s.words);
}

// In the order of app::kFindRows.
constexpr uint8_t kLightOf[kShoreLights] = {7,  0,  1,  2,  3,  4,  5,  6,  11, 10, 15, 8,  9,  12, 13, 14,
                                            17, 18, 19, 20, 16, 21, 22, 23, 27, 28, 29, 24, 30, 25, 31, 26};
constexpr bool eachOnce() {
    uint32_t seen = 0;
    for (const uint8_t l : kLightOf) seen |= 1u << l;
    return seen == ~0u;
}
static_assert(eachOnce(), "no two finds share a light");

void drawShore(Canvas& cv, const ShoreScene& s) {
    constexpr uint32_t kPicked = 0x8fd0c0;
    const float t = (float)(s.ms % 628319u) * 0.001f;
    quiet(cv, t);
    stand(cv, s.cast, kShore.boathouse, 0);
    for (int i = 0; i < kShoreLights; ++i) {
        const ShoreLight& l = kLights[kLightOf[i]];
        const bool found = s.found >> i & 1;
        if (found) light(cv, l, s.fresh[i], t, (float)kLightOf[i]);
        if (i != s.picked) continue;
        glow(cv, (float)l.x + 0.5f * (float)(l.w - 1), (float)l.y + 0.5f * (float)(l.h - 1), 7.0f,
             0.3f + 0.1f * sinf(t * 2.0f), kPicked);
        for (const int edge : {-2, 1}) {
            box(cv, (float)l.x - 1.0f, (float)(l.y + (edge < 0 ? edge : l.h + edge)), (float)l.w + 2.0f, 1.0f, kPicked);
            box(cv, (float)(l.x + (edge < 0 ? edge : l.w + edge)), (float)l.y - 1.0f, 1.0f, (float)l.h + 2.0f, kPicked);
        }
    }
    stand(cv, s.cast, kShore.you, 0);
    stand(cv, s.cast, kShore.drum, 0);
    stand(cv, s.cast, kShore.fern, 0);
}

namespace {
// tools/art/porch.py's windows, and where they go
constexpr Stand kThem{104, 107, {4, 4, 44, 42}}, kArm{96, 107, {4, 50, 24, 42}}, kBox{134, 137, {190, 8, 14, 9}},
    kMilo{162, 117, {4, 140, 24, 27}}, kTiny{190, 117, {108, 140, 24, 27}};
constexpr Stand kPanes{287, 65, {287, 4, 22, 46}}, kThrown{196, 144, {196, 144, 116, 36}};
// up, then from side to side
constexpr int kArmStep = 24, kArmRow = 44, kArmsARow = 13, kRaises = 8, kSwings = 17, kCatStep = 26, kTurned = 1;
constexpr Pane kYouTwo[] = {{148, 88, 1, 1}, {152, 88, 1, 1}};
constexpr struct {
    int16_t x, y;
    Lit kind;
} kAcross[] = {{136, 87, Lit::Lamp},   {131, 87, Lit::Lamp},   {122, 87, Lit::Lamp},   {117, 88, Lit::Lamp},
               {112, 87, Lit::Lamp},   {107, 88, Lit::Lamp},   {100, 88, Lit::Lamp},   {127, 74, Lit::Window},
               {76, 84, Lit::Window},  {78, 84, Lit::Window},  {84, 82, Lit::Window},  {91, 75, Lit::Window},
               {91, 80, Lit::Window},  {98, 85, Lit::Window},  {105, 86, Lit::Window}, {86, 82, Lit::Window},
               {66, 78, Lit::Fire},    {55, 80, Lit::Firefly}, {70, 81, Lit::Firefly}, {49, 76, Lit::Firefly},
               {39, 78, Lit::Firefly}, {30, 76, Lit::Firefly}, {45, 82, Lit::Firefly}, {54, 73, Lit::Firefly},
               {21, 58, Lit::Window},  {23, 58, Lit::Window},  {25, 58, Lit::Window},  {112, 30, Lit::Star},
               {72, 40, Lit::Star},    {84, 24, Lit::Star},    {230, 22, Lit::Star},   {12, 40, Lit::Star}};
static_assert(sizeof(kAcross) / sizeof(kAcross[0]) == kShoreLights, "every light of the shore, from here too");
void lay(Canvas& cv, const Backdrop* cast, const Stand& s, uint32_t c, uint32_t lit, float a) {
    if (cast)
        cv.figure(s.x * P, s.y * P, s.at.w, s.at.h, *cast, s.at.x, s.at.y, c, lit, 0, nearest(255.0f * clamp1(a)));
}
}   // namespace

void drawPorch(Canvas& cv, const PorchScene& s) {
    constexpr float kUpMs = 400.0f, kSwingMs = 1200.0f, kWaveMs = 3.0f * kSwingMs, kPi = 3.14159265f;
    const float t = (float)(s.ms % 628319u) * 0.001f;
    int i = 0;
    for (const auto& l : kAcross) {
        ++i;
        static constexpr uint32_t kIts[] = {0xffdc90, 0xffcc70, 0xff9440, 0xd8f088, 0xffffff};
        const bool lamp = l.kind == Lit::Lamp, fire = l.kind == Lit::Fire;
        const float turn = sinf(t * 1.2f + (float)i * 1.9f);
        if (lamp || fire) glow(cv, l.x, l.y, 3.2f, 0.45f);
        box(cv, l.x, l.y, fire ? 2.0f : 1.0f, fire ? 2.0f : 1.0f, kIts[(int)l.kind],
            l.kind == Lit::Firefly ? 0.65f + 0.35f * turn : 1.0f);
        if (l.kind == Lit::Star) {
            const float a = 0.5f + 0.3f * turn;
            box(cv, l.x - 1, l.y, 3, 1, 0xb4c0e0, a);
            box(cv, l.x, l.y - 1, 1, 3, 0xb4c0e0, a);
        } else if (l.y > 81 && turn > -0.4f) box(cv, l.x, kShore.horizon + 2 + i % 3, 1, 1, kRoad, 0.6f);
    }
    const float you = scenes::struckFor((float)s.yoursMs * 0.7f), on = 0.32f + 0.68f * you;
    road(cv, on, t);
    for (int y = kShore.horizon + 3; y < kShore.boards; ++y)
        if (const float g = sinf((float)y * 2.4f - t * 1.7f) - 0.4f; g > 0.0f)
            box(cv, (float)kShore.far.x - 1.0f - (float)(y - kShore.horizon) * 0.03f, (float)y,
                3.0f + (float)(y - kShore.horizon) * 0.06f, 1.0f, 0xffe8b0, g * 0.55f);
    glow(cv, kShore.far.x, kShore.far.y, 13.0f + 7.0f * on, 0.3f + 0.35f * you);
    box(cv, kShore.far.x, kShore.far.y, 1, 4, 0x141a40);
    box(cv, kShore.farPane.x, kShore.farPane.y, 3, 3, kFlame);
    for (const Pane& p : kYouTwo) box(cv, p.x, p.y, p.w, p.h, &p == kYouTwo ? 0xffc850 : 0xd85c28);
    const float w = (float)s.waveMs, left = kWaveMs + 2.0f * kUpMs - w, up = clamp1((w < left ? w : left) / kUpMs);
    const int raise = nearest(up * (float)kRaises),
              side = nearest((float)(kSwings - 1) * (0.5f - 0.5f * cosf(clamp1((w - kUpMs) / kWaveMs) * 6.0f * kPi)));
    const int arm = raise < kRaises ? raise : kRaises + side;
    const float them = scenes::struckFor((float)s.theirsMs * 0.7f), warm = them > 0.5f * up ? them : 0.5f * up;
    lay(cv, s.cast, kPanes, 0xffd890, 0xffd890, warm);
    lay(cv, s.cast, kThrown, 0xffb868, 0xffc880, 0.16f + 0.3f * warm);
    Stand a = kArm;
    a.at.y = (int16_t)(a.at.y + arm / kArmsARow * kArmRow);
    stand(cv, s.cast, a, arm % kArmsARow * kArmStep);
    stand(cv, s.cast, kThem,
          (s.theirsMs < 130       ? Struck
               : s.theirsMs < 230 ? Lifted
               : s.theirsMs < 330 ? Lifting
                                  : Resting) *
              kYouStep);
    stand(cv, s.cast, kBox, s.theirsMs < 130 ? kDrumStep : 0);
    const auto curls = [t](float often, float at) {
        const float u = sinf(t * often + at) - 0.9f;
        return u <= 0.0f ? 0 : u < 0.06f ? 1 : 2;
    };
    const bool looks = s.yoursMs > 250 && s.yoursMs < 1850;
    const int milo = curls(0.9f, 0.0f), tiny = curls(0.75f, 2.4f);
    stand(cv, s.cast, kMilo, (looks ? kTurned : milo ? kTurned + milo : 0) * kCatStep);
    stand(cv, s.cast, kTiny, tiny * kCatStep);
    say(cv, "THAT LIGHT IS YOU", s.words);
}

namespace {
constexpr uint32_t kSailMs = 9000;
constexpr Spot kMoored[] = {{159, 92},  {150, 97}, {146, 93},  {134, 92}, {145, 103}, {132, 104}, {156, 104},
                            {171, 94},  {125, 99}, {162, 97},  {140, 98}, {181, 105}, {174, 97},  {168, 104},
                            {109, 93},  {113, 97}, {194, 103}, {121, 94}, {109, 103}, {99, 94},   {87, 94},
                            {120, 104}, {182, 94}, {101, 98},  {95, 103}, {186, 97},  {90, 98},   {79, 97},
                            {71, 105},  {60, 104}, {85, 105},  {75, 93},  {63, 93},   {65, 97}};
static_assert(sizeof(kMoored) / sizeof(kMoored[0]) == app::kThankCount, "a place for each boat");

void boat(Canvas& cv, uint32_t ageMs, const Spot& to, float t, float i) {
    constexpr uint32_t kPaper = 0xf4e8d0, kFold = 0xb0a0b4, kKeel = 0x7c7498;
    constexpr float kFromX = 155.0f, kFromRows = 51.0f, kEase = 3.2f;
    const float u = ageMs < kSailMs ? (float)ageMs / (float)kSailMs : 1.0f, e = expf(-kEase),
                left = (expf(-kEase * u) - e) / (1.0f - e);
    const float end = (float)(to.y - kShore.horizon), d = end + (kFromRows - end) * left,
                up = clamp1((float)ageMs / 350.0f);
    const float x = (float)to.x + 0.5f + (kFromX - (float)to.x) * left + sinf(t * 0.7f + i * 2.0f) * d * 0.02f,
                y = (float)kShore.horizon + d + sinf(t * 1.6f + i * 1.7f) * d * 0.012f;
    const float w = 1.6f + d * 0.27f, hull = w * 0.27f, sail = w * 0.44f;
    glow(cv, x - 0.5f, y - hull - 0.5f, 1.5f + w * 0.75f, (0.5f + 0.06f * sinf(t * 5.0f + i * 2.0f)) * up);
    for (int k = 1; k <= 3; ++k) {
        const float at = w * (0.62f - 0.14f * (float)k);
        box(cv, x - at + sinf(t * 1.3f + i + (float)k * 2.0f) * w * 0.06f, y + (0.12f * (float)k + 0.05f) * w,
            2.0f * at, 1.0f, kRoad, 0.34f * up / (float)k);
    }
    if (w < 5.0f) {
        box(cv, x - 0.5f * w, y - 1.0f, w, 1.0f, kPaper, up);
        box(cv, x - 0.5f, y - 2.0f, 1.0f, 1.0f, kFlame, up);
        return;
    }
    const int hullRows = nearest(hull * (float)P), sailRows = nearest(sail * (float)P), px = nearest(x * (float)P),
              foot = nearest(y * (float)P), a = nearest(255.0f * up);
    for (int r = 0; r < sailRows; r += P) {
        const int half = nearest(0.27f * w * (float)P * ((float)(r + P) / (float)sailRows)),
                  rows = sailRows - r < P ? sailRows - r : P;
        cv.fill(px - half, foot - hullRows - sailRows + r, half, rows, kPaper, a);
        cv.fill(px, foot - hullRows - sailRows + r, half, rows, kFold, a);
    }
    for (int r = 0; r < hullRows; r += P) {
        const int half = nearest(w * (float)P * (0.5f - 0.2f * (float)r / (float)hullRows)),
                  rows = hullRows - r < P ? hullRows - r : P;
        cv.fill(px - half, foot - hullRows + r, 2 * half, rows, r + P < hullRows ? kPaper : kKeel, a);
    }
}

void thanksTitle(Canvas& cv, float a01) {
    constexpr int kPad = 18, kCentre = kWidth / 2, kScale = 2;
    const char* const what = app::kThanksTitle.what;
    const int a = nearest(255.0f * clamp1(a01)), w = Canvas::measure(fonts::kMono400_16, what) + 2 * kPad;
    splash::drawWord(cv, (kWidth / art::kPx - splash::kWord.cols * kScale) / 2, 19, kScale);
    cv.fill(kCentre - w / 2, 139, w, 26, 0x141a40, a * 200 / 255, 10);
    cv.text(fonts::kMono400_16, kCentre, 141, what, 0xd8d4e8, Align::Center, 0, 0, a);
}

constexpr uint32_t kPartColour[] = {0xfff4dc, 0xffcf8a, 0xa8e6dc, 0xfff4dc};   // app::ThankPart

// Rises into its place a little too far, and drifts on up as it goes.
void bubble(Canvas& cv, const ThanksScene::Bubble& b, int place) {
    constexpr int kLs = 15, kPad = 16, kTall = 52;
    constexpr Spot kAt[] = {{256, 64}, {704, 64}, {480, 122}, {264, 180}, {696, 180}, {480, 96}};
    static_assert(sizeof(kAt) / sizeof(kAt[0]) == app::kThankPlaces, "a place for each bubble");
    const bool last = place == app::kThanksAtOnce;
    const float in = clamp1((float)b.ageMs / 380.0f), stays = last ? 1.0f : clamp1((float)b.leftMs / 600.0f);
    if (stays <= 0.0f) return;
    const float u = in - 1.0f, over = 1.0f + u * u * (2.7f * u + 1.7f);
    const int a = nearest(255.0f * clamp1(in * 2.0f) * stays);
    const int x = kAt[place].x + (last ? 0 : (b.who * 7 % 5 - 2) * 8),
              y = kAt[place].y + nearest(16.0f * (1.0f - over) - 8.0f * (1.0f - stays));
    const app::Thank& k = app::kThanks[b.who];
    const int name = Canvas::measure(fonts::kDisplay700_22, k.name, kLs),
              what = Canvas::measure(fonts::kMono400_16, k.what), w = (name > what ? name : what) + 2 * kPad;
    cv.fill(x - w / 2, y, w, kTall, 0x141a40, a * 200 / 255, 14);
    cv.text(fonts::kDisplay700_22, x, y + 4, k.name, kPartColour[(int)k.part], Align::Center, kLs, 0, a);
    cv.text(fonts::kMono400_16, x, y + 28, k.what, 0xd8d4e8, Align::Center, 0, 0, a);
}
}   // namespace

void drawThanks(Canvas& cv, const ThanksScene& s) {
    const float t = (float)(s.ms % 628319u) * 0.001f;
    quiet(cv, t);
    stand(cv, s.cast, kShore.boathouse, 0);
    uint32_t went = ThanksScene::kAshore;   // since the last one
    bool all = true;
    for (const uint32_t ms : s.boatMs) {
        all &= ms != ThanksScene::kAshore;
        if (ms < went) went = ms;
    }
    if (all && went > kSailMs) {
        const float on = clamp1((float)(went - kSailMs) / 900.0f);
        glow(cv, kShore.far.x, kShore.far.y, 13.0f, 0.5f * on);
        pane(cv, kShore.farPane, on);
        road(cv, 0.6f * on, t);
    }
    lantern(cv, 0.0f, 0.42f);
    for (int i = 0; i < app::kThankCount; ++i)
        if (s.boatMs[i] != ThanksScene::kAshore) boat(cv, s.boatMs[i], kMoored[i], t, (float)i);
    stand(cv, s.cast, kShore.you, (went > 250 && went < 2600 ? Looking : Resting) * kYouStep);
    stand(cv, s.cast, kShore.drum, 0);
    const float wag = went < 2600 ? (1.0f - (float)went / 2600.0f) * (0.5f - 0.5f * cosf((float)went * 0.0132f)) : 0.0f;
    stand(cv, s.cast, kShore.fern, nearest((float)(kFernWags - 1) * wag) * kFernStep);
    if (s.who < 0) {
        thanksTitle(cv, (float)s.whoMs / 400.0f);
        return;
    }
    const int part = (int)app::kThanks[s.who].part;
    cv.text(fonts::kDisplay600_16, kWidth / 2, 28, app::kThankParts[part], kPartColour[part], Align::Center, 24, 0,
            nearest(255.0f * clamp1((float)s.partMs / 400.0f)));
    for (int i = 0; i < app::kThankPlaces; ++i)
        if (s.bubbles[i].who >= 0) bubble(cv, s.bubbles[i], i);
}

void drawFarLamp(Canvas& cv, const Backdrop* scene, int lit) {
    // before: the two strips of it on the ice
    static constexpr struct {
        core::UnitId place;
        Pane window, before[2];
        float halo;
    } kLamps[] = {
        {core::unit::Fireflies, {148, 77, 2, 1}, {}, 2.0f},
        {core::unit::Prism, {276, 127, 4, 4}, {{275, 136, 6, 1}, {276, 139, 4, 1}}, 7.0f},
    };
    constexpr float kNear = 4.0f;   // a smaller halo is a far lamp's: a faint ring
    if (!scene || !lit) return;
    const float a = (float)lit / (float)kLampFull;
    for (const auto& l : kLamps) {
        if (views::backdropOf(l.place) != scene) continue;
        const float x = (float)l.window.x + 0.5f * (float)l.window.w, y = (float)l.window.y + 0.5f * (float)l.window.h;
        if (l.halo < kNear)
            art::disc(cv, nearest(x * (float)P), nearest(y * (float)P), nearest(l.halo * (float)P), kGlow,
                      nearest(72.0f * a));
        else glow(cv, x - 0.5f, y - 0.5f, l.halo, 0.6f * a);
        pane(cv, l.window, a);
        for (const Pane& b : l.before)
            if (b.w) pane(cv, b, 0.7f * a);
    }
}

const Backdrop* evening(const Backdrop* dusk, int step) {
    constexpr int kWarm = 44, kBlue = 23;   // of 256, at the last step
    static Backdrop now;
    if (!dusk || step <= 0) return dusk;
    if (step > kEveningSteps) step = kEveningSteps;
    const uint32_t hash = dusk->hash * 16777619u + (uint32_t)step;
    if (now.hash == hash) return &now;
    now = *dusk;
    now.hash = hash;
    const auto down = [step](int v, int by) {
        return (v * (256 * kEveningSteps - by * step) + 128 * kEveningSteps) / (256 * kEveningSteps);
    };
    for (uint16_t& c : now.pal)
        c = (uint16_t)(down(c >> 11, kWarm) << 11 | down(c >> 5 & 63, kWarm) << 5 | down(c & 31, kBlue));
    return &now;
}

}   // namespace gfx
