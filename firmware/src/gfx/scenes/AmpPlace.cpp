// ENVELOPE of the struck engines: a bed of plants on the engine's own ground (gfx/scenes/Reeds.h). The grass is the
// envelope, the plants with heads are the sound that falls by itself under it. ATTACK, DECAY and RELEASE are as wide as
// their time; under RINGS the bed runs out of the picture.
#include "engines/Amp.h"
#include "engines/Drum.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/String.h"
#include "gfx/scenes/Reeds.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

constexpr uint8_t kNone = engines::kNoParam;
struct Row {
    core::UnitId engine;
    uint8_t attack;
    // the two parts of the body, each its DECAY and LEVEL; without a second DECAY it is the top, which DAMP shortens
    uint8_t decay, level, decay2, level2, damp;
    Crop crop;
};
namespace dr = engines::drum;
namespace me = engines::metal;
namespace mo = engines::modal;
namespace st = engines::string;
constexpr Row kRows[] = {
    {core::unit::Drum,
     dr::ATTACK,
     dr::A_DECAY,
     dr::A_LEVEL,
     dr::B_DECAY,
     dr::B_LEVEL,
     kNone,
     {0x2c6438, 0x1c4830, 0x4c9040, 0x9cc454, 0xf4d078, 0x4c8848, 0xa8d078, 0x24482c, 0x5c9048, 161, 110,
      Head::Horsetail}},
    {core::unit::Metal,
     me::ATTACK,
     me::LO_DECAY,
     me::LO_LEVEL,
     me::HI_DECAY,
     me::HI_LEVEL,
     kNone,
     {0x94704c, 0x5c4844, 0xb88c54, 0xe4bc78, 0xffecb8, 0x4c3438, 0x7c5844, 0xb4c4e4, 0xf4f8fc, 238, 130, Head::Umbel}},
    {core::unit::Modal,
     mo::ATTACK,
     mo::DECAY,
     kNone,
     kNone,
     mo::HARDNESS,
     mo::DAMP,
     {0x84602c, 0x4c3c2c, 0xb47c34, 0xe8b45c, 0xfce4a0, 0xa87034, 0xf0c070, 0x34382c, 0x7c6c3c, 86, 130,
      Head::Cattail}},
    {core::unit::String,
     st::ATTACK,
     st::DECAY,
     kNone,
     kNone,
     st::HARDNESS,
     st::DAMP,
     {0x8c4c58, 0x5c3854, 0xb4645c, 0xe89468, 0xfcc888, 0x7c5450, 0xe0a078, 0x6c4038, 0xb87858, 175, 150, Head::Tulip}},
};

constexpr int kLeft = 40;
constexpr float kTime = 40.0f, kHeld = 130.0f;   // px a step of turns(); between DECAY's end and the note's

// 0..1: how far the end has run out of the picture: at once on a page that opens, else over six pictures.
float runsOut(bool rings, uint32_t nowMs) {
    static float out;
    static uint32_t seen;
    const float step = (float)(nowMs - seen) * 0.005f;
    seen = nowMs;
    out = rings ? fminf(1.0f, out + step) : fmaxf(0.0f, out - step);
    return out;
}

}   // namespace

bool isAmpPlace(core::UnitId engine, const engines::PageDef& page) {
    for (const Row& r : kRows)
        if (r.engine == engine) return page.knob[4] == r.attack;
    return false;
}

void ampPlace(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    namespace amp = engines::amp;
    const Row* r = kRows;
    while (r->engine != in.engine) ++r;
    const int16_t* const v = in.v + r->attack;
    const Moves& m = in.moves;
    const float attack = (float)v[amp::kAttack], hold = (float)v[amp::kSustain] * 0.001f,
                x1 = (float)kLeft + 6.0f + kTime * turns(attack), x2 = x1 + 8.0f + kTime * turns((float)v[amp::kDecay]),
                out = runsOut(v[amp::kRelease] >= amp::kRings, in.nowMs), x3 = x2 + kHeld + out * ((float)kWidth - x2),
                x4 = x3 + 8.0f + kTime * turns((float)v[amp::kRelease]);
    const bool shot = v[amp::kSustain] <= 0;
    const auto envelope = [&](float x) {
        const auto fall = [](float part) { return (1.0f - part) * (1.0f - part); };
        if (x < x1) return (x - (float)kLeft) / (x1 - (float)kLeft);
        if (x < x2) return hold + (1.0f - hold) * fall((x - x1) / (x2 - x1));
        return x < x3 ? hold : x < x4 ? hold * fall((x - x3) / (x4 - x3)) : 0.0f;
    };
    const auto timeAt = [&](float x) {
        return x < x1 ? attack * (x - (float)kLeft) / (x1 - (float)kLeft)
                      : attack + 20.0f * (expf((x - x1) / kTime) - 1.0f);
    };
    const auto of = [&](uint8_t k, float none) { return k == kNone ? none : (float)in.v[k]; };
    const float shake = 1.0f + 0.05f * shaken(m, 500.0f, 0.02f);
    struct Part {
        float level, fall;   // ms
    };
    const float damp = of(r->damp, 0.0f) * 0.001f, decay = of(r->decay, 0.0f);
    Part part[] = {{0.88f * shake * of(r->level, 1000.0f) * 0.001f, decay},
                   {0.88f * shake * of(r->level2, 0.0f) * 0.001f, of(r->decay2, decay * (1.0f - 0.85f * damp))}};
    const auto high = [&](const Part& p, float x) {
        const float left = 1.0f - timeAt(x) / (p.fall > 1.0f ? p.fall : 1.0f);
        return left > 0.0f ? p.level * left * left * left * envelope(x) : 0.0f;
    };
    const int letGo = shot ? nearest(x2) / kPx : nearest(x3) / kPx;
    int16_t *const grass = reedGrass(), *const heard = reedHeard();
    for (int i = 0; i < kReedCols; ++i) {
        const float x = (float)(i * kPx + 1) < (float)kLeft ? (float)kLeft : (float)(i * kPx + 1), a = high(part[0], x),
                    b = high(part[1], x);
        grass[i] = (int16_t)(kReedTall * 16.0f * envelope(x));
        heard[i] = (int16_t)(kReedTall * 16.0f * (a > b ? a : b));
    }
    Stand s;
    s.first = kLeft / kPx + 1;
    s.letGo = letGo;
    s.rests = arrived(m) <= 0.0f;
    if (!s.rests) {
        const float age = (float)m.past[0],
                    x = age < attack ? (float)kLeft + (x1 - (float)kLeft) * age / attack
                                     : x1 + kTime * turns(age - attack);
        s.at = (x < x3 ? x : x3) / (float)kPx;
        const int col = s.at < (float)kReedCols ? (int)s.at : kReedCols - 1;
        s.loud = arrived(m) * root4((float)heard[col] / (kReedTall * 16.0f)) * (0.5f + 0.5f * m.force);
    }
    if (in.turnMs < 700 && in.turning >= 4) {
        const float at[] = {(float)kLeft, x1, x2, x3, x4};
        const int k = in.turning - 4;
        s.from = nearest(at[k]) / kPx;
        s.to = nearest(at[k + 1]) / kPx;
    }
    if (in.engine == core::unit::Modal)   // the drum's rock
        round(cv, 480, 351, 165.0f, 40.0f, 0x20585c);
    reeds(cv, r->crop, s, m, lane);
}

}   // namespace scenes
}   // namespace gfx
