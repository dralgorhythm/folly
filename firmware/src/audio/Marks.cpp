#include "audio/Marks.h"

#include <math.h>

#include "lean/LeanDsp.h"

namespace audio {

static constexpr int kApart = 4410, kFrom = 128, kUntil = 1312;   // samples: 100 ms; judged by its 3 to 30
static constexpr float kLouder = 2.2f, kLouderBy = 0.006f, kBrighter = 1.9f, kBrighterBy = 0.001f;
static constexpr float kForget = 1.0f / 2000.0f;   // a sample: what came before is a third after 45 ms
static constexpr int kKin = 8;   // a sound is low or high among so many
static constexpr float kSame = 0.12f;   // octaves: no gap between two kinds of sound
static constexpr float kLowTo = 8.6f, kMiddleTo = 11.5f;   // log2 Hz (390 and 2,900), when all are of one kind

void Marks::init(float rate) {
    *this = Marks();
    hz_ = lean::fastLog2(rate / 6.2832f);
}

int Marks::block(Strip& strip, const float* x, int frames) {
    float peak = 0.0f, was = last_, all = 0.0f, change = 0.0f;
    const float most = strip.sane();
    for (int i = 0; i < frames; ++i) {
        const float v = x[i] > -most && x[i] < most ? x[i] : 0.0f;
        all += v * v;
        change += (v - was) * (v - was);
        was = v;
        const float a = v < 0.0f ? -v : v;
        if (a > peak) peak = a;
    }
    last_ = was;
    if (since_ < 1 << 20) since_ += frames;
    const float edge = sqrtf(change / (float)frames);
    if (since_ > kApart && strip.sounded() &&
        (peak > kLouder * env_ + kLouderBy || edge > kBrighter * edgeEnv_ + kBrighterBy)) {
        // a block early: where it began
        const uint32_t n = (uint32_t)frames, back = strip.held() < 2 * n ? strip.held() : 2 * n;
        strip.addMark(strip.end() - back);
        since_ = 0;
        all_ = change_ = 0.0f;
        open_ = true;
    }
    env_ = fmaxf(peak, env_ * (1.0f - (float)frames * kForget));
    edgeEnv_ = fmaxf(edge, edgeEnv_ * (1.0f - (float)frames * kForget));
    if (!open_) return 0;
    if (!strip.marks()) {   // emptied meanwhile
        open_ = false;
        return 0;
    }
    Strip::Mark& m = strip.markAt(0);
    if (peak > m.loud) m.loud = peak;
    if (since_ < kFrom) return 0;
    all_ += all;
    change_ += change;
    if (since_ + frames <= kUntil) return 0;
    open_ = false;
    m.bright = hz_ + 0.5f * lean::fastLog2(change_ / (all_ + 1e-12f) + 1e-9f);
    judge(strip);
    return m.number;
}

// Cut at the two widest gaps between them, so a guitar fills all three bands as a mouth does.
Marks::Cuts Marks::cuts(const float* bright, int n) {
    float b[kMost], gap[2] = {kSame, kSame};   // the widest first
    Cuts c;
    if (n > kMost) n = kMost;
    for (int i = 0; i < n; ++i) {
        int at = i;
        for (; at > 0 && b[at - 1] > bright[i]; --at) b[at] = b[at - 1];
        b[at] = bright[i];
    }
    for (int i = 1; i < n; ++i) {
        const float g = b[i] - b[i - 1], at = 0.5f * (b[i] + b[i - 1]);
        if (g > gap[0]) {
            gap[1] = gap[0], c.at[1] = c.at[0];
            gap[0] = g, c.at[0] = at;
        } else if (g > gap[1]) gap[1] = g, c.at[1] = at;
    }
    return c;
}

Strip::Band Marks::Cuts::band(float bright) const {
    if (at[1] > 0.0f) return (Strip::Band)((bright > at[0]) + (bright > at[1]));
    if (at[0] > 0.0f) return bright > at[0] ? Strip::High : Strip::Low;
    return bright < kLowTo ? Strip::Low : bright < kMiddleTo ? Strip::Middle : Strip::High;
}

// The last ones are judged again with each, as a third kind of sound moves the cuts.
void Marks::judge(Strip& strip) {
    float b[kKin];
    int n = 0;
    const int kin = strip.marks() < kKin ? strip.marks() : kKin;
    for (int i = 0; i < kin; ++i)
        if (strip.mark(i).bright > 0.0f) b[n++] = strip.mark(i).bright;
    const Cuts c = cuts(b, n);
    for (int i = 0; i < kin; ++i)
        if (Strip::Mark& m = strip.markAt(i); m.bright > 0.0f) m.band = c.band(m.bright);
}

}   // namespace audio
