// CHORUS's line (fx/FxChorus.h) is as long as its DELAY knob can ask, and no longer: at the knob's top with DEPTH full the sound comes back between
// half the DELAY and half as much again, at its true time (a line too short would bring it back early); at a rate the line was not sized for, DELAY
// is held to what fits. This is the test that holds the line's size: raise DELAY's top in app/FxParams.cpp without the line and it fails.
#include <math.h>
#include <stdio.h>

#include <vector>

#include "app/FxParams.h"
#include "fx/FxChorus.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    printf("%s %s: %.3f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

struct Back { double least = 1e9, most = 0; int lost = 0; };   // when each click came back, in samples after it

// A click every `gap` samples for `sec` seconds at DELAY `ms`, DEPTH full, no FEEDBACK, the two sides in step: when the loudest sample came back
static Back clicks(float sr, float ms, double sec) {
    static fx::FxChorus c;
    c.prepare(sr);
    c.reset();
    c.set(0.5f, 1.0f, ms, 0.0f, 0.0f, 16000.0f, 20.0f, 1.0f);
    c.wake();
    constexpr int kBlock = 32;   // count-ok: the board's block
    const int gap = (int)(sr * 0.068f) | 1;   // longer than the line: one click sounds at a time
    std::vector<float> out;
    for (long t = 0; t < (long)(sec * sr); t += kBlock) {
        float il[kBlock], ir[kBlock], ol[kBlock], orr[kBlock];
        for (int i = 0; i < kBlock; ++i) il[i] = ir[i] = (t + i) % gap == 0 ? 1.0f : 0.0f;
        c.process(il, ir, ol, orr, kBlock);
        for (int i = 0; i < kBlock; ++i) out.push_back(ol[i]);
    }
    Back b;
    for (size_t at = 0; at + (size_t)gap <= out.size(); at += (size_t)gap) {
        int best = 0;
        for (int i = 1; i < gap; ++i) if (fabsf(out[at + (size_t)i]) > fabsf(out[at + (size_t)best])) best = i;
        if (fabsf(out[at + (size_t)best]) < 0.05f) { ++b.lost; continue; }
        b.least = best < b.least ? best : b.least;
        b.most = best > b.most ? best : b.most;
    }
    return b;
}

int main() {
    const float top = app::fxDef(app::FX_CHORUS, 2).b;   // DELAY at its top stop, ms
    ok(app::fxDef(app::FX_CHORUS, 2).name[2] == 'L' && top >= 30.0f, "DELAY's top, ms", top);
    {   // the rate of the board and of the browser (web/www/app-audio.js asks for 44,100)
        const float sr = 44100.0f;
        const Back b = clicks(sr, top, 6.0);
        const double ms = 1000.0 / sr;
        ok(b.lost == 0, "every click comes back, lost", b.lost);
        ok(b.most * ms > top * 1.5 - 0.5 && b.most * ms < top * 1.5 + 0.2, "the longest way back is DELAY and half as much again, ms", b.most * ms);
        ok(b.least * ms > top * 0.5 - 0.2 && b.least * ms < top * 0.5 + 0.5, "the shortest is half of DELAY, ms", b.least * ms);
    }
    {   // every other knob that moves the read point or what is read, at each of its ends: none takes the sound further back than DELAY and DEPTH do.
        // One click after silence at 24 places of the LFO's turn, and when it is first heard on the right (FEEDBACK's later rounds come after it)
        const app::FxParamDef& rate = app::fxDef(app::FX_CHORUS, 0), &fb = app::fxDef(app::FX_CHORUS, 3), &width = app::fxDef(app::FX_CHORUS, 4);
        constexpr float kSr = 44100.0f;
        constexpr int kBlock = 32, kPlaces = 24;   // count-ok: the board's block; places of the turn tried
        int most = 0, least = 1 << 30, lost = 0;
        for (const float r : {rate.a, rate.b})
            for (const float f : {fb.a, fb.b})
                for (const float w : {width.a, width.b})
                    for (int place = 0; place < kPlaces; ++place) {
                        static fx::FxChorus c;
                        c.prepare(kSr);
                        c.reset();
                        c.set(r, 1.0f, top, f / 100.0f, w / 100.0f, 16000.0f, 20.0f, 1.0f);
                        c.wake();
                        const long click = (long)(kSr / r * (float)place / (float)kPlaces) / kBlock * kBlock;
                        long heard = -1;
                        for (long t = 0; t < click + 4096 && heard < 0; t += kBlock) {
                            float il[kBlock] = {}, ir[kBlock] = {}, ol[kBlock], orr[kBlock];
                            if (t == click) il[0] = ir[0] = 1.0f;
                            c.process(il, ir, ol, orr, kBlock);
                            for (int i = 0; i < kBlock && heard < 0; ++i)
                                if (fabsf(orr[i]) > 1e-4f) heard = t + i - click;
                        }
                        if (heard < 0) { ++lost; continue; }
                        most = heard > most ? (int)heard : most;
                        least = heard < least ? (int)heard : least;
                    }
        ok(lost == 0, "RATE, FEEDBACK and WIDTH at each end: every click comes back, lost", lost);
        ok(most <= 1985 && most > 1960, "and from no further than 1,985 samples, the most the line is ever read", most);
        ok(least >= 660 && least < 690, "nor from nearer than half of DELAY, samples", least);
    }
    {   // a rate the line was not sized for: DELAY is held, the sound still comes back once and in order
        const Back b = clicks(96000.0f, top, 6.0);
        ok(b.lost == 0, "at 96 kHz every click comes back, lost", b.lost);
        ok(b.most <= 2048 && b.most > 1900, "and never from further than the line is long, samples", b.most);
        ok(b.least > b.most / 3.0 - 8 && b.least < b.most / 3.0 + 24, "with the sweep still half of DELAY either way, samples", b.least);
    }
    printf("%s\n", fails ? "FAILED" : "fx_chorus: all checks pass");
    return fails ? 1 : 0;
}
