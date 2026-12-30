#include "engines/Amp.h"

#include <math.h>

#include "core/Cold.h"

namespace engines {
namespace amp {

DBOY_COLD void compile(const int16_t* v, float sampleRate, Patch& P) {
    const auto in = [&](int k, int lo, int hi) { return (float)(v[k] < lo ? lo : v[k] > hi ? hi : v[k]); };
    const float attack = in(kAttack, 0, 1500) * 0.001f, decay = in(kDecay, 5, 8000) * 0.001f,
                release = in(kRelease, 5, kRings) * 0.001f;
    P.sus = in(kSustain, 0, 1000) * 0.001f;
    P.rings = v[kRelease] >= kRings;
    P.on = attack > 0.0f || P.sus < 1.0f || !P.rings;
    if (!P.on) return;
    P.attackN = attack > 0.0f ? 1.0f / (attack * sampleRate) : 1.0f;
    P.decayK = expf(dsp::kLn1e3 / (decay * sampleRate));
    P.relK = expf(dsp::kLn1e3 / (release * sampleRate));
    P.ends = P.sus <= 0.0f ? attack + decay : 0.0f;
}

void start(State& s, const Patch& P, bool sounding, uint16_t gate) {
    s.was = sounding ? s.env : 1.0f;
    s.let = 0;
    s.oneShot = P.sus <= 0.0f || gate == 0;   // gate 0: the engine decides the length
    const bool rises = P.on && P.attackN < 1.0f;
    s.stage = rises ? kRising : kFalling;
    s.env = rises ? 0.0f : 1.0f;
    constexpr int kFade = 66;   // 1.5 ms
    s.offN = rises && sounding ? kFade : 0;
    s.off = s.offN ? s.last : 0.0f;
    s.offStep = s.off * (1.0f / (float)kFade);
}

bool run(State& s, const Patch& P, float* y, int m) {
    if (s.let && !s.oneShot && !P.rings) s.stage = kReleased;
    float e = s.env;
    int j = 0;
    if (s.stage == kRising) {
        for (; j < m && e < 1.0f; ++j) {
            y[j] *= e;
            e += P.attackN;
        }
        if (e >= 1.0f) {
            e = 1.0f;
            s.stage = kFalling;
        }
    }
    if (j < m) {
        const float to = s.stage == kReleased ? 0.0f : P.sus, k = s.stage == kReleased ? P.relK : P.decayK;
        for (; j < m; ++j) {
            y[j] *= e;
            e = to + (e - to) * k;
        }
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
