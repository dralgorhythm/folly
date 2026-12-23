// The presets of the shared DELAY, REVERB and CHORUS (app/FxPresets.h), through the send section as a song plays them: picking one changes the
// space and not the mix, so what comes back is within kMaxDb of the effect as a new song has it, over hits and notes from low to high.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "app/FxParams.h"
#include "app/FxPresets.h"
#include "fx/FxSection.h"

namespace {
using S = fx::FxSection;
constexpr float kSr = 44100.0f;
constexpr double kMaxDb = 2.0;
constexpr int kBlock = S::kChunk, kFeeds = S::kSounds, kBlocks = (int)(4.0f * kSr) / kBlock, kHit = 22050;

// What comes back, in dB, of four hits half a second apart on one lane: noise (hz 0) or a saw, falling to -60 dB in `sec`
double returned(const app::FxSettings& fx, float hz, float sec) {
    double energy = 1e-12;
    const auto wet = std::make_unique<S>(), dry = std::make_unique<S>();
    app::FxSettings none = fx;
    for (auto& s : none.send) for (auto& v : s) v = 0;
    wet->init(kSr); dry->init(kSr);
    wet->apply(fx, 120); dry->apply(none, 120);
    static float feed[kFeeds][kBlock], feedR[kFeeds][kBlock];
    uint32_t seed = 1;
    for (int b = 0; b < kBlocks; ++b) {
        float out[2][2][kBlock] = {};
        float in[kBlock];
        for (int i = 0; i < kBlock; ++i) {
            const int at = b * kBlock + i;
            const float t = (float)(at % kHit) / kSr;
            seed = seed * 1664525u + 1013904223u;
            const float x = hz > 0.0f ? 2.0f * fmodf(t * hz, 1.0f) - 1.0f : (float)(int32_t)seed / 2147483648.0f;
            in[i] = at < 4 * kHit ? 0.1f * x * expf(-6.9f * t / sec) : 0.0f;
        }
        for (int s = 0; s < 2; ++s) {
            float *l[kFeeds], *r[kFeeds], gain[kFeeds];
            for (int p = 0; p < kFeeds; ++p) {
                l[p] = feed[p]; r[p] = feedR[p]; gain[p] = 1.0f;
                for (int i = 0; i < kBlock; ++i) feed[p][i] = feedR[p][i] = p ? 0.0f : in[i];
            }
            (s ? *dry : *wet).process(l, r, gain, 1u, out[s][0], out[s][1], kBlock);
        }
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kBlock; ++i) { const double d = out[0][c][i] - out[1][c][i]; energy += d * d; }
    }
    return 10.0 * log10(energy);
}

// The middle of what the presets of one effect give over the phrases, beside a new song's
bool level(int view) {
    app::FxSettings base;
    app::defaultFx(base);
    base.slots[0] = (int16_t)view;   // (SlotEffect goes in FxView's order)
    base.slots[1] = view == app::FX_REVERB ? app::SLOT_DELAY : app::SLOT_REVERB;
    base.send[0][0] = 100;
    bool ok = true;
    for (int p = 0; p < app::fxPresets(view); ++p) {
        app::FxSettings fx = base;
        app::setFxPreset(fx, view, p);
        std::vector<double> d;
        for (const float hz : {0.0f, 98.0f, 261.6f, 523.3f}) for (const float sec : {0.08f, 0.5f}) d.push_back(returned(fx, hz, sec) - returned(base, hz, sec));
        std::sort(d.begin(), d.end());
        const double mid = 0.5 * (d[d.size() / 2] + d[(d.size() - 1) / 2]);
        std::printf("%s %-8s %+.1f dB beside a new song's %s\n", fabs(mid) <= kMaxDb ? "  " : "FAIL", app::fxPresetName(view, p), mid, app::fxViewName(view));
        ok &= fabs(mid) <= kMaxDb;
    }
    return ok;
}
}  // namespace

int main() {
    bool ok = true;
    for (const int view : {app::FX_DELAY, app::FX_REVERB, app::FX_CHORUS}) ok &= level(view);
    std::printf("%s fx_presets\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
