// SHORTWAVE (fx/lane/Shortwave.cpp) by what a player would hear: your sound, sung on a chord. What every effect must
// hold (no click, WET, order, ids) is in lane_fx.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Shortwave.h"

using namespace fx::lane;

namespace {
constexpr float kSr = 44100.0f, kTurn = 6.2831853f;
int fails = 0;
void ok(bool good, const char* what) {
    if (!good) ++fails;
    printf("%s %s\n", good ? "  " : "FAIL", what);
}
using Sound = std::vector<float>;
enum : int { kChord = kOwn, kValves, kVoice, kStatic, kAfterglow };
const EffectDesc& shortwave() { return *find(core::unit::LaneShortwave); }

float noise(uint32_t& z) { return (float)(int32_t)(z = z * 1664525u + 1013904223u) / 2147483648.0f; }

struct Lane {
    std::vector<uint32_t> line = std::vector<uint32_t>(cap::kFxLineBytes / sizeof(uint32_t));
    std::unique_ptr<LaneFxPool> pool = std::make_unique<LaneFxPool>();
    LaneChain chain;
    Settings s = {};
    std::vector<int> struck, song = {50, 53, 57};   // D MINOR
    int n = 32;
    Lane() {
        pool->init(kSr, line.data(), 1);
        chain.init(pool.get());
        s.rec[0].effect = core::unit::LaneShortwave;
        defaults(shortwave(), s.rec[0].v);
    }
    int16_t& v(int k) { return s.rec[0].v[k]; }
    Sound play(const Sound& x) {
        chain.set(s, Song{});
        Sound out;
        for (size_t at = 0; at + (size_t)n <= x.size(); at += (size_t)n) {
            float l[64], r[64];
            for (int i = 0; i < n; ++i) l[i] = r[i] = x[at + (size_t)i];
            pool->step();
            pool->place = {};
            for (size_t k = 0; k < struck.size(); ++k) pool->place.notes[k] = (uint8_t)struck[k];
            for (size_t k = 0; k < song.size(); ++k) pool->place.chord[k] = (uint8_t)song[k];
            chain.process(l, r, n, true, true);
            out.insert(out.end(), l, l + n);
        }
        return out;
    }
};

// A voice: a buzz of 110 Hz through one vowel after another, a word a half second, an s before each
Sound voice(float sec, float loud = 0.3f) {
    Sound x((size_t)(sec * kSr));
    uint32_t z = 7;
    float b[2][2] = {}, phase = 0.0f, last = 0.0f;
    const float kVowel[4][2] = {{800, 1150}, {400, 1700}, {350, 2200}, {450, 800}};
    for (size_t i = 0; i < x.size(); ++i) {
        const float t = (float)i / kSr, in = std::fmod(t, 0.5f);
        phase = std::fmod(phase + 110.0f / kSr, 1.0f);
        const float* f = kVowel[(int)(t * 2.0f) % 4];
        float y = 0.0f;
        for (int k = 0; k < 2; ++k) {
            const float w = 2.0f * std::sin(3.14159265f * f[k] / kSr);
            b[k][0] += w * b[k][1];
            b[k][1] += w * ((2.0f * phase - 1.0f) * 0.1f - b[k][0] - 0.12f * b[k][1]);
            y += b[k][1];
        }
        const float hiss = noise(z), s = hiss - last;
        last = hiss;
        x[i] = loud * (in < 0.08f ? 0.08f * s : in < 0.42f ? y * std::min(1.0f, (0.42f - in) * 20.0f) : 0.0f);
    }
    return x;
}
Sound plucks(float sec, std::vector<float> hz, float every) {
    Sound x((size_t)(sec * kSr));
    for (size_t i = 0; i < x.size(); ++i) {
        const float t = (float)i / kSr, in = std::fmod(t, every);
        for (float f : hz)
            for (int h = 1; h < 8; ++h)
                x[i] += 0.2f / (float)h * std::sin(kTurn * f * (float)h * in) * std::exp(-in * (2.0f + (float)h));
    }
    return x;
}
Sound tone(float sec, float hz, float loud) {
    Sound x((size_t)(sec * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = loud * std::sin(kTurn * hz * (float)i / kSr);
    return x;
}
Sound hum(float sec, float loud) {   // a line with nobody on it: 60 Hz and hiss, half of each
    Sound x = tone(sec, 60.0f, loud);
    uint32_t z = 3;
    for (float& v : x) v += loud * noise(z);
    return x;
}
float rms(const Sound& x, float from, float to) {
    double e = 0;
    const size_t a = (size_t)(from * kSr), b = std::min(x.size(), (size_t)(to * kSr));
    for (size_t i = a; i < b; ++i) e += x[i] * x[i];
    return (float)std::sqrt(e / (double)(b - a) + 1e-20);
}
float db(float x) { return 20.0f * std::log10(x + 1e-10f); }
// How strong hz is, with what lies a quarter of a percent round it: the saws stand a hair apart
float at(const Sound& x, float hz, float from) {
    const size_t s = (size_t)(from * kSr), n = x.size() - s;
    const float by = kSr / (float)n;
    double e = 0;
    for (int k = -(int)(0.0025f * hz / by); (float)k * by <= 0.0025f * hz; ++k) {
        const double w = kTurn * (double)(hz + (float)k * by) / kSr, c = 2.0 * std::cos(w);
        double s1 = 0, s2 = 0;
        for (size_t i = 0; i < n; ++i) {
            const double s0 = (0.5 - 0.5 * std::cos(kTurn * (double)i / (double)n)) * x[s + i] + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        e += s1 * s1 + s2 * s2 - c * s1 * s2;
    }
    return (float)(std::sqrt(e) / (double)n);
}
// Where the sound's middle lies, in octaves over 100 Hz: by the strength of the chord's own harmonics
float middle(const Sound& x, float root) {
    float sum = 0.0f, by = 0.0f;
    for (int h = 1; (float)h * root < 8000.0f; ++h) {
        const float e = at(x, root * (float)h, 1.0f);
        sum += e * e;
        by += e * e * std::log2(root * (float)h / 100.0f);
    }
    return by / sum;
}
float hzOf(int note) { return 440.0f * std::exp2((float)(note - 69) / 12.0f); }
// The notes wanted stand this many dB over any other from B1 to B4 that is none of their harmonics
float over(const Sound& x, const std::vector<int>& wanted) {
    float in = 1e9f, other = 0.0f;
    for (int m = 35; m < 72; ++m) {
        bool want = false, harmonic = false;
        for (int w : wanted) {
            want = want || w == m;
            for (int h : {12, 19, 24, 28, 31, 34, 36}) harmonic = harmonic || m == w + h;
        }
        const float e = at(x, hzOf(m), 1.0f);
        if (want) in = std::min(in, e);
        else if (!harmonic) other = std::max(other, e);
    }
    return db(in) - db(other);
}
}   // namespace

int main() {
    const EffectDesc& d = shortwave();
    {   // a buzz of nothing but noise says nothing about the pitch, so what is heard is the chord
        Lane song, own, none, high;
        Sound x((size_t)(3 * kSr));
        uint32_t z = 5;
        for (float& v : x) v = 0.2f * noise(z);
        for (Lane* l : {&song, &own, &none, &high}) l->v(kStatic) = 0;
        own.v(kChord) = none.v(kChord) = 1;
        own.struck = {48, 55, 64};
        const float a = over(song.play(x), {50, 57, 65}), b = over(own.play(x), {48, 55, 64}),
                    c = over(none.play(x), {50, 57, 65});
        printf("     the notes sung stand %.0f, %.0f, %.0f dB over any other\n", a, b, c);
        ok(a > 6 && b > 6 && c > 6,
           "it sings the song's chord; on THIS LANE the notes struck, and the song's while there are none");
        const float to = high.chain.level(0, kVoiceNotes);
        high.play(x);
        ok(to == 0.0f && std::lround(high.chain.level(0, kVoiceNotes) * 128.0f) == 50 &&
               std::lround(high.chain.level(0, kVoiceNotes + 1) * 128.0f) == 65,
           "its page is told the notes it sings");
    }
    {
        const Sound in[] = {voice(6), plucks(6, {82, 124, 165}, 0.5f), plucks(6, {110, 165, 220, 277}, 1.0f),
                            voice(6, 0.05f)};
        float worst = 0.0f;
        for (int p = 0; p < d.nPresets; ++p) {
            printf("     %-16s", d.presets[p].name);
            for (const Sound& x : in) {
                Lane l;
                std::memcpy(l.s.rec[0].v, d.presets[p].v, sizeof l.s.rec[0].v);
                l.v(WET) = 1000;
                l.struck = {52, 59, 64};
                const float by = db(rms(l.play(x), 2, 6)) - db(rms(x, 2, 6));
                worst = std::max(worst, std::fabs(by));
                printf(" %+5.1f", by);
            }
            printf(" dB: a voice, picked, strummed, a soft voice\n");
        }
        ok(worst < 3.0f, "every preset is about as loud as what came in");
    }
    {
        Lane l, gap, soft;
        const float quiet = db(rms(l.play(hum(6, 0.0012f)), 1, 6));   // -58 dB of it
        Sound x = voice(3), h = hum(5, 0.0012f);
        x.resize((size_t)(8 * kSr));
        for (size_t i = 0; i < h.size(); ++i) x[(size_t)(3 * kSr) + i] = h[i];
        const float after = db(rms(gap.play(x), 6, 8));
        const Sound held = tone(20, 440.0f, 0.01f);   // steady: a lower one dips from block to block
        const float note = db(rms(soft.play(held), 18, 20)) - db(rms(held, 18, 20));
        printf("     hum and hiss %.0f dB, after a voice %.0f dB; a note held at -43 dB, after 18 s: %+.1f dB\n", quiet,
               after, note);
        ok(quiet < -90 && after < -90, "a line's hum and hiss sing nothing, nor do they after a voice");
        ok(note > -6, "a soft note is still sung after eighteen seconds");
    }
    {
        Sound x = tone(2, 440.0f, 0.3f);
        x.resize((size_t)(5 * kSr));
        float fell[2];
        for (int k = 0; k < 2; ++k) {
            Lane l;
            l.v(kAfterglow) = k ? 890 : 0;   // 600 ms, 10 ms
            const Sound y = l.play(x);
            fell[k] = db(rms(y, 2.3f, 2.4f)) - db(rms(y, 1.5f, 2.0f));
        }
        printf("     0.35 s after the voice stops: %.0f dB with AFTERGLOW at 0, %.0f with it at 600 ms\n", fell[0],
               fell[1]);
        ok(fell[0] < -50 && fell[1] > -12 && fell[1] < -2, "AFTERGLOW rings on after you stop, and not without it");
    }
    {   // one vowel's middle, a tone in the middle bands
        float mid[3];
        for (int k = 0; k < 3; ++k) {
            Lane l;
            l.song = {48, 48, 48};
            l.v(kVoice) = (int16_t)(2 * k);
            l.v(kStatic) = 0;
            mid[k] = middle(l.play(tone(3, 1056.0f, 0.3f)), hzOf(48));
        }
        printf("     a 1056 Hz whistle comes out at %.0f, %.0f and %.0f Hz\n", 100 * std::exp2(mid[0]),
               100 * std::exp2(mid[1]), 100 * std::exp2(mid[2]));
        ok(mid[1] - mid[0] > 0.7f && mid[2] - mid[1] > 0.7f, "a bigger VOICE sings lower vowels, a smaller one higher");
        float lit[2];
        for (int k = 0; k < 2; ++k) {
            Lane l;
            l.song = {48, 48, 48};
            l.v(kValves) = k ? 3 : 11;
            l.v(kStatic) = 0;
            const Sound y = l.play(tone(3, 1056.0f, 0.3f));
            lit[k] = db(at(y, hzOf(48) * 4, 1.0f)) - db(at(y, hzOf(48) * 8, 1.0f));   // 523 Hz beside 1046
        }
        printf("     523 Hz beside 1046: %.0f dB with eleven VALVES, %.0f with three\n", lit[0], lit[1]);
        ok(lit[1] > lit[0] + 8, "fewer VALVES tell less of the voice apart");
    }
    {
        const Sound x = voice(4);
        Lane full, lite;
        lite.chain.shed(0, 1);
        const float by = db(rms(lite.play(x), 1, 4)) - db(rms(full.play(x), 1, 4));
        Lane big;
        big.n = 64;
        const float block = db(rms(big.play(x), 1, 4)) - db(rms(Lane().play(x), 1, 4));
        printf("     its lighter way %+.1f dB, blocks of 64 %+.1f dB\n", by, block);
        ok(std::fabs(by) < 2 && std::fabs(block) < 0.5f, "its lighter way and the browser's block are as loud");
    }
    {   // loud in one band, then soft in another the lighter way, then full again
        Lane l;
        l.play(tone(2, 471.0f, 0.5f));
        l.chain.shed(0, 1);
        const Sound soft = tone(2, 1582.0f, 0.01f);
        const float before = db(rms(l.play(soft), 1, 2));
        l.chain.shed(0, 0);
        const float back = db(rms(l.play(tone(0.05f, 1582.0f, 0.01f)), 0, 0.04f));
        printf("     back from the lighter way: %+.1f dB over the soft tone before\n", back - before);
        ok(back - before < 4, "no band comes back with an old sound");
    }
    {
        Lane l;
        l.v(kChord) = 1;
        l.struck = {48};
        l.play(voice(0.5f));
        int low = 127;
        for (int k = 0; k < Place::kNotes; ++k)
            low = std::min(low, (int)std::lround(l.chain.level(0, kVoiceNotes + k) * 128.0f));
        ok(low == 36, "one note of the lane's own is sung with the octave under it, and no lower");
    }
    {
        Sound x = voice(4);
        x[(size_t)(1.2f * kSr)] = NAN;
        Lane l;
        const Sound y = l.play(x);
        bool sane = true;
        for (size_t i = (size_t)(1.3f * kSr); i < y.size(); ++i) sane = sane && std::isfinite(y[i]);
        ok(sane && rms(y, 2, 4) > 0.2f * rms(voice(4), 2, 4), "one broken sample, and it starts again");
    }
    {   // the table of bands, worked out again
        const float kRatio = 1.498f;
        float hz = 140.0f, worst = 0.0f;
        for (int k = 0; k < kVoiceBands; ++k, hz *= kRatio) {
            Lane l;
            l.song = {48, 48, 48};
            l.v(kStatic) = 0;
            l.play(tone(0.7f, hz, 0.2f));
            int best = 0;
            float most = 0.0f, loud[kVoiceBands];
            for (int j = 0; j < kVoiceBands; ++j) {
                const float wide = j ? 0.36f : 0.55f;   // its light, less what it weighs and how high it stands
                loud[j] = l.chain.level(0, j) /
                    (std::pow(140.0f * std::pow(kRatio, (float)j) / 600.0f, 0.55f) * wide * wide * 60.0f);
                if (loud[j] > most) {
                    most = loud[j];
                    best = j;
                }
            }
            worst = std::max(worst, best == k ? 0.0f : 1.0f);
        }
        ok(worst == 0.0f, "each band hears its own place best, a fifth over the one below");
    }
    printf(fails ? "%d FAILED\n" : "shortwave: all held\n", fails);
    return fails != 0;
}
