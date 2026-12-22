// The effect-model registries (fx/FxDelay.h kDelayModels, fx/FxReverb.h kReverbModels) held to their committed, append-only id lists in tests/core/ids: a project stores a
// model as its index, so a row may only ever be appended (check_ids.py holds each file to main's). And the models' levels: a new model changes the
// space, not the mix, so each one's return is within kMaxDb of the reference model's (DIGITAL, PLATE) over plucks and noise hits up the keyboard.
#include <math.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "fx/FxDelay.h"
#include "fx/FxReverb.h"

namespace {
constexpr float kSr = 48000.0f, kMaxDb = 1.5f;
constexpr int kN = 48000 * 3, kBlock = 64;

// Four hits, 0.5 s apart: a saw at `hz` (0: noise), falling to -60 dB in `sec`.
std::vector<float> phrase(float hz, float sec) {
    std::vector<float> x((size_t)kN, 0.0f);
    uint32_t seed = 1;
    for (int i = 0; i < 4 * 24000; ++i) {
        const float t = (float)(i % 24000) / kSr;
        seed = seed * 1664525u + 1013904223u;
        const float saw = 2.0f * fmodf(t * hz, 1.0f) - 1.0f, noise = (float)(int32_t)seed / 2147483648.0f;
        x[(size_t)i] = 0.2f * (hz > 0.0f ? saw : noise) * expf(-6.9f * t / sec);
    }
    return x;
}
double loud(const std::vector<float>& l, const std::vector<float>& r) {
    double s = 1e-15;
    for (size_t i = 0; i < l.size(); ++i) s += (double)l[i] * l[i] + (double)r[i] * r[i];
    return 10.0 * log10(s);
}
template <class Fx, class Play>
bool level(const fx::ModelDef* defs, int n, int ref, Play play) {   // the median over the phrases, model by model
    std::vector<std::vector<double>> db((size_t)n);
    for (const float hz : {0.0f, 65.4f, 98.0f, 130.8f, 196.0f, 261.6f, 392.0f, 523.3f, 784.0f})
        for (const float sec : {0.08f, 0.5f}) {
            const std::vector<float> x = phrase(hz, sec);
            for (int m = 0; m < n; ++m) {
                auto fx = std::make_unique<Fx>();
                fx->prepare(kSr);
                fx->setModel(m);
                fx->setCharacter(defs[m].characterDef);
                std::vector<float> l((size_t)kN), r((size_t)kN);
                play(*fx, x, l, r);
                db[(size_t)m].push_back(loud(l, r));
            }
        }
    bool ok = true;
    for (int m = 0; m < n; ++m) {
        std::vector<double> d;
        for (size_t i = 0; i < db[0].size(); ++i) d.push_back(db[(size_t)m][i] - db[(size_t)ref][i]);
        std::sort(d.begin(), d.end());
        const double mid = 0.5 * (d[d.size() / 2] + d[(d.size() - 1) / 2]);
        const bool in = fabs(mid) <= kMaxDb;
        std::printf("%s %-9s %+.1f dB beside %s\n", in ? "  " : "FAIL", defs[m].name, mid, defs[ref].name);
        ok &= in;
    }
    return ok;
}
}  // namespace

int main() {
    const bool delays = level<fx::FxDelay>(fx::kDelayModels, fx::kDelayModelCount, fx::FxDelay::DIGITAL, [](fx::FxDelay& d, const std::vector<float>& x, std::vector<float>& l, std::vector<float>& r) {
        d.set(300.0f, 0.4f, 5000.0f, 0.5f, 0.1f, 150.0f, 1.0f);   // app/FxParams.cpp's defaults, as the reverb's below
        d.wake();
        for (int i = 0; i < kN; i += kBlock) d.process(&x[(size_t)i], &x[(size_t)i], &l[(size_t)i], &r[(size_t)i], kBlock);
    });
    const bool reverbs = level<fx::FxReverb>(fx::kReverbModels, fx::kReverbModelCount, fx::FxReverb::PLATE, [](fx::FxReverb& v, const std::vector<float>& x, std::vector<float>& l, std::vector<float>& r) {
        v.set(0.6f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
        v.wake();
        for (int i = 0; i < kN; i += kBlock) v.process(&x[(size_t)i], &l[(size_t)i], &r[(size_t)i], kBlock);
    });
    std::vector<IdRow> d, r;
    for (int i = 0; i < fx::kDelayModelCount; ++i) d.push_back({std::to_string(i), fx::kDelayModels[i].name});
    for (int i = 0; i < fx::kReverbModelCount; ++i) r.push_back({std::to_string(i), fx::kReverbModels[i].name});
    std::string e = checkIdList(std::string(DBOY_IDS_DIR) + "/delay_models.ids", d);
    if (e.empty()) e = checkIdList(std::string(DBOY_IDS_DIR) + "/reverb_models.ids", r);
    if (e.empty() && !(delays && reverbs)) e = "a model is louder or quieter than the rest: set its level (fx/FxModels.h)";
    std::printf("%s fx_models%s%s\n", e.empty() ? "ok" : "FAIL", e.empty() ? "" : ": ", e.c_str());
    return e.empty() ? 0 : 1;
}
