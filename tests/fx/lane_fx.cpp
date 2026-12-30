// The effects a lane holds (fx/lane/LaneFx.h), in every place and order, at any WET. `lane_fx --levels` prints how loud
// each preset is against dry.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "../core/IdList.h"
#include "fx/FxAmp.h"
#include "fx/lane/BadLine.h"
#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Resonator.h"

using namespace fx::lane;

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;
int fails = 0;
void ok(bool good, const char* what) {
    if (!good) ++fails;
    printf("%s %s\n", good ? "  " : "FAIL", what);
}
using Sound = std::vector<float>;

enum Kind { DRUM, BASS, PAD, SINE, KINDS };
const char* const kKind[] = {"drum", "bass", "pad", "sine"};
float source(int kind, int i, uint32_t& rng) {
    const float t = (float)i / kSr, beat = std::fmod(t, 0.5f);
    const auto saw = [&](float hz) { return 2.0f * std::fmod(t * hz, 1.0f) - 1.0f; };
    rng = rng * 1664525u + 1013904223u;
    const float noise = (float)(int32_t)rng * (1.0f / 2147483648.0f);
    switch (kind) {
        case DRUM: return std::exp(-beat * 18.0f) * (0.5f * std::sin(6.2831853f * 180.0f * beat) + 0.35f * noise);
        case BASS: return 0.35f * std::exp(-beat * 3.0f) * (saw(55.0f) + 0.4f * std::sin(6.2831853f * 55.0f * t));
        case PAD: return 0.1f * (saw(220.0f) + saw(277.2f) + saw(329.6f) + saw(221.1f));
        default: return 0.3f * std::sin(6.2831853f * 220.0f * t);
    }
}

// its steps, or its clipping, are the effect: corners and new harmonics are no fault there
bool edgy(const EffectDesc& d) { return d.id == core::unit::LaneCrush || d.id == core::unit::LaneAmp; }

// new harmonics are the effect here too, but only as far as they are there with nothing moved
bool rich(const EffectDesc& d) {
    return d.id == core::unit::LaneSinger || d.id == core::unit::LaneCrease || d.id == core::unit::LaneShortwave ||
        d.id == core::unit::LaneVoiceTune;
}

struct Lane {
    std::unique_ptr<fx::FxAmp[]> amps{new fx::FxAmp[cap::kLaneFx]};
    int8_t holder[cap::kLaneFx];
    std::vector<uint32_t> lines = std::vector<uint32_t>(cap::kLaneFx * (cap::kFxLineBytes / sizeof(uint32_t)));
    std::unique_ptr<LaneFxPool> pool = std::make_unique<LaneFxPool>();
    bool was = false;
    LaneChain chain;
    Settings s = {};
    Song song;
    double at = 0.0;   // samples since PLAY
    uint8_t notes[Place::kNotes] = {};   // what it strikes
    bool hit = false;
    bool playing = false;   // only an effect that plays with the bar hears the difference
    Lane() {
        for (int i = 0; i < cap::kLaneFx; ++i) {
            amps[i].prepare(kSr);
            holder[i] = LaneFxPool::kFreeAmp;
        }
        pool->setAmps(amps.get(), holder, cap::kLaneFx);
        pool->init(kSr, lines.data(), cap::kLaneFx);
        chain.init(pool.get());
    }
    void put(int rec, const EffectDesc* d, int wet) {
        s.rec[rec].effect = d ? d->id : core::kNoUnit;
        if (d) defaults(*d, s.rec[rec].v);
        s.rec[rec].v[WET] = (int16_t)wet;
    }
    void lay() { chain.set(s, song); }
    void block(float* l, float* r, bool sounding, int n = kBlock) {
        pool->step();
        pool->place = {(float)(std::fmod(at / kSr * song.bpm / 60.0, kPlaceBeats)),
                       playing,
                       hit,
                       (uint32_t)at,
                       {notes[0], notes[1], notes[2], notes[3]}};

        at += n;
        if (!chain.idle()) chain.process(l, r, n, sounding, was);
        was = sounding;
    }
};

struct Heard {
    double dry = 0, wet = 0;
    float peak = 0, jump = 0;
    int when = 0;
    bool sane = true, same = true, mono = true;
};
// `at(block)` may change the lane as it goes. Loudness is taken after the first second.
template <class F>
Heard play(Lane& lane, int kind, float seconds, F at) {
    Heard h;
    uint32_t rng = 7;
    float last = 0.0f, before = 0.0f;
    const int blocks = (int)(seconds * kSr) / kBlock;
    for (int b = 0; b < blocks; ++b) {
        at(b);
        float l[kBlock], r[kBlock], x[kBlock];
        for (int i = 0; i < kBlock; ++i) x[i] = l[i] = r[i] = source(kind, b * kBlock + i, rng);
        lane.block(l, r, true);
        for (int i = 0; i < kBlock; ++i) {
            h.sane = h.sane && std::isfinite(l[i]) && std::isfinite(r[i]);
            h.same = h.same && l[i] == x[i] && r[i] == x[i];
            h.mono = h.mono && l[i] == r[i];
            h.peak = std::max({h.peak, std::fabs(l[i]), std::fabs(r[i])});
            if (std::fabs(l[i] - 2.0f * last + before) > h.jump) h.when = b;
            // the second difference: a sine has next to none, a step all of its height
            h.jump = std::max(h.jump, std::fabs(l[i] - 2.0f * last + before));
            before = last;
            last = l[i];
            if (b * kBlock < (int)kSr) continue;
            h.dry += 2.0 * x[i] * x[i];
            h.wet += (double)l[i] * l[i] + (double)r[i] * r[i];
        }
    }
    return h;
}
Heard play(Lane& lane, int kind, float seconds) {
    return play(lane, kind, seconds, [](int) {});
}
// dB it may be louder by: STUTTER plays more hits, each as loud as it was
float more(const EffectDesc& d) { return d.id == core::unit::LaneStutter ? 2.0f : 0.0f; }
float db(const Heard& h) { return (float)(10.0 * std::log10(h.wet / h.dry)); }
}   // namespace

int main(int argc, char** argv) {
    const bool levels = argc > 1 && !std::strcmp(argv[1], "--levels");
    if (levels) {
        for (int e = 0; e < count(); ++e)
            for (int p = 0; p < at(e)->nPresets; ++p) {
                printf("%-8s %-12s", at(e)->name, at(e)->presets[p].name);
                for (int k = 0; k < SINE; ++k) {
                    Lane lane;
                    lane.put(0, at(e), 0);
                    std::memcpy(lane.s.rec[0].v, at(e)->presets[p].v, sizeof lane.s.rec[0].v);
                    lane.lay();
                    const Heard h = play(lane, k, 4.0f);
                    printf("  %s %+5.1f dB peak %.2f", kKind[k], db(h), h.peak);
                }
                printf("\n");
            }
        return 0;
    }
    {
        bool ids = true, rows = true;
        for (int e = 0; e < count(); ++e) {
            const EffectDesc& d = *at(e);
            bool mono = true;
            for (int p = 0; p < d.nPresets; ++p) {
                Lane lane;
                lane.put(0, &d, 0);
                std::memcpy(lane.s.rec[0].v, d.presets[p].v, sizeof lane.s.rec[0].v);
                lane.lay();
                mono = mono && play(lane, DRUM, 2.0f).mono;
            }
            ok(mono == keepsMono(d.id),
               (std::string(d.name) + ": keepsMono() says what it does to a mono lane").c_str());
            ids = ids && find(d.id) == &d && !std::strcmp(d.params[WET].name, "WET") &&
                !std::strcmp(d.params[MODEL].name, "MODEL") && d.params[MODEL].hi + 1 == d.nModels;
            for (int m = 0; m < d.nModels; ++m) {
                rows = rows && d.pages[m][cap::kPageKnobs - 1] == WET;
                for (const uint8_t k : d.pages[m]) rows = rows && (k == kNoValue || k < d.nParams);
            }
            for (int i = 0; i < d.nParams; ++i) {
                rows = rows && d.params[i].def >= d.params[i].lo && d.params[i].def <= d.params[i].hi;
                for (int p = 0; p < d.nPresets; ++p)
                    rows = rows && d.presets[p].v[i] >= d.params[i].lo && d.presets[p].v[i] <= d.params[i].hi;
            }
        }
        ok(ids, "every effect is found by its id, and has WET and MODEL first");
        ok(rows, "every default, preset and page is inside its ranges, WET on the last knob");
        std::vector<IdRow> live;
        const auto word = [](std::string t) {
            for (char& c : t) c = c == ' ' ? '_' : c;
            return t;
        };
        for (int e = 0; e < count(); ++e) {
            std::string unit = word(at(e)->name);
            for (char& c : unit) c = (char)std::tolower(c);
            for (int i = 0; i < at(e)->nParams; ++i)
                live.push_back({unit + "." + std::to_string(i), word(at(e)->params[i].name)});
            for (int m = 0; m < at(e)->nModels; ++m)
                live.push_back({unit + ".model." + std::to_string(m), word(at(e)->params[MODEL].list[m])});
        }
        const std::string wrong = checkIdList(std::string(DBOY_IDS_DIR) + "/lane_fx.ids", live);
        ok(wrong.empty(),
           wrong.empty() ? "values and models keep their places (tests/core/ids/lane_fx.ids)" : wrong.c_str());
        ok(!find(core::unit::Prism), "an id that is no effect finds none");
    }
    {
        bool same = true, idle = true;
        for (int e = 0; e < count(); ++e) {
            Lane lane;
            for (int k = 0; k < cap::kLaneFx; ++k) lane.put(k, at((e + k) % count()), 0);
            lane.lay();
            idle = idle && lane.chain.idle();
            same = same && play(lane, DRUM, 0.5f).same;
        }
        Lane unknown;
        unknown.s.rec[1].effect = 60000;   // no unit has it
        unknown.s.rec[1].v[WET] = 1000;
        unknown.lay();
        ok(same && idle && unknown.chain.idle(),
           "WET at 0, and an effect this build lacks: the lane itself, bit for bit, and nothing runs");
    }
    {
        bool sane = true;
        float peak = 0.0f;
        for (int a = 0; a < count(); ++a)
            for (int b = 0; b < count(); ++b)
                for (int c = 0; c < count(); ++c)
                    for (int wet : {300, 1000}) {
                        Lane lane;
                        lane.put(0, at(a), wet);
                        lane.put(1, at(b), wet);
                        lane.put(2, at(c), wet);
                        lane.lay();
                        const Heard h = play(lane, DRUM, 1.5f);
                        sane = sane && h.sane;
                        peak = std::max(peak, h.peak);
                    }
        printf("     loudest peak %.2f (the drum's own is under 0.9)\n", peak);
        ok(sane && peak < 2.5f, "any three, in any order, the same one twice or three times: nothing runs away");
    }
    {
        float worst = 0.0f;
        for (int e = 0; e < count(); ++e)
            for (int k = 0; k < SINE; ++k) {
                printf("     %-7s %-5s", at(e)->name, kKind[k]);
                for (int wet = 200; wet <= 1000; wet += 200) {
                    Lane lane;
                    lane.put(0, at(e), wet);
                    lane.playing = true;
                    lane.lay();
                    const float d = db(play(lane, k, 4.0f));
                    worst = std::max(worst, std::fabs(d) - more(*at(e)));
                    printf(" %+5.1f", d);
                }
                printf(" dB at WET 20 to 100%%\n");
            }
        ok(worst <= 2.0f, "WET changes the sound and not how loud it is: within 2 dB of dry");
    }
    // an effect that is the same sound, changed, must keep step with it, or the two cancel (AMP turns the low notes)
    {
        float worst = 0.0f;
        std::string where;
        for (int e = 0; e < count(); ++e)
            for (int m = 0; at(e)->mix == Mix::Blend && m < at(e)->nModels; ++m)
                for (int k = 0; k < SINE; ++k) {
                    const auto at100 = [&](int wet) {
                        Lane lane;
                        lane.put(0, at(e), wet);
                        lane.s.rec[0].v[MODEL] = (int16_t)m;
                        lane.lay();
                        return db(play(lane, k, 2.5f));
                    };
                    const float full = at100(1000);
                    for (int wet : {250, 500, 750}) {
                        const float d = at100(wet) - full * (float)wet * 0.001f;
                        if (std::fabs(d) > std::fabs(worst)) {
                            worst = d;
                            where = std::string(at(e)->name) + " " + at(e)->params[MODEL].list[m] + " on " + kKind[k];
                        }
                    }
                }
        printf("     the worst: %s, %+.1f dB\n", where.c_str(), worst);
        ok(std::fabs(worst) < 2.0f, "WET at 25, 50 and 75%: between its two ends, nothing hollow");
    }
    {
        const EffectDesc* amp = find(core::unit::LaneAmp);
        float worst = 0.0f, peak = 0.0f;
        for (int m = 0; m < amp->nModels; ++m)
            for (int every : {30, 300}) {
                Lane lane;
                lane.put(0, amp, 1000);
                lane.s.rec[0].v[MODEL] = (int16_t)m;
                lane.s.rec[0].v[kOwn] = 0;
                lane.lay();
                const Heard h = play(lane, SINE, 4.0f, [&](int b) {
                    if (b % every == 0) {
                        lane.s.rec[0].v[WET] = (b / every) & 1 ? 0 : 1000;
                        lane.lay();
                    }
                });
                worst = std::max(worst, h.jump);
                peak = std::max(peak, h.peak);
                if (every == 30) continue;
                Lane half;
                half.put(0, amp, 500);
                half.s.rec[0].v[MODEL] = (int16_t)m;
                half.s.rec[0].v[kOwn] = 0;
                half.lay();
                const Heard c = play(half, SINE, 4.0f, [&](int b) {
                    if (b % every == 0) half.chain.shed(0, (b / every) & 1);
                    if (b % 700 == 699) {
                        half.s.rec[0].v[MODEL] = (int16_t)((half.s.rec[0].v[MODEL] + 1) % amp->nModels);
                        half.lay();
                    }
                });
                worst = std::max(worst, c.jump);
            }
        printf("     sharpest corner %.4f, peak %.2f of a sine of 0.30\n", worst, peak);
        ok(worst < 0.05f && peak < 0.5f, "AMP: no click from WET, its cheaper way or its model");
    }
    {
        float moved = 0.0f;
        const char* where = "";
        for (int e = 0; e < count(); ++e) {
            if (edgy(*at(e))) continue;
            const EffectDesc* other = edgy(*at((e + 1) % count())) ? at(0) : at((e + 1) % count());
            Lane lane;
            lane.put(0, at(e), 500);
            lane.put(1, other, 300);
            lane.lay();
            const Heard h = play(lane, SINE, 5.0f, [&](int b) {
                if (b == 1400) {
                    lane.s.swap(0, 1);
                    lane.lay();
                }
                if (b == 2400) {
                    lane.s.rec[0].v[WET] = 1000;
                    lane.lay();
                }
                if (b == 2800) {
                    lane.s.rec[0].v[WET] = 0;
                    lane.lay();
                }
                if (b == 3000) {
                    lane.s.rec[0].v[WET] = 600;
                    lane.lay();
                }
                if (b == 3600) {
                    lane.put(0, other, 500);
                    lane.lay();
                }
                if (b == 5000) {
                    lane.put(1, nullptr, 0);
                    lane.lay();
                }
            });
            printf("     %-7s sharpest corner %.4f, in block %d\n", at(e)->name, h.jump, h.when);
            float own = 0.0f;   // held, and twice in a row, as `other` is above
            for (const EffectDesc* d : {at(e), other}) {
                if (!rich(*d)) continue;
                Lane still;
                still.put(0, d, 500);
                still.put(1, d, 300);
                still.s.swap(0, 1);
                still.lay();
                own = std::max(own, play(still, SINE, 5.0f).jump);
            }
            if (own > 0.0f) {
                printf("     its own, held: %.4f\n", own);
                if (h.jump < 1.2f * own) continue;
            }
            if (h.jump > moved) {
                moved = h.jump;
                where = at(e)->name;
            }
        }
        printf("     the worst: %s. A sample dropped from this sine is %.2f\n", where, 0.3f);
        ok(moved < 0.01f, "another effect, another order, WET thrown from end to end: no click");
    }
    {   // what comes up above 4 kHz, against the sine
        const auto above = [](std::vector<float> x) {
            double e = 0;
            for (int pass = 0; pass < 2; ++pass) {   // 24 dB an octave
                const double w = 2 * 3.14159265358979 * 4000 / kSr, a = std::sin(w) / 1.4142135623731, c = std::cos(w),
                             a0 = 1 + a;
                double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
                for (float& v : x) {
                    const double y = ((1 + c) / 2 * (v - 2 * x1 + x2) + 2 * c * y1 - (1 - a) * y2) / a0;
                    x2 = x1;
                    x1 = v;
                    y2 = y1;
                    y1 = y;
                    v = (float)y;
                }
            }
            for (size_t i = x.size() / 4; i < x.size(); ++i) e = std::max(e, std::fabs((double)x[i]));
            return (float)(20.0 * std::log10(e / 0.3 + 1e-9));
        };
        float worst = -200.0f;
        std::string where;
        for (int e = 0; e < count(); ++e)
            for (int m = 0; m < at(e)->nModels; ++m) {
                const EffectDesc& d = *at(e);
                const std::string name = d.params[MODEL].list[m];
                if (edgy(d) || name == "LORES") continue;   // steps are what they are for
                for (int p = rich(d) && d.nModels > 1 ? (int)MODEL : (int)kOwn; p < d.nParams; ++p) {
                    const std::string knob = d.params[p].name;
                    // two slide like tape; one dips on purpose
                    if (knob == "TIME" || knob == "DELAY" || knob == "SIZE") continue;
                    const auto run = [&](int held) {   // -1: thrown
                        Lane lane;
                        lane.put(0, &d, 1000);
                        lane.s.rec[0].v[MODEL] = (int16_t)m;
                        if (held >= 0) lane.s.rec[0].v[p] = (int16_t)held;
                        lane.lay();
                        std::vector<float> out;
                        uint32_t rng = 7;
                        for (int b = 0; b < 2800; ++b) {
                            if (held < 0 && b >= 1400 && b % 100 == 0) {
                                lane.s.rec[0].v[p] = b % 200 ? d.params[p].hi : d.params[p].lo;
                                lane.lay();
                            }
                            float l[kBlock], r[kBlock];
                            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = source(SINE, b * kBlock + i, rng);
                            lane.block(l, r, true);
                            out.insert(out.end(), l, l + kBlock);
                        }
                        return above(out);
                    };
                    float a = run(-1);
                    if (rich(d)) {
                        float own = -200.0f;
                        // nine places of the knob
                        for (int k = 0; k <= 8; ++k)
                            own = std::max(own, run(d.params[p].lo + (d.params[p].hi - d.params[p].lo) * k / 8));
                        printf("     %s %s: %.0f dB, held %.0f\n", name.c_str(), knob.c_str(), a, own);
                        // halfway to another MODEL is a third sound
                        if (a < own + (p == MODEL ? 8.0f : 2.0f)) continue;
                    }
                    if (a > -60.0f) printf("     %s %s: %.0f dB\n", name.c_str(), knob.c_str(), a);
                    if (a > worst) {
                        worst = a;
                        where = name + " " + knob;
                    }
                }
            }
        printf("     the worst: %s, %.0f dB\n", where.c_str(), worst);
        ok(worst < -50.0f, "a knob thrown from end to end glides: no click");
    }
    {
        const auto run = [&](bool turned) {
            Lane lane;
            lane.put(0, find(core::unit::LaneDelay), 1000);
            const int16_t lores = 2;   // its place in the list
            lane.s.rec[0].v[MODEL] = lores;
            lane.lay();
            return play(lane, SINE, 5.0f, [&](int b) {
                if (turned && b > 400 && b % 37 == 0) {
                    lane.s.rec[0].v[MODEL] = (int16_t)(b / 37 % 2 ? 1 : lores);
                    lane.lay();
                }
            });
        };
        const float own = run(false).jump, turned = run(true).jump;
        printf("     LORES's own corner %.3f, turned there and back %.3f\n", own, turned);
        ok(turned < 1.3f * own, "DELAY's MODEL turned to LORES starts on what is there: no click");
    }
    {   // ROOM's lines change length, AMP its model (both add next to no harmonics)
        const auto turned = [&](uint16_t id, int from, int to) {
            const EffectDesc& d = *find(id);
            Lane lane;
            const auto put = [&](int p) {
                std::memcpy(lane.s.rec[0].v, d.presets[p].v, sizeof lane.s.rec[0].v);
                lane.s.rec[0].v[WET] = 1000;
                lane.lay();
            };
            lane.put(0, &d, 1000);
            put(from);
            return play(lane, SINE, 5.0f,
                        [&](int b) {
                            if (b > 400 && b % 600 == 0) put(b / 600 % 2 ? to : from);
                        })
                .jump;
        };
        const float room = std::max(turned(core::unit::LaneRoom, 0, 2), turned(core::unit::LaneRoom, 1, 3)),
                    amp = turned(core::unit::LaneAmp, 0, 4);
        printf("     sharpest corner: ROOM %.4f, AMP %.4f\n", room, amp);
        ok(room < 0.008f && amp < 0.0035f, "ROOM and AMP change preset under a held note: no tick");
    }
    {   // BASS' filters get there in steps (0.015 in one go)
        Lane lane;
        lane.put(0, find(core::unit::LaneAmp), 1000);
        lane.s.rec[0].v[MODEL] = 0;
        lane.lay();
        const float jump = play(lane, SINE, 5.0f, [&](int b) {
                               if (b > 400 && b % 300 == 0) {
                                   lane.s.rec[0].v[kOwn + 1] = b / 300 % 2 ? 120 : -120;
                                   lane.lay();
                               }
                           }).jump;
        printf("     AMP's BASS thrown: %.4f\n", jump);
        ok(jump < 0.006f, "AMP's BASS glides");
    }
    {
        bool rang = true, slept = true;
        for (int e = 0; e < count(); ++e) {
            Lane lane;
            lane.put(0, at(e), 500);
            lane.lay();
            play(lane, DRUM, 1.0f);
            rang = rang && lane.chain.ringing();
            for (int b = 0; b < (int)(20.0f * kSr) / kBlock; ++b) {
                float l[kBlock] = {}, r[kBlock] = {};
                lane.block(l, r, false);
            }
            slept = slept && !lane.chain.ringing() && lane.chain.cost() == 0.0f;
        }
        ok(rang && slept, "the tail rings on when the lane stops, and then the effect sleeps");
    }
    {   // LORES' steps fed on their own rounding can ring for good
        bool slept = true;
        for (int crush : {0, 500, 750, 1000}) {
            Lane lane;
            lane.put(0, find(core::unit::LaneDelay), 1000);
            int16_t* const v = lane.s.rec[0].v;
            v[MODEL] = 2;
            v[kOwn + 1] = 1000;
            v[kOwn + 6] = (int16_t)crush;
            lane.lay();
            play(lane, PAD, 3.0f);
            for (int b = 0; b < (int)(60.0f * kSr) / kBlock && lane.chain.ringing(); ++b) {
                float l[kBlock] = {}, r[kBlock] = {};
                lane.block(l, r, false);
            }
            if (lane.chain.ringing()) {
                slept = false;
                printf("     CRUSH %d still rings after a minute\n", crush);
            }
        }
        ok(slept, "DELAY at full FEEDBACK falls silent, whatever its CRUSH");
    }
    {
        bool slept = true;
        for (int e = 0; e < count(); ++e) {
            const EffectDesc& d = *at(e);
            const auto knob = [&](std::initializer_list<const char*> names) {
                for (int i = kOwn; i < d.nParams; ++i)
                    for (const char* n : names)
                        if (!std::strcmp(d.params[i].name, n)) return i;
                return 0;
            };
            const int keeps = knob({"FEEDBACK", "DECAY"}), depth = knob({"DEPTH"}), time = knob({"DELAY"});
            if (!keeps) continue;
            // DEPTH and DELAY at either end
            for (int m = 0; m < d.nModels; ++m)
                for (int kind : {BASS, PAD})
                    for (int ends = 0; ends < 4; ++ends) {
                        if ((!depth && (ends & 1)) || (!time && (ends & 2))) continue;
                        Lane lane;
                        lane.put(0, &d, 1000);
                        int16_t* const v = lane.s.rec[0].v;
                        v[MODEL] = (int16_t)m;
                        v[keeps] = d.params[keeps].hi;
                        if (depth) v[depth] = (ends & 1) ? d.params[depth].hi : d.params[depth].lo;
                        if (time) v[time] = (ends & 2) ? d.params[time].hi : d.params[time].lo;
                        lane.lay();
                        play(lane, kind, 3.0f);
                        for (int b = 0; b < (int)(60.0f * kSr) / kBlock && lane.chain.ringing(); ++b) {
                            float l[kBlock] = {}, r[kBlock] = {};
                            lane.block(l, r, false);
                        }
                        if (lane.chain.ringing()) {
                            slept = false;
                            printf("     %s model %d, DEPTH %s, DELAY %s, still rings after a minute\n", d.name, m,
                                   (ends & 1) ? "up" : "down", (ends & 2) ? "up" : "down");
                        }
                    }
        }
        ok(slept, "FEEDBACK or DECAY at the top: every effect falls silent and sleeps");
    }
    {
        float peak = 0.0f, most = -99.0f;
        const auto pile = [&](const std::vector<uint16_t>& ids, int kind) {
            Lane lane;
            int k = 0;
            for (const uint16_t id : ids) {
                const EffectDesc& d = *find(id);
                lane.put(k, &d, 1000);
                for (int i = kOwn; i < d.nParams; ++i)
                    if (!std::strcmp(d.params[i].name, "FEEDBACK")) lane.s.rec[k].v[i] = d.params[i].hi;
                ++k;
            }
            lane.lay();
            const Heard h = play(lane, kind, 12.0f);
            peak = std::max(peak, h.peak);
            most = std::max(most, db(h));
        };
        using namespace core::unit;
        for (int kind : {BASS, PAD}) {
            pile({LaneDelay}, kind);
            pile({LaneDelay, LaneDelay, LaneDelay}, kind);
            pile({LaneDelay, LaneDelay, LanePhaser}, kind);
            pile({LaneChorus, LanePhaser, LanePhaser}, kind);
        }
        printf("     loudest peak %.2f, %+.1f dB over dry\n", peak, most);
        ok(peak < 3.5f && most < 20.0f, "FEEDBACK at full in every slot: no runaway");
    }
    {   // what a high note leaves on the wrong side of ROOM's half rate
        const auto wrong = [&](double hz) {
            Lane lane;
            lane.put(0, find(core::unit::LaneRoom), 1000);
            lane.s.rec[0].v[kOwn + 2] = 1000;
            lane.s.rec[0].v[kOwn + 4] = 1000;
            lane.lay();
            double re = 0, im = 0;
            constexpr int from = (int)kSr, all = 3 * from;
            const double w = 2 * 3.14159265358979 / kSr, mirror = w * (kSr * 0.5 - hz);
            for (int b = 0; b < all / kBlock; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = (float)(0.3 * std::sin(w * hz * (b * kBlock + i)));
                lane.block(l, r, true);
                for (int i = 0; i < kBlock; ++i) {
                    const int at = b * kBlock + i;
                    if (at < from) continue;
                    re += l[i] * std::cos(mirror * at);
                    im += l[i] * std::sin(mirror * at);
                }
            }
            return (float)(20.0 * std::log10(2.0 * std::hypot(re, im) / (all - from) / 0.3 + 1e-9));
        };
        float worst = -200.0f;
        for (double hz : {5000.0, 7000.0, 8000.0, 14000.0, 15000.0, 17000.0}) {
            const float a = wrong(hz);
            printf("     ROOM, a note at %5.0f Hz: %.0f dB at %5.0f\n", hz, a, kSr * 0.5 - hz);
            worst = std::max(worst, a);
        }
        ok(worst < -26.0f, "ROOM adds no second note over a high one");
    }
    {
        const EffectDesc* room = find(core::unit::LaneRoom);
        bool good = true;
        for (int decay : {200, 500, 900}) {
            Lane lane;
            lane.put(0, room, 1000);
            lane.s.rec[0].v[kOwn + 1] = (int16_t)decay;
            lane.s.rec[0].v[kOwn + 2] = 1000;
            lane.lay();
            play(lane, PAD, 1.5f);
            const float want = expo(decay, 0.12f, 4.0f);
            double e0 = 0, e1 = 0;
            const int span = (int)(0.5f * want * kSr) / kBlock, from = (int)(0.09f * kSr) / kBlock,
                      win = std::max(8, span / 4);
            for (int b = 0; b < from + span + win; ++b) {
                float l[kBlock] = {}, r[kBlock] = {};
                lane.block(l, r, false);
                double e = 0;
                for (int i = 0; i < kBlock; ++i) e += l[i] * l[i] + r[i] * r[i];
                if (b >= from && b < from + win) e0 += e;
                if (b >= from + span) e1 += e;
            }
            const float fell = (float)(10.0 * std::log10(e0 / e1)), got = 0.5f * want * 60.0f / fell;
            printf("     DECAY %d: %.2f s, measured %.2f s\n", decay, want, got);
            good = good && got > 0.6f * want && got < 1.25f * want;
        }
        ok(good, "ROOM falls as fast as DECAY says");
    }
    {
        Lane lane;
        lane.put(1, find(core::unit::LanePhaser), 1000);
        lane.s.rec[1].v[kOwn] = 1000;   // RATE at 6 Hz
        lane.lay();
        float lo = 1.0f, hi = 0.0f, was = -1.0f;
        int turns = 0;
        bool up = true, sane = lane.chain.sweep(1) == 0.5f;
        play(lane, SINE, 2.0f, [&](int b) {
            const float at = lane.chain.sweep(1);
            sane = sane && at >= 0.0f && at <= 1.0f && lane.chain.sweep(0) == 0.5f;
            lo = std::min(lo, at);
            hi = std::max(hi, at);
            if (b > 2 && (at > was) != up && at != was) {
                up = !up;
                ++turns;
            }
            was = at;
        });
        printf("     PHASER's sweep: %.2f to %.2f, %d turns in 2 s at 6 Hz\n", lo, hi, turns);
        ok(sane && lo < 0.01f && hi > 0.99f && turns >= 23 && turns <= 25, "a page can ask where PHASER's sweep is");
    }
    {   // STUTTER: a sixteenth is 5513 samples at 120 BPM
        constexpr int kStep = 11025 / 2, kBar = 88200, kCatch = 3 * kBar / 4;
        struct Out {
            std::vector<float> in, out;
            float lo = 1.0f, hi = 0.0f, before = 0.0f;
        };
        // a burst that dies away, on each beat in `beats` of every bar; two bars of output
        const auto run = [&](unsigned beats, int speed, int fade, bool playing) {
            Lane lane;
            lane.put(0, find(core::unit::LaneStutter), 1000);
            int16_t* v = lane.s.rec[0].v;
            v[kOwn + 3] = (int16_t)speed;
            v[kOwn + 4] = (int16_t)fade;
            v[kOwn + 5] = 1000;   // SPEED, FADE, TONE
            lane.playing = playing;
            lane.lay();
            Out o;
            uint32_t rng = 7;
            for (int b = 0; b < 2 * kBar / kBlock; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) {
                    const int n = (b * kBlock + i) % kBar, beat = n / (kBar / 4), in = n % (kBar / 4);
                    rng = rng * 1664525u + 1013904223u;
                    l[i] = r[i] = (beats >> beat) & 1u
                        ? 0.5f * std::exp(-(float)in / 1500.0f) * ((float)(rng >> 8) / 8388608.0f - 1.0f)
                        : 0.0f;
                }
                o.in.insert(o.in.end(), l, l + kBlock);
                lane.block(l, r, true);
                o.out.insert(o.out.end(), l, l + kBlock);
                const float s = lane.chain.sweep(0);
                const int n = b * kBlock % kBar;
                if (n > kCatch + kBlock && n < kBar - 200) {
                    o.lo = std::min(o.lo, s);
                    o.hi = std::max(o.hi, s);
                } else if (n > kBlock && n < kCatch - kBlock) o.before = std::max(o.before, s);
            }
            return o;
        };
        // how far out[at..] is from g times in[from..], forward or back, as a share of the hit's height. The first and
        // last 200 are the seams'.
        const auto off = [](const Out& o, int at, int from, float g, int by) {
            float d = 0.0f;
            for (int i = 200; i < kStep - 200; ++i)
                d = std::max(d, std::fabs(o.out[(size_t)(at + i)] - g * o.in[(size_t)(from + by * i)]));
            return d;
        };
        const Out once = run(15u, 0, 0, true), fades = run(15u, 0, 1000, true), back = run(15u, 2, 0, true),
                  quiet = run(1u, 0, 0, true), still = run(1u, 0, 0, false);
        bool through = true;
        for (int i = 0; i < kCatch; ++i) through = through && once.out[(size_t)i] == once.in[(size_t)i];
        ok(through, "STUTTER leaves the lane alone until the last beat");
        // the slice starts at the block's sample the beat falls in: one either way
        const auto near = [&](const Out& o, int catchAt, int from) {
            float best = 1.0f;
            for (int j = -2; j <= 2; ++j)
                best = std::min(best,
                                std::max(off(o, catchAt + kStep, from + j, 1.0f, 1),
                                         off(o, catchAt + 2 * kStep, from + j, 1.0f, 1)));
            return best;
        };
        printf("     STUTTER repeats to %.4f, on a silent beat to %.4f\n", near(once, kCatch, kCatch),
               near(quiet, kBar + kCatch, kBar));
        ok(near(once, kCatch, kCatch) < 0.02f, "STUTTER plays the beat's first sixteenth again, in time");
        double loud[3] = {};
        for (int k = 0; k < 3; ++k)
            for (int i = 200; i < kStep - 200; ++i)
                loud[k] += std::pow(fades.out[(size_t)(kCatch + (k + 1) * kStep + i)], 2);
        ok(loud[1] < 0.2 * loud[0] && loud[2] < 0.2 * loud[1], "FADE takes from each repeat");
        double rise = 0, fall = 0;
        for (int i = 200; i < kStep / 2; ++i) {
            fall += std::pow(back.out[(size_t)(kCatch + kStep + i)], 2);
            rise += std::pow(back.out[(size_t)(kCatch + 2 * kStep - i)], 2);
        }
        ok(rise > 5.0 * fall, "BACK swells into the hit");
        double heard = 0, own = 0;
        for (int i = 200; i < kStep; ++i) {
            heard += std::pow(quiet.out[(size_t)(kBar + kCatch + kStep + i)], 2);
            own += std::pow(quiet.in[(size_t)(kBar + i)], 2);
        }
        ok(heard > 0.5 * own, "a beat that is silent gets the lane's last hit, a second and a half old");
        double soon = 0;
        for (int i = 200; i < kStep; ++i) soon += std::pow(still.out[(size_t)(kStep + i)], 2);
        ok(soon > 0.5 * own, "while the song stands still a hit is caught at once");
        ok(once.before == 0.0f && once.lo < 0.05f && once.hi > 0.9f && once.hi <= 1.0f,
           "a page can ask how far a catch has gone");
    }
    {   // three notches at a corner's tan 15, 45 and 75 degrees
        const EffectDesc& d = *find(core::unit::LanePhaser);
        const float hz = 200.0f * std::pow(20.0f, 0.46f);
        const auto at = [&](int feedback, float times) {   // dB of a sine that many times the corner
            alignas(8) unsigned char state[cap::kFxStateBytes] = {};
            // RATE lowest, DEPTH 0
            const int16_t v[cap::kFxValues] = {1000, 0, 0, 0, 460, (int16_t)feedback, 0, 1000, 2};
            d.start(state, nullptr, kSr);
            d.set(state, v, {});
            double in = 0, out = 0;
            for (int i = 0; i < 44100; i += kBlock) {
                float x[kBlock], l[kBlock], r[kBlock];
                for (int k = 0; k < kBlock; ++k)
                    x[k] = 0.3f * std::sin(6.2831853f * std::fmod(hz * times / kSr * (float)(i + k), 1.0f));
                d.process(state, nullptr, x, x, l, r, kBlock);
                for (int k = 0; i > 22050 && k < kBlock; ++k) {
                    in += x[k] * x[k];
                    out += l[k] * l[k];
                }
            }
            return (float)(10.0 * std::log10(out / in + 1e-12));
        };
        bool notched = true;
        for (int fb : {0, 900}) {
            printf("     PHASER, FEEDBACK %3d:", fb);
            for (const float times : {0.05f, 0.268f, 0.577f, 1.0f, 1.732f, 3.732f}) {
                const float g = at(fb, times);
                printf(" %+.1f", g);
                notched = notched &&
                    (times < 0.1f                                              ? std::fabs(g) < 1.5f
                         : times == 0.268f || times == 1.0f || times == 3.732f ? g < -20.0f
                                                                               : g > (fb ? 6.0f : 1.0f));
            }
            printf(" dB\n");
        }
        ok(notched, "PHASER takes three notches out, FEEDBACK lifts what is between, and the bass keeps its level");
    }
    {   // RING is the time to -60 dB
        const EffectDesc& d = *find(core::unit::LaneResonator);
        // its values, two of its chords
        const int kNote = kOwn, kChord = kOwn + 1, kRingAt = kOwn + 2, kCut = kOwn + 5, kSeventh = 5, kTriad = 4;
        alignas(8) unsigned char state[cap::kFxStateBytes];
        std::vector<uint32_t> line(cap::kFxLineBytes / sizeof(uint32_t));
        int16_t v[cap::kFxValues];
        // a burst of noise, and what comes of it
        const auto ring = [&](const Song& song, float seconds, std::vector<float>* heard = nullptr) {
            std::memset(state, 0, sizeof state);
            std::fill(line.begin(), line.end(), 0u);
            d.start(state, line.data(), kSr);
            d.set(state, v, song);
            Sound out;
            uint32_t rng = 7;
            for (int b = 0; b < (int)(seconds * kSr) / kBlock; ++b) {
                float l[kBlock], r[kBlock];
                // 9 ms
                for (int i = 0; i < kBlock; ++i) {
                    rng = rng * 1664525u + 1013904223u;
                    l[i] = r[i] = b < 12 ? 0.3f * (float)(int32_t)rng * (1.0f / 2147483648.0f) : 0.0f;
                }
                d.process(state, line.data(), l, r, l, r, kBlock);
                for (int i = 0; i < kBlock; ++i) out.push_back(0.5f * (l[i] + r[i]));
                if (heard)
                    for (int k = 0; k < kStrings; ++k) heard->push_back(d.level(state, k));
            }
            return out;
        };
        const auto strength = [&](const Sound& x, double hz) {
            double a = 0, q = 0;
            const int from = 4410, n = (int)x.size() - from;
            for (int i = 0; i < n; ++i) {
                const double h = 0.5 - 0.5 * std::cos(6.283185307 * i / n), w = 6.283185307 * hz / kSr * i;
                a += h * x[from + i] * std::cos(w);
                q += h * x[from + i] * std::sin(w);
            }
            return a * a + q * q;
        };
        const auto hzOf = [](double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); };
        double worst = 0;
        bool chords = true;
        for (int m = 0; m < d.nModels; ++m)
            for (int note : {-7, 0, 9})
                // C MINOR, A MAJOR, D# MIN PENT
                for (const Song song : {Song{120.0f, 0, 2}, Song{120.0f, 9, 1}, Song{120.0f, 3, 11}}) {
                    defaults(d, v);
                    v[MODEL] = (int16_t)m;
                    v[kNote] = (int16_t)note;
                    v[kChord] = kSeventh;
                    v[kRingAt] = 800;
                    v[kCut] = 0;
                    const Sound x = ring(song, 2.0f);
                    uint8_t notes[kStrings];
                    stringNotes(v, song, notes);
                    for (const uint8_t n : notes) {
                        double best = 0, at = 0;
                        for (int c = -30; c <= 30; c += 2) {
                            const double e = strength(x, hzOf(n + c * 0.01));
                            if (e > best) {
                                best = e;
                                at = c;
                            }
                        }
                        worst = std::max(worst, std::fabs(at));
                        chords = chords && best > 100.0 * strength(x, hzOf(n + 0.5));
                    }
                }
        printf("     its strings: at most %.0f cents off\n", worst);
        ok(chords && worst <= 4.0, "RESONATOR's strings sound the notes its page shows, in tune");
        defaults(d, v);
        v[kChord] = kTriad;
        uint8_t minor[kStrings], major[kStrings], none[kStrings];
        stringNotes(v, {120.0f, 9, 2}, minor);
        stringNotes(v, {120.0f, 9, 1}, major);
        stringNotes(v, {120.0f, 9, 0}, none);
        ok(minor[0] == 57 && minor[1] == 60 && minor[2] == 64 && minor[3] == 69 && major[1] == 61 &&
               !std::memcmp(major, none, sizeof none),
           "TRIAD is the key's own chord: A C E in A MINOR, A C# E in A MAJOR and with no scale");
        bool rings = true;
        for (int m = 0; m < d.nModels; ++m)
            for (int at : {300, 600, 900}) {
                defaults(d, v);
                v[MODEL] = (int16_t)m;
                v[kRingAt] = (int16_t)at;
                const float want = expo(at, 0.08f, 8.0f);
                std::vector<float> heard;
                const Sound x = ring({}, want + 0.5f, &heard);
                const auto energy = [&](int from) {
                    double e = 1e-20;
                    for (int i = from; i < from + 1600; ++i) e += x[i] * x[i];
                    return e;
                };
                const int from = 2205, span = (int)(0.5f * want * kSr);
                const float got = 0.5f * want * 60.0f / (float)(10.0 * std::log10(energy(from) / energy(from + span)));
                printf("     %s RING %d: %.2f s, measured %.2f s\n", d.params[MODEL].list[m], at, want, got);
                float most = 0.0f;
                for (const float h : heard) most = std::max(most, h);
                rings = rings && got > 0.6f * want && got < 1.4f * want && most > 0.02f && most < 1.0f &&
                    heard.back() < 0.1f * most;
            }
        ok(rings, "RESONATOR rings as long as RING says, and each string's level goes with it");
    }
    {
        const EffectDesc* crush = find(core::unit::LaneCrush);
        const auto off = [&](int bits) {   // what BITS adds to a pad, against the pad, dB
            Lane a, b;
            for (Lane* x : {&a, &b}) {
                x->put(0, crush, 1000);
                int16_t* v = x->s.rec[0].v;
                v[kOwn] = 0;
                v[kOwn + 1] = 0;
                v[kOwn + 2] = 0;
                v[kOwn + 3] = 1000;
            }
            b.s.rec[0].v[kOwn] = (int16_t)bits;
            a.lay();
            b.lay();
            double d = 0, e = 0;
            uint32_t rng = 7;
            for (int k = 0; k < 1000; ++k) {
                float l[kBlock], r[kBlock], m[kBlock], n[kBlock];
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = m[i] = n[i] = source(PAD, k * kBlock + i, rng);
                a.block(l, r, true);
                b.block(m, n, true);
                for (int i = 0; i < kBlock && k > 200; ++i) {
                    d += (l[i] - m[i]) * (l[i] - m[i]);
                    e += l[i] * l[i];
                }
            }
            return (float)(10.0 * std::log10(d / e));
        };
        const float third = off(300), all = off(1000);
        printf("     BITS adds %.0f dB at 300, %.0f dB at 1000\n", third, all);
        ok(third > -38.0f && all > third + 15.0f, "BITS is heard in its first third");
    }
    {   // a hit after a silence long enough for everything to sleep. WET up all along, or opened by a lock on the hit.
        bool same = true;
        for (int e = 0; e < count(); ++e)
            for (const bool lock : {false, true}) {
                const auto hit = [&](const EffectDesc* front, int fronts) {
                    Lane lane;
                    for (int k = 0; k < fronts; ++k) lane.put(k, front, 1);
                    lane.put(fronts, at(e), lock ? 0 : 1000);
                    lane.lay();
                    double sum = 0;
                    for (int b = 0; b < 9000; ++b) {
                        if (b == 8000) {
                            lane.s.rec[fronts].v[WET] = 1000;
                            lane.lay();
                        }
                        float l[kBlock] = {}, r[kBlock] = {};
                        const bool plays = b % 8000 < 4;   // a short hit, all attack
                        if (plays)
                            for (int i = 0; i < kBlock; ++i)
                                l[i] = r[i] = 0.8f * std::exp(-0.02f * (float)(b % 8000 * kBlock + i));
                        lane.block(l, r, plays);
                        if (b >= 8000)
                            for (float v : l) sum += v * v;
                    }
                    return (float)(10.0 * std::log10(sum));
                };
                const float alone = hit(nullptr, 0);
                for (int f = 0; f < count(); ++f)
                    for (int fronts = 1; fronts < cap::kLaneFx; ++fronts) {
                        const float d = hit(at(f), fronts) - alone;
                        // CRUSH matches its level over what came before, the tail in front of it too
                        if (std::fabs(d) > 1.0f) {
                            same = false;
                            printf("     %s behind %d of %s%s: %+.1f dB\n", at(e)->name, fronts, at(f)->name,
                                   lock ? ", WET opened on the hit" : "", d);
                        }
                    }
            }
        ok(same, "a hit after silence keeps its attack through an effect in every place");
    }
    // a tail past the half second an effect stays awake with its WET down. Then WET opened under a sound that came
    // while the effect slept.
    {
        bool same = true, smooth = true;
        for (int e = 0; e < count(); ++e) {
            Lane lane;
            lane.put(0, at(e), 0);
            lane.lay();
            constexpr int bar = 2760, open = 200;   // blocks: 2 s, 0.15 s
            double first = 0;
            uint32_t rng = 7;
            for (int hit = 0; hit < 3; ++hit) {
                double sum = 0;
                for (int b = 0; b < bar; ++b) {
                    if (b == 0 || b == open) {
                        lane.s.rec[0].v[WET] = b ? 0 : 1000;
                        lane.lay();
                    }
                    float l[kBlock] = {}, r[kBlock] = {};
                    const bool plays = b < 1240;
                    if (plays)
                        for (int i = 0; i < kBlock; ++i)
                            l[i] = r[i] =
                                source(SINE, b * kBlock + i, rng) + 0.5f * std::exp(-0.02f * (float)(b * kBlock + i));
                    lane.block(l, r, plays);
                    if (b < 60)
                        for (float v : l) sum += v * v;
                }
                // AMP learns its level in the first bar, and keeps it (fx/FxAmp.h, Ear)
                if (!hit || (hit == 1 && at(e)->id == core::unit::LaneAmp)) first = sum;
                const double d = 10.0 * std::log10(sum / first);
                if (std::fabs(d) > 0.3) {
                    same = false;
                    printf("     %s: bar %d is %+.1f dB\n", at(e)->name, hit + 1, d);
                }
            }
            if (edgy(*at(e))) continue;
            Lane held;
            held.put(0, at(e), 1000);
            if (at(e)->id == core::unit::LaneDelay) held.s.rec[0].v[kOwn] = 0;   // TIME, its shortest
            held.lay();
            float last = 0.0f, before = 0.0f, corner = 0.0f, own = 0.0f;   // own: half a second after
            for (int b = 0; b < 6000; ++b) {
                if (b == 1000 || b == 4000) {
                    held.s.rec[0].v[WET] = b == 4000 ? 1000 : 0;
                    held.lay();
                }
                float l[kBlock] = {}, r[kBlock] = {};
                const bool plays = b < 1200 || b >= 3000;   // silent while the effect falls asleep
                if (plays)
                    for (int i = 0; i < kBlock; ++i) l[i] = r[i] = source(SINE, b * kBlock + i, rng);
                held.block(l, r, plays);
                for (float v : l) {
                    const float c = std::fabs(v - 2.0f * last + before);
                    if (b > 4800 && rich(*at(e))) own = std::max(own, c);
                    else if (b > 3500) corner = std::max(corner, c);
                    before = last;
                    last = v;
                }
            }
            if (corner > std::max(0.01f, 1.2f * own)) {
                smooth = false;
                printf("     %s: a corner of %.3f\n", at(e)->name, corner);
            }
        }
        ok(same, "a lock on a hit that rings on is the same in every bar");
        ok(smooth, "WET opened under a sound that came while the effect slept: no click");
    }
    {
        bool loud = true, tame = true;
        for (int e = 0; e < count(); ++e)
            for (int p = 0; p < at(e)->nPresets; ++p)
                for (int k = 0; k < SINE; ++k) {
                    Lane lane, dry;
                    lane.put(0, at(e), 0);
                    std::memcpy(lane.s.rec[0].v, at(e)->presets[p].v, sizeof lane.s.rec[0].v);
                    lane.playing = true;
                    lane.lay();
                    const Heard h = play(lane, k, 4.0f), d = play(dry, k, 4.0f);
                    const bool thin = !std::strcmp(at(e)->presets[p].name, "PHONE LINE");   // a telephone has no bass
                    const float up = 20.0f * std::log10(h.peak / d.peak);
                    if (std::fabs(db(h)) > 2.0f + more(*at(e)) && !(thin && db(h) < 0.0f)) {
                        loud = false;
                        printf("     %s on %s: %+.1f dB\n", at(e)->presets[p].name, kKind[k], db(h));
                    }
                    if (at(e)->id == core::unit::LaneCrush && up > 3.0f) {
                        tame = false;
                        printf("     %s on %s: peak %+.1f dB\n", at(e)->presets[p].name, kKind[k], up);
                    }
                }
        ok(loud, "every preset within 2 dB of the lane without it");
        ok(tame, "no CRUSH preset raises a peak by more than 3 dB");
    }
    {   // an effect must wait for the part it uses and no more
        bool good = true;
        for (int e = 0; e < count(); ++e) {
            Lane lane;
            for (int k = 0; k < cap::kLaneFx; ++k) lane.put(k, find(core::unit::LaneDelay), 1000);
            lane.lay();
            play(lane, DRUM, 0.5f);
            lane.chain.clear();
            for (int k = 0; k < cap::kLaneFx; ++k) lane.put(k, nullptr, 0);
            lane.put(0, at(e), 1000);
            lane.lay();
            int waits = 0;
            for (; waits < 400 && lane.chain.cost() == 0.0f; ++waits) {
                float l[kBlock], r[kBlock];
                uint32_t rng = 7;
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = source(SINE, i, rng);
                lane.block(l, r, true);
            }
            printf("     %-7s starts after %d blocks\n", at(e)->name, waits);
            good = good && waits <= 1 + (int)(at(e)->lineBytes / 2048) + 1;
        }
        ok(good, "an effect waits for the part of a used line that it needs");
    }
    {   // the other length an effect is promised (LaneFx.h process)
        double most = 0.0;
        bool sane = true;
        for (int e = 0; e < count(); ++e) {
            double heard[2] = {};
            for (int two = 0; two < 2; ++two) {
                const int n = two ? 2 * kBlock : kBlock;
                Lane lane;
                lane.put(0, at(e), 1000);
                lane.lay();
                uint32_t rng = 7;
                for (int i = 0; i < 2 * (int)kSr / (2 * kBlock) * (2 * kBlock); i += n) {
                    float l[2 * kBlock], r[2 * kBlock];
                    for (int k = 0; k < n; ++k) l[k] = r[k] = source(DRUM, i + k, rng);
                    lane.block(l, r, true, n);
                    for (int k = 0; k < n; ++k) {
                        sane = sane && std::isfinite(l[k]) && std::isfinite(r[k]) && std::fabs(l[k]) < 4.0f;
                        heard[two] += (double)l[k] * l[k] + (double)r[k] * r[k];
                    }
                }
            }
            const double db = 10.0 * std::log10(heard[1] / heard[0]);
            printf("     %-7s in blocks of 64: %+.2f dB\n", at(e)->name, db);
            most = std::max(most, std::fabs(db));
        }
        ok(sane && most < 1.0, "every effect sounds in blocks of 64 as in blocks of 32");
    }
    {
        bool same = true, kept = true, still = true;
        for (const int bar : {600, 2760, 5000}) {   // blocks: under half a second, 2 s, 3.6 s
            Lane lane;
            lane.put(0, find(core::unit::LaneDelay), 0);
            lane.s.rec[0].v[kOwn] = 0;   // TIME, its shortest
            lane.s.rec[0].v[kOwn + 1] = 0;
            lane.lay();
            float first = 0.0f;
            for (int hit = 0; hit < 4; ++hit) {
                float top = 0.0f;
                for (int b = 0; b < bar; ++b) {
                    if (b == 0 || b == 100) {
                        lane.s.rec[0].v[WET] = b ? 0 : 1000;
                        lane.lay();
                    }
                    float l[kBlock] = {}, r[kBlock] = {};
                    const bool plays = b < 4;   // a short hit, all attack
                    if (plays)
                        for (int i = 0; i < kBlock; ++i)
                            l[i] = r[i] = 0.8f * std::exp(-0.02f * (float)(b * kBlock + i));
                    lane.block(l, r, plays);
                    // past the hit and before the lock's end
                    if (b > 12 && b < 100)
                        for (float v : l) top = std::max(top, std::fabs(v));
                    // past the half second it waits
                    if (b == bar - 1 && bar > 1000) still = still && lane.chain.idle();
                }
                kept = kept && lane.pool->inUse() == 1;
                if (!hit) first = top;
                same = same && top > 0.1f && std::fabs(top - first) < 0.01f * first;
            }
        }
        ok(kept && still, "WET at 0: the effect keeps its unit, and nothing runs");
        ok(same, "WET opened on one hit a bar: the echo has the hit's attack, every bar");
    }
    {
        Lane lane;
        lane.put(0, find(core::unit::LaneDelay), 1000);
        lane.s.rec[0].v[kOwn + 1] = 1000;
        lane.lay();
        play(lane, DRUM, 1.0f);
        const float full = lane.chain.fullCost();
        lane.chain.shed(1, 0);
        const auto quiet = [&](int blocks) {
            float top = 0.0f;
            for (int b = 0; b < blocks; ++b) {
                float l[kBlock] = {}, r[kBlock] = {};
                lane.block(l, r, false);
                if (b > 30)
                    for (float v : l) top = std::max(top, std::fabs(v));
            }
            return top;
        };
        quiet(200);
        const bool none = lane.chain.cost() == 0.0f && lane.chain.fullCost() == full && full > 0.0f;
        lane.chain.shed(0, 0);
        ok(none && quiet(4000) == 0.0f,
           "an effect the governor took comes back clean, and its full cost never changed");
    }
    {
        const EffectDesc* amp = find(core::unit::LaneAmp);
        const auto run = [&](int drive, int model, auto at) {
            Lane lane;
            lane.put(0, amp, 1000);
            lane.s.rec[0].v[MODEL] = (int16_t)model;
            lane.s.rec[0].v[kOwn] = (int16_t)drive;
            lane.lay();
            return play(lane, SINE, 5.0f, [&](int b) { at(lane, b); });
        };
        const auto none = [](Lane&, int) {};
        bool clean = true;
        for (int m = 0; m < amp->nModels; ++m) {
            const float own = std::max({run(0, m, none).jump, run(400, m, none).jump, run(1000, m, none).jump});
            const Heard knob = run(400, m, [&](Lane& l, int b) {
                if (b > 1400 && b % 200 == 0) {
                    l.s.rec[0].v[kOwn] = b % 400 ? 1000 : 0;
                    l.lay();
                }
            });
            const Heard level = run(400, m, [&](Lane& l, int b) {
                if (b > 1400 && b % 200 == 0) {
                    l.s.rec[0].v[8] = b % 400 ? 60 : -240;
                    l.lay();
                }
            });
            const Heard lite = run(400, m, [&](Lane& l, int b) {
                if (b > 1400 && b % 400 == 0) l.chain.shed(0, b % 800 ? 1 : 0);
            });
            printf("     %-6s corner %.3f; DRIVE thrown %.3f, peak %.2f; LEVEL %.3f; LITE %.3f, %+.1f dB\n",
                   amp->params[MODEL].list[m], own, knob.jump, knob.peak, level.jump, lite.jump, db(lite));
            clean = clean && knob.jump < 1.5f * own && level.jump < 2.2f * own && lite.jump < 1.5f * own &&
                std::fabs(db(lite)) < 2.0f && knob.peak < 1.5f;
        }
        ok(clean, "AMP: DRIVE, LEVEL and the governor's LITE move without a click");
        Lane lane;
        lane.holder[0] = lane.holder[1] = lane.holder[2] = 5;
        lane.put(0, amp, 1000);
        lane.lay();
        const bool dry = play(lane, DRUM, 0.3f).same;
        lane.holder[1] = LaneFxPool::kFreeAmp;
        const bool wet = !play(lane, DRUM, 0.3f).same && lane.holder[1] == LaneFxPool::kLentAmp;
        lane.chain.clear();
        ok(dry && wet && lane.holder[1] == LaneFxPool::kFreeAmp && lane.holder[0] == 5,
           "a lane waits for an amp, takes a free one only, and hands it back");
    }
    {   // more than there are units for
        auto pool = std::make_unique<LaneFxPool>();
        std::vector<uint32_t> lines(cap::kLaneFxRunning * (cap::kFxLineBytes / sizeof(uint32_t)));
        pool->init(kSr, lines.data(), cap::kLaneFxRunning);
        std::vector<LaneChain> lanes(cap::kLanes);
        Settings s = {};
        for (Record& r : s.rec) {
            r.effect = core::unit::LaneChorus;
            defaults(*find(r.effect), r.v);
        }
        for (LaneChain& c : lanes) {
            c.init(pool.get());
            c.set(s, {});
        }
        bool sane = true;
        for (int b = 0; b < 400; ++b) {
            pool->step();
            for (LaneChain& c : lanes) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.1f;
                c.process(l, r, kBlock, true, b > 0);
                for (float v : l) sane = sane && std::isfinite(v);
            }
        }
        const bool full = pool->inUse() == cap::kLaneFxRunning;
        for (LaneChain& c : lanes) c.clear();
        ok(sane && full && pool->inUse() == 0,
           "more effects than there is room for: the rest play dry, and every unit comes back");
    }
    // UNFOLD right lands folded and smooths, left the other way
    if (const EffectDesc* d = find(core::unit::LaneCrease)) {
        const auto folded = [&](int unfold, float* soon, float* late) {
            Lane lane;
            lane.put(0, d, 1000);
            // FOLD, UNFOLD, TIME (0.12 s)
            lane.s.rec[0].v[kOwn] = 1000;
            lane.s.rec[0].v[kOwn + 1] = (int16_t)unfold;
            lane.s.rec[0].v[kOwn + 2] = 300;
            lane.lay();
            play(lane, SINE, 1.0f, [&](int b) {
                lane.hit = b == 700;
                if (b == 720) *soon = lane.chain.level(0, 0);
                if (b == 1300) *late = lane.chain.level(0, 0);
            });
        };
        float soon[2] = {}, late[2] = {};
        folded(1000, &soon[0], &late[0]);
        folded(-1000, &soon[1], &late[1]);
        printf("     CREASE's folds 15 ms and 0.4 s after an even note's start: %.2f %.2f, UNFOLD left %.2f %.2f\n",
               soon[0], late[0], soon[1], late[1]);
        ok(soon[0] > 0.6f && late[0] < 0.1f && soon[1] < 0.35f && late[1] > 0.6f,
           "CREASE folds with every note that starts, though none is louder than the last");
    }
    if (const EffectDesc* d = find(core::unit::LaneSinger)) {   // SAY back at 0, the mouth is VOWEL's again
        Lane lane;
        lane.put(0, d, 1000);
        lane.s.rec[0].v[kOwn + 3] = 500;   // SAY, a vowel
        lane.lay();
        float was = 0.0f;
        bool said = true;
        play(lane, PAD, 1.0f, [&](int b) {
            lane.hit = b % 200 == 100;
            // how far VOWEL is, of five
            if (b % 200 == 0) {
                const float at = lane.chain.level(0, 4);
                said = said && (b == 0 || std::fabs(at - (was >= 0.79f ? 0.0f : was + 0.2f)) < 0.01f);
                was = at;
            }
        });
        lane.s.rec[0].v[kOwn + 3] = 0;
        lane.hit = false;
        lane.lay();
        play(lane, PAD, 0.5f);
        const float home = lane.chain.level(0, 4);
        ok(said && (home < 0.01f || home > 0.99f),
           "SINGER says the next vowel with every note that starts, and none with SAY down");
        // over a sound without pitch, by the notes the lane is said to play: how strong a note is among the sixteen
        // semitones round it
        const auto sings = [&](std::vector<int> played, int harmony, std::vector<int> wanted) {
            Lane choir;
            choir.song = {120, 2, 2};   // D MINOR
            choir.put(0, d, 1000);
            choir.s.rec[0].v[kOwn] = 1000;
            choir.s.rec[0].v[kOwn + 1] = (int16_t)harmony;
            choir.s.rec[0].v[kOwn + 6] = 0;
            for (size_t i = 0; i < played.size(); ++i) choir.notes[i] = (uint8_t)played[i];
            choir.lay();
            uint32_t rng = 7;
            Sound out;
            for (int b = 0; b < 2800; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i)
                    l[i] = r[i] = 0.3f * std::sin(6.2831853f * 60.0f * (float)i / kSr) +
                        0.1f * (float)(int32_t)(rng = rng * 1664525u + 1013904223u) / 2147483648.0f;
                choir.block(l, r, true);
                for (int i = 0; b > 1000 && i < kBlock; ++i) out.push_back(l[i] + r[i]);
            }
            // as many as a chord has
            for (size_t i = 0; i < 4; ++i)
                ok(std::lround(choir.chain.level(0, 6 + (int)i) * 128.0f) == (i < played.size() ? played[i] : 0),
                   "SINGER tells its page the notes played");
            float in = 1e9f, not_in = 0.0f;
            for (int m = 45; m < 80; ++m) {   // the notes looked at
                double a = 0, q = 0;
                const double hz = 440.0 * std::pow(2.0, (m - 69) / 12.0);
                for (size_t i = 0; i < out.size(); ++i) {
                    const double h = 0.5 - 0.5 * std::cos(6.283185307 * i / out.size()), w = 6.283185307 * hz / kSr * i;
                    a += h * out[i] * std::cos(w);
                    q += h * out[i] * std::sin(w);
                }
                const float e = (float)std::hypot(a, q);
                bool want = false, harmonic = false;
                for (int x : wanted) {
                    want = want || x == m;
                    harmonic = harmonic || m == x + 12 || m == x + 19 || m == x + 24 || m == x + 28;
                }
                if (want) in = std::min(in, e);
                else if (!harmonic) not_in = std::max(not_in, e);
            }
            const float over = 20.0f * std::log10(in / not_in);
            printf("     SINGER, HARMONY %d over %d: the notes it should sing stand %.0f dB over any other\n", harmony,
                   played.empty() ? 0 : played[0], over);
            return over > 6.0f;
        };
        const bool lead = sings({62}, 3, {62, 65, 57, 50}), next = sings({64}, 3, {64, 67, 58, 52}),
                   chord = sings({50, 53, 57}, 0, {62, 65, 69}), drum = sings({}, 3, {62, 65, 57, 50});
        ok(lead && next && chord && drum,
           "SINGER's voices are a triad of the scale on the note played, a chord's own notes an octave up, and the key's chord on a drum");
    }
    {   // every other loudness test here plays a lane that is not hot
        constexpr int kWeight = 3, kDepth = 5, kLampDrive = 7, kBlocks = 6000;   // its values, four seconds
        const auto loud = [&](int drive, int depth) {
            Lane lane;
            lane.put(0, find(core::unit::LaneLamp), 1000);
            int16_t* const v = lane.s.rec[0].v;
            v[kWeight] = 0;
            v[kDepth] = (int16_t)depth;
            v[kLampDrive] = (int16_t)drive;
            lane.lay();
            double was = 0, is = 0;
            for (int b = 0; b < kBlocks; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.8f * std::sin(0.05f * (float)(b * kBlock + i));
                if (b > kBlocks / 2)
                    for (float x : l) was += 2.0 * x * x;
                lane.block(l, r, true);
                if (b > kBlocks / 2)
                    for (int i = 0; i < kBlock; ++i) is += l[i] * l[i] + r[i] * r[i];
            }
            return (float)(10.0 * std::log10(is / was));
        };
        bool same = true;
        for (const int drive : {0, 350, 1000})
            for (const int depth : {0, 550, 1000}) {
                const float d = loud(drive, depth);
                if (std::fabs(d) > 1.5f) {
                    same = false;
                    printf("     LAMP on a hot lane, DRIVE %d, DEPTH %d: %+.1f dB\n", drive, depth, d);
                }
            }
        ok(same, "LAMP is as loud as a hot lane is, whatever DRIVE and DEPTH say");
    }
    if (const EffectDesc* d = find(core::unit::LaneLamp)) {
        float worst = 0.0f;
        for (const double hz : {60.0, 150.0, 250.0, 420.0, 600.0, 1000.0, 2500.0, 5000.0}) {
            Lane lane;
            lane.put(0, d, 1000);
            for (int i = kOwn; i < d->nParams; ++i) lane.s.rec[0].v[i] = 0;
            lane.lay();
            double in = 0, out = 0;
            for (int b = 0; b < 4000; ++b) {
                float l[kBlock], r[kBlock], x[kBlock];
                for (int i = 0; i < kBlock; ++i)
                    x[i] = l[i] = r[i] = (float)(0.05 * std::sin(6.283185307 * hz / kSr * (b * kBlock + i)));
                lane.block(l, r, true);
                for (int i = 0; b > 2000 && i < kBlock; ++i) {
                    in += x[i] * x[i];
                    out += l[i] * l[i];
                }
            }
            const float up = (float)(10.0 * std::log10(out / in));
            printf("     LAMP at rest, %4.0f Hz: %+.1f dB\n", hz, up);
            worst = std::max(worst, std::fabs(up));
        }
        ok(worst < 1.0f, "LAMP with its knobs down leaves the sound as it was");
    }
    {
        bool well = true;
        for (int e = 0; e < count(); ++e) {
            Lane lane;
            lane.put(0, at(e), 1000);
            lane.lay();
            play(lane, PAD, 0.5f);
            float l[kBlock], r[kBlock];
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = std::nanf("");
            lane.block(l, r, true);
            float peak = 0.0f;
            for (int b = 0; b < (int)kSr / kBlock; ++b) {
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.3f * std::sin(0.03f * (float)(b * kBlock + i));
                lane.block(l, r, true);
                for (int i = 0; i < kBlock; ++i) {
                    well = well && std::isfinite(l[i]) && std::isfinite(r[i]);
                    peak = std::max(peak, std::fabs(l[i]));
                }
            }
            printf("     %-7s back at peak %.2f, %d unit\n", at(e)->name, peak, lane.pool->inUse());
            well = well && peak > 0.1f && peak < 1.0f && lane.pool->inUse() == 1;
        }
        ok(well, "a block that is not a number: the effect is dropped, and starts again clean");
    }
    if (const EffectDesc* bad = find(core::unit::LaneBadLine)) {
        // the values after MODEL, WET all the way up
        const auto heard = [&](std::initializer_list<int> own, int kind, float seconds) {
            Lane lane;
            lane.playing = true;
            lane.put(0, bad, 1000);
            std::copy(own.begin(), own.end(), lane.s.rec[0].v + kOwn);
            lane.lay();
            Sound out;
            uint32_t rng = 7;
            for (int b = 0; b < (int)(seconds * kSr) / kBlock; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) l[i] = r[i] = source(kind, b * kBlock + i, rng);
                lane.block(l, r, true);
                out.insert(out.end(), l, l + kBlock);
            }
            return out;
        };
        const auto apart = [](const Sound& a, const Sound& b) {
            float d = 0.0f;
            for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::fabs(a[i] - b[i]));
            return d;
        };
        Sound dry;
        uint32_t rng = 7;
        for (int i = 0; i < (int)(4.0f * kSr) / kBlock * kBlock; ++i) dry.push_back(source(DRUM, i, rng));
        // LOSS, REPEAT, PIECE, TOGETHER, SWIRL, TONE, LUCK
        ok(apart(heard({0, 0, 2, 250, 0, 1000, 1}, DRUM, 4.0f), dry) < 1e-5f,
           "BAD LINE that loses nothing is the lane itself, and nothing is late");
        const Sound once = heard({500, 500, 2, 250, 500, 850, 1}, DRUM, 4.0f);
        ok(apart(once, heard({500, 500, 2, 250, 500, 850, 1}, DRUM, 4.0f)) == 0.0f,
           "BAD LINE breaks a song the same way each time it is played");
        ok(apart(once, heard({500, 500, 2, 250, 500, 850, 2}, DRUM, 4.0f)) > 0.1f,
           "... and another LUCK breaks it another way");
        const Sound gone = heard({700, 0, 2, 1000, 0, 1000, 1}, PAD, 8.0f),
                    whole = heard({0, 0, 2, 1000, 0, 1000, 1}, PAD, 8.0f);
        int lost = 0, kept = 0;
        const int piece = (int)(kSr * 0.125f);
        for (int k = 0; k < 64; ++k) {   // four bars of sixteenths
            double a = 0, b = 0;
            for (int i = k * piece + piece / 4; i < k * piece + piece / 2; ++i) {
                a += gone[(size_t)i] * gone[(size_t)i];
                b += whole[(size_t)i] * whole[(size_t)i];
            }
            lost += a < 0.2 * b;   // what is lost still leaves the floor under the lowest band
            kept += a > b;
        }
        printf(
            "     BAD LINE, LOSS 700 and TOGETHER all the way up: of 64 pieces of a chord %d are lost, %d come through\n",
            lost, kept);
        // what the page shows of a song that stands still: the bands that are not whole, as bits
        const auto houses = [&](int loss, int repeat, int luck) {
            int16_t v[cap::kFxValues];
            defaults(*bad, v);
            v[kOwn] = (int16_t)loss;
            v[kOwn + 1] = (int16_t)repeat;
            v[bad->nParams - 1] = (int16_t)luck;
            int bits = 0;
            for (int k = 0; k < badline::kBands; ++k) bits = bits << 2 | badline::dealt(badline::odds(v), 0, k);
            return bits;
        };
        std::set<int> hands;
        for (int luck = 1; luck <= 16; ++luck) hands.insert(houses(500, 500, luck));
        ok(houses(0, 0, 1) == 0 && hands.size() > 8,
           "BAD LINE's deal: every band is whole with LOSS and REPEAT down, and each LUCK deals another hand");
        ok(lost > 20 && kept > 15 && lost + kept >= 60, "BAD LINE's TOGETHER: a piece is there or it is not");
    }
    if (const EffectDesc* ice = find(core::unit::LaneIce)) {
        const auto arrives = [&](float hz) {   // ms: how late the middle of a soft burst comes
            Lane lane;
            lane.put(0, ice, 1000);
            lane.s.rec[0].v[kOwn + 2] = 0;
            lane.lay();
            double e = 0, t = 0, e0 = 0, t0 = 0;
            const float half = 0.04f * kSr;
            for (int b = 0; b < (int)(0.4f * kSr) / kBlock; ++b) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; ++i) {
                    const float n = (float)(b * kBlock + i), at = n / half - 1.0f;
                    l[i] = r[i] = std::fabs(at) < 1.0f ? 0.3f * std::cos(1.5707963f * at) * std::cos(1.5707963f * at) *
                            std::sin(6.2831853f * hz * n / kSr)
                                                       : 0.0f;
                    e0 += l[i] * l[i];
                    t0 += l[i] * l[i] * n;
                }
                lane.block(l, r, true);
                for (int i = 0; i < kBlock; ++i) {
                    const double s = 0.5 * (l[i] + r[i]);
                    e += s * s;
                    t += s * s * (b * kBlock + i);
                }
            }
            return (float)((t / e - t0 / e0) * 1000.0 / kSr);
        };
        const float kick = arrives(55.0f), middle = arrives(250.0f), high = arrives(3000.0f), top = arrives(9000.0f);
        printf("     ICE: 55 Hz comes %.1f ms late, 250 Hz %.1f, 3 kHz %.1f, 9 kHz %.1f\n", kick, middle, high, top);
        ok(std::fabs(kick) < 5.0f && top < 1.0f && high < 2.0f && middle > 20.0f,
           "ICE: the highs arrive first and the middle falls after them, and a kick is on time");
    }
    // CHORUS's third model
    if (const EffectDesc* comb = find(core::unit::LaneChorus); comb && comb->params[MODEL].hi > 1) {
        enum { kComb = 2, FB = 5, NOTE = 9, kNoteMover = 5 };
        const auto rings = [&](int key, int note, int fb, float moved) {
            Lane lane;
            lane.put(0, comb, 1000);
            int16_t* const v = lane.s.rec[0].v;
            // RATE, DEPTH, WIDTH and LOW CUT down, TONE up
            v[MODEL] = kComb;
            v[2] = v[3] = v[6] = v[8] = 0;
            v[7] = 1000;
            v[FB] = (int16_t)fb;
            v[NOTE] = (int16_t)note;
            lane.song.key = (uint8_t)key;
            lane.lay();
            std::vector<float> out;
            for (int b = 0; b < (int)(0.8f * kSr) / kBlock; ++b) {
                float l[kBlock] = {}, r[kBlock] = {};
                const int hit = (int)(0.3f * kSr) / kBlock;   // NOTE has glided by then
                if (b == hit) l[0] = r[0] = 0.8f;
                lane.chain.move(0, kNoteMover, moved);
                lane.block(l, r, true);
                if (b >= hit) out.insert(out.end(), l, l + kBlock);
            }
            return out;
        };
        const auto strength = [](const std::vector<float>& x, double hz) {
            double re = 0, im = 0;
            for (size_t i = 0; i < x.size(); ++i) {
                const double a = 6.283185307 * hz * (double)i / kSr;
                re += x[i] * std::cos(a);
                im += x[i] * std::sin(a);
            }
            return std::sqrt(re * re + im * im);
        };
        const auto cents = [&](const std::vector<float>& x, double hz) {   // how far its nearest peak is from hz
            int best = 0;
            double most = 0;
            for (int c = -80; c <= 80; c += 2)
                if (const double s = strength(x, hz * std::exp2(c / 1200.0)); s > most) most = s, best = c;
            return best;
        };
        int off = 0;
        for (const int fb : {-950, 950})
            for (const auto& [key, note, moved] :
                 {std::tuple{0, 0, 0.0f}, {9, -120, 0.0f}, {5, 240, 0.0f}, {0, 0, 0.5f}}) {
                const int c = cents(rings(key, note, fb, moved),
                                    130.813 * std::exp2(((double)key + note / 10.0 + 24.0 * moved) / 12.0));
                printf("     COMB in key %d, NOTE %+d, moved by %.1f, FEEDBACK %+d: %+d cents\n", key, note, moved, fb,
                       c);
                off = std::max(off, std::abs(c));
            }
        ok(off <= 12, "COMB rings at its NOTE, from the song's key, within 12 cents, and a mover takes it two octaves");
        const std::vector<float> bright = rings(0, 0, 900, 0.0f), hollow = rings(0, 0, -900, 0.0f);
        const auto even = [&](const std::vector<float>& x) {
            return 20.0 * std::log10(strength(x, 261.626) / strength(x, 130.813));
        };
        printf("     COMB's second harmonic against its first: bright %+.1f dB, hollow %+.1f\n", even(bright),
               even(hollow));
        ok(even(bright) > -6.0 && even(hollow) < -15.0,
           "COMB under the middle of FEEDBACK rings with its odd harmonics alone");
    }
    // Every effect with any int16 in every value: it stops on none, and lets out no sample that is no number. A write
    // the audio interrupt got into is not kept in range, so a value that reads a table or bounds a loop must be clamped
    // where the effect reads it (as tests/audio/test_engine_lanes.cpp does for the engines).
    {
        int effects = 0, sounds = 0, outside = 0, bad = 0;
        const auto tried = [&](const EffectDesc& d, const int16_t* v, const char* what) {
            ++sounds;
            for (int i = 0; i < d.nParams; ++i) outside += v[i] < d.params[i].lo || v[i] > d.params[i].hi;
            for (const int kind : {DRUM, PAD}) {
                Lane lane;
                lane.put(0, &d, 0);
                std::memcpy(lane.s.rec[0].v, v, sizeof(int16_t) * d.nParams);
                lane.playing = true;
                lane.lay();
                const Heard h = play(lane, kind, 0.25f);
                if (h.sane) continue;
                if (++bad <= 12) {   // enough to read
                    printf("     %s, %s: a sample that is no number:", d.name, what);
                    for (int i = 0; i < d.nParams; ++i)
                        if (v[i] < d.params[i].lo || v[i] > d.params[i].hi) printf(" %s=%d", d.params[i].name, v[i]);
                    printf("\n");
                }
            }
        };
        const auto i16 = [](int at) { return (int16_t)(at > 32767 ? 32767 : at < -32768 ? -32768 : at); };
        for (int e = 0; e < count(); ++e) {
            const EffectDesc& d = *at(e);
            ++effects;
            int16_t plain[cap::kFxValues] = {}, v[cap::kFxValues];
            defaults(d, plain);
            plain[WET] = 1000;
            for (int all = 0; all < 4; ++all) {   // just over, just under, and at each end of int16
                for (int i = 0; i < d.nParams; ++i)
                    v[i] = i16(all == 0       ? d.params[i].hi + 1
                                   : all == 1 ? d.params[i].lo - 1
                                   : all == 2 ? 32767
                                              : -32768);
                tried(d, v, "every value outside");
            }
            for (int i = 0; i < d.nParams; ++i)   // one value outside, near and far, the rest as it starts
                for (const int to : {-32768, d.params[i].lo - 100, d.params[i].lo - 1, d.params[i].hi + 1,
                                     d.params[i].hi + 100, 2 * d.params[i].hi + 50, 32767}) {
                    if (to < -32768 || to > 32767 || (to >= d.params[i].lo && to <= d.params[i].hi)) continue;
                    std::memcpy(v, plain, sizeof v);
                    v[i] = (int16_t)to;
                    tried(d, v, "one value outside");
                }
            uint32_t rnd = 0x9E3779B9u * (uint32_t)(e + 1);
            for (int mix = 0; mix < 60; ++mix) {   // a third of them anywhere
                std::memcpy(v, plain, sizeof v);
                for (int i = 0; i < d.nParams; ++i) {
                    rnd = rnd * 1664525u + 1013904223u;
                    if ((rnd >> 28) < 5) v[i] = (int16_t)(rnd >> 8);
                }
                tried(d, v, "a mix");
            }
        }
        printf(
            "     values outside their knobs' ranges: %d effects, %d sounds, %d values outside, %d with a sample that is no number\n",
            effects, sounds, outside, bad);
        ok(effects >= 10 && outside > 3000 && !bad,
           "no effect lets out a sample that is no number, whatever its values are");
    }
    // A knob that waits for another names it, on its own page, and turned it changes nothing; one that sometimes waits
    // changes the sound when it does not.
    for (int e = 0; e < count(); ++e) {
        const EffectDesc& d = *at(e);
        if (!d.needs) continue;
        const auto heard = [&](const int16_t* v, int k) {   // the knob k from end to end
            Sound was;
            for (const int16_t to : {d.params[k].lo, d.params[k].hi}) {
                Lane lane;
                lane.put(0, &d, 1000);
                memcpy(lane.s.rec[0].v, v, sizeof(int16_t) * (size_t)d.nParams);
                lane.s.rec[0].v[k] = to;
                lane.lay();
                Sound now;
                uint32_t rng = 7;
                for (int b = 0; b < 350; ++b) {
                    float l[kBlock], r[kBlock];
                    for (int i = 0; i < kBlock; ++i) l[i] = r[i] = source(SINE, b * kBlock + i, rng);
                    lane.block(l, r, true);
                    now.insert(now.end(), l, l + kBlock);
                    now.insert(now.end(), r, r + kBlock);
                }
                if (was.empty()) was = now;
                else return was != now;
            }
            return false;
        };
        std::vector<std::vector<int16_t>> all;
        for (int p = 0; p < d.nPresets; ++p) {
            const std::vector<int16_t> v(d.presets[p].v, d.presets[p].v + d.nParams);
            all.push_back(v);
            for (int k = kOwn; k < d.nParams; ++k)
                for (const int16_t to : {d.params[k].lo, d.params[k].hi}) {
                    all.push_back(v);
                    all.back()[(size_t)k] = to;
                }
        }
        int waiting = 0, unnamed = 0, wrong = 0, dead = 0;
        // LEVEL and WIDTH do nothing but shape the voices added; HARMONY is what wakes them
        const auto shapes = [&](int k) { return d.needs(all[0].data(), k) != nullptr; };
        for (const auto& v : all)
            for (int k = 0; k < d.nParams; ++k) {
                const char* const what = d.needs(v.data(), k);
                if (!what) {
                    dead += shapes(k) && !heard(v.data(), k);
                    continue;
                }
                ++waiting;
                int on = -1;
                for (const uint8_t p : d.pages[v[MODEL]])
                    if (p != kNoValue && !strcmp(what, d.params[p].name)) on = p;
                const char* const back = on >= 0 ? d.needs(v.data(), on) : nullptr;
                unnamed += on < 0 || on == k || (back && !strcmp(back, d.params[k].name));
                wrong += heard(v.data(), k);
            }
        printf("     %s: %d times a knob waits for another\n", d.name, waiting);
        ok(waiting && !unnamed, "it names another knob of its page, which does not wait for it");
        ok(!wrong, "until then it changes nothing");
        ok(!dead, "and awake it changes the sound");
    }
    printf("%s lane_fx\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
