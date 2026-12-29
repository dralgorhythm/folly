// VOICE TUNE (fx/lane/VoiceTune.cpp) by what a player would hear: your voice, on the note. What every effect must hold
// (no click, WET, order, ids) is in lane_fx.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/VoiceTune.h"

using namespace fx::lane;

namespace {
constexpr float kSr = 44100.0f, kTurn = 6.2831853f;
int fails = 0;
void ok(bool good, const char* what) {
    if (!good) ++fails;
    printf("%s %s\n", good ? "  " : "FAIL", what);
}
using Sound = std::vector<float>;
enum : int { kTunes = kOwn, kSpeed, kMouth, kHarmony, kLevel, kWidth };
enum : int { kScale, kChord, kThisLane };
enum : int { kOff, kAbove, kBelow, kEachSide, kTwoAbove, kOctaveUp, kOctaveDown };
const EffectDesc& tune() { return *find(core::unit::LaneVoiceTune); }
float hzOf(float note) { return 440.0f * std::exp2((note - 69) / 12.0f); }

struct Lane {
    std::vector<uint32_t> line = std::vector<uint32_t>(cap::kFxLineBytes / sizeof(uint32_t));
    std::unique_ptr<LaneFxPool> pool = std::make_unique<LaneFxPool>();
    LaneChain chain;
    Settings s = {};
    Song key;
    std::vector<int> struck, chord = {48, 52, 55};   // C E G
    std::vector<float> lead;   // the page's: the note sung, a block
    int n = 32;
    Lane() {
        pool->init(kSr, line.data(), 1);
        chain.init(pool.get());
        s.rec[0].effect = core::unit::LaneVoiceTune;
        defaults(tune(), s.rec[0].v);
    }
    int16_t& v(int k) { return s.rec[0].v[k]; }
    Sound play(const Sound& x) {   // both sides, half and half
        chain.set(s, key);
        Sound out;
        for (size_t at = 0; at + (size_t)n <= x.size(); at += (size_t)n) {
            float l[64], r[64];
            for (int i = 0; i < n; ++i) l[i] = r[i] = x[at + (size_t)i];
            pool->step();
            pool->place = {};
            for (size_t k = 0; k < struck.size(); ++k) pool->place.notes[k] = (uint8_t)struck[k];
            for (size_t k = 0; k < chord.size(); ++k) pool->place.chord[k] = (uint8_t)chord[k];
            chain.process(l, r, n, true, true);
            for (int i = 0; i < n; ++i) out.push_back(0.5f * (l[i] + r[i]));
            lead.push_back(chain.level(0, kTuneLead) * 128.0f);
        }
        return out;
    }
};

float noise(uint32_t& z) { return (float)(int32_t)(z = z * 1664525u + 1013904223u) / 2147483648.0f; }

// A held vowel: harmonics under two mouths' worth of formants. wave: a vibrato of 5.5 Hz, semitones to each side
Sound sung(float sec, float note, float loud = 0.3f, float wave = 0.0f) {
    Sound x((size_t)(sec * kSr));
    double ph = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const float hz = hzOf(note + wave * std::sin(kTurn * 5.5f * (float)i / kSr));
        ph += hz / kSr;
        ph -= std::floor(ph);
        float y = 0;
        for (int h = 1; (float)h * hz < 5000.0f; ++h) {
            const auto form = [&](float at, float wide) {
                const float d = ((float)h * hz - at) / wide;
                return 1.0f / (1.0f + d * d);
            };
            const float g =
                (0.05f + form(600, 150) + 0.6f * form(1100, 200) + 0.3f * form(2600, 300)) / std::sqrt((float)h);
            y += g * std::sin(kTurn * (float)std::fmod(ph * h, 1.0));
        }
        x[i] = loud * 0.5f * y * std::min(1.0f, (float)i / (0.01f * kSr));
    }
    return x;
}
Sound hiss(float sec, float loud) {
    Sound x((size_t)(sec * kSr));
    uint32_t z = 5;
    for (float& v : x) v = loud * noise(z);
    return x;
}
Sound join(Sound a, const Sound& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
float rms(const Sound& x, float from, float to) {
    double e = 0;
    const size_t a = (size_t)(from * kSr), b = std::min(x.size(), (size_t)(to * kSr));
    for (size_t i = a; i < b; ++i) e += x[i] * x[i];
    return (float)std::sqrt(e / (double)(b - a) + 1e-20);
}
float db(float x) { return 20.0f * std::log10(x + 1e-10f); }
// The note a sound has at a time, by where it is like itself again. near: a guess, or it could be any octave
float noteAt(const Sound& x, float sec, float near) {
    const size_t s = (size_t)(sec * kSr);
    const float mid = kSr / hzOf(near);
    const int n = std::max(1024, (int)(4 * mid)), lo = (int)(mid * 0.75f), hi = (int)(mid * 1.35f) + 1;
    std::vector<double> r((size_t)(hi + 2));
    int best = lo;
    for (int k = lo - 1; k <= hi + 1; ++k) {
        double ab = 0, aa = 0, bb = 0;
        for (int i = 0; i < n; ++i) {
            const double a = x[s + (size_t)i], b = x[s + (size_t)(i + k)];
            ab += a * b;
            aa += a * a;
            bb += b * b;
        }
        r[(size_t)k] = ab / std::sqrt(aa * bb + 1e-12);
        if (k >= lo && k <= hi && r[(size_t)k] > r[(size_t)best]) best = k;
    }
    const double a = r[(size_t)best - 1], b = r[(size_t)best], c = r[(size_t)best + 1];
    const double lag = best + 0.5 * (a - c) / (a - 2 * b + c);
    return 69.0f + 12.0f * std::log2(kSr / (float)lag / 440.0f);
}
// How strong hz is from a time on, with what lies 5 cents round it
float at(const Sound& x, float hz, float from) {
    const size_t s = (size_t)(from * kSr), n = x.size() - s;
    const float by = kSr / (float)n;
    double e = 0;
    for (int k = -(int)(0.003f * hz / by); (float)k * by <= 0.003f * hz; ++k) {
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
// Where the sound's middle lies, in octaves over 100 Hz: the size of the mouth, whatever the note
float middle(const Sound& x, float note) {
    float sum = 0, by = 0;
    for (int h = 1; (float)h * hzOf(note) < 5000.0f; ++h) {
        const float e = at(x, hzOf(note) * (float)h, 1.0f);
        sum += e * e;
        by += e * e * std::log2(hzOf(note) * (float)h / 100.0f);
    }
    return by / sum;
}
}   // namespace

int main() {
    const EffectDesc& d = tune();
    {   // SCALE OFF: the nearest semitone, from a low man's note to a high woman's
        float worst = 0, page = 0;
        for (int m = 42; m <= 77; m += 5)
            for (const float off : {-0.35f, 0.35f}) {
                Lane l;
                const Sound y = l.play(sung(1.0f, (float)m + off));
                for (const float t : {0.4f, 0.6f, 0.8f})
                    worst = std::max(worst, 100 * std::fabs(noteAt(y, t, (float)m) - (float)m));
                page = std::max(page, 100 * std::fabs(l.lead.back() - (float)m));
            }
        printf("     92 to 700 Hz, 35 cents off: comes out within %.1f cents, its page says within %.1f\n", worst,
               page);
        ok(worst < 2 && page < 2, "a held note comes out on its semitone, and the page is told");
    }
    {   // F sharp and a bit in C major: G. On CHORD, a D goes to C or E, an A to G
        Lane s, c;
        s.key.key = 0;
        s.key.scale = 1;
        c.v(kTunes) = kChord;
        const float a = noteAt(s.play(sung(1, 54.2f)), 0.7f, 55), b = noteAt(c.play(sung(1, 56.6f)), 0.7f, 55);
        printf("     an F sharp in C major: %.2f; an A on the chord of C: %.2f\n", a, b);
        ok(std::fabs(a - 55) < 0.02f && std::fabs(b - 55) < 0.02f, "SCALE and CHORD let only their own notes through");
    }
    {   // the tune is an octave and more away from the voice
        Lane l, none;
        for (Lane* q : {&l, &none}) q->v(kTunes) = kThisLane;
        l.struck = {76};   // E
        const float a = noteAt(l.play(sung(1, 50.3f)), 0.7f, 52);
        l.struck = {79};   // then G
        const float b = noteAt(l.play(sung(1, 50.3f)), 0.7f, 55), c = noteAt(none.play(sung(1, 50.3f)), 0.7f, 50);
        printf("     on THIS LANE an E: %.2f, then a G: %.2f; none struck: %.2f\n", a, b, c);
        ok(std::fabs(a - 52) < 0.02f && std::fabs(b - 55) < 0.02f && std::fabs(c - 50) < 0.02f,
           "THIS LANE sings the lane's tune where the voice is, and tunes by the scale while there is none");
    }
    {
        const float in = middle(sung(3, 50), 50);
        float mid[4];
        const int mouths[] = {0, -100, 100, 0};
        float off = 0;
        for (int k = 0; k < 4; ++k) {   // the last: pulled five semitones up, the mouth left alone
            Lane l;
            l.v(kTunes) = kThisLane;
            l.struck = {k == 3 ? 55 : 50};
            l.v(kMouth) = (int16_t)mouths[k];
            const Sound y = l.play(sung(3, 50));
            mid[k] = middle(y, (float)l.struck[0]) - in;
            off = std::max(off, std::fabs(noteAt(y, 2, (float)l.struck[0]) - (float)l.struck[0]));
        }
        printf("     the mouth moves %+.2f octaves, MOUTH at its ends %+.2f and %+.2f; five semitones up %+.2f\n",
               mid[0], mid[1], mid[2], mid[3]);
        ok(std::fabs(mid[0]) < 0.05f && std::fabs(mid[3]) < 0.2f, "the pitch moves and the mouth stays");
        ok(mid[1] < -0.3f && mid[2] > 0.3f && off < 0.05f, "MOUTH moves the mouth and not the pitch");
    }
    {   // C sung, the song on C E G: which other notes are there that were not
        const struct {
            int way;
            std::vector<int> notes;
        } ways[] = {{kOff, {}},        {kAbove, {52}},     {kBelow, {43}}, {kEachSide, {52, 43}}, {kTwoAbove, {52, 55}},
                    {kOctaveUp, {60}}, {kOctaveDown, {36}}};
        const Sound x = sung(3, 48);
        const float alone = db(at(Lane().play(x), hzOf(48), 1));
        bool good = true, told = true;
        for (const auto& w : ways) {
            Lane l;
            l.v(kHarmony) = (int16_t)w.way;
            l.v(kLevel) = 1000;
            l.v(kWidth) = 0;
            const Sound y = l.play(x);
            printf("     %-12s", tune().params[kHarmony].list[w.way]);
            for (const int m : {36, 43, 52, 55}) {   // an octave up lies on the lead's own harmonics: by the page alone
                const float by = db(at(y, hzOf((float)m), 1)) - alone;
                const bool wanted = std::count(w.notes.begin(), w.notes.end(), m) != 0;
                bool harmonic = false;
                for (const int low : w.notes) harmonic = harmonic || m == low + 12 || m == low + 19;
                printf(" %4.0f", by);
                good = good && (wanted ? by > -15 : harmonic || by < -30);
            }
            printf(" dB of a low C, G, E, G beside the lead\n");
            for (size_t k = 0; k < 2; ++k) {
                const float said = l.chain.level(0, kTuneOther + (int)k) * 128.0f;
                told = told && std::fabs(said - (k < w.notes.size() ? (float)w.notes[k] : 0.0f)) < 0.05f;
            }
        }
        ok(good, "each HARMONY sings the chord's own notes and no others");
        ok(told, "and its page is told them");
    }
    {
        Lane fast, slow;
        slow.v(kSpeed) = 0;
        const Sound x = sung(3, 50.4f), a = fast.play(x), b = slow.play(x);
        const float now = noteAt(a, 0.08f, 50), early = noteAt(b, 0.08f, 50), late = noteAt(b, 2.5f, 50);
        Lane wave, held;
        held.v(kSpeed) = 300;
        const auto swing = [](const Sound& y) {
            float lo = 99, hi = 0;
            for (float t = 1.0f; t < 1.6f; t += 0.01f) {
                const float m = noteAt(y, t, 50);
                lo = std::min(lo, m);
                hi = std::max(hi, m);
            }
            return hi - lo;
        };
        const Sound v = sung(2, 50.1f, 0.3f, 0.3f);
        const float in = swing(v), flat = swing(wave.play(v)), kept = swing(held.play(v));
        printf(
            "     40 cents off, 80 ms in: %.0f AT ONCE, %.0f slowest, %.0f after 2.5 s; a vibrato of %.0f cents: %.0f "
            "AT ONCE, %.0f slower\n",
            100 * (now - 50), 100 * (early - 50), 100 * (late - 50), 100 * in, 100 * flat, 100 * kept);
        ok(std::fabs(now - 50) < 0.05f && early - 50 > 0.25f && std::fabs(late - 50) < 0.05f,
           "SPEED: on the note at once, or slid there");
        ok(flat < 0.35f * in && kept > 0.7f * in, "AT ONCE flattens a vibrato, a slower SPEED lets it live");
    }
    {
        Lane half;
        half.v(WET) = 500;
        const Sound y = half.play(sung(1, 50.4f));
        const float got = noteAt(y, 0.7f, 50) - 50, loud = db(rms(y, 0.4f, 0.9f)) - db(rms(sung(1, 50.4f), 0.4f, 0.9f));
        printf("     WET at half: 40 cents off comes out %.0f off, %+.1f dB\n", 100 * got, loud);
        ok(std::fabs(got - 0.2f) < 0.03f && std::fabs(loud) < 1, "WET is how far it pulls, and nothing combs");
    }
    {   // a voice that leaps up in loudness: when has half of the leap come out
        float worst = 0;
        for (const float m : {42.0f, 50.0f, 62.0f, 74.0f})
            for (const float off : {-0.4f, 0.0f, 0.4f}) {
                const float period = kSr / hzOf(m + off);
                Sound x = sung(1.5f, m + off, 0.5f);
                const size_t leap = (size_t)(0.75f * kSr);
                for (size_t i = 0; i < leap; ++i) x[i] *= 0.05f;
                const auto when = [&](const Sound& y) {
                    float top = 0;
                    for (size_t i = leap + 4000; i < leap + 8000; ++i) top = std::max(top, std::fabs(y[i]));
                    for (size_t i = leap - 200; i < y.size(); ++i)
                        if (std::fabs(y[i]) > 0.5f * top) return (float)i;
                    return 1e9f;
                };
                Lane l;
                worst = std::max(worst, (when(l.play(x)) - when(x)) / period);
            }
        printf("     late by %.2f periods at most\n", worst);
        ok(worst < 1.1f, "it is late by one period at most");
    }
    {
        const Sound x = hiss(3, 0.1f), y = Lane().play(x);
        double ab = 0, aa = 0, bb = 0;
        for (size_t i = 4410; i < y.size(); ++i) ab += x[i] * y[i], aa += x[i] * x[i], bb += y[i] * y[i];
        Lane l;
        l.v(kHarmony) = kTwoAbove;
        l.v(kLevel) = 1000;
        const float two = db(rms(l.play(x), 1, 3)) - db(rms(x, 1, 3));
        printf("     noise comes out %.3f like itself; %+.1f dB with two others\n", ab / std::sqrt(aa * bb), two);
        ok(ab / std::sqrt(aa * bb) > 0.95, "an s or a breath passes as it is");
    }
    {   // what a grain reads is in already, whatever the knobs: the ring ahead of the voice is full of cracks
        float worst = 0;
        int turned = 0;
        uint32_t z = 9;
        for (const float note : {38.0f, 55.0f, 74.0f}) {
            Sound x = sung(4, note, 0.2f, 1.0f);
            std::vector<uint32_t> state(cap::kFxStateBytes / 4), line(cap::kFxLineBytes / 4);
            d.start(state.data(), line.data(), kSr);
            int16_t v[cap::kFxValues];
            defaults(d, v);
            constexpr size_t kRing = 4096;   // of 16 bits, at the start of the line (VoiceTune.cpp's Line)
            int16_t* const ring = (int16_t*)line.data();
            for (size_t b = 0; (b + 1) * 32 <= x.size(); ++b) {
                if (b % 50 == 0) {
                    const auto any = [&](int from, int to) {
                        return (int16_t)(from + (int)((0.5f + 0.5f * noise(z)) * (float)(to - from + 1)));
                    };
                    for (int k = kTunes; k <= kWidth; ++k)
                        v[k] = std::min(any(d.params[k].lo, d.params[k].hi), d.params[k].hi);
                    if (b % 100) v[kMouth] = b % 200 < 100 ? -100 : 100;
                    d.set(state.data(), v, Song{});
                    ++turned;
                }
                for (size_t k = 32; k < 32 + 512; ++k) ring[(b * 32 + k) % kRing] = 32767;
                float l[32], r[32];
                Place p;
                p.notes[0] = (uint8_t)(b / 300 % 2 ? 0 : 60 + b / 300 % 7);
                p.chord[0] = 48, p.chord[1] = 52, p.chord[2] = 55;
                d.place(state.data(), p);
                d.process(state.data(), line.data(), &x[b * 32], &x[b * 32], l, r, 32);
                for (const float y : l) worst = std::max(worst, std::fabs(y));
            }
        }
        printf("     %d turns of every knob: %.2f at most, the cracks ahead are 1\n", turned, worst);
        ok(worst < 0.75f, "no grain catches up with what is in");
    }
    {
        const Sound x = sung(2, 50.4f);
        Lane full, lite, two, big;
        for (Lane* l : {&full, &lite, &big}) l->v(kHarmony) = kTwoAbove;
        two.v(kHarmony) = kTwoAbove, two.v(kLevel) = 1000;
        big.n = 64;
        lite.chain.shed(0, 1);
        const Sound a = full.play(x), b = big.play(x), c = lite.play(x);
        float apart = 0;
        for (size_t i = 8820; i < b.size(); ++i) apart = std::max(apart, std::fabs(a[i] - b[i]));
        const float by = db(rms(c, 1, 2)) - db(rms(x, 1, 2)), all = db(rms(two.play(x), 1, 2)) - db(rms(x, 1, 2));
        printf("     blocks of 32 and 64 are %.4f apart; the lighter way %+.1f dB, two others at the top %+.1f dB\n",
               apart, by, all);
        ok(apart < 1e-5f, "the board's block and the browser's sing the same");
        ok(std::fabs(noteAt(c, 1.5f, 50) - 50) < 0.02f && std::fabs(by) < 1.5f,
           "the lighter way leaves the lead, in tune and as loud");
        ok(std::fabs(all) < 3, "with every voice up it is about as loud as what came in");
    }
    {   // a singer between two notes, unsteady: the note may not chatter
        Lane l;
        l.play(sung(3, 50.5f, 0.3f, 0.12f));
        int turns = 0;
        for (size_t i = 1400; i < l.lead.size(); ++i)   // after a second
            turns += std::fabs(l.lead[i] - l.lead[i - 1]) > 0.5f;
        printf("     on the edge between two notes for two seconds: %d changes\n", turns);
        ok(turns <= 2, "a singer on the edge does not chatter");
    }
    {
        for (const float bad : {(float)NAN, (float)INFINITY, 1e30f}) {
            Sound x = sung(2, 50.4f);
            x[(size_t)(0.8f * kSr)] = bad;
            Lane l;
            const Sound y = l.play(x);
            bool sane = true;
            for (size_t i = (size_t)(0.85f * kSr); i < y.size(); ++i) sane = sane && std::isfinite(y[i]);
            ok(sane && std::fabs(noteAt(y, 1.5f, 50) - 50) < 0.02f, "one broken sample, and it sings again");
        }
        Lane l;
        const Sound y = l.play(join(join(sung(1, 50.4f), Sound((size_t)(2 * kSr))), sung(1, 57.4f)));
        ok(rms(y, 1.2f, 3) < 1e-6f && std::fabs(noteAt(y, 3.5f, 57) - 57) < 0.02f,
           "after a rest there is silence, and then the next word is in tune");
    }
    printf(fails ? "%d FAILED\n" : "voice tune: all held\n", fails);
    return fails != 0;
}
