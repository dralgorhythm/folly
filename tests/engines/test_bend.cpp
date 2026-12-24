// C3's bend (ModIn::bend, octaves; W100): the MIDI wheel's, and what a mover on PITCH adds. One test over every engine, by its kBends flag:
//   - an engine without the flag changes no sample for any bend;
//   - an engine with it moves a note that already sounds: the spectrum after the bend is the unbent one's, moved along by the bend, within
//     25 cents;
//   - a bend gliding between its ends, past what the wheel asks, stays clean on every preset.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/Registry.h"

using namespace engines;
using namespace enginehost;

namespace {

constexpr int kBefore = kSeg * 64, kAfter = 16384;   // the bend comes 23 ms into the note; what follows is what is measured

// A held note, bent by `oct` from kBefore on: what it plays from there.
std::vector<float> bent(const EngineDesc& d, const int16_t* v, float oct) {
    Lane L(d, v);
    NoteEvent ev{};
    ev.step = core::kNoStep; ev.note = 60; ev.vel = 127; ev.ratchet = 1; ev.gate = 96;
    d.start(L.voice, L.patch, ev, L.ctx);
    std::vector<float> first((size_t)kBefore, 0.0f), x((size_t)kAfter, 0.0f);
    L.render(first.data(), kBefore);
    L.mod.bend = oct;
    L.render(x.data(), kAfter);
    return x;
}

// The spectrum over log frequency, 10 cents a bin from 60 Hz, as the ear weighs it: the square root of the magnitude.
constexpr double kLow = 60.0, kBinCents = 10.0;
constexpr int kBins = 800;
std::vector<double> logSpectrum(std::vector<float> x) {
    for (size_t i = 0; i < x.size(); ++i) x[i] *= (float)(0.5 - 0.5 * std::cos(2.0 * M_PI * (double)i / (double)x.size()));
    std::vector<std::complex<double>> a(4 * x.size());
    for (size_t i = 0; i < x.size(); ++i) a[i] = x[i];
    fft(a);
    std::vector<double> s((size_t)kBins);
    for (int b = 0; b < kBins; ++b) {
        const double at = kLow * std::pow(2.0, b * kBinCents / 1200.0) * (double)a.size() / kSr;
        const size_t i = (size_t)at;
        const double t = at - (double)i;
        s[(size_t)b] = std::sqrt((1.0 - t) * std::abs(a[i]) + t * std::abs(a[i + 1]));
    }
    return s;
}

// How far b lies above a, in cents: where the two spectra agree best.
double movedCents(const std::vector<float>& a, const std::vector<float>& b) {
    const std::vector<double> A = logSpectrum(a), B = logSpectrum(b);
    double best = -1.0;
    int at = 0;
    for (int k = -60; k <= 60; ++k) {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (int i = 60; i < kBins - 60; ++i) {
            const double x = A[(size_t)i], y = B[(size_t)(i + k)];
            ab += x * y; aa += x * x; bb += y * y;
        }
        const double r = ab / std::sqrt(aa * bb + 1e-30);
        if (r > best) { best = r; at = k; }
    }
    return at * kBinCents;
}

// A preset of each engine with a pitch to follow.
const char* tuned(const EngineDesc& d) {
    static const struct { UnitId id; const char* preset; } kRows[] = {
        {core::unit::Drum, "TOM"}, {core::unit::Metal, "COWBELL"}, {core::unit::Fm, "BELL"}, {core::unit::Modal, "MARIMBA"},
        {core::unit::Grain, "HAZE"}, {core::unit::Prism, "SAW BASS"}, {core::unit::String, "PLUCK"}, {core::unit::Bow, "REED"},
    };
    for (const auto& r : kRows) if (r.id == d.id) return r.preset;
    return nullptr;
}

void one(const EngineDesc& d) {
    const char* name = tuned(d);
    const int16_t* v = name ? presetValues(d, name) : nullptr;
    if (!v) std::printf("%s: give test_bend.cpp a preset of it with a pitch\n", d.name);
    CHECK(v != nullptr);
    if (!v) return;
    const std::vector<float> rest = bent(d, v, 0.0f);
    for (float oct : {1.0f / 6.0f, -1.0f / 6.0f, 1.0f / 24.0f}) {
        const std::vector<float> x = bent(d, v, oct);
        if (!(d.flags & kBends)) { CHECK(x == rest); continue; }
        const double c = movedCents(rest, x);
        std::printf("  %-8s %-9s bent %6.0f cents: moved %6.0f\n", d.name, name, 1200.0 * oct, c);
        CHECK(std::fabs(c - 1200.0 * oct) <= 25.0);
    }
    for (int p = 0; p < d.presets.count; ++p) {
        Lane L(d, d.presets.values(p));
        L.strike(127);
        std::vector<float> x((size_t)ms(400) / kSeg * kSeg, 0.0f);
        for (size_t i = 0; i < x.size(); i += kSeg) {
            L.mod.bend = std::sin((float)i * 0.0012f);   // an octave either way, eight times a second
            L.render(x.data() + i, kSeg);
        }
        CHECK(allClean(x));
    }
}

}  // namespace

int main() {
    for (int i = 0; i < count(); ++i) one(*at(i));
    std::printf("bend: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
