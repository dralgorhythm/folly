// COLOUR, on every lane: what the lane's tone and its place are, as they sound. The surface is the tone, low to high, as the stage plays it
// (engines/Colour.h), and it lives while the lane does: it swells while a note sounds, and every hit rolls through it from the low end to the high.
// Where FILTER lets nothing through it lies still. LEVEL lifts or sinks it, RESO heaps it up, ENV throws it over and ENV DECAY lets it come back,
// DRIVE sets it alight, BITS cuts it into terraces and RATE into blocks, DRIFT frays it into strands, and DUCK pushes it under when its source strikes.
// The light on the floor is the lane in the room: PAN moves it, DELAY throws its repeats out to both sides, each lit when it is heard, and REVERB
// spreads rings from it.
#include "gfx/pages/ColourPicture.h"
#include "gfx/pages/Surface.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
using scenes::nearest;

constexpr int kStep = scenes::kPx;
constexpr float kDeepest = 170.0f;   // what DUCK takes away, as a part of the gain

float part(const int16_t* v, int i) { return (float)v[i] * 0.001f; }

// Where ENV has the filter, 0..1 of its reach: a hit takes it up from where the last one had let it come back to.
float thrownNow(const Moves& m, float decayMs) {
    constexpr float kUpMs = 130.0f;   // (a whole slope swings over, and is not just there)
    const float t = (float)m.past[0], up = t < kUpMs ? t / kUpMs : 1.0f, left = scenes::seenFall((float)m.past[1], decayMs);
    return left + (scenes::seenFall(t, decayMs) - left) * up * up * (3.0f - 2.0f * up);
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
    const uint32_t c = mix(kEmber, acc, nearest(220.0f * drive)), hot = mix(kWhite, c, nearest(125.0f + 45.0f * m.heard));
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
        const float lit = scenes::ringing(m, 150.0f, 190.0f, room.repeatMs * (float)i), size = sqrtf(left);
        for (int side = -1; side <= 1; side += 2) pool(cv, x + (float)(side * i) * 112.0f, 92.0f * size, 27.0f * size, mix(kWhite, acc, nearest(120.0f * lit)), 80 + nearest(90.0f * lit));
    }
    const float struck = scenes::ringing(m, 70.0f, 200.0f);
    shines(cv, x, 112.0f * body * (1.0f + 0.35f * struck), 33.0f * body * (1.0f + 0.35f * struck), mix(kWhite, acc, nearest(85.0f + 60.0f * struck)));

    // what the hits stray to, where ENV throws the tone, and how deep DUCK pushes it
    live.frayed(cv, s, drift, c);
    if (v[col::DUCK] > 0 && room.deepest > 0.0f) {
        Surface low = live;
        low.lift = kPerDb * level - kDeepest * room.deepest * part(v, col::DUCK);
        low.tone(s);
        for (int i = 6; i < kWidth; i += 15) cv.fill(i, clampi(kFlat - nearest(kPerDb * (float)gColumns.b[i / kStep] / 256.0f + low.lift), kHigh, kLow), 2 * kStep, kStep, room.ducker);   // (still, whatever rolls through the tone over it)
    }
    const uint32_t waits = mix(kScreenBg, acc, 80);
    if (s.on && reach != 0.0f) live.strand(cv, s, reach, 0.0f, waits);
    const bool wait = !s.on && (v[col::RESO] > 0 || reach != 0.0f);
    if (wait)   // FILTER is open: what waits at both ends of its travel, and comes in with it
        for (int from = -kAsleep; from <= kAsleep; from += 2 * kAsleep) live.strand(cv, FilterShape(from, v[col::RESO]), reach, 0.0f, waits);
    const float thrown = s.on ? reach * env : 0.0f;
    live.tone(s, thrown);
    live.shape();
    live.flames(cv, drive, c);
    if (thrown != 0.0f) live.tone(s);   // (its rays stay where FILTER is: ENV lifts the line off them, and the lane's colour fills what is between)
    live.line(cv, 5, hot, c, 0x34);
    if (s.on) {   // the edge FILTER holds, riding what it does
        const int at = clampi(nearest((acrossOf(s.hz) + thrown / kOctavesShown) * (float)kWidth), 14, kWidth - 15), r = 9 + nearest(7.0f * struck);
        cv.fill(at - r, rowOf(ys[at]) - r, 2 * r, 2 * r, kWhite, 255, r);
    }
    if (wait && f.active > 0 && f.active < 4) says(cv, "TURN FILTER TO HEAR RESO AND ENV");
}

// The sampler's GRIT: the same surface, worn. What went in is the thin line where the two differ.
void drawGrit(Canvas& cv, const UiFrameState& f, const int16_t* pg, bool loops, uint32_t acc) {
    enum { BITS, COMPAND, RATE, DRIFT, LOOP_ERR, WOW, CLIP, MIX };   // app/Params.cpp
    constexpr float kAll = 1.0f / 127.0f;
    harbour(cv);
    const FilterShape open(0, 0);
    const uint32_t c = mix(kEmber, acc, pg[CLIP]);
    Surface worn{f.moves, -44.0f, 22.0f + 14.0f * f.moves.heard, {0.0f, (float)(16 - pg[BITS]) / 15.0f, (float)(127 - pg[RATE]) * kAll, (float)pg[COMPAND] * kAll, (float)pg[LOOP_ERR] * kAll, (float)pg[WOW] * kAll, (float)pg[CLIP] * kAll, (float)pg[MIX] * kAll}};
    Surface clean = worn;
    clean.w = {};
    clean.strand(cv, open, 0.0f, 0.0f, mix(kWhite, acc, 60));
    worn.frayed(cv, open, (float)pg[DRIFT] * kAll * worn.w.mix, c);
    worn.tone(open);
    worn.shape();
    worn.line(cv, 5, mix(kWhite, c, 140), c, 0x34);
    enum { AtCompand, AtLoopErr = 2, AtMix };   // f.active is a place on the page: app::Ui::knobOrder has them in another order than app/Params.cpp
    if (f.active == AtCompand && pg[BITS] == 16) says(cv, "TURN GRIT BITS TO HEAR COMPAND");
    if (f.active == AtLoopErr && !loops) says(cv, "SET PLAY TO LOOP TO HEAR LOOP ERR");
    if (f.active == AtMix && pg[BITS] == 16 && pg[RATE] == 127 && !(pg[DRIFT] | pg[LOOP_ERR] | pg[WOW] | pg[CLIP])) says(cv, "TURN ANOTHER KNOB TO HEAR GRIT MIX");
}

// The sampler's AMP: how loud a hit is from its first moment to its last, left to right. Each part is as wide as its time (a little of it for a long
// one), so a knob moves its own corner; a light goes along it as the note does. AMP LEVEL is how high all of it stands, VEL SENS how far under it a
// soft hit stays, PAN the light on the floor, and CHOKE the lanes that cut each other off.
void drawSampAmp(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* pg, uint32_t acc) {
    enum { ATTACK, DECAY, SUSTAIN, RELEASE, VEL_SENS, LEVEL, PAN, CHOKE };   // app/Params.cpp
    constexpr float kFoot = 368.0f, kTall = 250.0f, kAll = 1.0f / 127.0f, kHeld = 230.0f;
    harbour(cv);
    const Moves& m = f.moves;
    const float ms[3] = {(float)envMs(pg[ATTACK]), (float)envMs(pg[DECAY]), (float)envMs(pg[RELEASE])};   // count-ok: the three times
    const float x1 = 40.0f + 44.0f * scenes::turns(ms[0]), x2 = x1 + 8.0f + 44.0f * scenes::turns(ms[1]), x3 = x2 + kHeld, x4 = x3 + 8.0f + 44.0f * scenes::turns(ms[2]);
    const float top = kTall * (float)pg[LEVEL] * kAll * (1.0f + 0.05f * scenes::shaken(m, 500.0f, 0.02f)), hold = (float)pg[SUSTAIN] * kAll;
    const auto high = [&](float x) {
        if (x < x1) return (x - 40.0f) / (x1 - 40.0f);
        if (x < x2) { const float left = 1.0f - (x - x1) / (x2 - x1); return hold + (1.0f - hold) * left * left; }
        if (x < x3) return hold + 0.025f * m.heard * sinf((x - x2) * 0.074f) * sinf(2.0f * scenes::kPi * (float)(m.runMs % 900u) / 900.0f);
        const float left = 1.0f - (x - x3) / (x4 - x3);
        return hold * left * left;
    };
    int16_t* const ys = gColumns.a;
    const auto hill = [&](float part_, int thick, uint32_t ink, int alpha) {
        const int n = nearest(x4) - 40;
        for (int x = 0; x < n; ++x) ys[x] = (int16_t)nearest((float)kFine * (kFoot - top * part_ * high((float)(x + 40))));
        cv.line(40, ys, n, thick, ink, nearest(kFoot) + 3, mix(acc, 0x8a3c50, 90), alpha);   // (red in it: amber over the night's sea is mud)
    };
    hill(1.0f, 5, mix(kWhite, acc, nearest(10.0f + 150.0f * m.heard)), 0x38);
    const float age = (float)m.past[0], at = age < ms[0] ? 40.0f + (x1 - 40.0f) * age / ms[0] : age < ms[0] + ms[1] ? x1 + (x2 - x1) * (age - ms[0]) / ms[1] : x2 + kHeld * (1.0f - expf((ms[0] + ms[1] - age) * 0.002f));
    if (const int r = nearest(13.0f * m.heard); r > 0) {
        const int x = nearest(at);
        cv.fill(x - r, rowOf(ys[x - 40]) - r, 2 * r, 2 * r, kWhite, 255, r);
    }
    if (pg[VEL_SENS] > 0) hill(1.0f - 0.8f * (float)pg[VEL_SENS] * kAll, kStep, mix(kWhite, acc, 40), 0);
    const float struck = scenes::ringing(m, 70.0f, 200.0f);
    shines(cv, 480.0f + 6.2f * (float)(pg[PAN] - 64), 112.0f * (1.0f + 0.35f * struck), 33.0f * (1.0f + 0.35f * struck), mix(mix(kWhite, acc, 85), kStepOff, nearest(130.0f + 125.0f * struck)));   // an ember until a hit
    for (int l = 0, x = kWidth - 40; pg[CHOKE] && l < kLanes; ++l) {
        if (!samplerOf(ui.project(), l) || ui.project().sounds[l].params[lanePageIndex(PG_SAMP) * kParamsPerPage + CHOKE] != pg[CHOKE]) continue;
        cv.fill(x - 15, 204 + 30 * pg[CHOKE], 30, 30, kPartHex[l], 255, 15);
        x -= 40;
    }
}

}  // namespace gfx::page
