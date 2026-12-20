// PITCH (fx/FxDelay.h, model 5): repeats stay on the TIME grid (the shifter's mean delay is taken back out of the loop), and INTERVAL turned to
// 0 while it plays leaves one tap in the loop, not two half a window apart (a comb and a flam on every repeat).
#include <cmath>
#include <cstdio>
#include <vector>

#include "fx/FxDelay.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;          // count-ok: the section's chunk
constexpr float kTimeMs = 200.0f;   // the delay time under test
constexpr int kRepeats = 4;         // count-ok: repeats checked

// renders `seconds`, input from `in(t)`, appends the left wet output
void render(fx::FxDelay& d, std::vector<float>& out, float seconds, int& t, float (*in)(int)) {
    float il[kBlock], ir[kBlock], ol[kBlock], orr[kBlock];
    for (int b = 0; b < (int)(seconds * kSr) / kBlock; ++b) {
        for (int i = 0; i < kBlock; ++i, ++t) il[i] = ir[i] = in(t);
        d.process(il, ir, ol, orr, kBlock);
        out.insert(out.end(), ol, ol + kBlock);
    }
}
float silence(int) { return 0.0f; }
float tone(int t) { return 0.3f * sinf(6.2831853f * 330.0f / kSr * (float)t); }
int clickAt = 0;
float click(int t) { return t == clickAt ? 1.0f : 0.0f; }

// for each repeat k (1..kRepeats) of a click at `at`: the peak's offset from k x TIME, and the largest other peak within half a window
int checkRepeats(const std::vector<float>& y, int at, const char* what) {
    const int T = (int)(kTimeMs * 0.001f * kSr);
    int fails = 0;
    for (int k = 1; k <= kRepeats; ++k) {
        const int c = at + k * T;
        int arg = c;
        float pk = 0.0f;
        for (int i = c - 1000; i <= c + 1000; ++i) if (fabsf(y[(size_t)i]) > pk) { pk = fabsf(y[(size_t)i]); arg = i; }
        float other = 0.0f;
        for (int i = c - 1000; i <= c + 1000; ++i) if (std::abs(i - arg) > 64) other = fmaxf(other, fabsf(y[(size_t)i]));
        const bool ok = std::abs(arg - c) <= 4 && other < 0.15f * pk;   // count-ok: samples of slack (the loop filters smear the click)
        std::printf("%s repeat %d: %+d samples off TIME, second tap %.0f%% %s\n", what, k, arg - c, 100.0f * other / pk, ok ? "ok" : "FAIL");
        fails += ok ? 0 : 1;
    }
    return fails;
}
}  // namespace

int main() {
    int fails = 0;
    {   // INTERVAL 0 from the start: the repeats land on the grid
        fx::FxDelay d;
        d.prepare(kSr);
        d.set(kTimeMs, 0.6f, 20000.0f, 0.0f, 0.0f, 20.0f, 1.0f);
        d.setModel(fx::FxDelay::PITCH);
        d.setCharacter(0.5f);   // the middle stop: 0 semitones
        d.wake();
        std::vector<float> y;
        int t = 0;
        render(d, y, 0.2f, t, silence);
        clickAt = t;
        render(d, y, 1.2f, t, click);
        fails += checkRepeats(y, clickAt, "INTERVAL 0");
    }
    {   // +12 while a tone plays, then 0: the heads park, one tap, still on the grid
        fx::FxDelay d;
        d.prepare(kSr);
        d.set(kTimeMs, 0.0f, 20000.0f, 0.0f, 0.0f, 20.0f, 1.0f);
        d.setModel(fx::FxDelay::PITCH);
        d.wake();   // INTERVAL at its default, +12
        std::vector<float> y;
        int t = 0;
        render(d, y, 0.513f, t, tone);   // stops the heads mid-window (not on a wrap)
        d.setCharacter(0.5f);
        render(d, y, 0.6f, t, silence);   // the old echo goes; the heads run on to their wrap
        d.set(kTimeMs, 0.6f, 20000.0f, 0.0f, 0.0f, 20.0f, 1.0f);
        render(d, y, 0.2f, t, silence);   // the feedback glides up
        clickAt = t;
        render(d, y, 1.2f, t, click);
        fails += checkRepeats(y, clickAt, "+12 then 0");
    }
    std::printf("%s fx_pitch\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
