// The movers on the instrument's lanes (W100): four bars of the demo set with one lane's movers set, heard. A reading reaches the engine's points as
// LISTEN's columns did, a wave reaches PITCH, FILTER, LEVEL, PAN and both sends on an engine and on a sampler, a run replays exactly, and a mover with DEPTH 0
// changes nothing. Also the readings FROM walks. (What each mover gives out is tests/audio/test_movers.cpp's.)
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "app/CostBridge.h"
#include "app/ListenFrom.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "engines/Registry.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
int failed = 0, checks = 0;
void ok(bool c, const char* what) { ++checks; if (!c) { printf("FAIL %s\n", what); ++failed; } }

void fromList() {
    for (int f = 0; f < kListenFroms; ++f) ok(listenFrom(listenSource(f)) == f, "a FROM entry round trips");
    ok(listenSource(kListenWorldFrom + cap::kReadings + 1) == moverWorld(1, 1), "slot B's second reading");
    ok(listenSource(999) == MSRC_TOUCH && listenFrom(moverWave(audio::Wave::Sine)) == 0, "past the end is the last entry; a wave is not on the list");
}

SampleLib& lib() {
    static SampleLib* l = nullptr;
    static std::vector<int16_t> store;
    if (!l) { l = new SampleLib; store.assign(kFactoryFrames, 0); buildFactorySamples(*l, store.data(), store.size()); }
    return *l;
}

int laneOf(const Project& pj, core::UnitId e) {
    for (int i = 0; i < kSounds; ++i)
        if (pj.sounds[i].engine == e) return i;
    return -1;
}

// Four bars of the demo set with mover `m` on its kick lane, that lane's sound changed to engine `e` at its defaults if not DRUM (the kick plays every
// beat). `own`: on the demo's own first lane on `e` instead, as it is.
std::vector<float> play(const Mover& m, core::UnitId e = core::unit::Drum, bool own = false) {
    static Project pj;
    makeDemo(pj);
    const int lane = laneOf(pj, own ? e : core::unit::Drum);
    if (lane >= 0 && e == core::unit::Sampler) {   // (with the demo's own sample)
        const int from = laneOf(pj, e);
        ok(from >= 0, "the demo set has a sampler lane");
        if (from >= 0) pj.sounds[lane] = pj.sounds[from];
        pj.sounds[lane].mute = 0;   // (the demo opens with it muted)
    } else if (lane >= 0 && !own && e != core::unit::Drum) {
        const engines::EngineDesc* d = engines::find(e);
        pj.sounds[lane].engine = e;
        for (int i = 0; d && i < d->nParams; ++i) pj.sounds[lane].params[i] = d->params[i].def;
    }
    ok(lane >= 0, "the demo set has the engine");
    if (lane >= 0) pj.sounds[lane].movers[1] = m;
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, lib());
    tp.playing = 1;
    tp.playGen = 1;
    const int blocks = (int)(4 * 4 * 60.0 / pj.bpm * kRate / kBlock);
    std::vector<float> out;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < blocks; ++b) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        out.insert(out.end(), l, l + kBlock);
        out.insert(out.end(), r, r + kBlock);
    }
    delete inst;
    return out;
}

Mover wave(uint8_t target, int depth, int rate = 96) {
    Mover m = moverOn(moverWave(audio::Wave::Sine), target, depth);
    m.rate = (int16_t)rate;
    return m;
}

void instrument() {
    const std::vector<float> plain = play(Mover{});
    const Mover bar = moverOn(MSRC_ZERO, 0, 1000);
    const std::vector<float> a = play(bar), b = play(bar);
    ok(a != plain, "a DRUM lane's PITCH point following the bar is heard");
    ok(a == b, "and replays the same samples");
    ok(play(moverOn(MSRC_ZERO, 0, 0)) == plain, "a mover with DEPTH 0 changes nothing");
    ok(play(moverOn(MSRC_ZERO, 40, 1000)) == plain, "nor one on a point the engine lacks");
    ok(play(moverOn(200, 0, 1000)) == plain && play(moverOn(MSRC_VEL, 200, 1000)) == plain, "nor one with a source or a target from a later build");   // count-ok: no such ids
    ok(play(moverOn(MSRC_VEL, 1, -1000, MFOL_PER_HIT)) != plain, "DRUM DECAY per hit from velocity is heard");
    ok(play(moverOn(MSRC_VALUE, 0, 1000, MFOL_PER_HIT), core::unit::Metal, true) != play(Mover{}, core::unit::Metal, true), "METAL DECAY from a world hit's value is heard");   // (the demo's hat is played by Fireflies too)
    ok(play(moverOn(MSRC_VEL, 0, 800), core::unit::Modal) != play(Mover{}, core::unit::Modal), "MODAL DECAY (per hit only) set to SMOOTH still plays, per hit");
    for (core::UnitId e : {core::unit::Drum, core::unit::Prism, core::unit::Sampler}) {
        const std::vector<float> still = play(Mover{}, e);
        for (uint8_t t : {(uint8_t)MTGT_PITCH, (uint8_t)MTGT_FILTER, (uint8_t)MTGT_LEVEL, (uint8_t)MTGT_PAN, (uint8_t)MTGT_SEND_A, (uint8_t)MTGT_SEND_B})
            for (int rate : {96, -550}) {   // count-ok: a beat, 5.5 Hz
                const std::vector<float> w = play(wave(t, 700, rate), e);
                if (w == still) printf("  engine %d target %d rate %d\n", (int)e, (int)t, rate);
                ok(w != still, "a wave reaches it");
                ok(w == play(wave(t, 700, rate), e), "the same each time");
            }
    }
    const std::vector<float> string = play(Mover{}, core::unit::String);
    ok(play(wave(MTGT_PITCH, 700), core::unit::String) == string, "STRING does not bend");
}

// The governor counts an effect a mover alone sends to.
void counted() {
    static Project pj;
    makeProject(pj, engines::paramsOf);
    pj.sounds[0].engine = core::unit::Drum;
    const uint8_t none = fxMaskOf(pj, 0);
    pj.sounds[0].movers[0] = wave(MTGT_SEND_B, 500);
    ok(!(none & cost::kFxReverb) && (fxMaskOf(pj, 0) & cost::kFxReverb), "a send that a mover alone moves is counted");
}

}  // namespace

int main() {
    counted();
    fromList();
    instrument();
    printf("mover lanes: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
