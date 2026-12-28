// A setting that is stored and shown but never reaches the sound fails here, as the project's value and as a lock. One
// that needs something else turned up first gets a line in prepareColour() or prepareFx(). Part of demo_listen_test:
// ctest --test-dir tests/build -R demo_listen
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "app/FxParams.h"
#include "app/Model.h"
#include "app/ParamIds.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Temp.h"
#include "audio/Instrument.h"
#include "engines/ColourParams.h"
#include "engines/Prism.h"
#include "engines/Registry.h"

using namespace app;
namespace col = engines::colour;

namespace {
constexpr double kRate = 44100.0, kFloorDb = -70.0;   // a change quieter than this counts as none
// 0.8 s: two kicks and a delay's first repeats
constexpr int kBlock = 32, kKick = 0, kTone = 1, kGate = 120, kBlocks = 1200;
int failures = 0, checks = 0;

void scene(Project& pj, UnitId engine = core::unit::Prism) {
    makeProject(pj, engines::paramsOf);
    makeSound(pj.sounds[kKick], core::unit::Drum, engines::paramsOf);
    makeSound(pj.sounds[kTone], engine, engines::paramsOf);
    if (engine == core::unit::Sampler) {   // as a new one has them
        int16_t synth[kSynthPages][kParamsPerPage], *v = pj.sounds[kTone].params;
        defaultSynthPages(synth);
        defaultLanePages(reinterpret_cast<int16_t(*)[kParamsPerPage]>(v));
        memcpy(v + PG_GLOB * kParamsPerPage, synth[PG_GLOB], sizeof(synth[PG_GLOB]));
    }
    pj.bpm = 120;
    Ground& g = pj.grounds[0];
    for (const int l : {kKick, kTone}) {
        pj.sounds[l].colour[col::LEVEL] = -120;
        for (int i = 0; i < 16; i += 4) {
            setStepOn(stepAt(g, l, i), true);
            stepAt(g, l, i).gate = kGate;
        }
    }
}

std::vector<float> render(const Project& from) {
    static Project pj;
    static SampleLib lib;
    static std::vector<int16_t> store;
    const auto owned = std::make_unique<audio::Instrument>();   // a new one each time: init() keeps what it had seen
    audio::Instrument& inst = *owned;
    if (store.empty()) {
        store.resize(kFactoryFrames);
        buildFactorySamples(lib, store.data(), store.size());
    }
    pj = from;
    Transport tp;
    inst.init(kRate, pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    std::vector<float> out;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < kBlocks; ++b) {
        inst.beginBlock();
        inst.render(l, r, kBlock);
        out.insert(out.end(), l, l + kBlock);
        out.insert(out.end(), r, r + kBlock);
    }
    return out;
}

double changeDb(const Project& a, const Project& b) {
    const std::vector<float> x = render(a), y = render(b);
    double d = 0, s = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        d += (x[i] - y[i]) * (x[i] - y[i]);
        s += x[i] * x[i];
    }
    return s > 0 ? 10 * log10((d + 1e-20) / s) : -999;
}
void expect(const char* what, const char* name, const Project& a, const Project& b) {
    const double db = changeDb(a, b);
    ++checks;
    if (db > kFloorDb) return;
    ++failures;
    printf("  FAIL %s %s: the mix changes by %.0f dB (nothing to hear)\n", what, name, db);
}

int16_t farEnd(int v, int lo, int hi) { return (int16_t)(v - lo > hi - v ? lo : hi); }

void prepareColour(Project& pj, int i) {
    int16_t* c = pj.sounds[kTone].colour;
    if (i == col::RESO || i == col::ENV) c[col::FILTER] = -500;
    if (i == col::LOUD) c[col::DRIVE] = 500;   // what DRIVE's level match goes by
    if (i == col::LOW_FREQ) c[col::LOW] = 120;   // a corner is heard where the levels beside it differ
    if (i == col::HIGH_FREQ) c[col::HIGH] = 120;
    if (i == col::WIDTH) c[col::PAN] = 500;   // to widen
    if (i == col::ENV_DECAY) {
        c[col::FILTER] = -600;
        c[col::ENV] = 800;
    }
    if (i == col::SLIDE)   // notes that reach one another
        for (int k = 0; k < 16; k += 4) {
            stepAt(pj.grounds[0], kTone, k).gate = gateOf(4 * kGatePerStep);
            setStepNotch(pj, pj.grounds[0], kTone, k, k == 4 ? 7 : 0);
        }
}
void testColour(UnitId engine, const char* what) {
    static Project base, turned;
    char locked[48];
    snprintf(locked, sizeof(locked), "a step's lock on %s", what);
    for (int i = 0; i < col::kParams; ++i) {
        const core::ParamDef& d = col::kParamDefs[i];
        if (engine == core::unit::Sampler && i == col::DRIFT) continue;   // a sampler lane has no DRIFT knob
        if (engine == core::unit::Sampler && i == col::SLIDE) continue;   // a sample always strikes
        scene(base, engine);
        prepareColour(base, i);
        const int16_t to = farEnd(base.sounds[kTone].colour[i], d.lo, d.hi);
        turned = base;
        turned.sounds[kTone].colour[i] = to;
        expect(what, d.name, base, turned);
        turned = base;
        if (setLock(turned.grounds[0], stepPos(kTone, i == col::SLIDE ? 4 : 0), (uint8_t)(kLockColour + i), to))
            expect(locked, d.name, base, turned);
        else {
            ++failures;
            printf("  FAIL COLOUR %s does not lock\n", d.name);
        }
    }
}

void prepareFx(Project& pj, int view, int i) {
    FxSettings& fx = pj.fx;
    int16_t* c = pj.sounds[kTone].colour;
    if (view == FX_DELAY || view == FX_SLOTS) c[col::DELAY] = 800;
    if (view == FX_REVERB || view == FX_SLOTS) c[col::REVERB] = 800;
    // MODE FREE, for TIME, and repeats inside the locked step
    if (view == FX_DELAY && i != 0) {
        fx.delay[0] = 0;
        fx.delay[1] = 24;
    }
    // MOD is in the tail; DECAY 1.2 s, where ROOM is still small (FxPlate kGrowFrom)
    if (view == FX_REVERB && i == 5) {
        fx.reverb[1] = 55;
        fx.reverb[3] = 0;
    }
    // heard once the sound is round the loop, for ROOM inside the locked step
    if (view == FX_REVERB && (i == 1 || i == 5)) setFxModel(fx, view, 2);
    if (view == FX_CHORUS) {
        fx.slots[0] = SLOT_CHORUS;
        fx.slots[1] = SLOT_REVERB;
        c[col::DELAY] = 800;
    }
    if (view == FX_COMP && i < kFxParams) {
        fx.comp[0] = i != 0;
        fx.comp[1] = 32;
    }
    if (view == FX_COMP && i >= kFxParams) c[col::DUCK] = 1000;
    if (view == FX_COMP && i == kFxMost) {
        fx.comp[0] = 1;
        fx.comp[1] = 0;
    }
    if (view == FX_COMP && i == kFxDuckTails) {
        c[col::DELAY] = 800;
        fx.delay[0] = 0;
        fx.delay[1] = 24;
    }
    if (view == FX_AMP) fx.amp[kTone][0] = i != 0;
    if (view == FX_PUNCH && i == kPunchReso) fx.punch[kPunchAmount] = 24;
    if (view == FX_PUNCH && i == kPunchLowFreq) fx.punch[kPunchLow] = 127;
    if (view == FX_PUNCH && i == kPunchHighFreq) fx.punch[kPunchHigh] = 127;
    if (view == FX_PUNCH && i == kPunchKeepLow) fx.punch[kPunchAmount] = 110;
    if (view == FX_PUNCH && i == kPunchGritMix) fx.punch[kPunchDrive] = 110;
    if (view == FX_PUNCH && i == kPunchMonoLow) c[col::PAN] = 500;
    if (view == FX_PUNCH && i == kPunchModel) fx.punch[kPunchAmount] = 110;
    if (view == FX_PUNCH && i == kPunchWidth) c[col::REVERB] = 800;   // to widen
    // an echo inside the locked step
    if (view == FX_PUNCH && i == kPunchInto) {
        c[col::DELAY] = 800;
        fx.delay[0] = 0;
        fx.delay[1] = 24;
    }
    if (view == FX_DELAY || view == FX_REVERB)   // the first model that uses the knob
        for (int m = 0; i != kFxModel && fxIgnored(fx, view, i) && m <= fxMax(fxDef(view, kFxModel)); ++m)
            setFxModel(fx, view, m);
}
void testFx() {
    static Project base, turned;
    for (const int view : {FX_DELAY, FX_REVERB, FX_CHORUS, FX_COMP, FX_AMP, FX_PUNCH, FX_SLOTS})
        for (int i = 0; i < fxValueCount(view); ++i) {
            const FxParamDef& d = fxDef(view, i);
            char name[40];
            snprintf(name, sizeof(name), "%s %s", fxViewName(view), d.name);
            scene(base);
            prepareFx(base, view, i);
            const int16_t to = farEnd(fxValues(base.fx, view, kTone)[i], 0, fxMax(d));
            turned = base;
            fxValues(turned.fx, view, kTone)[i] = to;
            expect("effect", name, base, turned);
            for (int row = 0; row < kFxLockRows; ++row) {
                if (kFxLocks.view[row] != view || kFxLocks.index[row] != i) continue;
                turned = base;
                setLock(turned.grounds[0], stepPos(kTone, 0), (uint8_t)(kLockFx + row), to);
                expect("a step's lock on", name, base, turned);
            }
        }
}

// As the demo's Ground 4 does it.
void testKickLocksItsPump() {
    static Project base, turned;
    scene(base);
    base.sounds[kTone].colour[col::DUCK] = 700;
    base.fx.comp[kFxDuckDepth] = 0;
    turned = base;
    const int row = fxLockRow(core::ParamId{core::unit::FxComp, (uint8_t)kFxDuckDepth});
    for (int i = 0; i < 16; i += 4) setLock(turned.grounds[0], stepPos(kKick, i), (uint8_t)(kLockFx + row), 100);
    expect("DUCK DEPTH", "locked on the kick's own steps", base, turned);
}

// Also through a driven amp.
void testFader() {
    static Project base, turned;
    for (const core::UnitId unit : {core::unit::Sampler, core::unit::Prism})
        for (const int amp : {0, 2})
            for (const bool trim : {false, true}) {   // LEVEL, or the loudness match under it
                scene(base, unit);
                base.sounds[kKick].mute = 1;
                base.fx.amp[kTone][0] = (int16_t)amp;
                base.sounds[kTone].colour[col::LEVEL] = -200;   // under the limiter
                turned = base;
                if (trim) turned.sounds[kTone].trim = -120;
                else turned.sounds[kTone].colour[col::LEVEL] = -320;
                const std::vector<float> x = render(base), y = render(turned);
                double a = 0, b = 0;
                for (size_t i = 0; i < x.size(); ++i) {
                    a += x[i] * x[i];
                    b += y[i] * y[i];
                }
                const double db = 10 * log10((b + 1e-20) / (a + 1e-20));
                ++checks;
                if (fabs(db + 12) < 0.1) continue;
                ++failures;
                printf("  FAIL %s %s 12 dB down%s: %.1f dB\n",
                       unit == core::unit::Sampler ? "a sampler's" : "a synth's", trim ? "trim" : "LEVEL",
                       amp ? " through its amp" : "", db);
            }
}

// 20 detents, one every 20 ms.
void testLevelGlides() {
    static Project pj;
    static SampleLib lib;
    constexpr int kTurnEvery = 28, kTurns = 20, kStill = 700;   // blocks
    // Dry: without the effects section. Drop: to its floor in one move, as a card can
    enum { Dry, Wet, Main, Drop, Cases };
    static const char* const what[Cases] = {"LEVEL", "LEVEL with the effects running", "MAIN", "LEVEL dropped at once"};
    for (int c = 0; c < Cases; ++c) {
        scene(pj);
        pj.sounds[kKick].mute = 1;
        pj.bpm = 40;
        Sound& so = pj.sounds[kTone];
        so.params[engines::prism::SUSTAIN] = 1000;
        so.params[engines::prism::CUTOFF] = 250;
        if (c == Wet) so.colour[col::REVERB] = 1;
        for (int i = 1; i < 16; ++i) setStepOn(stepAt(pj.grounds[0], kTone, i), false);
        stepAt(pj.grounds[0], kTone, 0).gate = 127;
        const auto inst = std::make_unique<audio::Instrument>();
        Transport tp;
        inst->init(kRate, pj, tp, lib);
        tp.playing = 1;
        tp.playGen = 1;
        float l[kBlock], r[kBlock], a = 0, b = 0, bend[2] = {};
        for (int n = 0; n < kStill + kTurns * kTurnEvery; ++n) {
            const bool turning = n >= kStill;
            if (turning && (n - kStill) % kTurnEvery == 0) {
                if (c == Main) --pj.master;
                else if (c == Drop) so.colour[col::LEVEL] = -600;
                else so.colour[col::LEVEL] -= 5;
            }
            inst->beginBlock();
            inst->render(l, r, kBlock);
            for (const float x : l) {
                if (n > kStill / 2) bend[turning] = std::max(bend[turning], fabsf(x - 2 * a + b));
                b = a;
                a = x;
            }
        }
        printf("%s turned: the wave bends %.1f times as sharply as the note alone\n", what[c], bend[1] / bend[0]);
        ++checks;
        // 60 dB in one move falls over kLevelMs; taken at once it bends 35 times
        const float most = c == Drop ? 5.0f : 3.0f;
        if (bend[0] > 0 && bend[1] < most * bend[0]) continue;
        ++failures;
        printf("  FAIL %s moves in steps\n", what[c]);
    }
}

// What a page draws of a lane's sound (laneScope, laneLoud) is there for a note played by hand too.
void testHandIsRead() {
    static Project pj;
    static SampleLib lib;
    for (const bool playing : {false, true})
        for (const bool steps : {false, true}) {
            scene(pj);
            for (int i = 0; !steps && i < cap::kMaxSteps; ++i) setStepOn(stepAt(pj.grounds[0], kTone, i), false);
            const auto inst = std::make_unique<audio::Instrument>();
            Transport tp;
            inst->init(kRate, pj, tp, lib);
            tp.playing = playing;
            tp.playGen = playing;
            float l[kBlock], r[kBlock], before = 0.0f, after = 0.0f;
            int head = 0, most = 0;
            const int half = (int)kRate / 4 / kBlock;   // a quarter of a second
            for (int b = 0; b < 2 * half; ++b) {
                if (b == half) tp.live.push(LiveHit{kTone, 127, 0, 0, 0});
                inst->laneScope(kTone, head);
                inst->beginBlock();
                inst->render(l, r, kBlock);
                float& loud = b < half ? before : after;
                loud = std::max(loud, inst->laneLoud(kTone));
            }
            const int16_t* const ring = inst->laneScope(kTone, head);
            for (int i = 0; ring && i < 2048; ++i) most = std::max(most, std::abs((int)ring[i]));
            ++checks;
            if ((steps && playing) == (before > 0.001f) && after > 0.01f && most > 300) continue;
            ++failures;
            printf("  FAIL a note by hand, %s, on a lane %s steps, is not read: %.4f before, %.4f after, %d\n",
                   playing ? "playing" : "stopped", steps ? "with" : "without", before, after, most);
        }
}

// The meters read after DUCK, laneLoud before it.
void testMeterPumps() {
    static Project pj;
    static SampleLib lib;
    // blocks: a beat at 120 bpm; two of the note's cycles or more
    constexpr int kBeat = (int)kRate / 2 / kBlock, kPeriod = 64;
    double swing[2] = {}, own[2] = {};
    bool rings = true;
    for (const bool duck : {false, true}) {
        scene(pj);
        pj.sounds[kTone].colour[col::DUCK] = duck ? 1000 : 0;
        pj.sounds[kTone].params[engines::prism::SUSTAIN] = 1000;
        // no gap to fall into
        for (int i = 1; i < 16; ++i)
            stepAt(pj.grounds[0], kTone, i) = stepAt(pj.grounds[0], kTone, 0),
                                         setStepOn(stepAt(pj.grounds[0], kTone, i), true);
        const auto inst = std::make_unique<audio::Instrument>();
        Transport tp;
        inst->init(kRate, pj, tp, lib);
        tp.playing = 1;
        tp.playGen = 1;
        float l[kBlock], r[kBlock], low = 1e9f, high = 0.0f, quiet = 1e9f, loud = 0.0f;
        for (int b = 0; b < 3 * kBeat; ++b) {
            inst->beginBlock();
            inst->render(l, r, kBlock);
            const float at = inst->laneLevel(kTone), was = inst->laneLoud(kTone);
            if (b < kBeat + kPeriod) continue;   // the notes and the meter start
            low = std::min(low, at);
            high = std::max(high, at);
            quiet = std::min(quiet, was);
            loud = std::max(loud, was);
        }
        swing[duck] = 20 * log10((high + 1e-9) / (low + 1e-9));
        own[duck] = 20 * log10((loud + 1e-9) / (quiet + 1e-9));
        int head = 0;
        rings = rings && loud > 0.01f && inst->laneScope(kTone, head) && inst->laneScope(kLanes, head) &&
            !inst->laneScope(kLanes + 1, head) && !inst->laneScope(-1, head);
    }
    ++checks;
    if (!rings || std::fabs(own[1] - own[0]) > 0.5)
        ++failures,
            printf("  FAIL a lane's own sound can't be read, or PUMP moves it: %.1f dB a beat, %.1f without\n", own[1],
                   own[0]);
    printf("meter: a ducked lane swings %.1f dB a beat, %.1f dB without DUCK\n", swing[1], swing[0]);
    ++checks;
    // the pump lets go before the meter (20 dB in 0.3 s) has fallen: about 6 dB show
    if (swing[1] > swing[0] + 4.0) return;
    ++failures;
    printf("  FAIL MIX's meter does not show DUCK's pump\n");
}

// FOLLOW: a softer sound is another kick, and its first hit is the whole dip.
void testPumpNewKick() {
    static Project pj;
    static SampleLib lib;
    constexpr int kBeat = (int)kRate / 2 / kBlock, kBefore = 6, kAfter = 3;   // beats
    float dip[2] = {};
    for (const bool other : {false, true}) {
        scene(pj);
        pj.fx.comp[kFxDuckSource] = kTone;
        pj.fx.comp[kFxFollow] = (int16_t)fxMax(fxDef(FX_COMP, kFxFollow));
        for (int l = 0; l < kLanes; ++l)
            if (l != kTone) pj.sounds[l].colour[col::DUCK] = 1000;
        const auto inst = std::make_unique<audio::Instrument>();
        Transport tp;
        inst->init(kRate, pj, tp, lib);
        tp.playing = 1;
        tp.playGen = 1;
        float l[kBlock], r[kBlock];
        for (int b = 0; b < (kBefore + kAfter) * kBeat; ++b) {
            if (b == kBefore * kBeat - kBeat / 2) {   // soft from here on, in one run from another sound
                for (int i = 0; i < 16; ++i) stepAt(pj.grounds[0], kTone, i).vel = 40;
                if (other) ++pj.sounds[kTone].preset;
            }
            inst->beginBlock();
            inst->render(l, r, kBlock);
            if (b >= (kBefore + 1) * kBeat) dip[other] = std::max(dip[other], inst->effects().duckLevel());
        }
    }
    printf("pump: soft hits of the same kick dip %.2f, of another %.2f\n", dip[0], dip[1]);
    ++checks;
    if (dip[0] < 0.75f && dip[1] > 0.9f) return;
    ++failures;
    printf("  FAIL a softer kick is still measured by the last one\n");
}

// Sounding notes keep what they had through their tails, and the next hit plays home.
void testTempTail() {
    static Project pj;
    static SampleLib lib;
    // the second note's step; blocks, kNext how much of that note is compared
    constexpr int kSecond = 8, kPress = 60, kUp = 300, kEnd = 2400, kNext = 300;
    enum { Held, LetGo, Never, Runs };
    std::vector<float> out[Runs];
    int second = 0;
    for (int run = 0; run < Runs; ++run) {
        scene(pj);
        pj.sounds[kKick].mute = 1;
        Sound& so = pj.sounds[kTone];
        so.params[engines::prism::SUSTAIN] = 1000;
        so.params[engines::prism::CUTOFF] = 250;
        for (int i = 1; i < 16; ++i) setStepOn(stepAt(pj.grounds[0], kTone, i), i == kSecond);
        stepAt(pj.grounds[0], kTone, 0).gate = 2 * (kSecond - 1);
        stepAt(pj.grounds[0], kTone, kSecond).gate = 8;
        const auto inst = std::make_unique<audio::Instrument>();
        Transport tp;
        inst->init(kRate, pj, tp, lib);
        tp.playing = 1;
        tp.playGen = 1;
        const int16_t home = so.params[engines::prism::CUTOFF];
        float l[kBlock], r[kBlock];
        for (int b = 0; b < kEnd; ++b) {
            // what Temp::press and Temp::edit leave (tests/play/test_temp.cpp has the keys)
            if (run != Never && b == kPress) {
                so.params[engines::prism::CUTOFF] = 900;
                tp.temp.held = 1;
                tp.temp.e[0] =
                    TempEdit{(uint32_t)((uint8_t*)&so.params[engines::prism::CUTOFF] - (uint8_t*)&pj), home, 2, 0};
                tp.temp.n = 1;
            }
            if (run == LetGo && b == kUp) {
                tempLetGo(pj, tp.temp);
                tp.landings.push(
                    core::Landing{core::LandKind::TempRelease, tempGrid(pj.tempLand), 0, 0, tp.temp.posted});
            }
            inst->beginBlock();
            inst->render(l, r, kBlock);
            if (!second && tp.gstep == kSecond) second = b * kBlock;
            out[run].insert(out[run].end(), l, l + kBlock);
        }
        if (run == LetGo && so.params[engines::prism::CUTOFF] != home) {
            ++failures;
            printf("  FAIL TEMP's release did not land\n");
        }
    }
    const auto apart = [&](int a, int b, int from, int to) {   // dB under the first
        double d = 0, s = 0;
        for (int i = from; i < to; ++i) {
            d += (out[a][i] - out[b][i]) * (out[a][i] - out[b][i]);
            s += out[a][i] * out[a][i];
        }
        return 10 * log10((d + 1e-20) / (s + 1e-20));
    };
    const int up = kUp * kBlock, on = second - 2 * kBlock;
    const double kept = apart(Held, LetGo, up, on), teeth = apart(Held, Never, up, on),
                 next = apart(Never, LetGo, second, second + kNext * kBlock);
    printf(
        "TEMP let go under a note: the note moves by %.0f dB (going home would be %.0f), the next plays home to %.0f dB\n",
        kept, teeth, next);
    ++checks;
    if (kept < -100 && teeth > -20 && next < -40) return;
    ++failures;
    printf("  FAIL a TEMP release moves a note already sounding, or the next is not home\n");
}
}   // namespace

int audibleFailures() {
    static Project a;
    scene(a);
    if (changeDb(a, a) > -150) {
        printf("  FAIL the same song renders differently twice\n");
        return 1;
    }
    testColour(core::unit::Prism, "COLOUR");
    testColour(core::unit::Sampler, "a sampler's COLOUR");
    testFader();
    testLevelGlides();
    testTempTail();
    testFx();
    testKickLocksItsPump();
    testHandIsRead();
    testMeterPumps();
    testPumpNewKick();
    printf("audible: %d of %d settings change the sound\n", checks - failures, checks);
    return failures;
}
