// COLOUR, on every lane: what the lane's tone and its place are, as they sound. The surface is the tone, low to high, as the stage plays it
// (engines/Colour.h), and it lives while the lane does: it swells while a note sounds, and every hit rolls through it from the low end to the high.
// Where FILTER lets nothing through it lies still. LEVEL lifts or sinks it, RESO heaps it up, ENV throws it over and ENV DECAY lets it come back,
// DRIVE sets it alight, BITS cuts it into terraces and RATE into blocks, DRIFT frays it into strands, and DUCK pushes it under when its source strikes.
// The light on the floor is the lane in the room: PAN moves it, DELAY throws its repeats out to both sides, each lit when it is heard, and REVERB
// spreads rings from it.
#include "gfx/WaveScratch.h"
#include "gfx/pages/ColourPicture.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/Shapes.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
using scenes::nearest;

constexpr int kStep = scenes::kPx, kCols = kWidth / kStep;
constexpr int kFlat = kMainTop + 116, kHigh = kMainTop + 34, kLow = kMainTop + kMainH + 6, kFloorY = 402;
constexpr float kPerDb = 4.0f, kMid = 480.0f, kDeepest = 170.0f;   // (what DUCK takes away, as a part of the gain)

float part(const int16_t* v, int i) { return (float)v[i] * 0.001f; }
// A stair whose edges are as hard as `hard` (0..1): 0 leaves the slope as it is.
float stair(float at, float tall, float hard) {
    const float n = at / tall, k = floorf(n), edge = 0.5f + (n - k - 0.5f) * (1.0f + 11.0f * hard);   // the edge is half way between two floors
    return tall * (k + (edge < 0.0f ? 0.0f : edge > 1.0f ? 1.0f : edge));
}

// What a sound is put through on its way, each 0..1, as the surface shows it.
struct Wear {
    float drive = 0.0f, bits = 0.0f, rate = 0.0f;
    float compand = 0.0f, seam = 0.0f, wow = 0.0f, clip = 0.0f, mix = 1.0f;   // the sampler's GRIT
};

struct Surface {
    const Moves& m;
    float lift, swell;   // over the flat line, and how high its waves go, in pixels
    Wear w;
    float raw(const FilterShape& s, float at, float oct, float off, float own) const {
        constexpr float kHitPace = 0.95f, kHitWide = 84.0f, kHitTall = 40.0f;   // px a ms, px, px: a hit is through in about a second
        const float u = at / (float)kWidth, slow = 2.0f * scenes::kPi * (float)(m.runMs % 2400u) / 2400.0f, quick = 2.0f * scenes::kPi * (float)(m.runMs % 1400u) / 1400.0f;
        const float db = s.db(hzAt(u), oct), passes = db >= 0.0f ? 1.0f : db < -30.0f ? 0.0f : 1.0f + db / 30.0f;
        float up = off + swell * (0.62f * sinf(18.0f * u - slow + own) + 0.38f * sinf(41.0f * u - quick - 1.7f * own) + 0.5f * w.drive * sinf(83.0f * u - 2.0f * slow + own));   // (the last: the harmonics DRIVE adds)
        for (const uint32_t ago : m.past) {
            const float d = (at + kHitWide * 1.6f - (float)ago * kHitPace) / kHitWide;
            if (d > -2.6f && d < 2.6f) up += kHitTall * expf(-d * d - (float)ago * 0.0011f);
        }
        return kPerDb * db + passes * up;
    }
    float worn(float h) const {
        constexpr float kLoudest = 60.0f;
        if (w.clip > 0.0f) {
            const float most = 40.0f - 26.0f * w.clip, up = h * (1.0f + 2.0f * w.clip);
            h = up > most ? most : up < -most ? -most : up;
        }
        if (w.bits <= 0.0f) return h;
        const float mu = 60.0f * w.compand, all = log1pf(mu), size = fabsf(h);
        if (mu > 0.0f) h *= kLoudest * log1pf(mu * size / kLoudest) / (all * (size > 0.01f ? size : 0.01f));   // COMPAND: more floors for what is quiet
        h = stair(h * (1.0f + 0.8f * w.bits), 5.0f + 33.0f * w.bits, w.bits < 0.2f ? 5.0f * w.bits : 1.0f);
        if (mu > 0.0f) h = (h < 0.0f ? -kLoudest : kLoudest) * (expf(fabsf(h) * all / kLoudest) - 1.0f) / mu;
        return h;
    }
    // `s` at `oct` octaves from its cutoff, as heights in gColumns.a, a value a screen column. `off`: how far this strand stands from the surface, `own` its phase.
    void shape(const FilterShape& s, float oct, float off = 0.0f, float own = 0.0f) const {
        const float blocks = w.rate > 0.0f ? 3.0f + 69.0f * w.rate : 0.0f, sway = 0.6f * swell * w.wow * scenes::swaying(m.runMs, 3400, 1.0f);
        int16_t* const ys = gColumns.a;
        float last = 0.0f, block = -1e6f, held = 0.0f;
        for (int i = 0; i <= kCols; ++i) {
            const float x = (float)(i * kStep), b = blocks > 0.0f ? floorf((x - kMid) / blocks + 0.5f) : (float)i;
            if (b != block) {
                block = b;
                float at = blocks > 0.0f ? kMid + b * blocks : x;
                at += 8.0f * sway + 70.0f * w.seam * (float)(((int)x / 240 & 1) * 2 - 1);   // LOOP ERR: what meets at a seam does not fit
                held = worn(raw(s, at, oct, off, own));
            }
            const float h = w.mix < 1.0f ? held * w.mix + (1.0f - w.mix) * raw(s, x, oct, off, own) : held;
            const int y = clampi(kFlat - nearest(h + lift), kHigh, kLow);
            if (i) for (int k = 0; k < kStep; ++k) ys[(i - 1) * kStep + k] = (int16_t)nearest(blocks > 0.0f ? last : last + ((float)y - last) * (float)k / (float)kStep);
            last = (float)y;
        }
    }
    // The strands the hits stray to with DRIFT, then the surface itself.
    void strand(Canvas& cv, const FilterShape& at, float oct, float stray, uint32_t ink) const {
        shape(at, oct, 34.0f * stray, 1.9f * stray);
        cv.curve(0, gColumns.a, kWidth, kStep, ink);
    }
    void frayed(Canvas& cv, const FilterShape& s, float drift, uint32_t ink) const {
        if (drift > 0.0f) for (int way = -1; way <= 1; way += 2) strand(cv, s, 0.25f * drift * (float)way, drift * (float)way, ink);   // count-ok: the furthest either way
    }
};

// Where ENV has the filter, 0..1 of its reach: a hit takes it up from where the last one had let it come back to.
float thrownNow(const Moves& m, float decayMs) {
    constexpr float kUpMs = 130.0f;   // (a whole slope swings over, and is not just there)
    const float t = (float)m.past[0], up = t < kUpMs ? t / kUpMs : 1.0f, left = scenes::seenFall((float)m.past[1], decayMs);
    return left + (scenes::seenFall(t, decayMs) - left) * up * up * (3.0f - 2.0f * up);
}

// A pool of light on the floor, `wide` across, in rows an art pixel high.
void pool(Canvas& cv, float x, float wide, float tall, uint32_t c, int alpha) {
    const int rows = nearest(tall / (float)(2 * kStep));   // over and under its middle
    if (alpha <= 0) return;
    for (int r = -rows; r <= rows; ++r) {
        const float up = (float)r / ((float)rows + 0.6f);
        const int half = nearest(0.5f * wide * sqrtf(1.0f - up * up));
        if (half > 0) cv.fill(nearest(x) - half, kFloorY + r * kStep, 2 * half, kStep, c, alpha);
    }
}

// Why a knob that was just turned is not heard yet, and what to turn.
void says(Canvas& cv, const char* what) {
    cv.fill(320, 142, 320, 27, 0x0c0e18, 200, 6);
    cv.text(F::kDisplay600_16, 480, 147, what, kCapInk, Align::Center);
}

}  // namespace

void drawColour(Canvas& cv, const UiFrameState& f, const int16_t* v, const ColourRoom& room, uint32_t acc) {
    constexpr float kEnvOct = 5.0f;   // engines/Colour.h's ENV
    constexpr int kAsleep = 11;       // the nearest FILTER gets to its centre with the stage running
    const Moves& m = f.moves;
    const float drive = part(v, col::DRIVE), reach = kEnvOct * part(v, col::ENV), drift = part(v, col::DRIFT), level = (float)v[col::LEVEL] * 0.1f;
    const float loud = level < -48.0f ? 0.0f : 1.0f + (level < 0.0f ? level / 48.0f : level / 24.0f);
    const float sunk = f.duck * part(v, col::DUCK);
    const FilterShape s(v[col::FILTER], v[col::RESO]);
    const uint32_t c = mix(0xff6a30, acc, nearest(170.0f * drive)), hot = mix(kWhite, c, nearest(125.0f + 45.0f * m.heard));
    const Surface live{m, kPerDb * level - kDeepest * sunk, (5.0f + 9.0f * m.heard * loud) * (1.0f + 0.9f * drive), {drive, part(v, col::BITS), part(v, col::RATE)}};
    const float env = f.plays ? thrownNow(m, (float)v[col::ENV_DECAY]) : 1.0f;
    int16_t* const ys = gColumns.a;

    // the room, on the floor behind it
    const float x = 480.0f + 0.4f * (float)v[col::PAN], rings = part(v, col::REVERB), repeats = part(v, col::DELAY);
    const float body = 0.35f + 0.65f * (loud > 1.0f ? 1.0f : loud);
    for (int i = 3; i >= 1 && rings > 0.0f; --i) {   // count-ok: three rings
        const float lit = scenes::ringing(m, 120.0f, 260.0f + 500.0f * rings, 110.0f * (float)i), out = rings * (70.0f + 170.0f * (float)i) * (1.0f + 0.10f * lit);
        pool(cv, x, 110.0f + out, 26.0f + 0.085f * out, acc, 26 + nearest(52.0f * lit));
    }
    float left = repeats;
    for (int i = 1; i <= 4 && left > 0.0f; ++i, left *= 0.35f + 0.5f * repeats) {   // count-ok: as many as are to be told apart
        const float lit = scenes::ringing(m, 150.0f, 190.0f, room.repeatMs * (float)i), size = sqrtf(left) * (1.0f + 0.3f * lit);
        for (int side = -1; side <= 1; side += 2) pool(cv, x + (float)(side * i) * 112.0f, 92.0f * size, 27.0f * size, mix(kWhite, acc, nearest(120.0f * lit)), 80 + nearest(175.0f * lit));
    }
    const float struck = scenes::ringing(m, 70.0f, 200.0f);
    pool(cv, x, 112.0f * body * (1.0f + 0.35f * struck), 33.0f * body * (1.0f + 0.35f * struck), mix(kWhite, acc, nearest(85.0f + 60.0f * struck)), 255);

    // what the hits stray to, where ENV throws the tone, and how deep DUCK pushes it
    live.frayed(cv, s, drift, c);
    if (v[col::DUCK] > 0 && room.deepest > 0.0f) {
        Surface low = live;
        low.lift = kPerDb * level - kDeepest * room.deepest * part(v, col::DUCK);
        low.shape(s, 0.0f);
        for (int i = 6; i < kWidth; i += 16) cv.fill(i, ys[i], 6, kStep, room.ducker);
    }
    const uint32_t waits = mix(kScreenBg, acc, 80);
    if (s.on && reach != 0.0f) live.strand(cv, s, reach, 0.0f, waits);
    const bool wait = !s.on && (v[col::RESO] > 0 || reach != 0.0f);
    if (wait)   // FILTER is open: what waits at both ends of its travel, and comes in with it
        for (int from = -kAsleep; from <= kAsleep; from += 2 * kAsleep) live.strand(cv, FilterShape(from, v[col::RESO]), reach, 0.0f, waits);
    const float thrown = s.on ? reach * env : 0.0f;
    live.shape(s, thrown);
    if (drive > 0.0f) {   // it burns: taller where a hit is
        const float flare = 0.5f + 0.5f * m.heard;
        for (int i = 7, k = 0; i < kWidth; i += 14, ++k) {
            const float lick = 0.62f + 0.38f * sinf((float)(m.runMs % 6283u) * 0.007f + (float)((k * 5) % 7));
            const int tall = nearest(78.0f * drive * lick * flare * (0.6f + 0.4f * (float)((k * 3) % 5) / 4.0f)), top = clampi(ys[i] - tall, kHigh, kLow);
            if (ys[i] > top && ys[i] < kLow) cv.fill(i - 2, top, 5, ys[i] - top, c, 170, 2);
        }
    }
    cv.curve(0, ys, kWidth, 5, hot, kMainTop + kMainH, c, 0x34);
    if (s.on) {   // the edge FILTER holds, riding what it does
        const int at = clampi(nearest((acrossOf(s.hz) + thrown / kOctavesShown) * (float)kWidth), 14, kWidth - 15), r = 9 + nearest(7.0f * struck);
        cv.fill(at - r, ys[at] - r, 2 * r, 2 * r, kWhite, 255, r);
    }
    if (wait && f.active >= 0) says(cv, "TURN FILTER TO HEAR RESO AND ENV");
}

// The sampler's GRIT: the same surface, worn. What went in is the thin line where the two differ.
void drawGrit(Canvas& cv, const UiFrameState& f, const int16_t* pg, bool loops, uint32_t acc) {
    enum { BITS, COMPAND, RATE, DRIFT, LOOP_ERR, WOW, CLIP, MIX };   // app/Params.cpp
    constexpr float kAll = 1.0f / 127.0f;
    const FilterShape open(0, 0);
    const uint32_t c = mix(0xff6a30, acc, pg[CLIP]);
    Surface worn{f.moves, -44.0f, 22.0f + 14.0f * f.moves.heard, {0.0f, (float)(16 - pg[BITS]) / 15.0f, (float)(127 - pg[RATE]) * kAll, (float)pg[COMPAND] * kAll, (float)pg[LOOP_ERR] * kAll, (float)pg[WOW] * kAll, (float)pg[CLIP] * kAll, (float)pg[MIX] * kAll}};
    Surface clean = worn;
    clean.w = {};
    clean.strand(cv, open, 0.0f, 0.0f, mix(kWhite, acc, 60));
    worn.frayed(cv, open, (float)pg[DRIFT] * kAll * worn.w.mix, c);
    worn.shape(open, 0.0f);
    cv.curve(0, gColumns.a, kWidth, 5, mix(kWhite, c, 140), kMainTop + kMainH, c, 0x34);
    if (f.active == COMPAND && pg[BITS] == 16) says(cv, "TURN BITS TO HEAR COMPAND");
    if (f.active == LOOP_ERR && !loops) says(cv, "SET PLAY TO LOOP TO HEAR LOOP ERR");
    if (f.active == MIX && pg[BITS] == 16 && pg[RATE] == 127 && !(pg[DRIFT] | pg[LOOP_ERR] | pg[WOW] | pg[CLIP])) says(cv, "TURN ANOTHER KNOB TO HEAR MIX");
}

// The sampler's AMP: how loud a hit is from its first moment to its last, left to right. Each part is as wide as its time (a little of it for a long
// one), so a knob moves its own corner; a light goes along it as the note does. AMP LEVEL is how high all of it stands, VEL SENS how far under it a
// soft hit stays, PAN the light on the floor, and CHOKE the lanes that cut each other off.
void drawSampAmp(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* pg, uint32_t acc) {
    enum { ATTACK, DECAY, SUSTAIN, RELEASE, VEL_SENS, LEVEL, PAN, CHOKE };   // app/Params.cpp
    constexpr float kFoot = 368.0f, kTall = 250.0f, kAll = 1.0f / 127.0f, kHeld = 230.0f;
    const Moves& m = f.moves;
    const float ms[3] = {(float)envMs(pg[ATTACK]), (float)envMs(pg[DECAY]), (float)envMs(pg[RELEASE])};   // count-ok: the three times
    const float x1 = 40.0f + 44.0f * scenes::turns(ms[0]), x2 = x1 + 8.0f + 44.0f * scenes::turns(ms[1]), x3 = x2 + kHeld, x4 = x3 + 8.0f + 44.0f * scenes::turns(ms[2]);
    const float top = kTall * (float)pg[LEVEL] * kAll * (1.0f + 0.05f * scenes::shaken(m, 500.0f, 0.02f)), hold = (float)pg[SUSTAIN] * kAll;
    const auto high = [&](float x) {
        if (x < 40.0f || x > x4) return 0.0f;
        if (x < x1) return (x - 40.0f) / (x1 - 40.0f);
        if (x < x2) { const float left = 1.0f - (x - x1) / (x2 - x1); return hold + (1.0f - hold) * left * left; }
        if (x < x3) return hold + 0.025f * m.heard * sinf((x - x2) * 0.074f) * sinf(2.0f * scenes::kPi * (float)(m.runMs % 900u) / 900.0f);
        const float left = 1.0f - (x - x3) / (x4 - x3);
        return hold * left * left;
    };
    int16_t* const ys = gColumns.a;
    const auto hill = [&](float part_, int thick, uint32_t ink, int alpha) {
        for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)nearest(kFoot - top * part_ * high((float)x));
        cv.curve(0, ys, kWidth, thick, ink, nearest(kFoot) + 3, acc, alpha);
    };
    hill(1.0f, 5, mix(kWhite, acc, nearest(90.0f + 60.0f * m.heard)), 0x38);
    const float age = (float)m.past[0], at = age < ms[0] ? 40.0f + (x1 - 40.0f) * age / ms[0] : age < ms[0] + ms[1] ? x1 + (x2 - x1) * (age - ms[0]) / ms[1] : x2 + kHeld * (1.0f - expf((ms[0] + ms[1] - age) * 0.002f));
    if (const int r = nearest(13.0f * m.heard); r > 0) {
        const int x = nearest(at);
        cv.fill(x - r, ys[x] - r, 2 * r, 2 * r, kWhite, 255, r);
    }
    if (pg[VEL_SENS] > 0) hill(1.0f - 0.8f * (float)pg[VEL_SENS] * kAll, kStep, mix(kWhite, acc, 40), 0);
    const float struck = scenes::ringing(m, 70.0f, 200.0f);
    pool(cv, 480.0f + 6.2f * (float)(pg[PAN] - 64), 112.0f * (1.0f + 0.35f * struck), 33.0f * (1.0f + 0.35f * struck), mix(kWhite, acc, nearest(85.0f + 60.0f * struck)), 255);
    for (int l = 0, x = kWidth - 40; pg[CHOKE] && l < kLanes; ++l) {
        if (!samplerOf(ui.project(), l) || ui.project().sounds[l].params[lanePageIndex(PG_SAMP) * kParamsPerPage + CHOKE] != pg[CHOKE]) continue;
        cv.fill(x - 15, 99 + 38 * pg[CHOKE], 30, 30, kPartHex[l], 255, 15);
        x -= 40;
    }
}

}  // namespace gfx::page
