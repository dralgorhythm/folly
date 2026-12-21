// The engines (Drum, Metal, FM, Modal, String, PRISM, Grain) and the COLOUR stage on the host: cost per voice-sample for each preset, re-struck on every 16th at 140 BPM, rendered in
// 32-sample blocks as two 16-sample segments (the audio ISR's block, the contract's largest segment). Optionally writes an audition WAV.
//   engine_cost [SECONDS] [AUDITION.wav]
// Host numbers are relative: compare with tests/build/lean_bench -1 60 SECONDS x.wav (the plain lean voice = 1 u) on the same machine, and
// for instructions run both under valgrind --tool=callgrind (see the PR / ledger line). No board ratio yet (K3 measures it).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../tests/engines/EngineHost.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"

using namespace engines;
using enginehost::kSr;

static void colourDefaults(int16_t* v) { for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def; }

// Each preset of one engine, re-struck on every 16th: host ns per sounding voice-sample and the engine's own cost() for it.
template <class Preset>
static void costPresets(const EngineDesc& d, const Preset* presets, int count, int blocks, int step) {
    const char* only = std::getenv("ENGINE_COST_ONLY");   // one preset (for callgrind's instruction counts per preset)
    for (int p = 0; p < count; ++p) {
        if (only && std::strcmp(only, presets[p].name) != 0) continue;
        enginehost::Lane L(d, presets[p].v);
        float buf[32];
        double ns = 0, vs = 0, peak = 0;
        int next = 0;
        for (int b = 0; b < blocks; ++b) {
            std::memset(buf, 0, sizeof buf);
            const int t0 = b * 32;
            if (t0 >= next) { L.strike(127); next += step; }
            const auto a = std::chrono::steady_clock::now();
            const uint32_t alive = L.render(buf, 32);
            ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count();
            vs += alive ? 32 : 0;
            for (float x : buf) peak = std::fmax(peak, std::fabs(x));
        }
        std::printf("%-10s %10.2f %10.2f %8.2f %12.3f\n", presets[p].name, ns / vs, vs / kSr, d.cost(L.patch), peak);
    }
}

int main(int argc, char** argv) {
    const double seconds = argc > 1 ? atof(argv[1]) : 10.0;
    const int blocks = (int)(seconds * kSr / 32), step = (int)lround(60.0 / 140.0 / 4.0 * kSr);
    std::printf("%-10s %10s %10s %8s %12s\n", "preset", "ns/vsample", "voice-sec", "est u", "peak");
    costPresets(drum::kDesc, drum::kPresets, drum::kPresetCount, blocks, step);
    costPresets(metal::kDesc, metal::kPresets, metal::kPresetCount, blocks, step);
    costPresets(fm::kDesc, fm::kPresets, fm::kPresetCount, blocks, step);
    costPresets(modal::kDesc, modal::kPresets, modal::kPresetCount, blocks, step);
    costPresets(string::kDesc, string::kPresets, string::kPresetCount, blocks, step);
    costPresets(prism::kDesc, prism::kPresets, prism::kPresetCount, blocks, step);
    costPresets(grain::kDesc, grain::kPresets, grain::kPresetCount, blocks, step);
    // COLOUR: neutral (gain only) and busy (filter + envelope + drive), per lane-sample, mono in, stereo out
    const char* kinds[] = {"neutral", "filter", "drive", "bits", "rate", "busy"};
    for (int busy = 0; busy < 6; ++busy) {
        int16_t v[colour::kParams];
        colourDefaults(v);
        if (busy == 1) { v[colour::FILTER] = -300; v[colour::RESO] = 500; v[colour::ENV] = 600; }
        if (busy == 2) v[colour::DRIVE] = 400;
        if (busy == 3) v[colour::BITS] = 500;
        if (busy == 4) v[colour::RATE] = 500;
        if (busy == 5) { v[colour::FILTER] = -300; v[colour::RESO] = 500; v[colour::ENV] = 600; v[colour::DRIVE] = 400; v[colour::PAN] = 300; }
        colour::Patch cp; colour::State cs;
        colour::compile(v, kSr, cp);
        colour::reset(cs);
        std::vector<float> in(32), l(32), r(32);
        for (int i = 0; i < 32; ++i) in[(size_t)i] = 0.5f * std::sin(0.1f * i);
        double ns = 0;
        for (int b = 0; b < blocks; ++b) {
            if (b % 147 == 0) colour::hit(cs, cp, 1.0f);
            const auto a = std::chrono::steady_clock::now();
            colour::process(cs, cp, kSr, in.data(), nullptr, l.data(), r.data(), 32);
            ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count();
        }
        std::printf("COLOUR %-7s %6.2f ns per lane-sample  cost() %.2f u\n", kinds[busy], ns / ((double)blocks * 32), colour::cost(cp));
    }
    {   // an idle lane (voices silent, tail settled): the cost the governor sees should be nothing
        int16_t v[colour::kParams];
        colourDefaults(v);
        v[colour::FILTER] = -300; v[colour::DRIVE] = 400;
        colour::Patch cp; colour::State cs;
        colour::compile(v, kSr, cp);
        colour::reset(cs);
        float l[32], r[32];
        const auto a = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) colour::process(cs, cp, kSr, nullptr, nullptr, l, r, 32);
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count();
        std::printf("COLOUR idle    %6.3f ns per lane-sample\n", ns / ((double)blocks * 32));
    }
    if (argc > 2) {   // the audition: two bars of a groove, then each preset alone, stereo, through COLOUR
        const int bar = 16 * step, n = bar * 4;
        std::vector<float> outL((size_t)n, 0.0f), outR((size_t)n, 0.0f);
        struct Part { const char* preset; const char* pattern; int16_t filter, pan; uint8_t lane; bool metal; };
        const Part parts[] = {
            {"KICK",  "x...x...x...x...", 0, 0, 0, false},
            {"SNARE", "....x.......x..x", 0, -150, 1, false},
            {"CLAP",  "....x.......x...", 150, 200, 2, false},
            {"TOM",   "..........x..x.x", 0, -300, 3, false},
            {"CLOSED HAT", "x.x.x.x.x.x.x.x.", 0, 250, 4, true},
            {"OPEN HAT",   "..x...x...x...x.", 0, 250, 7, true},
            {"COWBELL",    "...x.....x....x.", 0, -250, 5, true},
            {"CYMBAL",     "x...............", 0, 350, 6, true},
        };
        for (const Part& pt : parts) {
            enginehost::Lane L(pt.metal ? metal::kDesc : drum::kDesc, pt.metal ? metal::findPreset(pt.preset)->v : drum::findPreset(pt.preset)->v, pt.lane);
            int16_t cv[colour::kParams];
            colourDefaults(cv);
            cv[colour::FILTER] = pt.filter; cv[colour::PAN] = pt.pan;
            colour::Patch cp; colour::State cs;
            colour::compile(cv, kSr, cp);
            colour::reset(cs);
            std::vector<enginehost::Hit> hits;
            for (int b = 0; b < 2; ++b)
                for (int s = 0; s < 16; ++s)
                    if (pt.pattern[s] == 'x') hits.push_back({b * bar + s * step, (uint8_t)(s % 4 == 0 ? 120 : 100), 60});
            // then the preset alone, once, a beat apart per lane from bar 3
            hits.push_back({2 * bar + pt.lane * (bar / 4), 127, 60});
            const std::vector<float> dry = enginehost::play(L, hits, n);
            colour::process(cs, cp, kSr, dry.data(), nullptr, outL.data(), outR.data(), n);
        }
        double pk = 0;   // normalise the mix to -3 dBFS: four lanes summed run past full scale where hits overlap
        for (int i = 0; i < n; ++i) pk = std::fmax(pk, std::fmax(std::fabs(outL[(size_t)i]), std::fabs(outR[(size_t)i])));
        const float g = pk > 0 ? (float)(0.7071 / pk) : 1.0f;
        FILE* f = std::fopen(argv[2], "wb");
        if (!f) return 1;
        const uint32_t bytes = (uint32_t)n * 4, sr = (uint32_t)kSr, br = sr * 4, riff = 36 + bytes, fl = 16;
        const uint16_t pcm = 1, ch = 2, al = 4, bits = 16;
        std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fl, 4, 1, f);
        std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f);
        std::fwrite(&al, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
        for (int i = 0; i < n; ++i) {
            const int16_t a = (int16_t)lrintf(std::fmax(-1.f, std::fmin(1.f, g * outL[(size_t)i])) * 32767.f);
            const int16_t b = (int16_t)lrintf(std::fmax(-1.f, std::fmin(1.f, g * outR[(size_t)i])) * 32767.f);
            std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f);
        }
        std::fclose(f);
        std::printf("wrote %s (mix peak %.2f dBFS before the -3 dBFS normalise)\n", argv[2], 20.0 * std::log10(pk));
    }
    return 0;
}
