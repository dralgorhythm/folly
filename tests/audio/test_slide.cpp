// SLIDE: a note held into the next one glides to it and is not struck again, on every engine that bends; anything else
// strikes.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Slides.h"
#include "app/Transport.h"
#include "audio/Instrument.h"
#include "engines/ColourParams.h"
#include "engines/Engine.h"
#include "engines/Registry.h"
#include "midi/MidiTypes.h"

using namespace app;

namespace {

int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kRate = 44100, kBlock = 32;
constexpr int kLane = 1;
SampleLib lib;
std::vector<int16_t> store;

struct Rig {
    std::unique_ptr<Project> pj = std::make_unique<Project>();
    Transport tp;
    std::unique_ptr<audio::Instrument> in = std::make_unique<audio::Instrument>();
    std::vector<float> out;
    midi::SpscQueue<64> keys;
    explicit Rig(core::UnitId engine, int slide, int preset = -1) {
        makeDefaultProject(*pj);
        for (Sound& s : pj->sounds) s.mute = 1;
        for (LaneHead& h : pj->grounds[0].lanes) setSource(h, SRC_STEPS);
        for (StepCore& s : pj->grounds[0].steps) setStepOn(s, false);
        Sound& s = pj->sounds[kLane];
        const uint8_t ch = s.midiCh;
        makeSound(s, engine, engines::paramsOf);
        const engines::EngineDesc* d = engines::find(engine);
        if (preset >= 0)
            for (int i = 0; i < d->nParams; ++i) s.params[i] = d->presets.values(preset)[i];
        s.midiCh = ch;
        tp.wires.set(Wire::KeysPlay, 1);   // the lane under test is not the one on screen
        s.colour[engines::colour::SLIDE] = (int16_t)slide;
        in->init(kRate, *pj, tp, lib);
        in->setMidi(&keys, nullptr);
        in->setCycleCounter([] {
            static uint32_t t = 0;
            return ++t;
        });   // it counts the starts only with one
    }
    void run(double seconds) {
        float l[kBlock], r[kBlock];
        for (int b = (int)(seconds * kRate / kBlock); b > 0; --b) {
            in->beginBlock();
            in->render(l, r, kBlock);
            out.insert(out.end(), l, l + kBlock);
        }
    }
    void key(int note, bool down) {
        midi::Event e;
        e.type = down ? midi::Type::NoteOn : midi::Type::NoteOff;
        e.channel = (uint8_t)(pj->sounds[kLane].midiCh - 1);
        e.data1 = (uint8_t)note;
        e.data2 = down ? 100 : 0;
        keys.push(e);
    }
    StepCore& step(int i, int note, float steps) {
        StepCore& s = stepAt(pj->grounds[0], kLane, i);
        // a position: ROOT, PITCH, the key and the chords are set first
        setStepNotch(*pj, pj->grounds[0], kLane, i, note);
        setStepOn(s, true);
        s.gate = gateOf((int)(steps * kGatePerStep));
        return s;
    }
    uint32_t starts() const { return in->sectionCycles().starts; }
    void play() {
        pj->sounds[kLane].mute = 0;
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
    }
};

// samples; the best lag within a semitone and a half of `guess`
double period(const std::vector<float>& x, double from, double to, double guess) {
    const int a = (int)(from * kRate), n = (int)((to - from) * kRate);
    double best = -1, at = guess;
    for (double lag = guess * 0.92; lag < guess * 1.09; lag *= 1.0007) {
        double c = 0, p = 1e-12, q = 1e-12;
        const int k = (int)lag;
        const float f = (float)(lag - k);
        for (int i = 0; i + k + 1 < n; ++i) {
            const double u = x[a + i], v = x[a + i + k] * (1 - f) + x[a + i + k + 1] * f;
            c += u * v;
            p += u * u;
            q += v * v;
        }
        c /= sqrt(p * q);
        if (c > best) {
            best = c;
            at = lag;
        }
    }
    return at;
}
double jump(const std::vector<float>& x, double from, double to) {   // the largest second difference: what a click has
    double m = 0;
    for (int i = (int)(from * kRate); i + 2 < (int)(to * kRate); ++i)
        m = std::max(m, (double)fabsf(x[i] - 2 * x[i + 1] + x[i + 2]));
    return m;
}
double loud(const std::vector<float>& x, double from, double to) {
    double e = 0;
    const int a = (int)(from * kRate), b = (int)(to * kRate);
    for (int i = a; i < b; ++i) e += (double)x[i] * x[i];
    return sqrt(e / (b - a));
}
}   // namespace

int main(int argc, char**) {
    store.resize(kFactoryFrames);
    buildFactorySamples(lib, store.data(), store.size());
    setSampleLib(&lib);
    const bool survey = argc > 1;
    if (survey) {
        const int n = engines::count();
        for (int k = 0; k < n; ++k) {
            const engines::EngineDesc& d = *engines::at(k);
            if (d.flags & engines::kReadsStrip) continue;   // it plays what comes in: tests/audio/test_live.cpp
            for (int p = 0; p < d.presets.count; ++p)
                for (const int by : {7, -12, 24}) {
                    Rig r(d.id, 60, p);
                    r.run(0.05);
                    r.key(45, true);
                    r.run(0.45);
                    r.key(45 + by, true);
                    r.run(0.1);
                    r.key(45, false);
                    r.run(0.6);
                    const double now = 440.0 * pow(2.0, (45 + by - 69) / 12.0), T = kRate / now;
                    const double got = 1200 * log2(T / period(r.out, 0.7, 0.85, T));
                    printf(
                        "%-8s %-16s %+3d  before %.4f after %.4f  cents %+7.1f  jump: before %.4f glide %.4f after %.4f  voices %d\n",
                        d.name, d.presets.name(p), by, loud(r.out, 0.35, 0.45), loud(r.out, 0.7, 0.85), got,
                        jump(r.out, 0.3, 0.49), jump(r.out, 0.49, 0.6), jump(r.out, 0.7, 0.85),
                        r.in->voicePool().inUse());
                }
        }
        return 0;
    }
    const auto pitch = [](const Rig& r, int note, double from, double to) {   // cents off `note`
        const double T = kRate / (440.0 * pow(2.0, (note - 69) / 12.0));
        return fabs(1200 * log2(T / period(r.out, from, to, T)));
    };
    const auto preset = [](const engines::EngineDesc& d, const char* name) {
        int i = 0;
        while (i < d.presets.count && strcmp(d.presets.name(i), name)) ++i;
        return i;
    };
    const engines::EngineDesc& prism = *engines::find(core::unit::Prism);
    const int organ = preset(prism, "DRAWBAR");
    ok(organ < prism.presets.count, "a sound that holds");

    int glided = 0;
    for (int k = 0; k < engines::count(); ++k) {
        const engines::EngineDesc& d = *engines::at(k);
        if (d.flags & engines::kReadsStrip) continue;   // it plays what comes in: tests/audio/test_live.cpp
        bool any = false;
        for (int p = 0; p < d.presets.count; ++p) {
            for (const int by : {7, -24}) {
                Rig r(d.id, 60, p);
                r.run(0.05);
                r.key(45, true);
                r.run(0.1);
                r.key(45 + by, true);
                r.run(0.1);
                if (r.starts() != 1) {
                    ok(r.starts() == 2,
                       std::string(d.name) + " " + d.presets.name(p) + ": struck, if it does not glide");
                    continue;
                }
                any = true;
                ++glided;
                r.key(45, false);
                r.run(0.1);
                ok(r.in->voicePool().inUse() <= 1, "the first key's end is nothing to it");
                r.key(45 + by, false);
                const double at = jump(r.out, 0.15, 0.225),
                             beside = std::max(jump(r.out, 0.06, 0.145), jump(r.out, 0.225, 0.3));
                ok(at <= 1.25 * beside,
                   std::string(d.name) + " " + d.presets.name(p) + ": no click in the glide, " + std::to_string(at) +
                       " beside " + std::to_string(beside));
            }
        }
        ok(any == ((d.flags & engines::kBends) != 0), std::string(d.name) + (any ? " glides" : " does not glide"));
    }
    printf("  %d glides\n", glided);

    {   // past what a mover may bend
        Rig r(core::unit::Prism, 100, organ);
        r.key(36, true);
        r.run(0.2);
        r.key(72, true);
        r.run(0.05);
        r.key(36, false);
        r.run(0.25);
        ok(pitch(r, 72, 0.32, 0.45) < 3, "three octaves up");
        r.key(36, true);
        r.run(0.05);
        r.key(72, false);
        r.run(0.5);
        ok(pitch(r, 36, 0.65, 0.95) < 3 && r.starts() == 1, "and down again, one note all the way");
        r.key(36, false);
        r.run(3.0);
        ok(r.in->voicePool().inUse() == 0, "let go, it ends");
    }
    {
        Rig off(core::unit::Prism, 0, organ), gap(core::unit::Prism, 100, organ);
        for (Rig* r : {&off, &gap}) {
            r->key(45, true);
            r->run(0.2);
            if (r == &gap) {
                r->key(45, false);
                r->run(0.01);
            }
            r->key(52, true);
            r->run(0.1);
        }
        ok(off.starts() == 2, "with SLIDE at 0 a key over another is struck");
        ok(gap.starts() == 2, "and so is one after a gap");
    }
    {   // three voices, each the shortest way
        Rig r(core::unit::Prism, 60, organ);
        r.pj->sounds[kLane].voices = 6;
        for (const int n : {48, 52, 55}) {
            r.key(n, true);
            r.run(0.004);
        }
        ok(r.starts() == 3, "a chord under a hand is struck, key by key");
        r.run(0.2);
        for (const int n : {50, 53, 57}) {
            r.key(n, true);
            r.run(0.004);
        }
        for (const int n : {48, 52, 55}) r.key(n, false);
        r.run(0.2);
        ok(r.starts() == 3 && r.in->voicePool().inUse() == 3, "and glides into the next, voice by voice");
    }
    const auto line = [&](int slide, float gate, const auto& more) {   // `more`: put behind them
        Rig r(core::unit::Prism, slide, organ);
        r.step(0, 0, gate);
        r.step(2, 7, 0.5f);
        more(r);
        r.play();
        r.run(9.0 * 15.0 / r.pj->bpm);
        return (int)r.starts();
    };
    const auto steps = [&](int slide, float gate, const auto& more) {
        Rig r(core::unit::Prism, slide, organ);
        r.step(0, 0, gate);
        r.step(2, 7, 0.5f);
        more(r);
        r.play();
        r.run(0.6);
        return r.starts();
    };
    const auto plain = [](Rig&) {};
    ok(steps(60, 2.0f, plain) == 1, "a step as long as the way to the next glides into it");
    ok(steps(60, 3.0f, plain) == 1, "and so does a longer one");
    ok(steps(60, 1.5f, plain) == 2, "a shorter one does not");
    ok(steps(0, 3.0f, plain) == 2, "nor any with SLIDE at 0");
    ok(steps(0, 2.0f,
             [](Rig& r) {
                 setLock(r.pj->grounds[0], stepPos(kLane, 2), (uint8_t)(kLockColour + engines::colour::SLIDE), 60);
             }) == 1,
       "a step's lock on SLIDE: that one glides");
    ok(steps(60, 2.0f,
             [](Rig& r) {
                 StepCore& s = stepAt(r.pj->grounds[0], kLane, 0);
                 s.energy = (uint8_t)(s.energy | 1 << 4);
                 s.gate = gateOf(kGatePerStep / 2);
             }) == 3,
       "a ratchet's hits are struck, though they touch");
    const auto arp = [&](int gate) {
        return steps(20, 0.5f, [gate](Rig& r) {
            Arp& a = r.pj->grounds[0].lanes[kLane].arp;
            a.mode = 1;
            a.oct = 2;
            a.gate = (uint8_t)gate;
            a.rate = 0;
            while (kArpRates[a.rate] != 4) ++a.rate;
            setStepOn(stepAt(r.pj->grounds[0], kLane, 2), false);
        });
    };
    const uint32_t shut = arp(50), full = arp(100);
    ok(shut > 1 && full == 1,
       "an arpeggio at a gate of 100 % glides from note to note, one at 50 % strikes each: " + std::to_string(full) +
           " and " + std::to_string(shut));
    // Notes that touch: each time is rounded to a sample by itself, so they may fall either side of a block's edge.
    int wrong = 0;
    for (int bpm = 61; bpm < 200; bpm += 3) {
        const auto at = [bpm](Rig& r) {
            r.pj->bpm = (int16_t)bpm;
            for (int i = 4; i < 8; ++i) r.step(i, i % 2 ? 5 : 2, 1.0f);
        };
        const auto locked = [&](Rig& r) {
            at(r);
            for (int i = 0; i < 8; ++i)
                if (i != 1 && i != 3)
                    setLock(r.pj->grounds[0], stepPos(kLane, i), (uint8_t)(kLockColour + engines::colour::SLIDE), 40);
        };
        const auto hits = [&](Rig& r) {
            at(r);
            for (int i = 4; i < 8; ++i) r.step(i, 2, 1.0f);
        };
        wrong += line(40, 2.0f, at) != 2;
        wrong += line(0, 2.0f, locked) != 2;
        wrong += line(0, 2.0f, at) != 6;
        wrong += line(40, 2.0f, hits) != 5;
    }
    ok(wrong == 0, "at every tempo, by the lane's value and by locks: " + std::to_string(wrong) + " wrong");
    {   // what STEP draws ahead is what is played
        uint32_t seed = 7;
        const auto dice = [&seed](int n) {
            seed = seed * 1664525u + 1013904223u;
            return (int)((seed >> 16) % (uint32_t)n);
        };
        int apart = 0, slid = 0, struck = 0, torn = 0;
        for (int go = 0; go < 200; ++go) {
            Rig r(core::unit::Prism, dice(4) ? 10 + dice(150) : 0, organ);
            Ground& g = r.pj->grounds[0];
            constexpr int kLen = 8;
            g.lanes[kLane].len = kLen;
            r.pj->bpm = (int16_t)(70 + dice(100));
            r.pj->sounds[kLane].voices = (uint8_t)(1 + dice(4));
            const int rate = go % 3;
            setStepRate(g.lanes[kLane], (uint8_t)(rate == 0 ? PR_NORMAL : rate == 1 ? PR_HALF : PR_DOUBLE));
            for (int i = 0; i < kLen; ++i) {
                if (dice(3) == 0) continue;
                StepCore& s = r.step(i, dice(8), (float)(1 + dice(12)) * 0.25f);
                s.micro = (int8_t)(dice(3) ? 0 : dice(9) - 4);
                s.prob = 100;
                // with a chord held, its later hits may take the chord's other notes: the picture has the first hit's
                if (dice(5) == 0 && r.pj->sounds[kLane].voices == 1) s.energy = packEnergy(energyLo(s), energyHi(s), 2);
                if (dice(4) == 0) setLock(g, stepPos(kLane, i), lockKeyOfStep(LS_CHORD), (int16_t)(1 + dice(4)));
                if (dice(5) == 0)
                    setLock(g, stepPos(kLane, i), (uint8_t)(kLockColour + engines::colour::SLIDE),
                            (int16_t)(dice(2) * 80));
            }
            NoteSlide seen[kLen][kMaxChordNotes];
            slidesOf(*r.pj, g, lib, kLane, ChordPlace(), false, EN_GROUND, 0, kLen, seen);
            int slides = 0;
            for (const auto& step : seen)
                for (const NoteSlide& n : step) slides += n.on;
            // What is not struck in the fourth and fifth laps slid.
            const double lap = kLen * 15.0 / r.pj->bpm * (rate == 1 ? 2.0 : rate == 2 ? 0.5 : 1.0);
            const auto starts = [&](double at) {
                r.run(at - (double)r.out.size() / kRate);
                return (int)r.starts();
            };
            r.play();
            const int a = starts(2.5 * lap), b = starts(4.5 * lap), all = [&] {
                Rig off(core::unit::Prism, 0, organ);
                off.pj->grounds[0] = g;
                off.pj->bpm = r.pj->bpm;
                off.pj->sounds[kLane].voices = r.pj->sounds[kLane].voices;
                for (int i = 0; i < kLen; ++i)
                    setLock(off.pj->grounds[0], stepPos(kLane, i), (uint8_t)(kLockColour + engines::colour::SLIDE), 0);
                off.play();
                off.run(2.5 * lap);
                const int from = (int)off.starts();
                off.run(2 * lap);
                return (int)off.starts() - from;
            }();
            // Two notes of a held chord may be equally near: either may go on.
            if ((all - (b - a)) % 2) {
                ++torn;
                continue;
            }
            if (all - (b - a) != 2 * slides) {
                ++apart;
                printf("  line %d: %d slides drawn, %d of %d notes slid in two laps, voices %d\n", go, slides,
                       all - (b - a), all, r.pj->sounds[kLane].voices);
            }
            slid += slides;
            struck += all / 2 - slides;
        }
        ok(torn <= 2, "hardly a line that differs from itself: " + std::to_string(torn));
        ok(apart == 0, "what is drawn is what glides: " + std::to_string(apart) + " of 200 lines differ");
        ok(slid > 60 && struck > 60,
           "and both happen: " + std::to_string(slid) + " glide, " + std::to_string(struck) + " strike");
    }
    {   // where the chord changes by the bar, one number may be two notes, and two numbers one
        uint32_t seed = 11;
        const auto dice = [&seed](int n) {
            seed = seed * 1664525u + 1013904223u;
            return (int)((seed >> 16) % (uint32_t)n);
        };
        int apart = 0, slid = 0, torn = 0, sameSlid = 0, otherStruck = 0;
        for (int go = 0; go < 60; ++go) {
            constexpr int kLen = 8, kBars = 3;
            // `shown`: passes a bar
            const int rate = go % 3, voices = 1 + (go / 6) % 2 * 3, bars = 1 + dice(kBars),
                      shown = rate == 1 ? 1
                : rate == 2             ? 4
                                        : 2,
                      passes = bars * shown;
            Rig r(core::unit::Prism, 20 + dice(150), organ);
            Ground& g = r.pj->grounds[0];
            LaneHead& ln = g.lanes[kLane];
            ln.len = kLen;
            ln.pitch = (uint8_t)(go % 6 < 3 ? Follow::Chord : Follow::Key);
            ln.base = (int8_t)(dice(5) - 2);
            r.pj->key = (uint8_t)dice(12);
            r.pj->scale = (uint8_t)(1 + dice(2));
            r.pj->bpm = (int16_t)(80 + dice(80));
            r.pj->sounds[kLane].voices = (uint8_t)voices;
            g.bars = (uint8_t)(1 + dice(4));
            g.prog.length = (uint8_t)bars;
            g.prog.rate = 1;
            g.prog.advance = ADV_BAR;
            g.prog.wander = 0;
            for (int c = 0; c < bars; ++c) g.prog.slots[c] = {(uint8_t)dice(7), (uint8_t)(dice(4) ? 0 : kSlotBorrow)};
            setStepRate(ln, (uint8_t)(rate == 0 ? PR_NORMAL : rate == 1 ? PR_HALF : PR_DOUBLE));
            for (int i = 0; i < kLen; ++i) {
                if (dice(4) == 0) continue;
                r.step(i, dice(ln.pitch == (uint8_t)Follow::Chord ? 3 : 5), (float)(1 + dice(12)) * 0.25f).prob = 100;
                if (voices > 1 && dice(4) == 0)
                    setLock(g, stepPos(kLane, i), lockKeyOfStep(LS_CHORD), (int16_t)(1 + dice(4)));
            }
            int slides = 0, before = -1;
            for (int pass = 0; pass < passes; ++pass) {
                NoteSlide seen[kLen][kMaxChordNotes];
                slidesOf(*r.pj, g, lib, kLane, ChordPlace{pass * cap::kStepsPerBar / shown}, false, EN_GROUND, 0, kLen,
                         seen);
                for (int i = 0; i < kLen; ++i) {
                    for (const NoteSlide& n : seen[i]) slides += n.on;
                    if (!stepOn(stepAt(g, kLane, i))) continue;
                    if (voices == 1 && before >= 0 &&
                        gateLen(stepAt(g, kLane, before % kLen).gate) >= (pass * kLen + i - before) * kGatePerStep) {
                        const bool same = stepNotch(*r.pj, g, kLane, stepAt(g, kLane, i)) ==
                            stepNotch(*r.pj, g, kLane, stepAt(g, kLane, before % kLen));
                        sameSlid += same && seen[i][0].on;
                        otherStruck += !same && !seen[i][0].on;
                    }
                    before = pass * kLen + i;
                }
            }
            // well in, half a pass from its line
            const double lap = kLen * 15.0 / r.pj->bpm *
                (rate == 1       ? 2.0
                     : rate == 2 ? 0.5
                                 : 1.0),
                         from = (passes * (1 + 1 / passes) + 0.5) * lap;
            const auto played = [&](Rig& x, int* two) {
                x.play();
                x.run(from);
                int was = (int)x.starts();
                for (int k = 0; k < 2; ++k) {
                    x.run(from + (k + 1) * passes * lap - (double)x.out.size() / kRate);
                    two[k] = (int)x.starts() - was;
                    was = (int)x.starts();
                }
            };
            Rig off(core::unit::Prism, 0, organ);
            *off.pj = *r.pj;
            off.pj->sounds[kLane].colour[engines::colour::SLIDE] = 0;
            int with[2], all[2];
            played(r, with);
            played(off, all);
            if (with[0] != with[1] || all[0] != all[1]) {
                ++torn;
                continue;
            }
            if (all[0] - with[0] != slides) {
                ++apart;
                printf("  %s line %d: %d slides drawn, %d of %d slid, %d chords, voices %d, rate %d\n",
                       go % 6 < 3 ? "CHORD" : "KEY", go, slides, all[0] - with[0], all[0], bars, voices, rate);
            }
            slid += slides;
        }
        ok(torn <= 2, "hardly a line whose rounds differ: " + std::to_string(torn));
        ok(apart == 0,
           "what is drawn is what glides as the chords change: " + std::to_string(apart) + " of 60 lines differ");
        ok(slid > 100, "and they do glide: " + std::to_string(slid));
        printf(
            "  the same number bent into another chord's note %d times, another number struck as the same note %d times\n",
            sameSlid, otherStruck);
    }
    {
        Rig r(core::unit::Prism, 400, organ);
        r.key(45, true);
        r.run(0.2);
        r.key(57, true);
        r.run(0.15);
        r.key(50, true);
        r.run(0.61);   // a run is whole blocks: 0.6 would end 70 samples before the 0.95 s read here
        ok(r.starts() == 1 && pitch(r, 50, 0.76, 0.95) < 3, "a glide cut short ends on the newest key");
        ok(jump(r.out, 0.34, 0.37) <= 1.25 * std::max(jump(r.out, 0.25, 0.34), jump(r.out, 0.37, 0.45)),
           "...without a click where it turns");
    }
    printf("slide: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
