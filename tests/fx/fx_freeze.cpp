// FREEZE (fx/FxReverb.h): DECAY at its top stop holds the tail in every reverb model. Two copies run in lockstep from the same hits; once
// frozen, one hears loud noise and the other silence: they must stay the same (the input is shut), and the held tail must keep its level for
// seconds. DECAY back down lets it die away. CLOUD at full SHIMMER and the longest unfrozen DECAY must stay bounded (the climb is damped).
#include <cmath>
#include <cstdio>
#include <cstdint>

#include "fx/FxReverb.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;   // count-ok: FxSection's chunk
constexpr float kHoldDb = 1.0f;   // a held tail may drift this far in 4 s (a loop gain over 1 grows it: the Hall's DC blocker did, 1.7 dB)

struct Pair {
    fx::FxReverb a, b;
    float inA[kBlock], inB[kBlock], aL[kBlock], aR[kBlock], bL[kBlock], bR[kBlock];
};

uint32_t rng = 1;
float noise() {
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * 4.6e-10f;
}
float db(double ms) { return 10.0f * log10f((float)ms + 1e-30f); }

void setAll(Pair& p, float decay, float character = -1.0f) {
    for (fx::FxReverb* r : {&p.a, &p.b}) {
        r->set(0.6f, decay, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
        if (character >= 0.0f) r->setCharacter(character);
    }
}

// runs `sec` seconds; a hears `ga` x noise, b hears `gb` x the same noise. Returns the mean square of a's output; the largest |a - b| and
// |a| go to diff and peak
double run(Pair& p, float sec, float ga, float gb, float& diff, float& peak) {
    double ms = 0.0;
    const int blocks = (int)(sec * kSr) / kBlock;
    for (int k = 0; k < blocks; ++k) {
        for (int i = 0; i < kBlock; ++i) {
            const float x = noise() * 0.3f;
            p.inA[i] = 2.0f * ga * x;   // (the reverb's input is its bus summed to mono, L + R)
            p.inB[i] = 2.0f * gb * x;
        }
        p.a.process(p.inA, p.aL, p.aR, kBlock);
        p.b.process(p.inB, p.bL, p.bR, kBlock);
        for (int i = 0; i < kBlock; ++i) {
            ms += (double)p.aL[i] * p.aL[i];
            diff = fmaxf(diff, fabsf(p.aL[i] - p.bL[i]));
            peak = fmaxf(peak, fabsf(p.aL[i]));
        }
    }
    return ms / (blocks * kBlock);
}
}  // namespace

int main() {
    static Pair p;
    int fails = 0;
    for (int m = 0; m < fx::kReverbModelCount; ++m) {
        p.a.prepare(kSr);
        p.b.prepare(kSr);
        setAll(p, 2.5f);
        p.a.setModel(m);
        p.b.setModel(m);
        float diff = 0.0f, peak = 0.0f;
        run(p, 0.5f, 0.0f, 0.0f, diff, peak);   // the change lands (fade, clear)
        run(p, 0.5f, 1.0f, 1.0f, diff, peak);   // the same hits into both
        setAll(p, 12.0f);                       // FREEZE
        run(p, 0.3f, 0.0f, 0.0f, diff, peak);   // the input fades out
        diff = 0.0f;
        const double held = run(p, 1.0f, 1.0f, 0.0f, diff, peak);   // a hears loud noise, b silence
        run(p, 3.0f, 1.0f, 0.0f, diff, peak);
        const double later = run(p, 1.0f, 1.0f, 0.0f, diff, peak);
        const float leak = db((double)diff * diff) - db(held);
        setAll(p, 2.5f);
        run(p, 3.0f, 0.0f, 0.0f, diff, peak);
        const double gone = run(p, 0.5f, 0.0f, 0.0f, diff, peak);
        const char* name = fx::kReverbModels[m].name;
        std::printf("%-6s frozen %.1f dB, 4 s later %.1f dB, input leak %.1f dB, released %.1f dB\n", name, db(held), db(later), leak,
                    db(gone));
        if (db(held) < -50.0f) { std::printf("FAIL fx_freeze: %s holds nothing\n", name); ++fails; }
        if (fabsf(db(later) - db(held)) > kHoldDb) { std::printf("FAIL fx_freeze: %s does not hold its level\n", name); ++fails; }
        if (leak > -60.0f) { std::printf("FAIL fx_freeze: %s still hears its input\n", name); ++fails; }
        if (db(gone) - db(held) > -30.0f) { std::printf("FAIL fx_freeze: %s does not let go\n", name); ++fails; }
        if (!std::isfinite(peak) || peak > 4.0f) { std::printf("FAIL fx_freeze: %s ran away\n", name); ++fails; }
    }
    // CLOUD climbing as hard as it can, as long as it can without freezing
    p.a.prepare(kSr);
    p.b.prepare(kSr);
    setAll(p, 2.5f);
    p.a.setModel(fx::FxReverb::CLOUD);
    p.b.setModel(fx::FxReverb::CLOUD);
    float diff = 0.0f, peak = 0.0f;
    run(p, 0.5f, 0.0f, 0.0f, diff, peak);
    setAll(p, fx::FxReverb::kFreezeSec * 0.99f, 1.0f);
    peak = 0.0f;
    run(p, 8.0f, 1.0f, 1.0f, diff, peak);
    std::printf("CLOUD at SHIMMER 100, DECAY %.1f s under noise: peak %.3f\n", fx::FxReverb::kFreezeSec * 0.99f, peak);
    if (!std::isfinite(peak) || peak > 4.0f) { std::printf("FAIL fx_freeze: CLOUD's climb runs away\n"); ++fails; }
    std::printf("%s fx_freeze\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
