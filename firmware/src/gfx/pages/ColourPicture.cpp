// COLOUR: the lane's tone, low to high, as the stage plays it (engines/Colour.h): a surface that every hit rolls
// through.
#include "gfx/pages/ColourPicture.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Reeds.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
using scenes::nearest;

constexpr int kStep = scenes::kPx;
constexpr float kDeepest = 170.0f;   // what DUCK takes away, as a part of the gain

float part(const int16_t* v, int i) { return (float)v[i] * 0.001f; }

// 0..1 of its reach: a hit takes it up from where it had come back to.
float thrownNow(const Moves& m, float decayMs) {
    constexpr float kUpMs = 130.0f;
    const float t = (float)m.past[0], up = t < kUpMs ? t / kUpMs : 1.0f,
                left = scenes::seenFall((float)m.past[1], decayMs);
    return left + (scenes::seenFall(t, decayMs) - left) * up * up * (3.0f - 2.0f * up);
}

}   // namespace

void drawColour(Canvas& cv, const UiFrameState& f, const int16_t* v, const ColourRoom& room, uint32_t acc) {
    constexpr float kEnvOct = 5.0f;
    constexpr int kAsleep = 11;   // the nearest FILTER gets to its centre with the stage running
    const Moves& m = f.moves;
    const float drive = part(v, col::DRIVE), reach = kEnvOct * part(v, col::ENV), drift = part(v, col::DRIFT),
                level = (float)v[col::LEVEL] * 0.1f;
    const float loud = level < -48.0f ? 0.0f : 1.0f + (level < 0.0f ? level / 48.0f : level / 24.0f);
    const float sunk = f.duck * part(v, col::DUCK);
    const FilterShape s(v[col::FILTER], v[col::RESO]);
    const uint32_t c = mix(kEmber, acc, nearest(220.0f * drive)),
                   hot = mix(kWhite, c, nearest(125.0f + 45.0f * m.heard));
    const Surface live{m,
                       kPerDb * level - kDeepest * sunk,
                       (5.0f + 9.0f * m.heard * loud) * (1.0f + 0.9f * drive),
                       {drive, part(v, col::BITS), part(v, col::RATE)}};
    const float env = f.plays ? thrownNow(m, (float)v[col::ENV_DECAY]) : 1.0f;
    int16_t* const ys = gColumns.a;

    const float x = 480.0f + 0.4f * (float)v[col::PAN], rings = part(v, col::REVERB), repeats = part(v, col::DELAY);
    const float body = 0.35f + 0.65f * (loud > 1.0f ? 1.0f : loud);
    for (int i = 3; i >= 1 && rings > 0.0f; --i) {
        const float lit = scenes::ringing(m, 120.0f, 260.0f + 500.0f * rings, 110.0f * (float)i),
                    out = rings * (70.0f + 170.0f * (float)i) * (1.0f + 0.10f * lit);
        pool(cv, x, 110.0f + out, 26.0f + 0.085f * out, acc, 26 + nearest(52.0f * lit));
    }
    float left = repeats;
    for (int i = 1; i <= 4 && left > 0.0f; ++i, left *= 0.35f + 0.5f * repeats) {
        const float lit = scenes::ringing(m, 150.0f, 190.0f, room.repeatMs * (float)i), size = sqrtf(left);
        for (int side = -1; side <= 1; side += 2)
            pool(cv, x + (float)(side * i) * 112.0f, 92.0f * size, 27.0f * size,
                 mix(kWhite, acc, nearest(120.0f * lit)), 80 + nearest(90.0f * lit));
    }
    const float struck = scenes::ringing(m, 70.0f, 200.0f);
    shines(cv, x, 112.0f * body * (1.0f + 0.35f * struck), 33.0f * body * (1.0f + 0.35f * struck),
           mix(kWhite, acc, nearest(85.0f + 60.0f * struck)));

    live.frayed(cv, s, drift, c);
    if (v[col::DUCK] > 0 && room.deepest > 0.0f) {
        Surface low = live;
        low.lift = kPerDb * level - kDeepest * room.deepest * part(v, col::DUCK);
        low.tone(s);
        for (int i = 6; i < kWidth; i += 15)
            cv.fill(i, clampi(kFlat - nearest(kPerDb * (float)gColumns.b[i / kStep] / 256.0f + low.lift), kHigh, kLow),
                    2 * kStep, kStep, room.ducker);
    }
    const uint32_t waits = mix(kScreenBg, acc, 80);
    if (s.on && reach != 0.0f) live.strand(cv, s, reach, 0.0f, waits);
    const bool wait = !s.on && (v[col::RESO] > 0 || reach != 0.0f);
    if (wait)   // FILTER is open: what waits at both ends of its travel
        for (int from = -kAsleep; from <= kAsleep; from += 2 * kAsleep)
            live.strand(cv, FilterShape(from, v[col::RESO]), reach, 0.0f, waits);
    const float thrown = s.on ? reach * env : 0.0f;
    live.tone(s, thrown);
    live.shape();
    live.flames(cv, drive, c);
    if (thrown != 0.0f) live.tone(s);
    live.line(cv, 5, hot, c, 0x34);
    if (s.on) {
        const int at = clampi(nearest((acrossOf(s.hz) + thrown / kOctavesShown) * (float)kWidth), 14, kWidth - 15),
                  r = 9 + nearest(7.0f * struck);
        cv.fill(at - r, rowOf(ys[at]) - r, 2 * r, 2 * r, kWhite, 255, r);
    }
    if (wait && f.active > 0 && f.active < 4) says(cv, "TURN FILTER TO HEAR RESO AND ENV");
}

void drawGrit(Canvas& cv, const UiFrameState& f, const int16_t* pg, bool loops, uint32_t acc) {
    enum { BITS, COMPAND, RATE, DRIFT, LOOP_ERR, WOW, CLIP, MIX };   // app/Params.cpp
    constexpr float kAll = 1.0f / 127.0f;
    harbour(cv);
    const FilterShape open(0, 0);
    const uint32_t c = mix(kEmber, acc, pg[CLIP]);
    Surface worn{f.moves,
                 -44.0f,
                 22.0f + 14.0f * f.moves.heard,
                 {0.0f, (float)(16 - pg[BITS]) / 15.0f, (float)(127 - pg[RATE]) * kAll, (float)pg[COMPAND] * kAll,
                  (float)pg[LOOP_ERR] * kAll, (float)pg[WOW] * kAll, (float)pg[CLIP] * kAll, (float)pg[MIX] * kAll}};
    Surface clean = worn;
    clean.w = {};
    clean.strand(cv, open, 0.0f, 0.0f, mix(kWhite, acc, 60));
    worn.frayed(cv, open, (float)pg[DRIFT] * kAll * worn.w.mix, c);
    worn.tone(open);
    worn.shape();
    worn.line(cv, 5, mix(kWhite, c, 140), c, 0x34);
    // f.active is a place on the page: app::Ui::knobOrder has them in another order than app/Params.cpp
    enum { AtCompand, AtLoopErr = 2, AtMix };
    if (f.active == AtCompand && pg[BITS] == 16) says(cv, "TURN GRIT BITS TO HEAR COMPAND");
    if (f.active == AtLoopErr && !loops) says(cv, "SET PLAY TO LOOP TO HEAR LOOP ERR");
    if (f.active == AtMix && pg[BITS] == 16 && pg[RATE] == 127 && !(pg[DRIFT] | pg[LOOP_ERR] | pg[WOW] | pg[CLIP]))
        says(cv, "TURN ANOTHER KNOB TO HEAR GRIT MIX");
}

// The sampler's ENVELOPE: a bed of beach grass (gfx/scenes/Reeds.h), as tall as AMP LEVEL. The ears stand where a soft
// hit is, which VEL SENS sinks, and rise with a hard one. PAN: the boat on the water; CHOKE: a float for each lane of
// its group.
void drawSampAmp(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* pg, uint32_t lane) {
    using scenes::kPx;
    enum { ATTACK, DECAY, SUSTAIN, RELEASE, VEL_SENS, LEVEL, PAN, CHOKE };
    constexpr float kAll = 1.0f / 127.0f, kLeft = 40.0f, kTime = 40.0f, kHeld = 130.0f,
                    kTall = 16.0f * scenes::kReedTall;
    static constexpr scenes::Crop kDune = {0x98704c, 0x6c4c54, 0xb08450, 0xecc07c, 0xffe0a0, 0x84603c,
                                           0xc09050, 0xa08464, 0xe4c498, 60,       170,      scenes::Head::Oat};
    if (!views::backdropOf(core::unit::Sampler)) cv.fill(0, scenes::kReedFoot * kPx, kWidth, kPx, kDune.edge);
    for (const int own : {DECAY, RELEASE})
        if (const char* const waits = ui.ampWaits(own); waits && f.active == ui.placeOfKnob(own))
            drawNeeds(cv, waits, kDune.sun);
    const Moves& m = f.moves;
    const float ms[3] = {(float)envMs(pg[ATTACK]), (float)envMs(pg[DECAY]), (float)envMs(pg[RELEASE])};
    const float at[] = {kLeft, kLeft + 6.0f + kTime * scenes::turns(ms[0]), at[1] + 8.0f + kTime * scenes::turns(ms[1]),
                        at[2] + kHeld, at[3] + (pg[RELEASE] ? 11.0f : 8.0f) + kTime * scenes::turns(ms[2])};
    const float hold = (float)pg[SUSTAIN] * kAll, level = (float)pg[LEVEL] * kAll;
    const auto high = [&](float x) {
        const auto fall = [](float u) { return (1.0f - u) * (1.0f - u); };
        if (x < at[1]) return x < kLeft ? 0.0f : (x - kLeft) / (at[1] - kLeft);
        if (x < at[2]) return hold + (1.0f - hold) * fall((x - at[1]) / (at[2] - at[1]));
        return x < at[3] ? hold : x < at[4] ? hold * fall((x - at[3]) / (at[4] - at[3])) : 0.0f;
    };
    const float struck = scenes::ringing(m, 70.0f, 200.0f), give = 0.8f * (float)pg[VEL_SENS] * kAll,
                hit = 1.0f - give * (1.0f - m.force * struck);
    int16_t *const grass = scenes::reedGrass(), *const heard = scenes::reedHeard();
    for (int i = 0; i < scenes::kReedCols; ++i) {
        const float h = kTall * (level > 0.0f ? 0.06f + 0.94f * level : 0.0f) * high((float)(i * kPx + 1));
        grass[i] = (int16_t)h;
        heard[i] = (int16_t)(0.86f * h * hit);
    }
    scenes::Stand s;
    s.first = (int)kLeft / kPx + 1;
    s.letGo = nearest(at[hold > 0.0f ? 3 : 2]) / kPx;
    s.rests = scenes::arrived(m) <= 0.0f;
    if (!s.rests) {
        const float age = (float)m.past[0],
                    x = age < ms[0] ? kLeft + (at[1] - kLeft) * age / ms[0]
            : age < ms[0] + ms[1]   ? at[1] + (at[2] - at[1]) * scenes::turns(age - ms[0]) / scenes::turns(ms[1])
                                    : at[2] + kHeld * (1.0f - expf((ms[0] + ms[1] - age) * 0.002f));
        s.at = x / (float)kPx;
        s.loud = scenes::arrived(m) * scenes::root4(level * high(x)) * (0.5f + 0.5f * m.force);
    }
    for (int k = 0; k < 4 && f.turnMs < 700; ++k)
        if (f.active == ui.placeOfKnob(k)) {
            s.from = nearest(at[k]) / kPx;
            s.to = nearest(at[k + 1]) / kPx;
        }
    {   // the boat
        const int x = 480 + nearest(6.2f * (float)(pg[PAN] - 64)) / kPx * kPx, y = 249 - nearest(1.4f * struck) * kPx;
        const uint32_t sail = mix(kWhite, lane, nearest(20.0f + 90.0f * struck)), shade = mix(lane, 0x3c2c50, 150);
        for (int k = 0; k < 9; ++k) {
            cv.fill(x - (k / 2 + 1) * kPx, y - (11 - k) * kPx, (k / 2 + 1) * kPx, kPx, sail);
            if (k > 2) cv.fill(x + kPx, y - (11 - k) * kPx, (k / 3 + 1) * kPx, kPx, shade);
        }
        cv.fill(x, y - 12 * kPx, kPx, 11 * kPx, 0x3c2830);
        cv.fill(x - 6 * kPx, y - kPx, 12 * kPx, kPx, 0xc05a44);
        cv.fill(x - 5 * kPx, y, 10 * kPx, kPx, 0x7c3438);
        cv.fill(x - 4 * kPx, y + 2 * kPx, 7 * kPx, kPx, sail, 90);
    }
    for (int l = 0, x = kWidth - 60; pg[CHOKE] && l < kLanes; ++l) {
        if (app::chokeOf(ui.project().sounds[l]) != pg[CHOKE]) continue;
        const int y = 306 + 3 * pg[CHOKE];
        cv.fill(x + kPx, y, 3 * kPx, 5 * kPx, kPartHex[l]);
        cv.fill(x, y + kPx, 5 * kPx, 3 * kPx, kPartHex[l]);
        cv.fill(x + kPx, y + kPx, kPx, kPx, kWhite);
        cv.fill(x - kPx, y + 5 * kPx, 7 * kPx, kPx, 0x3c2c50, 120);
        x -= 27;
    }
    scenes::reeds(cv, kDune, s, m, lane);
}

}   // namespace gfx::page
