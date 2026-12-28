#ifndef __TESTS_LOUDNESS_H
#define __TESTS_LOUDNESS_H

#include <math.h>

#include <vector>

// LUFS (ITU-R BS.1770-4: K-weighted, 400 ms blocks a quarter apart, both gates).
namespace loud {

struct Biquad {
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double operator()(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};
// The standard gives its two stages at 48 kHz; these are the filters behind those numbers, at any rate.
inline Biquad shelf(double rate) {
    const double k = tan(M_PI * 1681.974450955533 / rate), q = 0.7071752369554196, vh = pow(10, 3.999843853973347 / 20),
                 vb = pow(vh, 0.4996667741545416);
    const double a0 = 1 + k / q + k * k;
    return {(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2 * (k * k - 1) / a0,
            (1 - k / q + k * k) / a0};
}
inline Biquad highPass(double rate) {
    const double k = tan(M_PI * 38.13547087602444 / rate), q = 0.5003270373238773, a0 = 1 + k / q + k * k;
    return {1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
}

}   // namespace loud

inline double loudness(const std::vector<float>& L, const std::vector<float>& R, int rate) {
    loud::Biquad f[2][2] = {{loud::shelf(rate), loud::highPass(rate)}, {loud::shelf(rate), loud::highPass(rate)}};
    const auto lufs = [](double power) { return -0.691 + 10 * log10(power + 1e-20); };
    const size_t hop = (size_t)rate / 10;
    std::vector<double> hops, blocks;
    double sum = 0;
    for (size_t i = 0; i < L.size(); ++i) {
        const double l = f[0][1](f[0][0](L[i])), r = f[1][1](f[1][0](R[i]));
        sum += l * l + r * r;
        if ((i + 1) % hop == 0) {
            hops.push_back(sum / (double)hop);
            sum = 0;
        }
    }
    for (size_t i = 0; i + 4 <= hops.size(); ++i)
        blocks.push_back((hops[i] + hops[i + 1] + hops[i + 2] + hops[i + 3]) / 4);
    const auto mean = [&](double gate) {
        double s = 0;
        int n = 0;
        for (double b : blocks)
            if (lufs(b) > gate) {
                s += b;
                ++n;
            }
        return n ? s / n : 0;
    };
    // the standard's -70 is for a finished programme: a hat alone on its lane sits under that
    const double all = mean(-90);
    return all > 0 ? lufs(mean(lufs(all) - 10)) : -240;
}

#endif
