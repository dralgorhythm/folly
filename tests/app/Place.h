#ifndef __TESTS_PLACE_H
#define __TESTS_PLACE_H

#include <math.h>

#include <complex>
#include <vector>

// Where a sound sits on the shelf (row W5): dark to bright and short to long, as heard on its role's phrase, in the bytes a .PRS file keeps
// (app/PresetFile.h). Against 173 pairs of sounds built to be near or far apart, these two told near from far 90% of the time, 86% on those
// kept back until the measure was chosen
// (tools/sound_places.py says how to try another measure).
namespace place {

constexpr int kWindow = 2048, kHop = 1024, kBands = 36;
constexpr double kLow = 30, kHigh = 16000;

inline void fft(std::vector<std::complex<double>>& a) {   // in place, a power of two
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> t = 1;
            for (size_t k = 0; k < len / 2; ++k, t *= w) {
                const auto u = a[i + k], v = a[i + k + len / 2] * t;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}
inline double aWeight(double f) {   // IEC 61672's A curve, as power
    const double q = f * f, r = 12194.0 * 12194.0 * q * q / ((q + 20.6 * 20.6) * sqrt((q + 107.7 * 107.7) * (q + 737.9 * 737.9)) * (q + 12194.0 * 12194.0));
    return r * r;
}
inline double mel(double f) { return 2595 * log10(1 + f / 700); }
inline double hz(double m) { return 700 * (pow(10, m / 2595) - 1); }

struct Place {
    double bright = 0;    // Hz: the centre, over octaves, of the amplitude in 36 bands as the ear weights them
    double length = 0;    // seconds: how long the phrase would last at one steady level
};

inline Place measure(const std::vector<float>& L, const std::vector<float>& R, int rate) {
    const int bins = kWindow / 2 + 1;
    double edge[kBands + 2];
    for (int b = 0; b < kBands + 2; ++b) edge[b] = hz(mel(kLow) + (mel(kHigh) - mel(kLow)) * b / (kBands + 1));
    std::vector<double> weight[kBands];
    for (int b = 0; b < kBands; ++b) {
        double sum = 0;
        weight[b].assign((size_t)bins, 0);
        for (int k = 1; k < bins; ++k) {
            const double m = mel((double)k * rate / kWindow), up = (m - mel(edge[b])) / (mel(edge[b + 1]) - mel(edge[b])), down = (mel(edge[b + 2]) - m) / (mel(edge[b + 2]) - mel(edge[b + 1]));
            sum += weight[b][(size_t)k] = fmax(0, fmin(up, down));
        }
        for (int k = 1; k < bins; ++k) weight[b][(size_t)k] *= aWeight((double)k * rate / kWindow) / (sum + 1e-9);
    }
    double centre = 0, amplitude = 0, level = 0, square = 0;
    std::vector<std::complex<double>> x((size_t)kWindow);
    for (size_t at = 0; at + kWindow <= L.size(); at += kHop) {
        for (int i = 0; i < kWindow; ++i) x[(size_t)i] = 0.5 * (L[at + (size_t)i] + R[at + (size_t)i]) * (0.5 - 0.5 * cos(2 * M_PI * i / (kWindow - 1)));
        fft(x);
        double frame = 0;
        for (int b = 0; b < kBands; ++b) {
            double p = 0;
            for (int k = 1; k < bins; ++k) if (weight[b][(size_t)k] > 0) p += weight[b][(size_t)k] * std::norm(x[(size_t)k]);
            frame += p;
            amplitude += sqrt(p);
            centre += sqrt(p) * log2(edge[b + 1]);
        }
        level += sqrt(frame);
        square += frame;
    }
    if (square <= 0) return {};
    return {exp2(centre / amplitude), level * level / square * kHop / rate};
}

// The bytes: 1 to 255, one scale for every role; 0 is a sound that has no place. 36 steps an octave from 80 Hz, 40 a doubling from 0.1 s.
inline int byteOf(double v, double from, double steps) { return v <= 0 ? 0 : (int)fmax(1, fmin(255, 1 + lrint(steps * log2(v / from)))); }
inline int bright(const Place& p) { return byteOf(p.bright, 80, 36); }
inline int length(const Place& p) { return byteOf(p.length, 0.1, 40); }

}  // namespace place

#endif
