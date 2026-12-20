// PUNCH (fx/FxPunch.h): off at the centre and bit for bit untouched there; left closes a low pass over the mix, right opens a high pass; the
// knob glides, so a jump is no click; back at the centre the mix is untouched again.
#include <math.h>
#include <stdio.h>

#include "fx/FxPunch.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;   // count-ok: the board's block

// RMS of a sine at `hz` through the punch at `amount`, after it has settled (0.5 s), over the next 0.2 s
static double through(int amount, float hz) {
    fx::FxPunch p;
    p.prepare(kSr);
    p.set(amount, 0);
    p.reset();   // (no glide from the centre: straight to the knob)
    double s = 0;
    long n = 0;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < (int)(0.7f * kSr) / kBlock; ++b) {
        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = sinf(6.2831853f * hz * (float)(b * kBlock + i) / kSr);
        p.process(l, r, kBlock);
        if (b * kBlock > (int)(0.5f * kSr)) for (int i = 0; i < kBlock; ++i) { s += (double)l[i] * l[i]; ++n; }
    }
    return sqrt(s / (double)n) / sqrt(0.5);
}

int main() {
    {   // centre: untouched, bit for bit, and nothing runs
        fx::FxPunch p;
        p.prepare(kSr);
        p.set(0, 500);
        float l[kBlock], r[kBlock];
        bool same = true;
        for (int b = 0; b < 100; ++b) {   // count-ok: blocks
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.3f * sinf(0.01f * (float)(b * kBlock + i));
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) same = same && l[i] == 0.3f * sinf(0.01f * (float)(b * kBlock + i)) && r[i] == l[i];
        }
        ok(same && !p.running(), "at the centre the mix is untouched and nothing runs", 0.0);
    }
    const double lpHi = through(-700, 5000.0f), lpLo = through(-700, 80.0f), hpLo = through(700, 80.0f), hpHi = through(700, 5000.0f);
    ok(lpHi < 0.05 && lpLo > 0.9, "left: a low pass (5 kHz gone, 80 Hz kept)", lpHi);
    ok(hpLo < 0.05 && hpHi > 0.9, "right: a high pass (80 Hz gone, 5 kHz kept)", hpLo);
    {   // a jump of the knob glides: no sample step on a DC-free signal beyond what the signal itself makes; back at the centre, untouched
        fx::FxPunch p;
        p.prepare(kSr);
        p.set(0, 0);
        float l[kBlock], r[kBlock], prev = 0.0f, maxStep = 0.0f;
        bool back = true;
        for (int b = 0; b < (int)(2.0f * kSr) / kBlock; ++b) {
            if (b == 100) p.set(-1000, 0);   // count-ok: hard left after ~70 ms
            if (b == 1500) p.set(0, 0);      // count-ok: back to the centre after ~1.1 s
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.5f * sinf(6.2831853f * 220.0f * (float)(b * kBlock + i) / kSr);
            const float in0 = l[0];
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) { maxStep = fmaxf(maxStep, fabsf(l[i] - prev)); prev = l[i]; }
            if (b > 1900) back = back && l[0] == in0 && !p.running();   // count-ok: after the glide and the tail
        }
        ok(maxStep < 0.04f, "a jump of the knob glides: the largest sample step (a 220 Hz sine moves 0.016)", maxStep);
        ok(back, "back at the centre: untouched again, and nothing runs", 0.0);
    }
    printf("%s fx_punch\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
