#include "gfx/scenes/EffectScenes.h"

// SHORTWAVE's place. All in whole art pixels, as the picture under it.
namespace gfx::scenes {
namespace {

constexpr int kValves = Shortwave::kValves, kNotes = Shortwave::kNotes;
// as painted (tools/art/wireless.py): the set's top, the window, the dial, the knob, and where the listener sits
constexpr int kTop = 104, kWindowX = 265, kPanes = 55, kPost = 17, kWindowY = 32, kSill = 112, kDialX = 112,
              kDialEnd = 212, kDialY = 112, kKnobX = 88, kKnobY = 121, kLowest = 43, kHighest = 71;
constexpr Figure kSits = {1, 1, 50, 77};
constexpr Figure kTail = {19, 102, 14, 14};   // Milo's: lying, halfway, up
constexpr int kSitsX = 35, kSitsY = 72, kEach = 51, kTailX = 275, kTailY = 101, kTailEach = 33, kMiloX = 265,
              kMiloWide = 15, kMiloY = 80;
// the low voices' fat and tall; x and half width in tenths
constexpr struct {
    int16_t x;
    uint8_t tall, half;
} kValve[kValves] = {{920, 56, 100}, {1134, 53, 90}, {1333, 49, 85}, {1522, 45, 80}, {1696, 41, 70}, {1855, 38, 65},
                     {2004, 34, 60}, {2138, 31, 50}, {2262, 28, 50}, {2376, 25, 40}, {2480, 22, 40}};
// VALVES takes them out in this order; the first and the last always stay
constexpr uint8_t kOut[] = {4, 6, 2, 8, 3, 7, 1, 9};
// from dark to white hot: the glass's rim, the glass, its lit edge, the wire
constexpr int kHeats = 5;
constexpr uint32_t kHeat[kHeats][4] = {{0x1c1a30, 0x2c2a48, 0x4c5478, 0x241c34},
                                       {0x4a2030, 0x6c3038, 0xa06850, 0x8a3828},
                                       {0x8c3c30, 0xb4583c, 0xe0a070, 0xe87830},
                                       {0xd07038, 0xf09c50, 0xffd090, 0xffd070},
                                       {0xf4a858, 0xffd488, 0xfff0c0, 0xfffbe0}};
constexpr uint32_t kDial[kHeats] = {0x2a1c28, 0x5c4034, 0x94703c, 0xcca050, 0xf0d078},
                   kDialRim[kHeats] = {0x3a2838, 0x745444, 0xb48c50, 0xecc468, 0xfff0b0};
constexpr uint32_t kInk = 0x1c1020, kSteel = 0x8c90a8, kShade = 0x34344c, kWallLit = 0x5a3040, kDrop = 0x5c4c78,
                   kWood = 0x3a1c28, kCloud = 0x2c2c48, kNight = 0x16142e, kPool = 0x241a36, kPoolIn = 0x3a2440;
constexpr float kTailMs = 360.0f;   // Milo's tail: up while there is a voice, down in a third of it
constexpr float kLiftMs = 260.0f, kQuietest = 0.02f;   // under this a band is hiss, however quiet the voice has been

struct State {
    float top[kValves], in[kValves], note[kNotes], mouth, own, wet, ember, tail;
    uint8_t heat[kValves], waits[kValves];
};
State gState;

void art(Canvas& cv, int x0, int y0, int x1, int y1, uint32_t c) {
    if (x1 > x0 && y1 > y0) cv.fill(x0 * kPx, y0 * kPx, (x1 - x0) * kPx, (y1 - y0) * kPx, c);
}

struct Glass {
    float x, half;
    int y0, foot;
};

// `there`: 0 gone into the wall behind it, 1 whole
void valve(Canvas& cv, const Glass& g, int heat, float there) {
    const uint32_t* const c = kHeat[heat];
    const int part = 64 * nearest(4.0f * there);
    const auto of = [&](uint32_t col) { return part < 256 ? mix(col, kPoolIn, part) : col; };
    const uint32_t rim = of(c[0]), glass = of(c[1]), lit = of(c[2]), wire = of(c[3]);
    const int body = nearest(g.half + 0.49f);   // rows of its round top
    const auto from = [&](float half) { return (int)ceilf(g.x - half); };
    const auto to = [&](float half) { return (int)floorf(g.x + half) + 1; };
    for (int i = 0; i <= body; ++i) {   // the last is all the rest of it
        const float in = g.half - (float)i, half = i < body ? sqrtf(g.half * g.half - in * in) : g.half;
        const int y0 = g.y0 + i, y1 = i < body ? y0 + 1 : g.foot - 4;
        art(cv, from(half) + 1, y0, to(half), y1, rim);
        art(cv, from(half), y0, from(half) + 1, y1, lit);
        if (i >= 3) art(cv, from(half - 2.0f), y0, to(half - 2.0f), i < body ? y1 : y1 - 2, glass);
    }
    const int t = nearest((float)g.y0 + g.half + 1.0f), left = nearest(g.x - 0.55f * g.half),
              right = nearest(g.x + 0.55f * g.half), thin = g.half < 6.0f ? 1 : 2, mid = nearest(g.x);
    art(cv, left, t, right + 1, t + 2, lit);
    art(cv, left, t + 2, left + 1, g.foot - 6, rim);
    art(cv, right, t + 2, right + 1, g.foot - 6, rim);
    art(cv, mid - thin, t + 4, mid + thin + 1, g.foot - 6, heat == kHeats - 1 ? 0xffffff : wire);
    art(cv, nearest(g.x - g.half + 1.0f), g.foot - 4, nearest(g.x + g.half), g.foot, of(kInk));
    art(cv, nearest(g.x - g.half + 1.0f), g.foot - 4, nearest(g.x + g.half), g.foot - 3, of(kSteel));
    const int shine = nearest(g.x - g.half + 2.0f);
    art(cv, shine, nearest((float)g.y0 + g.half - 2.0f), shine + 1, nearest((float)g.y0 + g.half + 3.0f),
        heat > 2 ? 0xfff0d8 : lit);
}

// A valve lights whole, so a hit on all of them would flash: a picture changes the ones furthest from their sound, as
// many as kMost art pixels hold, and the rest are next.
void light(const int* to, bool opened) {
    constexpr float kMost = 1900.0f;
    State& s = gState;
    float left = kMost;
    for (bool first = true;; first = false) {
        int best = -1, far = 0;
        for (int k = 0; k < kValves; ++k) {
            const int off = to[k] > s.heat[k] ? to[k] - s.heat[k] : s.heat[k] - to[k];
            if (off && off + s.waits[k] > far) far = off + s.waits[k], best = k;
        }
        if (best < 0) return;
        left -= 0.2f * (float)(kValve[best].half * kValve[best].tall) *
            (to[best] == kHeats - 1 || s.heat[best] == kHeats - 1 ? 1.4f : 1.0f);
        if (!opened && !first && left < 0.0f) break;
        s.heat[best] = (uint8_t)to[best];
        s.waits[best] = 0;
    }
    for (int k = 0; k < kValves; ++k)
        if (to[k] != s.heat[k] && s.waits[k] < kHeats) ++s.waits[k];
}

// The set's light on the wall and the desk is painted as at full WET (tools/art/wireless.py); it goes in two steps.
void darken(Canvas& cv, float wet) {
    constexpr float kX = 142.5f, kY = 86.5f, kHalf = 98.0f, kTall = 54.0f, kOuter = 1.21f;
    constexpr int kWallEnd = 132, kSetTop = 104, kFrame = 258;
    const auto pool = [&](float wide, uint32_t c) {
        for (int y = nearest(kY - kTall * wide); y < kWallEnd; ++y) {
            const float off = ((float)y + 0.5f - kY) / (kTall * wide),
                        half = kHalf * wide * sqrtf(unit(1.0f - off * off));
            const int x0 = nearest(kX - half), x1 = nearest(kX + half) < kFrame ? nearest(kX + half) : kFrame;
            const int left = y < kSetTop + 4 ? 74 : 72,
                      right = y < kSetTop + 4 ? 252 : 254;   // the set stands before it
            if (y < kSetTop) {
                art(cv, x0, y, x1, y + 1, c);
                continue;
            }
            art(cv, x0, y, x1 < left ? x1 : left, y + 1, c);
            art(cv, x0 > right ? x0 : right, y, x1, y + 1, c);
        }
    };
    if (wet > 0.5f) return;
    if (wet < 0.12f) {
        pool(kOuter, kNight);
        for (int y = 135; y < 147; ++y) {
            const float off = (float)(y - kWallEnd) / 14.0f, half = 111.0f * sqrtf(unit(1.0f - off * off));
            art(cv, nearest(160.0f - half), y, kFrame, y + 1, kWood);
        }
    }
    pool(1.04f, kPool);
}

void rain(Canvas& cv, float much, uint32_t ms) {
    constexpr int kMost = 56, kFalls = 84, kRuns = 6;
    const float s = (float)(ms % 3600000u) * 0.001f;
    const int tall = kSill - kWindowY;
    // Milo is painted before it
    const auto ends = [&](int x) { return x >= kMiloX && x < kMiloX + kMiloWide ? kMiloY - kWindowY : tall; };
    // it falls out of a cloud, which stays over the mast
    constexpr struct {
        uint8_t x, w, hangs;
    } kCloudIs[] = {{0, 8, 17}, {8, 9, 21}, {20, 9, 19}, {29, 8, 15}, {37, 9, 20}, {46, 9, 16}};
    for (const auto& c : kCloudIs)
        cv.fill((kWindowX + c.x) * kPx, kWindowY * kPx, c.w * kPx, nearest(much * (float)(c.hangs * kPx)), kCloud);
    for (int i = 0; i < nearest(much * (float)kMost); ++i) {
        const int x = (i * 37 + i * i * 5) % (kPanes - 1), y = (i * 47 + (int)(s * (float)(70 + i * 31 % 50))) % kFalls,
                  long_ = 4 + i % 3 + (int)(4.0f * much);
        const int end = ends(kWindowX + x);
        if (y >= end || (x >= kPost && x < kPost + 3)) continue;
        art(cv, kWindowX + x, kWindowY + y, kWindowX + x + 1, kWindowY + (y + long_ < end ? y + long_ : end),
            i % 3 ? kDrop : kSteel);
    }
    const int runs = (int)((much - 0.5f) * 14.0f);   // down the glass
    for (int i = 0; i < runs && i < kRuns; ++i) {
        const int x = kWindowX + (i * 23 + 7) % (kPanes - 3),
                  y = kWindowY + (i * 41 + (int)(s * (float)(9 + i % 5 * 3))) % (tall - 4);
        if (y + 3 > kWindowY + ends(x)) continue;
        art(cv, x, y - 7 > kWindowY ? y - 7 : kWindowY, x + 1, y, kShade);
        art(cv, x, y, x + 1, y + 3, kSteel);
    }
}

}   // namespace

void wireless(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Shortwave& to,
              const Moves& moves) {
    State& s = gState;
    const float way = opened ? 1.0f : 1.0f - powf(0.62f, dtMs * 0.03f);
    const auto glide = [&](float& v, float now) { v += (now - v) * way; };
    glide(s.mouth, to.mouth);
    glide(s.wet, to.wet);
    glide(s.ember, to.ember);
    glide(s.own, to.own ? 1.0f : 0.0f);
    bool in[kValves];
    for (bool& b : in) b = true;
    for (int i = 0; i < kValves - to.in; ++i) in[kOut[i]] = false;

    // beside the loudest of the last seconds, so a quiet voice shows too; VALVES: neighbours light together
    float all = 0.0f, group[kValves] = {}, mid[kValves] = {};
    int many[kValves] = {};
    for (int k = 0; k < kValves; ++k) {
        s.top[k] = fmaxf(opened ? 0.0f : s.top[k] * expf(-dtMs * (1.0f / 6000.0f)), to.shown ? 0.0f : to.loud[k]);
        all = fmaxf(all, s.top[k]);
    }
    for (int k = 0; k < kValves; ++k) {
        const int g = k * to.in / kValves;
        group[g] +=
            to.shown ? to.loud[k] : powf(unit(to.loud[k] / fmaxf(s.top[k], fmaxf(0.3f * all, kQuietest))), 0.7f);
        mid[g] += (float)k;
        ++many[g];
    }
    int now[kValves];
    for (int k = 0; k < kValves; ++k) {
        int g = 0;
        for (int i = 1; i < to.in; ++i)
            if (fabsf(mid[i] / (float)many[i] - (float)k) < fabsf(mid[g] / (float)many[g] - (float)k)) g = i;
        const float hot = group[g] / (float)many[g] * 4.999f;
        const int h =
            !s.heat[k] && hot < 1.3f ? 0 : (int)hot;   // a dark one doesn't blink at a sound that only touches it
        now[k] = h < 0 ? 0 : h < kHeats ? h : kHeats - 1;
        s.in[k] = opened ? (float)in[k] : unit(s.in[k] + (in[k] ? dtMs : -dtMs) * (1.0f / kLiftMs));
    }

    light(now, opened);
    const uint8_t* const heat = s.heat;

    darken(cv, s.wet);
    Glass glass[kValves];
    for (int k = 0; k < kValves; ++k) {
        const int up = nearest(12.0f * (1.0f - soft(s.in[k])));
        const float tall = (float)kValve[k].tall * (1.0f - 0.10f * s.mouth);
        glass[k] = {(float)kValve[k].x * 0.1f, (float)kValve[k].half * 0.1f * (1.0f - 0.05f * s.mouth),
                    kTop - up - nearest(tall), kTop - up};
        if (in[k] && !up && heat[k] == kHeats - 1)   // the wall behind it
            for (int y = 0, half = nearest(0.5f * tall + 8.0f); y < 2 * half; y += 2) {
                const float off = ((float)(y - half) + 1.0f) / (float)half,
                            wide = (glass[k].half + 8.0f) * sqrtf(unit(1.0f - off * off));
                const int at = kTop - nearest(0.5f * tall) - half + y;
                art(cv, nearest(glass[k].x - wide), at, nearest(glass[k].x + wide) + 1, at + 2 < kTop ? at + 2 : kTop,
                    kWallLit);
            }
    }
    for (int k = 0; k < kValves; ++k) {
        const Glass& g = glass[k];
        const int x = nearest(g.x), x0 = nearest(g.x - g.half + 1.0f), x1 = nearest(g.x + g.half);
        if (g.foot < kTop || s.in[k] <= 0.0f) {   // its socket
            art(cv, x0, kTop - 4, x1, kTop, kInk);
            art(cv, x0, kTop - 4, x1, kTop - 3, kSteel);
            for (int side = -2; side <= 2 && s.in[k] <= 0.0f; side += 4)
                art(cv, x + side, kTop - 6, x + side + 1, kTop - 4, kSteel);
        }
        if (s.in[k] <= 0.0f) continue;
        valve(cv, g, in[k] ? heat[k] : 0, unit(2.5f * s.in[k]));
        if (g.foot == kTop) {   // its heater, whenever it is in its socket, and the embers over it
            const int thin = g.half < 6.0f ? 1 : 3, dark = heat[k] < 2,
                      high = nearest(s.ember * (0.70f * (float)(g.foot - g.y0) - 11.0f));
            art(cv, x - thin, kTop - 9 - high, x + thin + 1, kTop - 9 - high / 2, dark ? 0x5a2434 : 0xe87830);
            art(cv, x - thin, kTop - 9 - high / 2, x + thin + 1, kTop - 7, dark ? 0x8a3828 : 0xc85028);
            art(cv, x - thin, kTop - 7, x + thin + 1, kTop - 6, 0xe87830);
        }
    }
    rain(cv, unit(to.rain), moves.runMs);
    art(cv, 295, 52, 298, 55, 0xe85040);   // the mast's lamp

    const float lit = unit(s.wet) * (float)(kHeats - 1);
    const int lamp = lit < (float)(kHeats - 2) ? (int)lit : kHeats - 2, part = 8 * nearest(31.0f * (lit - (float)lamp));
    const auto by = [&](const uint32_t* c) { return mix(c[lamp + 1], c[lamp], part); };
    art(cv, kDialX - 2, kDialY, kDialEnd + 2, kDialY + 16, kWood);
    art(cv, kDialX, kDialY + 4, kDialEnd, kDialY + 14, by(kDial));
    art(cv, kDialX, kDialY + 2, kDialEnd, kDialY + 4, by(kDialRim));
    for (int i = 0; i < 25; ++i)
        art(cv, kDialX + 3 + i * 4, kDialY + 2, kDialX + 4 + i * 4, kDialY + (i % 6 ? 4 : 7),
            lit > 1.5f ? 0x5c3828 : 0x745444);
    for (int k = 0; k < kNotes; ++k) {
        float n = to.note[k];
        while (n < (float)kLowest) n += 12.0f;
        while (n > (float)kHighest) n -= 12.0f;
        glide(s.note[k], n);
        const int x = nearest((float)(kDialX + 3) + (s.note[k] - (float)kLowest) * 3.35f);
        const bool own = s.own >= 0.5f;
        art(cv, x - 1, kDialY + 1, x + 2, kDialY + 15, own ? kInk : 0xc83830);
        art(cv, own ? x : x - 1, kDialY + 1, own ? x + 1 : x, kDialY + 15, own ? lane : 0xff8068);
    }

    const auto disc = [&](float x, float y, float r, uint32_t c) {
        for (int j = (int)ceilf(y - r); (float)j <= y + r; ++j) {
            const float off = (float)j - y, half = sqrtf(r * r - off * off);
            art(cv, (int)ceilf(x - half), j, (int)floorf(x + half) + 1, j + 1, c);
        }
    };
    disc((float)kKnobX, (float)kKnobY, 8.4f, kInk);
    disc((float)kKnobX - 0.3f, (float)kKnobY - 0.3f, 7.4f, kShade);
    disc((float)kKnobX - 0.8f, (float)kKnobY - 0.8f, 5.6f, kSteel);
    const float turn = 0.62f * s.mouth;
    for (int r = 3; r <= 6; ++r) {
        const int x = nearest((float)kKnobX - 0.6f + (float)r * sinf(turn)),
                  y = nearest((float)kKnobY - 0.6f - (float)r * cosf(turn));
        art(cv, x, y, x + 1, y + 1, 0xfffbe0);
    }
    if (!cast) return;
    bool voice = false;
    for (int k = 0; k < kValves; ++k) voice |= now[k] > 1;
    s.tail = opened ? (float)voice : unit(s.tail + (voice ? dtMs : -3.0f * dtMs) * (1.0f / kTailMs));
    cv.figure(kTailX * kPx, kTailY * kPx, kTail.w, kTail.h, *cast, kTail.x + nearest(2.0f * s.tail) * kTailEach,
              kTail.y, 0, 0);
    const int nods = moves.quick.ms < 170 ? 3 : 0, wrist = s.mouth > 0.5f ? 0 : s.mouth < -0.5f ? 2 : 1;
    cv.figure(kSitsX * kPx, kSitsY * kPx, kSits.w, kSits.h, *cast, kSits.x + (nods + wrist) * kEach, kSits.y, 0, 0);
}

}   // namespace gfx::scenes
