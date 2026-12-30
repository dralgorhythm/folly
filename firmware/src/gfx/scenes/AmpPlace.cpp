// AMP of the struck engines: the envelope is a line over the engine's own place by night, and the sound that falls by
// itself lies filled under it. ATTACK, DECAY and RELEASE are as wide as their time; RINGS runs out of the picture.
#include "engines/Amp.h"
#include "engines/Drum.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/String.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

using page::kDim;
using page::kInk;
using page::kWhite;
namespace F = fonts;

constexpr uint8_t kNone = engines::kNoParam;
struct Row {
    core::UnitId engine;
    uint8_t attack;
    // the two parts of the body, each its DECAY and LEVEL; without a second DECAY it is the top, which DAMP shortens
    uint8_t decay, level, decay2, level2, damp;
    Figure sits;
};
namespace dr = engines::drum;
namespace me = engines::metal;
namespace mo = engines::modal;
namespace st = engines::string;
constexpr Row kRows[] = {
    {core::unit::Drum, dr::ATTACK, dr::A_DECAY, dr::A_LEVEL, dr::B_DECAY, dr::B_LEVEL, kNone, {181, 61, 22, 29}},
    {core::unit::Metal, me::ATTACK, me::LO_DECAY, me::LO_LEVEL, me::HI_DECAY, me::HI_LEVEL, kNone, {5, 91, 22, 29}},
    {core::unit::Modal, mo::ATTACK, mo::DECAY, kNone, kNone, mo::HARDNESS, mo::DAMP, {30, 67, 28, 28}},
    {core::unit::String, st::ATTACK, st::DECAY, kNone, kNone, st::HARDNESS, st::DAMP, {197, 59, 22, 29}},
};

constexpr int kLeft = 40, kFoot = 393, kTop = 134;
constexpr float kTime = 40.0f, kHeld = 130.0f;   // px a step of turns(); between DECAY's end and the note's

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
                x3 = x2 + kHeld, x4 = x3 + 8.0f + kTime * turns((float)v[amp::kRelease]);
    const bool rings = v[amp::kRelease] >= amp::kRings, shot = v[amp::kSustain] <= 0;
    const auto envelope = [&](float x) {
        const auto fall = [](float part) { return (1.0f - part) * (1.0f - part); };
        if (x < x1) return (x - (float)kLeft) / (x1 - (float)kLeft);
        if (x < x2) return hold + (1.0f - hold) * fall((x - x1) / (x2 - x1));
        return x < x3 || rings ? hold : x < x4 ? hold * fall((x - x3) / (x4 - x3)) : 0.0f;
    };
    const auto timeAt = [&](float x) {
        return x < x1 ? attack * (x - (float)kLeft) / (x1 - (float)kLeft)
                      : attack + 20.0f * (expf((x - x1) / kTime) - 1.0f);
    };
    const auto of = [&](uint8_t k, float none) { return k == kNone ? none : (float)in.v[k]; };
    const float shake = 1.0f + 0.05f * shaken(m, 500.0f, 0.02f), tall = (float)(kFoot - kTop);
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
    const bool swap = part[1].fall > part[0].fall;   // the longer one behind
    const uint32_t pale = mix(kWhite, lane, 120), body = mix(lane, 0x10131c, 215);
    int16_t *const lo = gColumns.a, *const foot = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    for (int which = 0; which < 2; ++which) {
        const Part& p = part[(which == 0) == swap];
        int n = 0;
        for (; n < (kWidth - kLeft) / kPx; ++n) {
            const float x = (float)(kLeft + n * kPx), h = tall * high(p, x);
            if (h < 1.0f && x > x1) break;
            lo[n] = (int16_t)(kFoot - nearest(h));
            foot[n] = kFoot;
            pick[n] = 0;
        }
        const uint32_t c = &p == &part[0] ? body : pale;
        if (n > 0) cv.columns(kLeft, lo, foot, pick, n, c, c, kPx);
    }
    cv.fill(kLeft, kFoot, kWidth - 2 * kLeft, kPx, kDim);
    if (!shot) {   // where the note ends; RELEASE goes on from here
        const int x = nearest(x3);
        art::dots(cv, x, kTop, x, kFoot, 12, kDim);
        cv.text(F::kDisplay600_16, x + 5, kTop - 27, "KEY UP", rings ? kDim : kInk);
    }
    const int end = rings && !shot ? kWidth : nearest(shot ? x2 : x4), n = end - kLeft;
    int16_t* const ys = gColumns.a;
    for (int i = 0; i < n; ++i)
        ys[i] = (int16_t)nearest((float)Canvas::kFine * ((float)kFoot - tall * envelope((float)(kLeft + i))));
    cv.line(kLeft, ys, n, 8, 0x0b0d14);
    cv.line(kLeft, ys, n, 4, mix(kWhite, lane, nearest(20.0f + 90.0f * m.heard)));
    // a knob that waits for SUSTAIN keeps its mark on the line, and the mark still moves
    if (hold >= 1.0f) cv.fill(nearest(x2) - 1, kTop - 6, kPx, 12, kDim);
    if (shot) cv.fill(nearest(x4) - 1, kFoot - 6, kPx, 12, kDim);
    if (in.cast && r->sits.w) {
        const Figure& f = r->sits;
        const int w = f.w * kPx, at = nearest(x4) + 12, most = kWidth - kLeft - w;
        cv.figure(at < most ? at : most, kFoot - f.h * kPx, f.w, f.h, *in.cast, f.x, f.y, lane, lane);
    }
    if (const int size = nearest(11.0f * m.heard); size > 0) {   // the note, on the body it is falling with
        const float age = (float)m.past[0],
                    x = age < attack ? (float)kLeft + (x1 - (float)kLeft) * age / attack
                                     : x1 + kTime * turns(age - attack),
                    held = x < x3 ? x : x3, a = high(part[0], held), b = high(part[1], held);
        art::disc(cv, nearest(held), kFoot - nearest(tall * (a > b ? a : b)), size, kWhite, 255, true);
    }
}

}   // namespace scenes
}   // namespace gfx
