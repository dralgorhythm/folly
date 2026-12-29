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
    for (int i = 0; i < frames; ++i) {
        const float v = x[i] > -4.0f && x[i] < 4.0f ? x[i] : 0.0f;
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

// Among the last sounds: cut at the two widest gaps between them, so a guitar fills all three bands as a mouth does.
// The ones before are judged again, as a third kind of sound moves the cuts.
void Marks::judge(Strip& strip) {
    float b[kKin];
    int n = 0;
    const int kin = strip.marks() < kKin ? strip.marks() : kKin;
    for (int i = 0; i < kin; ++i) {
        const float x = strip.mark(i).bright;
        if (x <= 0.0f) continue;
        int at = n++;
        for (; at > 0 && b[at - 1] > x; --at) b[at] = b[at - 1];
        b[at] = x;
    }
    float gap[2] = {kSame, kSame}, cut[2] = {};   // the widest first; a cut of 0: none
    for (int i = 1; i < n; ++i) {
        const float g = b[i] - b[i - 1], at = 0.5f * (b[i] + b[i - 1]);
        if (g > gap[0]) {
            gap[1] = gap[0], cut[1] = cut[0];
            gap[0] = g, cut[0] = at;
        } else if (g > gap[1]) gap[1] = g, cut[1] = at;
    }
    for (int i = 0; i < kin; ++i) {
        Strip::Mark& m = strip.markAt(i);
        if (m.bright <= 0.0f) continue;
        const int over = (cut[0] > 0.0f && m.bright > cut[0]) + (cut[1] > 0.0f && m.bright > cut[1]);
        if (cut[1] > 0.0f) m.band = (uint8_t)over;
        else if (cut[0] > 0.0f) m.band = over ? Strip::High : Strip::Low;
        else m.band = m.bright < kLowTo ? Strip::Low : m.bright < kMiddleTo ? Strip::Middle : Strip::High;
    }
}

}   // namespace audio
