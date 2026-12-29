// audio/Marks.h: made-up guitar, mouth, voice, hum and hiss on the strip. Every sound is found once, where it begins,
// and nothing else is.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

#include "audio/Marks.h"

namespace {
int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kBlock = 32, kRate = 44100;
using Sound = std::vector<float>;
uint32_t gSeed = 1;
float noise() {
    gSeed = gSeed * 1664525u + 1013904223u;
    return (float)(int32_t)gSeed / 2147483648.0f;
}
int at(double s) { return (int)(s * kRate); }

void pluck(Sound& to, int from, float hz, float level) {
    const int n = (int)(kRate / hz);
    std::vector<float> string((size_t)n);
    float soft = 0.0f;
    for (float& s : string) s = soft += 0.6f * (noise() - soft);
    for (int i = from; i < (int)to.size(); ++i) {
        const size_t k = (size_t)((i - from) % n);
        to[(size_t)i] += level * string[k];
        string[k] = 0.4985f * (string[k] + string[(k + 1) % (size_t)n]);
    }
}
void mouth(Sound& to, int from, int kind, float level) {   // 0 a boom, 1 a ka, 2 a tss
    float a = 0.0f, b = 0.0f;
    double turn = 0.0;
    const float fades = kind == 0 ? 0.09f : kind == 1 ? 0.04f : 0.06f;
    for (int i = 0; i < at(0.4) && from + i < (int)to.size(); ++i) {
        const float t = (float)i / kRate, env = fminf(1.0f, t / 0.002f) * expf(-t / fades);
        turn += (60.0 + 120.0 * exp(-t / 0.02)) / kRate;
        const float w = noise();
        a += 0.25f * (w - a);
        b += 0.06f * (a - b);
        const float x = kind == 0 ? sinf((float)(6.2831853 * turn)) : kind == 1 ? 3.0f * (a - b) : 0.8f * (w - a);
        to[(size_t)(from + i)] += level * env * x;
    }
}
void hiss(Sound& to, float rms) {
    for (size_t i = 0; i < to.size(); ++i) to[i] += rms * 1.73f * noise();
}
void hum(Sound& to, float level) {
    for (size_t i = 0; i < to.size(); ++i)
        to[i] += level * (0.8f * sinf(0.008549f * (float)i) + 0.2f * sinf(0.025646f * (float)i));
}

struct Found {
    int at;
    int number, band;
    float loud;
    int known;
};
std::vector<Found> hear(const Sound& x) {
    static std::vector<int16_t> own(audio::Strip::kOwn), room(20 * kRate);
    audio::Strip strip;
    audio::Marks marks;
    strip.init(own.data(), kRate);
    strip.lend(room.data(), (uint32_t)room.size());
    marks.init(kRate);
    const uint32_t zero = strip.end();
    std::vector<Found> out;
    BarNow now;
    now.playing = true;   // no rest: the count is the time
    for (int i = 0; i + kBlock <= (int)x.size(); i += kBlock) {
        strip.block(&x[(size_t)i], kBlock, now, 0);
        const int had = strip.marks();
        if (const int n = marks.block(strip, &x[(size_t)i], kBlock)) {
            const audio::Strip::Mark* const m = strip.numbered(n);
            if (!m || m != &strip.mark(0) || had > audio::Strip::kMarks) return {};
            out.push_back({(int)(m->at - zero), n, m->band, m->loud, i + kBlock});
        }
    }
    return out;
}

struct Score {
    int hit = 0, extra = 0;
    double early = 0, late = 0;   // ms
};
Score score(const std::vector<Found>& f, const std::vector<int>& truth) {
    Score s;
    std::vector<bool> got(truth.size());
    for (const Found& m : f) {
        int best = -1;
        for (size_t i = 0; i < truth.size(); ++i)
            if (!got[i] && abs(m.at - truth[i]) < at(0.012)) best = (int)i;
        if (best < 0) {
            ++s.extra;
            continue;
        }
        got[(size_t)best] = true;
        ++s.hit;
        const double off = 1000.0 * (m.at - truth[(size_t)best]) / kRate;
        s.late = fmax(s.late, off);
        s.early = fmax(s.early, -off);
    }
    return s;
}
std::string told(const Score& s, size_t of) {
    char t[120];
    snprintf(t, sizeof t, ": %d of %d, %d too many, %.1f ms early, %.1f late at most", s.hit, (int)of, s.extra, s.early,
             s.late);
    return t;
}

void played() {
    for (const float noiseRms : {0.0f, 0.0007f, 0.0015f}) {   // the board's own is 0.0007, most of it hum
        const std::string over = " over noise of " + std::to_string(noiseRms);
        const auto rough = [&](Sound& x) { hiss(x, 0.5f * noiseRms), hum(x, 1.2f * noiseRms); };
        std::vector<int> truth;
        Sound picked((size_t)at(12.0));
        const float notes[] = {110.0f, 164.8f, 220.0f, 277.2f, 329.6f, 220.0f, 146.8f, 440.0f};
        for (int i = 0; i < 24; ++i) {
            truth.push_back(at(0.5 + 0.45 * i + 0.02 * noise()));
            pluck(picked, truth.back(), notes[i % 8], i % 3 ? 0.12f : 0.3f);
        }
        rough(picked);
        Score s = score(hear(picked), truth);
        ok(s.hit >= 23 && s.extra <= 1 && s.late < 1.0, "a picked guitar" + over + told(s, truth.size()));

        truth.clear();
        Sound strummed((size_t)at(12.0));
        for (int i = 0; i < 16; ++i) {
            truth.push_back(at(0.5 + 0.7 * i));
            for (int k = 0; k < 6; ++k)
                pluck(strummed, truth.back() + at(0.006 * k), 82.4f * powf(2.0f, k * 0.4f), 0.08f);
        }
        rough(strummed);
        s = score(hear(strummed), truth);
        ok(s.hit == 16 && s.extra == 0 && s.late < 1.0, "a strummed one" + over + told(s, truth.size()));

        truth.clear();
        Sound beat((size_t)at(12.0));
        const int kinds[] = {0, 2, 1, 2, 0, 0, 1, 2};
        for (int i = 0; i < 40; ++i) {
            truth.push_back(at(0.5 + 0.25 * i));
            mouth(beat, truth.back(), kinds[i % 8], i % 2 ? 0.2f : 0.35f);
        }
        rough(beat);
        const std::vector<Found> f = hear(beat);
        s = score(f, truth);
        ok(s.hit == 40 && s.extra == 0 && s.late < 1.5, "a beat by mouth" + over + told(s, truth.size()));
        int right = 0, numbers = 0;
        for (size_t i = 8; i < f.size() && i < 40; ++i) right += f[i].band == (kinds[i % 8] == 0 ? 0 : kinds[i % 8]);
        for (size_t i = 0; i < f.size(); ++i) numbers += f[i].number == (int)i + 1 && f[i].known - f[i].at < at(0.032);
        ok(right == 32, "low, middle and high are told apart" + over + ": " + std::to_string(right) + " of 32");
        ok(numbers == 40, "they are numbered in turn and known within 32 ms" + over + ": " + std::to_string(numbers));
    }
}

void nothing() {
    for (const float rms : {0.0004f, 0.0015f, 0.004f}) {
        Sound x((size_t)at(40.0));
        hiss(x, rms);
        ok(hear(x).empty(), "hiss is no sound: " + std::to_string(rms) + ", " + std::to_string(hear(x).size()));
    }
    for (const float level : {0.001f, 0.003f, 0.02f}) {   // a loud hum counts as one, at its beginning
        Sound x((size_t)at(40.0));
        hum(x, level);
        hiss(x, 0.0003f);
        const size_t n = hear(x).size();
        ok(n <= (level > 0.004f), "a hum goes on: " + std::to_string(level) + ", " + std::to_string(n));
    }
    // sung: four notes held, each with a vibrato and a swell, a breath before each
    Sound x((size_t)at(12.0));
    double turn = 0.0;
    for (int i = at(0.5); i < at(11.5); ++i) {
        const double t = (double)i / kRate, note = fmod(t, 2.75);
        const double hz = 220.0 * (1.0 + 0.02 * sin(35.0 * t));
        turn += hz / kRate;
        const float env =
            (float)(fmin(1.0, note / 0.03) * fmax(0.0, fmin(1.0, (2.5 - note) / 0.1)) * (0.8 + 0.2 * sin(5.0 * t)));
        for (int h = 1; h < 8; ++h) x[(size_t)i] += 0.2f * env * sinf((float)(6.2831853 * h * turn)) / (float)h;
    }
    hiss(x, 0.0005f);
    const size_t n = hear(x).size();
    ok(n >= 4 && n <= 5, "a held voice is a sound a note, one more at most: " + std::to_string(n) + " for 4");
}

void many() {
    Sound x((size_t)at(60.0));
    for (int i = 0; i < 280; ++i) mouth(x, at(0.2 + 0.2 * i), i % 3, 0.3f);
    const std::vector<Found> f = hear(x);
    bool round = f.size() == 280;
    for (size_t i = 0; i < f.size(); ++i) round = round && f[i].number == (int)(i % 127) + 1;
    ok(round, "the numbers go round, 1 to 127: " + std::to_string(f.size()) + " of 280");
}
}   // namespace

int main() {
    played();
    nothing();
    many();
    printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
