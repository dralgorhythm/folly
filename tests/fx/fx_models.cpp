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
#include "app/FxParams.h"
#include "fx/FxComp.h"
#include "fx/FxDelay.h"
#include "fx/FxReverb.h"

namespace {
constexpr float kSr = 44100.0f, kMaxDb = 1.5f;
constexpr int kBlock = 64, kN = 44100 * 3 / kBlock * kBlock;   // three seconds, in whole blocks

// Four hits, 0.5 s apart: a saw at `hz` (0: noise), falling to -60 dB in `sec`.
std::vector<float> phrase(float hz, float sec) {
    std::vector<float> x((size_t)kN, 0.0f);
    uint32_t seed = 1;
    for (int i = 0; i < 4 * ((int)kSr / 2); ++i) {
        const float t = (float)(i % ((int)kSr / 2)) / kSr;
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

// LORES: a quiet echo is as loud beside its sound as a loud one is, wherever CRUSH stands; its last bits once rounded it to silence. And it ends:
// ten seconds after the last hit, at the most FEEDBACK there is, it has fallen by kEnds at least.
bool crushed() {
    constexpr float kApart = 2.0f, kEnds = 20.0f;   // dB
    bool ok = true;
    const std::vector<float> x = phrase(196.0f, 0.5f);
    const auto echo = [&](float gain, float crush, float feedback, int n, std::vector<float>& l, std::vector<float>& r) {
        auto d = std::make_unique<fx::FxDelay>();
        d->prepare(kSr);
        d->setModel(fx::FxDelay::LORES);
        d->setCharacter(crush);
        d->set(300.0f, feedback, 5000.0f, 0.5f, 0.1f, 150.0f, 1.0f);
        d->wake();
        std::vector<float> in(kBlock);
        l.assign((size_t)n, 0.0f);
        r = l;
        for (int i = 0; i + kBlock <= n; i += kBlock) {
            for (int k = 0; k < kBlock; ++k) in[(size_t)k] = i + k < kN ? gain * x[(size_t)(i + k)] : 0.0f;
            d->process(in.data(), in.data(), &l[(size_t)i], &r[(size_t)i], kBlock);
        }
    };
    std::vector<float> l, r;
    for (const float crush : {0.0f, 0.5f, 0.8f, 0.95f, 1.0f}) {
        double full = 0.0;
        for (const float under : {0.0f, 20.0f, 40.0f}) {
            echo(powf(10.0f, -under / 20.0f), crush, 0.4f, kN, l, r);
            const double db = loud(l, r) + under;
            if (under == 0.0f) full = db;
            const bool in = fabs(db - full) <= kApart;
            std::printf("%s LORES CRUSH %3.0f%%, %2.0f dB down: its echo %+.1f dB beside the loud one's\n", in ? "  " : "FAIL", 100.0f * crush, under, db - full);
            ok &= in;
        }
    }
    const int sec = (int)kSr, n = kN + 10 * sec;
    echo(1.0f, 1.0f, 0.95f, n, l, r);
    const auto second = [&](int at) { return loud({l.begin() + at, l.begin() + at + sec}, {r.begin() + at, r.begin() + at + sec}); };
    const double fell = second(kN - sec) - second(n - sec - kBlock);
    std::printf("%s LORES at FEEDBACK 95%% falls %.1f dB in ten seconds\n", fell >= kEnds ? "  " : "FAIL", fell);
    return ok && fell >= kEnds;
}
}  // namespace

// COMP: every stop of RATIO holds a loud note down further than the one before, and every quarter of RELEASE's turn, the fast one too, lets go sooner or later
// than the next.
bool compHeard() {
    const auto level = [](float ratio, float releaseMs, float gain, bool after) {   // dB of the last 50 ms of a second; `after`: the first 50 ms behind it, 24 dB down
        fx::FxComp c;
        c.prepare(kSr);
        c.set(true, -30.0f, ratio, 5.0f, releaseMs, 0.0f, 1.0f, 60.0f);
        double sum = 0;
        const int loud = (int)kSr, tail = (int)(kSr * 0.05f), total = loud + (after ? tail : 0);
        for (int i = 0; i < total; i += kBlock) {
            float l[kBlock], r[kBlock];
            for (int k = 0; k < kBlock; ++k) l[k] = r[k] = (i + k < loud ? gain : gain / 16.0f) * std::sin(6.2831853f * 500.0f * (float)(i + k) / kSr);
            c.process(l, r, kBlock);
            for (int k = 0; k < kBlock; ++k) if (i + k >= total - tail) sum += l[k] * l[k];
        }
        return 10.0f * std::log10((float)sum / (float)tail + 1e-12f);
    };
    bool ok = true;
    for (int i = 1; i < 9; ++i) ok = ok && level((float)app::compRatio(i), 200.0f, 0.5f, false) < level((float)app::compRatio(i - 1), 200.0f, 0.5f, false) - 0.1f;
    for (float ms = 10.0f; ms < 700.0f; ms *= 3.16f) ok = ok && level(4.0f, ms, 0.5f, true) > level(4.0f, ms * 3.16f, 0.5f, true) + 0.3f;
    return ok;
}

// ROOM's EARLY: each half of its turn brings the first 45 ms behind a click up.
bool earlyHeard() {
    float was = -1e9f;
    for (const float early : {0.0f, 0.5f, 1.0f}) {
        auto fx = std::make_unique<fx::FxReverb>();
        fx->prepare(kSr);
        fx->setModel(fx::FxReverb::ROOM);
        fx->setCharacter(early);
        fx->set(0.5f, 1.0f, 8000.0f, 0.0f, 1.0f, 0.0f, 20.0f, 1.0f);
        float in[kBlock] = {1.0f}, l[kBlock], r[kBlock];
        double sum = 0;
        for (int i = 0; i < (int)(kSr * 0.045f); i += kBlock) {
            fx->process(in, l, r, kBlock);
            in[0] = 0.0f;
            for (int k = 0; k < kBlock; ++k) sum += l[k] * l[k] + r[k] * r[k];
        }
        const float now = 10.0f * std::log10((float)sum + 1e-12f);
        if (now < was + 1.5f) return false;
        was = now;
    }
    return true;
}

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
    if (e.empty() && !crushed()) e = "LORES loses a quiet echo, or holds one for good";
    if (e.empty() && !compHeard()) e = "a stop of COMP's RATIO or RELEASE is not heard";
    if (e.empty() && !earlyHeard()) e = "ROOM's EARLY is not heard";
    std::printf("%s fx_models%s%s\n", e.empty() ? "ok" : "FAIL", e.empty() ? "" : ": ", e.c_str());
    return e.empty() ? 0 : 1;
}
