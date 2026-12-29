// The baker's scale (gfx/Tuner.h) over a strip: known notes to a cent, in the right octave, and nothing of what isn't
// one steady note.   ctest --test-dir tests/build -R tuner
#include <math.h>
#include <stdio.h>

#include <functional>
#include <vector>

#include "audio/Strip.h"
#include "gfx/Tuner.h"
#include "gfx/WaveScratch.h"

namespace gfx {
Columns gColumns;
}

namespace {
constexpr int kBlock = 32, kFrameMs = 33;
int checks = 0, fails = 0;
void ok(bool good, const char* what, double got = 0) {
    ++checks;
    if (!good) ++fails, printf("FAIL %s: %g\n", what, got);
}
double hzOf(double note) { return 440.0 * pow(2.0, (note - 69.0) / 12.0); }

uint32_t seed = 7;
double white() {
    seed = seed * 1664525u + 1013904223u;
    return (double)(int32_t)seed / 2147483648.0;
}

struct Heard {
    int shown = 0, all = 0, firstMs = -1;
    double off = 0, worst = 0;   // cents from what it is
};

struct Ear {
    int rate;
    std::vector<int16_t> own = std::vector<int16_t>(audio::Strip::kOwn);
    audio::Strip strip;
    gfx::Tuner tuner;
    uint32_t ms = 5000;
    explicit Ear(int r) : rate(r) { strip.init(own.data(), (uint32_t)r); }
    Heard hear(const std::function<double()>& sound, double note, double seconds = 1.0) {
        Heard h;
        double due = 0;
        for (int at = 0; at < seconds * rate; at += kBlock) {
            float x[kBlock];
            for (float& v : x) v = (float)sound();
            strip.block(x, kBlock, {}, 0);
            if ((due += kBlock * 1000.0 / rate) < kFrameMs) continue;
            due -= kFrameMs, ms += kFrameMs;
            tuner.look(&strip, ms);
            ++h.all;
            if (!tuner.steady()) continue;
            if (!h.shown++) h.firstMs = at * 1000 / rate;
            h.off = (tuner.note() + tuner.cents() * 0.01 - note) * 100.0;
            h.worst = fmax(h.worst, fabs(h.off));
        }
        return h;
    }
    void hush() {
        hear([] { return 0.0; }, 0, 0.8);
        ok(!tuner.steady() && tuner.needle() == (float)gfx::Tuner::kRests, "it lies empty after a note",
           tuner.needle());
    }
};

// A plucked string (Karplus and Strong's), in tune to a hundredth of a cent
struct String {
    std::vector<double> line;
    double a, in = 0, out = 0;
    size_t at = 0;
    String(double hz, int rate) {
        const double n = rate / hz + 0.2;   // its filter is half a sample late
        line.resize((size_t)n);
        const double part = 0.3 + n - (double)line.size();
        a = (1 - part) / (1 + part);
        double low = 0, mean = 0;
        for (double& v : line) v = low += 0.5 * (0.7 * white() - low), mean += v / (double)line.size();
        for (double& v : line) v -= mean;
    }
    double operator()() {
        const double was = line[at], y = 0.499 * (was + line[(at + 1) % line.size()]);
        out = a * (y - out) + in, in = y;
        line[at] = out;
        at = (at + 1) % line.size();
        return was;
    }
};
}   // namespace

int main() {
    constexpr double kMost = 1.0;   // cents: its number is a whole one
    for (const int rate : {44100, 48000}) {
        Ear e(rate);
        // from a five-string bass's lowest to a whistle, and between the notes
        for (const double note : {23.0, 28.0, 40.0, 45.31, 57.0, 63.78, 69.0, 76.12, 84.0}) {
            double t = 0;
            const double by = hzOf(note) / rate;
            const Heard h = e.hear([&] { return t += by, 0.4 * (2 * (t - floor(t)) - 1); }, note);
            ok(h.shown > h.all * 3 / 4 && h.worst <= kMost, "a steady note", h.worst);
            e.hush();
        }
        // a guitar's six strings and a bass's four, 13 cents flat
        for (const int open : {40, 45, 50, 55, 59, 64, 28, 33, 38, 43}) {
            String s(hzOf(open - 0.13), rate);
            const Heard h = e.hear([&] { return s() + 0.0005 * white(); }, open - 0.13, 2.0);
            ok(h.shown > h.all / 3 && h.worst <= kMost, "a string", h.worst);
            ok(e.tuner.note() == open && e.tuner.cents() < 0 && !e.tuner.inTune(), "which one, and flat",
               e.tuner.note());
            e.hush();
        }
        const auto silent = [&](const std::function<double()>& sound, const char* what) {
            const Heard h = e.hear(sound, 0, 1.5);
            ok(!h.shown, what, h.firstMs);
        };
        const auto chord = [&](std::initializer_list<int> notes, const char* what) {
            std::vector<String> all;
            for (const int n : notes) all.emplace_back(hzOf(n), rate);
            silent(
                [&] {
                    double y = 0;
                    for (String& s : all) y += 0.4 * s();
                    return y;
                },
                what);
        };
        chord({48, 52, 55, 60, 64}, "a chord");
        chord({40, 47}, "a fifth");
        chord({50, 55}, "a fourth");
        chord({48, 52}, "a third");
        silent([] { return 0.3 * white(); }, "noise");
        double low = 0;
        silent([&] { return low += 0.03 * (white() - low), 2 * low; }, "low noise");
        for (const double mains : {50.0, 60.0}) {
            double t = 0;
            silent([&] { return t += 6.2831853 * mains / rate, 0.014 * sin(t) + 0.005 * sin(3 * t); }, "hum");
        }
    }
    printf("tuner: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
