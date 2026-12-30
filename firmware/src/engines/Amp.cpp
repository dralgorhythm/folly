#include "engines/Amp.h"

#include <math.h>

#include "core/Cold.h"

namespace engines {
namespace amp {

DBOY_COLD void compile(const int16_t* v, float sampleRate, Patch& P) {
    const auto in = [&](int k, int lo, int hi) { return (float)(v[k] < lo ? lo : v[k] > hi ? hi : v[k]); };
    P.rings = v[kRelease] >= kRings;
    P.on = v[kAttack] > 0 || v[kSustain] < 1000 || !P.rings;
    const float attack = in(kAttack, 0, 1500), decay = in(kDecay, 5, 8000), msRate = 0.001f * sampleRate;
    P.sus = in(kSustain, 0, 1000) * 0.001f;
    constexpr float kUp = 5.0f;   // ms: a note on its way up as ATTACK is turned to 0
    P.rises = attack > 0.0f;
    P.attackN = 1.0f / ((P.rises ? attack : kUp) * msRate);
    P.decayX = dsp::kLn1e3 / (decay * msRate);
    P.relX = dsp::kLn1e3 / (in(kRelease, 5, kRings) * msRate);
    P.ends = P.sus <= 0.0f ? (attack + decay) * 0.001f : 0.0f;
}

void start(State& s, const Patch& P, bool sounding, uint16_t gate) {
    s.was = sounding ? s.was * s.env : 1.0f;
    s.let = 0;
    s.oneShot = P.sus <= 0.0f || gate == 0;   // gate 0: the engine decides the length
    const bool rises = P.rises;
    s.stage = rises ? kRising : kFalling;
    s.env = rises ? 0.0f : 1.0f;
    constexpr int kFade = 66;   // 1.5 ms
    s.offN = rises && sounding ? kFade : 0;
    s.off = s.offN ? s.last : 0.0f;
    s.offStep = s.off * (1.0f / (float)kFade);
}

// y times a straight line from e, up by `step` a sample; back comes its end.
static float ramp(float* y, int m, float e, float step) {
    for (; m >= 4; m -= 4, y += 4) {
        y[0] *= e;
        e += step;
        y[1] *= e;
        e += step;
        y[2] *= e;
        e += step;
        y[3] *= e;
        e += step;
    }
    for (; m > 0; --m) {
        *y++ *= e;
        e += step;
    }
    return e;
}

bool run(State& s, const Patch& P, float* y, int m) {
    if (P.rings) s.stage = s.stage == kReleased ? kFalling : s.stage;
    else if (s.let && !s.oneShot) s.stage = kReleased;
    float e = s.env;
    int j = 0;
    if (s.stage == kRising) {
        const float left = (1.0f - e) / P.attackN;
        const bool top = left <= (float)m;
        j = top ? (int)ceilf(left) : m;
        e = ramp(y, j, e, P.attackN);
        if (top) {
            e = 1.0f;
            s.stage = kFalling;
        }
    }
    if (j < m) {   // straight from here to where the curve is at the segment's end
        const float to = s.stage == kReleased ? 0.0f : P.sus,
                    x = (float)(m - j) * (s.stage == kReleased ? P.relX : P.decayX);
        // e^x - 1, x from -0.5 to 0
        const float fall = x * (1.0f + x * (0.5f + x * (1.0f / 6.0f + x * (1.0f / 24.0f + x * (1.0f / 120.0f)))));
        const float end = e + (e - to) * fall;
        ramp(y + j, m - j, e, (end - e) / (float)(m - j));
        e = to >= 1.0f && end > 0.9999f ? 1.0f : end;
    }
    s.env = e;
    for (j = 0; j < m && s.offN > 0; ++j, --s.offN) {
        y[j] += s.off;
        s.off -= s.offStep;
    }
    s.last = y[m - 1];
    return s.stage == kRising || e >= dsp::kTailEnd || s.offN > 0;
}

}   // namespace amp
}   // namespace engines
