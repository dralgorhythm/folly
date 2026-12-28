// A lane's LOW, MID, HIGH and COMP (fx/lane/LaneStrip.h) in the section: only their lane, nothing at 0, no click, and
// COMP doesn't move the lane in the mix.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "app/FxSettings.h"
#include "fx/FxSection.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, P = fx::FxSection::kSounds;
using Strip = fx::lane::LaneStrip;
int fails = 0;
void ok(bool good, const char* what) {
    printf("%s %s\n", good ? "  " : "FAIL", what);
    fails += !good;
}

struct Rig {
    std::vector<uint32_t> lines = std::vector<uint32_t>(cap::kFxLineBytes / sizeof(uint32_t));
    std::unique_ptr<fx::FxSection> s = std::make_unique<fx::FxSection>();
    app::FxSettings f;
    float l[P][kBlock], r[P][kBlock], gain[P];
    int at = 0;
    Rig() {
        app::defaultFx(f);
        s->setLaneLines(lines.data(), 1);
        s->init(kSr);
        for (float& g : gain) g = 1.0f;
        s->apply(f, 120);
    }
    void set(int lane, int low, int mid, int high, int comp) {
        const int16_t v[Strip::kKnobs] = {(int16_t)low, (int16_t)mid, (int16_t)high, (int16_t)comp};
        s->setStrip(lane, v);
    }
    // `voice(i)`: the lanes' sound at sample i; `each(b)`: before block b
    template <class V, class E>
    std::vector<float> play(uint32_t mask, float seconds, V voice, E each, float side = 1.0f, bool* same = nullptr) {
        std::vector<float> out;
        for (int b = 0, n = (int)(seconds * kSr) / kBlock; b < n; ++b, at += kBlock) {
            each(b);
            float *pl[P], *pr[P], ol[kBlock] = {}, orr[kBlock] = {};
            for (int p = 0; p < P; ++p) {
                pl[p] = l[p];
                pr[p] = r[p];
                for (int i = 0; i < kBlock; ++i) {
                    l[p][i] = (mask >> p) & 1u ? voice(at + i) : 0.0f;
                    r[p][i] = side * l[p][i];
                }
            }
            s->process(pl, pr, gain, mask, ol, orr, kBlock);
            out.insert(out.end(), ol, ol + kBlock);
            for (int i = 0; same && i < kBlock; ++i) *same = *same && ol[i] == orr[i];
        }
        return out;
    }
    template <class V>
    std::vector<float> play(uint32_t mask, float seconds, V voice) {
        return play(mask, seconds, voice, [](int) {});
    }
};
auto sine(float hz, float amp) {
    return [=](int i) { return amp * (float)std::sin(6.283185307 * hz * i / kSr); };
}
// four a second
float hit(int i) {
    const int k = i % 11025;
    return 0.7f * std::exp(-(float)k / 3000.0f) * (float)std::sin(6.283185307 * 180.0 * k / kSr);
}
double level(const std::vector<float>& v, float from = 0.0f) {
    double e = 0.0;
    size_t n = 0;
    for (size_t i = (size_t)(from * kSr); i < v.size(); ++i, ++n) e += v[i] * v[i];
    return 10.0 * std::log10(e / (double)n + 1e-20);
}
float corner(const std::vector<float>& v) {
    float c = 0.0f;
    for (size_t i = 2; i < v.size(); ++i) c = std::fmax(c, std::fabs(v[i] - 2.0f * v[i - 1] + v[i - 2]));
    return c;
}
}   // namespace

int main() {
    {
        Rig a, b;
        a.set(0, 0, 0, 0, 0);
        ok(!a.s->active(), "all at 0: the section has nothing to do");
        a.f.send[2][0] = b.f.send[2][0] = 40;   // (both sections run)
        a.s->apply(a.f, 120);
        b.s->apply(b.f, 120);
        b.set(0, 60, -60, 120, 1000);
        ok(a.play(4, 0.5f, hit) == b.play(4, 0.5f, hit), "one lane's knobs leave the others as they were, bit for bit");
        b.set(3, 120, 0, 0, 500);
        b.play(8, 0.2f, hit);
        a.play(8, 0.2f, hit);
        b.set(3, 0, 0, 0, 0);
        b.play(0, 0.1f, hit);
        a.play(0, 0.1f, hit);
        ok(!b.s->strip(3).running(), "turned back to 0 it rests");
        ok(a.play(8, 0.5f, hit) == b.play(8, 0.5f, hit), "and the lane is as it was, bit for bit");
    }
    {   // each its own part: 40 Hz, 900 Hz, 10 kHz
        const float hz[3] = {40.0f, 900.0f, 10000.0f};
        double db[3][3];
        for (int k = 0; k < 3; ++k)
            for (int t = 0; t < 3; ++t) {
                Rig a;
                a.set(1, k == 0 ? 90 : 0, k == 1 ? 90 : 0, k == 2 ? 90 : 0, 0);
                db[k][t] = level(a.play(2, 0.6f, sine(hz[t], 0.1f)), 0.2f) -
                    level(Rig().play(2, 0.6f, sine(hz[t], 0.1f)), 0.2f);
            }
        for (int k = 0; k < 3; ++k)
            printf("     knob %d at 9 dB: %.1f %.1f %.1f dB at 40, 900 and 10,000 Hz\n", k, db[k][0], db[k][1],
                   db[k][2]);
        bool own = true;
        for (int k = 0; k < 3; ++k)
            for (int t = 0; t < 3; ++t) own = own && (k == t ? db[k][t] > 6.5 : db[k][t] < 4.0);
        ok(own, "LOW, MID and HIGH each lean on their own part");
    }
    {   // every knob thrown to and fro twenty times a second on a held tone, against the tone at its loudest
        Rig a;
        const std::vector<float> got = a.play(1, 1.0f, sine(220.0f, 0.2f), [&](int b) {
            if (b % 69 == 0) {
                const bool up = (b / 69) & 1;
                a.set(0, up ? 120 : -120, up ? -120 : 120, up ? 120 : -120, up ? 1000 : 0);
            }
        });
        const float still = 0.2f * 4.0f * std::pow(6.2832f * 220.0f / kSr, 2.0f);   // 12 dB up
        printf("     sharpest corner %.5f, a still tone 12 dB up has %.5f\n", corner(got), still);
        ok(corner(got) < 1.5f * still, "a fast turn of all four never clicks");
    }
    {   // both corners thrown twenty times a second under a held tone, LOW up and HIGH down
        Rig a;
        const auto at = [&](bool far) {
            const int16_t v[Strip::kKnobs] = {120, 0, -120, 0};
            a.s->setStrip(0, v, far ? 790 : 60, far ? 8000 : 1200);
        };
        at(false);
        a.play(1, 0.2f, sine(220.0f, 0.2f));
        const std::vector<float> got = a.play(1, 1.0f, sine(220.0f, 0.2f), [&](int b) {
            if (b % 69 == 0) at((b / 69) & 1);
        });
        const float still = 0.2f * 4.0f * std::pow(6.2832f * 220.0f / kSr, 2.0f);
        printf("     corners thrown: sharpest corner %.5f, a still tone 12 dB up has %.5f\n", corner(got), still);
        ok(corner(got) < 1.5f * still, "a fast turn of the corners never clicks");
    }
    {   // LOW CUT, TILT and WIDTH
        const auto shaped = [&](int cut, int tilt, int width, float hz, float side) {
            Rig a, b;
            const int16_t v[Strip::kTurns] = {(int16_t)cut, (int16_t)tilt, (int16_t)width};
            a.s->shapeStrip(1, v);
            a.play(2, 0.5f, sine(hz, 0.2f), [](int) {}, side);
            b.play(2, 0.5f, sine(hz, 0.2f), [](int) {}, side);
            return (float)(level(a.play(
                               2, 0.5f, sine(hz, 0.2f), [](int) {}, side)) -
                           level(b.play(2, 0.5f, sine(hz, 0.2f), [](int) {}, side)));
        };
        const float under = shaped(200, 0, 100, 50.0f, 1.0f), over = shaped(200, 0, 100, 2000.0f, 1.0f);
        printf("     LOW CUT at 200 Hz: %.1f dB at 50 Hz, %.1f at 2 kHz\n", under, over);
        ok(under < -22.0f && over > -0.3f, "LOW CUT takes what is under it, 12 dB an octave");
        ok(shaped(20, 60, 100, 40.0f, 1.0f) < -4.0f && shaped(20, 60, 100, 12000.0f, 1.0f) > 4.0f,
           "TILT takes from the low end what it gives the high one");
        ok(shaped(20, 0, 0, 440.0f, -1.0f) < -60.0f && std::fabs(shaped(20, 0, 200, 440.0f, -1.0f) - 6.02f) < 0.05f,
           "WIDTH: at 0 what stands apart is gone, at 200% it is twice as loud");
        ok(shaped(20, 0, 200, 440.0f, 1.0f) == 0.0f, "and a lane in the middle stays as it came");
        Rig a, b;
        const int16_t all[Strip::kTurns] = {400, -60, 180}, rest[Strip::kTurns] = {20, 0, 100};
        a.s->shapeStrip(1, all);
        a.play(2, 0.2f, hit);
        b.play(2, 0.2f, hit);
        a.s->shapeStrip(1, rest);
        a.play(2, 0.4f, hit);
        b.play(2, 0.4f, hit);
        ok(!a.s->active(), "all at rest again: the section has nothing to do");
        ok(a.play(2, 0.3f, hit) == b.play(2, 0.3f, hit), "bit for bit");
        Rig m, k;   // a mover at a half: LOW CUT goes half its way in octaves
        const float by[Strip::kKnobs] = {}, turned[Strip::kTurns] = {0.5f, 0.5f, 0.5f};
        const int16_t same[Strip::kTurns] = {141, 30, 150};
        m.s->moveStrip(1, by, turned);
        k.s->shapeStrip(1, same);
        m.play(2, 0.4f, hit, [](int) {}, 0.3f);
        k.play(2, 0.4f, hit, [](int) {}, 0.3f);
        ok(std::fabs(level(m.play(
                         2, 0.5f, hit, [](int) {}, 0.3f)) -
                     level(k.play(
                         2, 0.5f, hit, [](int) {}, 0.3f))) < 0.1,
           "a mover at a half is each knob at a half");
        Rig f;
        const std::vector<float> got = f.play(
            1, 1.0f, sine(220.0f, 0.2f),
            [&](int b2) {
                if (b2 % 69 == 0) f.s->shapeStrip(0, (b2 / 69) & 1 ? all : rest);
            },
            0.3f);
        const float still = 0.2f * 2.0f * std::pow(6.2832f * 220.0f / kSr, 2.0f);   // 6 dB up
        printf("     the three thrown: sharpest corner %.5f, a still tone 6 dB up has %.5f\n", corner(got), still);
        ok(corner(got) < 1.5f * still, "a fast turn of all three never clicks");
    }
    {   // EQ switched off in a Ground
        Rig a, b;
        const float by[Strip::kKnobs] = {0.0f, 0.0f, 0.4f, 0.0f};
        a.set(1, 90, -60, 40, 0);
        a.play(2, 0.2f, sine(220.0f, 0.2f));
        b.play(2, 0.2f, sine(220.0f, 0.2f));
        a.s->flatStrips(true);
        a.set(1, 80, -60, 40, 0);
        a.s->moveStrip(1, by);
        const std::vector<float> down = a.play(2, 0.2f, sine(220.0f, 0.2f));
        b.play(2, 0.2f, sine(220.0f, 0.2f));
        ok(corner(down) < 1.5f * 0.2f * 4.0f * std::pow(6.2832f * 220.0f / kSr, 2.0f), "switched off without a click");
        ok(a.play(2, 0.3f, hit) == b.play(2, 0.3f, hit), "EQ off: the lane as it came, bit for bit");
        a.s->flatStrips(false);
        a.play(2, 0.2f, hit);
        b.play(2, 0.2f, hit);
        ok(std::fabs(level(a.play(2, 0.5f, sine(40.0f, 0.1f))) - level(b.play(2, 0.5f, sine(40.0f, 0.1f)))) > 4.0,
           "and on again");
    }
    {   // COMP
        Rig a, b, c;
        b.set(0, 0, 0, 0, 1000);
        c.set(0, 0, 0, 0, 1000);
        const std::vector<float> dry = a.play(1, 4.0f, hit), wet = b.play(1, 4.0f, hit);
        const std::vector<float> loud = c.play(1, 4.0f, [](int i) { return 0.05f * hit(i); });
        // a hit's first 60 ms against what is left a fifth of a second on
        const auto ends = [](const std::vector<float>& v) {
            const size_t at = 11025 * 12;
            return level(std::vector<float>(v.begin() + at, v.begin() + at + 2600)) -
                level(std::vector<float>(v.begin() + at + 8000, v.begin() + at + 10600));
        };
        printf("     four hits a second: %.1f dB louder; a hit falls %.1f dB, was %.1f\n",
               level(wet, 1.0f) - level(dry, 1.0f), ends(wet), ends(dry));
        ok(ends(wet) < ends(dry) - 5.0, "COMP draws a hit and its tail together");
        ok(std::fabs(level(wet, 1.0f) - level(dry, 1.0f)) < 2.0, "and the lane keeps its place in the mix");
        ok(std::fabs(level(loud, 1.0f) + 26.02 - level(wet, 1.0f)) < 0.1, "a sound 26 dB softer is held just as much");
    }
    {   // the start of a hit after a rest, the lane silent before it or only quiet
        struct Sound {
            const char* name;
            float (*at)(int);
        };
        static constexpr int kEvery = 22050;   // two a second
        const Sound sounds[] = {
            {"a steady tone",
             [](int i) {
                 const int k = i % kEvery;
                 return k < 11025 ? 0.5f * (float)std::sin(6.283185307 * 440.0 * k / kSr) : 0.0f;
             }},
            {"a kick",
             [](int i) {
                 const int k = i % kEvery;
                 return k < 13230 ? 0.8f * std::exp(-(float)k / 2600.0f) *
                         (float)std::sin(6.283185307 * (50.0 * k / kSr + 2.0 * (1.0 - std::exp(-k / 900.0))))
                                  : 0.0f;
             }},
            {"a 5 ms tick",
             [](int i) {
                 const int k = i % kEvery;
                 return k < 220 ? 0.6f * (1.0f - (float)k / 220.0f) * (float)std::sin(6.283185307 * 6000.0 * k / kSr)
                                : 0.0f;
             }},
            {"a tone over a hush",
             [](int i) {
                 const int k = i % kEvery;
                 return (k < 11025 ? 0.5f : 0.005f) * (float)std::sin(6.283185307 * 440.0 * k / kSr);
             }},
        };
        const auto peak = [](const std::vector<float>& v) {
            float p = 0.0f;
            for (size_t i = (size_t)kSr; i < v.size(); ++i) p = std::fmax(p, std::fabs(v[i]));
            return 20.0 * std::log10(p);
        };
        for (const Sound& s : sounds)
            for (int comp : {500, 1000}) {
                const auto run = [&](int amount) {
                    Rig a;
                    a.set(0, 0, 0, 0, amount);
                    std::vector<float> out;
                    // a silent lane is out of the mask, as the instrument leaves it
                    for (int b = 0; b < (int)(5.0f * kSr) / kBlock; ++b) {
                        bool any = false;
                        for (int i = 0; i < kBlock; ++i) any = any || s.at(a.at + i) != 0.0f;
                        const std::vector<float> one = a.play(any ? 1u : 0u, (kBlock + 0.5f) / kSr, s.at);
                        out.insert(out.end(), one.begin(), one.end());
                    }
                    return out;
                };
                const std::vector<float> dry = run(0), wet = run(comp);
                const double up = peak(wet) - peak(dry), more = level(wet, 1.0f) - level(dry, 1.0f);
                printf("     %s, COMP %d%%: peak %+.1f dB, loudness %+.1f dB\n", s.name, comp / 10, up, more);
                ok(up < 3.0 && std::fabs(more) < 2.0,
                   "a hit after a rest peaks no more than 3 dB higher, and is as loud");
            }
    }
    // no tick in front of a round note over the tail of the last: above 5 kHz it grows by no more than COMP can lift
    {
        const auto bass = [](int i) {
            const int k = i % 22050;   // two a second, each up in 2 ms without a corner
            const float rise = k < 88 ? 0.5f - 0.5f * (float)std::cos(3.14159265 * k / 88.0) : 1.0f;
            const auto ring = [](int n) {
                return std::exp(-(float)n / 6000.0f) * (float)std::cos(6.283185307 * 110.0 * n / kSr);
            };
            return 0.6f * (rise * ring(k) + ring(k + 22050));
        };
        const auto above = [](const std::vector<float>& v) {   // the highest above 5 kHz, once COMP has learnt the lane
            double z[4] = {}, top = 0.0;
            for (size_t i = 0; i < v.size(); ++i) {
                double y = v[i];
                for (double& p : z) {
                    p += 0.41 * (y - p);
                    y -= p;
                }
                if (i > 2 * (size_t)kSr) top = std::fmax(top, std::fabs(y));
            }
            return 20.0 * std::log10(top + 1e-9);
        };
        Rig dry;
        const std::vector<float> was = dry.play(1, 5.0f, bass);
        for (int comp : {500, 1000}) {
            Rig a;
            a.set(0, 0, 0, 0, comp);
            const std::vector<float> now = a.play(1, 5.0f, bass);
            // (60 dB under the note is not heard)
            const double grows = above(now) - std::fmax(above(was), 20.0 * std::log10(0.6e-3));
            printf("     a soft bass, COMP %d%%: %+.1f dB above 5 kHz\n", comp / 10, grows);
            ok(grows < 12.0, "no tick at the front of a soft note");
        }
    }
    {
        Rig a;
        a.set(0, 70, -30, 50, 800);
        bool same = true;
        a.play(1, 0.5f, hit, [](int) {}, 1.0f, &same);
        ok(same, "a mono lane stays mono");
        Rig b, m;
        b.set(0, 0, 0, 0, 500);
        const float by[Strip::kKnobs] = {0.0f, 0.0f, 0.0f, 0.5f};
        m.s->moveStrip(0, by);
        ok(b.play(1, 0.5f, hit) == m.play(1, 0.5f, hit), "a mover at a half is the knob at a half");
    }
    printf("%s\n", fails ? "FAILED" : "all good");
    return fails ? 1 : 0;
}
