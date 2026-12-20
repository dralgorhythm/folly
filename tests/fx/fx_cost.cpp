// The effects section on the stress scene (app::makeStressProject: seven parts, every one sounding on every 16th at 140 BPM, delay and
// reverb sends at 40 on each), in the board's effects configuration (float DSP, FX_HALF_RATE as built). Writes the section's output so
// a change can be compared with the build before it, and times FxSection::process.
//   fx_cost SECONDS [OUT.f32]   a cost run (callgrind: --toggle-collect='fx::FxSection::process*' for instructions per sample)
//   fx_cost --check             the render gate (ctest fx_render): 3 s against tests/fx/golden/stress.f32, three windows, SNR >= 60 dB
//   DBOY_UPDATE_GOLDEN=1 fx_cost --check   rewrites the golden (a line in docs/CHANGE_MANIFEST.md)
// The scene moves a send at 1 s (part 0's delay to 90, part 3's reverb to 0), so the smoothed path is in the render too.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifndef FX_COST_ARM
#define FX_COST_ARM 0
#endif

#include "app/FxParams.h"
#include "fx/FxSection.h"

#if FX_COST_ARM   // tests/fx/fx_cost_arm.sh: QEMU's SysTick under -icount shift=0 ticks once per 40 instructions (a 25 MHz clock, 1 ns each)
static inline uint32_t ticks() { return *(volatile uint32_t*)0xE000E018; }
static void startTicks() { *(volatile uint32_t*)0xE000E014 = 0xFFFFFF; *(volatile uint32_t*)0xE000E018 = 0; *(volatile uint32_t*)0xE000E010 = 5; }
#endif

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;   // the audio ISR's block (DBOY_AUDIO_BLOCK)
constexpr int P = fx::FxSection::kSounds;

// a part's hit: a decaying tone plus noise, a different pitch per part, struck on every 16th (the stress scene's rhythm)
struct Hit {
    float ph = 0.0f, inc = 0.0f, env = 0.0f;
    uint32_t rng = 1;
    float next() {
        rng = rng * 1664525u + 1013904223u;
        const float n = (float)(int32_t)rng * (1.0f / 2147483648.0f);
        ph += inc;
        if (ph > 1.0f) ph -= 1.0f;
        const float s = env * (0.6f * (2.0f * ph - 1.0f) + 0.2f * n);
        env *= 0.9997f;
        return s;
    }
};
}  // namespace

constexpr int kWindowFrames = 4096;
constexpr double kTolDb = 60.0;

double snrDb(const std::vector<float>& ref, const std::vector<float>& got) {
    if (ref.size() != got.size()) return -INFINITY;
    double sig = 0, err = 0;
    for (size_t i = 0; i < ref.size(); ++i) { sig += (double)ref[i] * ref[i]; err += ((double)ref[i] - got[i]) * ((double)ref[i] - got[i]); }
    if (err == 0) return INFINITY;
    return sig == 0 ? -INFINITY : 10 * log10(sig / err);
}

int check(const std::vector<float>& lr, int model, int rmodel) {
    const size_t frames = lr.size() / 2;
    std::vector<float> w;
    for (double at : {0.1, 0.5, 0.9}) {
        const size_t f0 = (size_t)(at * (double)(frames - kWindowFrames));
        for (size_t f = f0; f < f0 + kWindowFrames; ++f) { w.push_back(lr[2 * f]); w.push_back(lr[2 * f + 1]); }
    }
    for (float v : lr) if (!std::isfinite(v)) { std::printf("FAIL fx_render: a non-finite sample\n"); return 1; }
    // one golden per delay model: the default (model 0) keeps the original name
    const std::string path = std::string(DBOY_FX_GOLDEN_DIR) + (model    ? "/stress_delay" + std::to_string(model) + ".f32"
                                                                : rmodel ? "/stress_reverb" + std::to_string(rmodel) + ".f32"
                                                                         : "/stress.f32");
    if (std::getenv("DBOY_UPDATE_GOLDEN")) {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return 1;
        std::fwrite(w.data(), sizeof(float), w.size(), f);
        std::fclose(f);
        std::printf("wrote %s\n", path.c_str());
        return 0;
    }
    std::vector<float> ref(w.size());
    FILE* f = std::fopen(path.c_str(), "rb");
    const size_t got = f ? std::fread(ref.data(), sizeof(float), ref.size(), f) : 0;
    if (f) std::fclose(f);
    if (got != ref.size()) { std::printf("FAIL fx_render: no golden at %s\n", path.c_str()); return 1; }
    const double snr = snrDb(ref, w);
    const bool ok = snr >= kTolDb;
    std::printf("%s fx_render: SNR %.1f dB against the golden (passes at %.0f dB)\n", ok ? "ok" : "FAIL", snr, kTolDb);
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
#if FX_COST_ARM
    const double seconds = FX_COST_SECONDS;   // (semihosting passes no arguments here)
#ifdef FX_COST_OUT
    const char* outPath = FX_COST_OUT;   // fx_cost_arm.sh OUT.f32: the M7's own render, to compare two builds as the board computes them
#else
    const char* outPath = nullptr;
#endif
    const bool checking = false;
#ifndef FX_COST_DELAY_MODEL
#define FX_COST_DELAY_MODEL 0
#endif
    const int model = FX_COST_DELAY_MODEL;   // fx_cost_arm.sh FX_COST_DELAY_MODEL=1 PINGPONG, 2 TAPE, 3 LORES, 4 REVERSE, 5 PITCH
#ifndef FX_COST_REVERB_MODEL
#define FX_COST_REVERB_MODEL 0
#endif
    const int rmodel = FX_COST_REVERB_MODEL;   // FX_COST_REVERB_MODEL=1 PLATE, 2 ROOM
#else
    const bool checking = argc > 1 && std::strcmp(argv[1], "--check") == 0;
    const double seconds = checking ? 3.0 : argc > 1 ? atof(argv[1]) : 10.0;
    const char* outPath = !checking && argc > 2 ? argv[2] : nullptr;
    // --check [DELAY [REVERB]] or SECONDS OUT [DELAY [REVERB]]: the models (fx/FxDelay.h kDelayModels, fx/FxReverb.h kReverbModels)
    const int at = checking ? 2 : 3;
    const int model = argc > at ? atoi(argv[at]) : 0, rmodel = argc > at + 1 ? atoi(argv[at + 1]) : 0;
#endif
    static fx::FxSection fxs;
#if FX_COST_ARM
    startTicks();
#endif
    fxs.init(kSr);
    app::FxSettings s;
    app::defaultFx(s);
#ifndef FX_COST_SENDS
#define FX_COST_SENDS 3   // bit 0 the delay, bit 1 the reverb: one effect alone splits the section's cost (fx_cost_arm.sh -DFX_COST_SENDS=1)
#endif
#ifdef FX_COST_COMP
    s.comp[0] = 1;   // COMP ACTIVE at its defaults (fx_cost_arm.sh FX_COST_COMP=1)
#endif
    for (int p = 0; p < P; ++p) { s.send[p][0] = (FX_COST_SENDS & 1) ? 40 : 0; s.send[p][1] = (FX_COST_SENDS & 2) ? 40 : 0; }
    fxs.apply(s, 140);
    fxs.setDelayModel(model);   // picked before any sound: lands at once, no dip
    fxs.setReverbModel(rmodel);
#ifdef FX_COST_PROBE
    fxs.setReverbProbe(FX_COST_PROBE);   // the board's K2 short-lines row, counted here first (fx_cost_arm.sh, FX_COST_PROBE=1)
#endif
    const int step = (int)lround(60.0 / 140.0 / 4.0 * kSr);
    Hit hit[P];
    for (int p = 0; p < P; ++p) { hit[p].inc = (55.0f * (float)(p + 2)) / kSr; hit[p].rng = 1u + (uint32_t)p * 7919u; }
    static float bl[P][kBlock], br[P][kBlock];
    float* pl[P];
    float* pr[P];
    for (int p = 0; p < P; ++p) { pl[p] = bl[p]; pr[p] = br[p]; }
    const float gain[P] = {0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.8f};
    const long blocks = (long)(seconds * kSr / kBlock);
    std::vector<float> out;
    if (outPath || checking) out.reserve((size_t)blocks * kBlock * 2);
    double ns = 0.0;
    long clock = 0, next = 0;
    float outL[kBlock], outR[kBlock];
    for (long b = 0; b < blocks; ++b) {
        if (b == (long)(kSr / kBlock)) { s.send[0][0] = (FX_COST_SENDS & 1) ? 90 : 0; s.send[3][1] = 0; fxs.apply(s, 140); }
        for (int i = 0; i < kBlock; ++i, ++clock) {
            if (clock >= next) { for (Hit& h : hit) h.env = 0.5f; next += step; }
            for (int p = 0; p < P; ++p) { const float x = hit[p].next(); bl[p][i] = x; br[p][i] = 0.9f * x; }
        }
        for (int i = 0; i < kBlock; ++i) outL[i] = outR[i] = 0.0f;
#if FX_COST_ARM
        const uint32_t a = ticks();
        fxs.process(pl, pr, gain, (1u << P) - 1, outL, outR, kBlock);
        ns += (double)((a - ticks()) & 0xFFFFFF) * 40.0;   // instructions
#else
        const auto a = std::chrono::steady_clock::now();
        fxs.process(pl, pr, gain, (1u << P) - 1, outL, outR, kBlock);
        ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count();
#endif
        if (outPath || checking) for (int i = 0; i < kBlock; ++i) { out.push_back(outL[i]); out.push_back(outR[i]); }
    }
    std::printf("fx_cost half_rate=%d %.1f s: %.2f %s/sample  delay %s reverb %s\n", FX_HALF_RATE, seconds, ns / ((double)blocks * kBlock), FX_COST_ARM ? "M7 instructions" : "ns",
                fxs.asleep(fx::FxSection::DELAY) ? "asleep" : "awake", fxs.asleep(fx::FxSection::REVERB) ? "asleep" : "awake");
    if (checking) return check(out, model, rmodel);
    if (outPath) {
        FILE* f = std::fopen(outPath, "wb");
        if (!f) return 1;
        std::fwrite(out.data(), sizeof(float), out.size(), f);
        std::fclose(f);
    }
    return 0;
}
