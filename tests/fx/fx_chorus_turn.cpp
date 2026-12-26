// CHORUS while DELAY is turned from stop to stop at once (fx/FxChorus.cpp): the read point then moves by more than a sample a sample, and what is
// heard must still lie between two samples of the line, so it is never louder than the tone that went in. (It was: the read was put right by one
// step where it needed two, and drew the line on past its two samples: a peak of 1.33 for a tone of 0.98.)
#include <math.h>
#include <stdio.h>

#include "app/FxParams.h"
#include "fx/FxChorus.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

// A tone of `hz` through CHORUS with DELAY at `from` ms, then turned to `to` at once: the loudest sample heard from the turn on
static float turned(float hz, float from, float to, float depth) {
    constexpr float kSr = 44100.0f, kTone = 0.98f;
    constexpr int kBlock = 32;   // count-ok: the board's block
    static fx::FxChorus c;
    c.prepare(kSr);
    c.reset();
    c.set(0.8f, depth, from, 0.0f, 1.0f, 16000.0f, 20.0f, 1.0f);
    c.wake();
    float peak = 0.0f;
    long t = 0;
    for (int b = 0; b < 6000; ++b) {   // 4.4 s: the tone has filled the line and the low cut has settled when DELAY is turned, a second in
        if (b == 1400) c.set(0.8f, depth, to, 0.0f, 1.0f, 16000.0f, 20.0f, 1.0f);
        float il[kBlock], ir[kBlock], ol[kBlock], orr[kBlock];
        for (int i = 0; i < kBlock; ++i, ++t) il[i] = ir[i] = kTone * sinf(6.2831853f * hz * (float)t / kSr);
        c.process(il, ir, ol, orr, kBlock);
        if (b >= 1400)
            for (int i = 0; i < kBlock; ++i) peak = fmaxf(peak, fmaxf(fabsf(ol[i]), fabsf(orr[i])));
    }
    return peak;
}

int main() {
    const app::FxParamDef& delay = app::fxDef(app::FX_CHORUS, 2);
    float most = 0.0f;
    for (const float hz : {220.0f, 1000.0f, 4000.0f, 9000.0f})
        for (const float depth : {0.0f, 1.0f}) {
            most = fmaxf(most, turned(hz, delay.a, delay.b, depth));
            most = fmaxf(most, turned(hz, delay.b, delay.a, depth));
        }
    ok(most <= 0.98f + 1e-3f, "DELAY from stop to stop at once, four tones, DEPTH at each end: the loudest sample heard, of a tone of 0.98", most);
    printf("%s\n", fails ? "FAILED" : "fx_chorus_turn: all checks pass");
    return fails ? 1 : 0;
}
