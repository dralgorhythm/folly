// LOW, MID and HIGH (fx/FxTone.h): at 0 the sound is untouched and nothing runs; each knob moves its own part of the sound and leans on the others less;
// a turn glides; back at 0 it stops running.
#include <cmath>
#include <cstdio>

#include "app/FxParams.h"
#include "fx/FxTone.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;
int fails = 0;
void ok(bool good, const char* what) {
    if (!good) ++fails;
    printf("%s %s\n", good ? "  " : "FAIL", what);
}

// what the three knobs do to a sine of `hz`, in dB
float moved(float low, float mid, float high, float hz, float lowHz = fx::FxTone::kLowHz, float highHz = fx::FxTone::kHighHz) {
    fx::FxTone t;
    t.prepare(kSr);
    t.corners(lowHz, highHz);
    t.set(low, mid, high);
    double in = 0, out = 0;
    for (int b = 0; b < 700; ++b) {   // half a second, the last three fifths listened to
        float l[kBlock], r[kBlock], x[kBlock];
        for (int i = 0; i < kBlock; ++i) x[i] = l[i] = r[i] = 0.3f * std::sin(6.2831853f * hz * (float)(b * kBlock + i) / kSr);
        t.process(l, r, kBlock);
        if (b < 280) continue;
        for (int i = 0; i < kBlock; ++i) { in += x[i] * x[i]; out += l[i] * r[i]; }
    }
    return (float)(10.0 * std::log10(out / in));
}
}  // namespace

int main() {
    ok(app::toneDb(app::fxDefault(app::FX_PUNCH, app::kPunchLow)) == 0.0f && app::toneDb(63) == 0.0f && app::toneDb(64) == 0.0f && app::toneDb(62) < 0.0f && app::toneDb(65) > 0.0f &&
           app::toneDb(0) == -12.0f && app::toneDb(127) == 12.0f, "the knob: -12 to 12 dB, its two centre stops exactly 0");
    constexpr float kLow = 50.0f, kMid = 840.0f, kHigh = 12000.0f;   // Hz: well inside each part
    printf("     knob at +12 dB:   50 Hz   840 Hz   12 kHz\n");
    for (int k = 0; k < 3; ++k) {
        const float hz[3] = {kLow, kMid, kHigh};
        float up[3], down[3];
        for (int f = 0; f < 3; ++f) {
            up[f] = moved(k == 0 ? 12.0f : 0, k == 1 ? 12.0f : 0, k == 2 ? 12.0f : 0, hz[f]);
            down[f] = moved(k == 0 ? -12.0f : 0, k == 1 ? -12.0f : 0, k == 2 ? -12.0f : 0, hz[f]);
        }
        static const char* const kNames[3] = {"LOW", "MID", "HIGH"};
        printf("     %-14s %+7.1f  %+7.1f  %+7.1f   (at -12: %+.1f %+.1f %+.1f)\n", kNames[k], up[0], up[1], up[2], down[0], down[1], down[2]);
        bool good = up[k] > 10.0f && down[k] < -9.0f;
        for (int f = 0; f < 3; ++f) if (f != k) good = good && fabsf(up[f]) < 0.5f * up[k] && fabsf(down[f]) < 0.5f * fabsf(down[k]);
        ok(good, "moves its own part, and the others by less than half as much");
    }
    {   // the corners: each moves its own knob's reach, and a song that never moved them has the ones there always were
        using namespace app;
        ok(toneHz(kPunchLowFreq, fxDefault(FX_PUNCH, kPunchLowFreq)) == 220.0f && toneHz(kPunchHighFreq, fxDefault(FX_PUNCH, kPunchHighFreq)) == 3200.0f, "at rest 220 Hz and 3.2 kHz, exactly");
        const float low = moved(12, 0, 0, 300, 60), wide = moved(12, 0, 0, 300, 790), high = moved(0, 0, 12, 2000, 220, 8000), far = moved(0, 0, 12, 2000, 220, 1200);
        printf("     LOW at 300 Hz from 60 Hz %+.1f, from 790 %+.1f; HIGH at 2 kHz from 8 kHz %+.1f, from 1.2 %+.1f dB\n", low, wide, high, far);
        ok(low < 3.0f && wide > 10.0f && high < 3.0f && far > 9.0f, "LOW FREQ and HIGH FREQ say how far LOW and HIGH reach");
    }
    {   // off, on and off again
        fx::FxTone t;
        t.prepare(kSr);
        bool same = !t.running(), free = false;
        float last = 0.0f, most = 0.0f, turn = 0.0f;
        for (int b = 0; b < 1200; ++b) {
            if (b == 100) t.set(12.0f, -12.0f, 12.0f);
            if (b == 600) t.set(0.0f, 0.0f, 0.0f);
            float l[kBlock], r[kBlock];
            float x[kBlock];
            for (int i = 0; i < kBlock; ++i) x[i] = l[i] = r[i] = 0.2f * std::sin(6.2831853f * 60.0f * (float)(b * kBlock + i) / kSr);
            const bool ran = t.running();
            t.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) {
                if (b < 100 || !ran) same = same && l[i] == x[i] && r[i] == x[i];
                most = fmaxf(most, fabsf(l[i] - last));
                if (b >= 100) turn = fmaxf(turn, fabsf(l[i] - last));
                last = l[i];
            }
            free = free || (b > 600 && !t.running());
        }
        ok(same && free, "at 0 the sound goes through bit for bit, and after a turn back it stops running");
        ok(turn < 0.2f * 4.0f * 6.2831853f * 60.0f / kSr * 1.3f, "a knob thrown from end to end glides: no step beyond the louder sound's own");
    }
    printf("%s fx_tone\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
