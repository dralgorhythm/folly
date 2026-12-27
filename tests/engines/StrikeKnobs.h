// The shared exciter's knobs (engines/Exciter.h) as MODAL and STRING hold them: one set of checks, run by each engine's test on its own presets.
#pragma once
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/Exciter.h"
#include "engines/Registry.h"

struct StrikeKnobs { int hardness, noise, burst, bounce, rise, scatter, tone; };

inline double loudest(const std::vector<float>& y, int from, int to) {
    double m = 0;
    for (int i = from; i < to && i < (int)y.size(); ++i) m = std::fmax(m, std::fabs((double)y[(size_t)i]));
    return m;
}
inline std::vector<float> struckAt(const engines::EngineDesc& d, const int16_t* v, core::Tick tick, int n) {
    enginehost::Lane L(d, v);
    L.tick = tick;
    return enginehost::play(L, {{0, 127, 60}}, n);
}

// `dry`: a preset that rings shortly, so each fall stands alone.
inline void testStrikeKnobs(const engines::EngineDesc& d, const StrikeKnobs& k, const char* dry) {
    std::vector<int16_t> v0(engines::presetValues(d, dry), engines::presetValues(d, dry) + d.nParams);
    const auto with = [&](std::initializer_list<std::pair<int, int>> set) { std::vector<int16_t> v = v0; for (const auto& s : set) v[(size_t)s.first] = (int16_t)s.second; return v; };
    // BOUNCE: every fall is where Falls says, louder than the ring before it and softer than the fall before
    {
        const std::vector<float> y = enginehost::hitOnce(d, with({{k.bounce, 1000}}).data(), ms(1200));
        const engines::exciter::Falls f = engines::exciter::fallsOf(1.0f, 1.0f);
        double at = 0, gap = f.gapMs, last = loudest(y, 0, ms(20));
        for (int i = 0; i < 3; ++i) {
            at += gap; gap *= f.keeps;
            const double before = loudest(y, ms(at - 15), ms(at - 1)), here = loudest(y, ms(at - 1), ms(at + 15));
            CHECK(here > 1.5 * before);
            CHECK(here < 0.95 * last && here > 0.4 * last);
            last = here;
        }
    }
    // RISE: the hit is all there after it. Its peak eases down as the swell outlasts the ring, and its power still grows: it is not a volume knob
    for (const int rise : {60, 200, 500})
        for (int p = 0; p < d.presets.count; ++p) {
            std::vector<int16_t> v(d.presets.values(p), d.presets.values(p) + d.nParams);
            const double snap = peakOf(enginehost::hitOnce(d, v.data(), ms(400)));
            v[(size_t)k.rise] = (int16_t)rise;
            const std::vector<float> y = enginehost::hitOnce(d, v.data(), ms(rise + 400));
            CHECK_IN(20 * std::log10(peakOf(y) / snap), -8, 5, "a hit that leans in against one that snaps, dB");
            CHECK(loudest(y, 0, ms(rise * 0.25)) < 0.5 * peakOf(y));
            CHECK(loudest(y, ms(rise * 0.7), ms(rise + 60)) > 0.95 * peakOf(y));
        }
    // SCATTER: another tick lands elsewhere, the same one in the same place, and none at 0
    {
        const auto v = with({{k.scatter, 1000}});
        CHECK(struckAt(d, v.data(), 96, ms(100)) == struckAt(d, v.data(), 96, ms(100)));
        CHECK(struckAt(d, v.data(), 96, ms(100)) != struckAt(d, v.data(), 120, ms(100)));
        CHECK(struckAt(d, v0.data(), 96, ms(100)) == struckAt(d, v0.data(), 120, ms(100)));
    }
    // NOISE TONE: darker below, brighter above, and no louder than it was by more than a little
    {
        double c[3], pk[3];
        for (int i = 0; i < 3; ++i) {
            const std::vector<float> y = enginehost::hitOnce(d, with({{k.noise, 1000}, {k.burst, 80}, {k.hardness, 500}, {k.tone, (i - 1) * 1000}}).data(), ms(200));
            c[i] = centroid(y, ms(200));
            pk[i] = 20 * std::log10(peakOf(y));
        }
        CHECK_IN(c[0] / c[1], 0, 0.97, "NOISE TONE down, its centroid");
        CHECK_IN(c[2] / c[1], 1.03, 99, "NOISE TONE up, its centroid");
        CHECK_IN(pk[0] - pk[1], -5, 5, "NOISE TONE down, dB");
        CHECK_IN(pk[2] - pk[1], -5, 5, "NOISE TONE up, dB");
    }
    // all of it at once: clean, bounded, over in the time tail() says, and where the host cuts a block never moves a sample
    for (int p = 0; p < d.presets.count; ++p) {
        std::vector<int16_t> v(d.presets.values(p), d.presets.values(p) + d.nParams);
        v[(size_t)k.bounce] = 700; v[(size_t)k.rise] = 90; v[(size_t)k.scatter] = 1000; v[(size_t)k.tone] = 500;
        enginehost::Lane a(d, v.data()), b(d, v.data());
        const std::vector<enginehost::Hit> hits = {{0, 127, 60}, {ms(130), 60, 67}, {ms(150), 127, 48}};
        const std::vector<float> x = enginehost::play(a, hits, ms(900)), y = enginehost::play(b, hits, ms(900), {1, 7, 32, 5, 19});
        CHECK(allClean(x));
        CHECK(x == y);
        CHECK_IN(peakOf(x), 0, 1.4, "three hits that rub and bounce, on top of each other");
        CHECK_IN(decay60(enginehost::hitOnce(d, v.data(), ms(8000))) / d.tail(a.patch), 0.8, 1.15, "the ring against tail()");
    }
}
