// The movers on the instrument's lanes (W100): four bars of the demo set with one lane's movers set, heard. A reading
// reaches the engine's points as LISTEN's columns did, a wave reaches PITCH, FILTER, LEVEL, PAN and both sends on an
// engine and on a sampler, a run replays exactly, and a mover with DEPTH 0 changes nothing. Also the readings FROM
// walks. (What each mover gives out is tests/audio/test_movers.cpp's.)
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
#include "fx/lane/LaneFx.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
int failed = 0, checks = 0;
void ok(bool c, const char* what) {
    ++checks;
    if (!c) {
        printf("FAIL %s\n", what);
        ++failed;
    }
}

void fromList() {
    for (int f = 0; f < kListenFroms; ++f) ok(listenFrom(listenSource(f)) == f, "a FROM entry round trips");
    ok(listenSource(kListenWorldFrom + cap::kReadings + 1) == moverWorld(1, 1), "slot B's second reading");
    ok(listenSource(999) == MSRC_LOUD + cap::kLanes - 1 && listenFrom(moverWave(audio::Wave::Sine)) == 0,
       "past the end is the last entry; a wave is not on the list");
}

SampleLib& lib() {
    static SampleLib* l = nullptr;
    static std::vector<int16_t> store;
    if (!l) {
        l = new SampleLib;
        store.assign(kFactoryFrames, 0);
        buildFactorySamples(*l, store.data(), store.size());
    }
    return *l;
}

int laneOf(const Project& pj, core::UnitId e) {
    for (int i = 0; i < kSounds; ++i)
        if (pj.sounds[i].engine == e) return i;
    return -1;
}

// Four bars of the demo set with mover `m` on its kick lane, that lane's sound changed to engine `e` at its defaults if
// not DRUM (the kick plays every beat). `own`: on the demo's own first lane on `e` instead, as it is.
std::vector<float> play(const Mover& m, core::UnitId e = core::unit::Drum, bool own = false,
                        void (*set)(int16_t* colour) = nullptr) {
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
    if (lane >= 0 && set) set(pj.sounds[lane].colour);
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
    ok(play(moverOn(200, 0, 1000)) == plain && play(moverOn(MSRC_VEL, 200, 1000)) == plain,
       "nor one with a source or a target from a later build");
    ok(play(moverOn(MSRC_VEL, 1, -1000, MFOL_PER_HIT)) != plain, "DRUM DECAY per hit from velocity is heard");
    // (the demo's hat is played by Fireflies too)
    ok(play(moverOn(MSRC_VALUE, 0, 1000, MFOL_PER_HIT), core::unit::Metal, true) !=
           play(Mover{}, core::unit::Metal, true),
       "METAL DECAY from a world hit's value is heard");
    ok(play(moverOn(MSRC_VEL, 0, 800), core::unit::Modal) != play(Mover{}, core::unit::Modal),
       "MODAL DECAY (per hit only) set to SMOOTH still plays, per hit");
    for (core::UnitId e : {core::unit::Drum, core::unit::Prism, core::unit::Sampler}) {
        const std::vector<float> still = play(Mover{}, e);
        for (uint8_t t : {(uint8_t)MTGT_PITCH, (uint8_t)MTGT_FILTER, (uint8_t)MTGT_LEVEL, (uint8_t)MTGT_PAN,
                          (uint8_t)MTGT_SEND_A, (uint8_t)MTGT_SEND_B})
            for (int rate : {96, -550}) {
                const std::vector<float> w = play(wave(t, 700, rate), e);
                if (w == still) printf("  engine %d target %d rate %d\n", (int)e, (int)t, rate);
                ok(w != still, "a wave reaches it");
                ok(w == play(wave(t, 700, rate), e), "the same each time");
            }
    }
    // the lane's EQ and its RESO. RESO is the edge of FILTER, so it is heard where FILTER is turned; WIDTH where the
    // lane's two sides differ
    using engines::colour::FILTER;
    using engines::colour::PAN;
    const auto turned = [](int16_t* c) {
        c[FILTER] = -300;
        c[PAN] = 500;
    };
    for (core::UnitId e : {core::unit::Drum, core::unit::Prism, core::unit::Sampler}) {
        const std::vector<float> still = play(Mover{}, e, false, turned);
        for (uint8_t t : {(uint8_t)MTGT_LOW_CUT, (uint8_t)MTGT_TILT, (uint8_t)MTGT_WIDTH, (uint8_t)MTGT_RESO}) {
            const std::vector<float> w = play(wave(t, 700), e, false, turned);
            if (w == still) printf("  engine %d target %d\n", (int)e, (int)t);
            ok(w != still, "a wave reaches LOW CUT, TILT, WIDTH and RESO");
            ok(w == play(wave(t, 700), e, false, turned), "the same each time");
        }
    }
    const std::vector<float> string = play(Mover{}, core::unit::String);
    ok(play(wave(MTGT_PITCH, 700), core::unit::String) == string, "STRING does not bend");
}

// The lane's own effects (#1240): a mover reaches the WET and every point of each, and follows its effect to another
// place.
std::vector<float> withSlots(const Mover& m, const fx::lane::Settings& slots) {
    static Project pj;
    makeDemo(pj);
    const int lane = laneOf(pj, core::unit::Drum);
    pj.sounds[lane].movers[1] = m;
    pj.sounds[lane].slots = slots;
    for (const fx::lane::Record& r : slots.rec)
        if (r.effect == core::unit::LaneVoiceTune) {   // it leaves a kick as it is: a voice that wavers
            const engines::EngineDesc* d = engines::find(core::unit::Prism);
            pj.sounds[lane].engine = d->id;
            for (int i = 0; i < d->nParams; ++i) pj.sounds[lane].params[i] = d->params[i].def;
            pj.sounds[lane].movers[0] = moverOn(moverWave(audio::Wave::Sine), MTGT_PITCH, 60);
            pj.sounds[lane].movers[0].rate = 200;
        }
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, lib());
    tp.playing = 1;
    tp.playGen = 1;
    std::vector<float> out;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < 2800; ++b) {   // two seconds
        inst->beginBlock();
        inst->render(l, r, kBlock);
        out.insert(out.end(), l, l + kBlock);
        out.insert(out.end(), r, r + kBlock);
    }
    delete inst;
    return out;
}
fx::lane::Settings holding(core::UnitId effect, int record, int wet) {
    fx::lane::Settings s{};
    s.rec[record].effect = effect;
    if (const fx::lane::EffectDesc* d = fx::lane::find(effect)) fx::lane::defaults(*d, s.rec[record].v);
    s.rec[record].v[fx::lane::WET] = (int16_t)wet;
    return s;
}
// The first MODEL that has the value on its page: a value of COMB's alone does nothing in CHORUS
int modelWith(const fx::lane::EffectDesc& d, int value) {
    for (int m = 0; m < d.nModels; ++m)
        for (const uint8_t v : d.pages[m])
            if (v == value) return m;
    return 0;
}
void slots() {
    for (int e = 0; e < fx::lane::count(); ++e) {
        const fx::lane::EffectDesc& d = *fx::lane::at(e);
        const int record = e % cap::kLaneFx;
        const fx::lane::Settings on = holding(d.id, record, 500), shut = holding(d.id, record, 0);
        const std::vector<float> still = withSlots(Mover{}, on), dry = withSlots(Mover{}, shut);
        for (int k = 0; k < kSlotReach; ++k) {
            fx::lane::Settings as = on;
            const int model = k ? modelWith(d, d.points[k - 1].value) : 0;
            if (model) as.rec[record].v[fx::lane::MODEL] = (int16_t)model;
            if (d.id == core::unit::LaneVoiceTune)
                as.rec[record].v[5] = 3;   // HARMONY: LEVEL and WIDTH are the other voices'
            const bool dice = k && d.points[k - 1].value != fx::lane::kNoValue &&
                !strcmp(d.params[d.points[k - 1].value].name, "LUCK");
            // a catch a beat and even odds, so that two seconds hold a throw the wave turns
            if (dice) {
                as.rec[record].v[fx::lane::kOwn + 1] = 0;
                as.rec[record].v[d.points[k - 1].value] = 500;
            }
            const std::vector<float> alone = model || dice || d.id == core::unit::LaneVoiceTune ? withSlots(Mover{}, as)
                                                                                                : still,
                                     w = withSlots(wave(slotTarget(record, k), 700, dice ? 144 : 96), as);
            if (k && d.points[k - 1].value == fx::lane::kNoValue) {
                ok(w == alone, "a point the effect lacks moves nothing");
                continue;
            }
            if (w == alone) printf("  %s point %d\n", d.name, k);
            ok(w != alone, "a wave reaches a lane effect");
        }
        ok(withSlots(wave(slotTarget(record, 0), 700), shut) != dry, "a wave opens a WET that stands at 0");
        ok(withSlots(wave(slotTarget((record + 1) % cap::kLaneFx, 0), 700), on) == still,
           "one on an empty place moves nothing");
        fx::lane::Settings other = on;
        other.swap(0, 2);
        ok(withSlots(wave(slotTarget(record, 0), 700), other) != withSlots(Mover{}, other),
           "in another place the effect keeps its mover");
    }
    const core::UnitId later = 60000;
    ok(withSlots(wave(slotTarget(0, 0), 700), holding(later, 0, 500)) == withSlots(Mover{}, holding(later, 0, 500)),
       "an effect this build lacks: still, and kept");

    static Project pj;
    makeProject(pj, engines::paramsOf);
    Mover* m = pj.sounds[2].movers;
    putLaneEffect(pj, 2, 1, holding(core::unit::LaneChorus, 1, 500).rec[1]);
    m[0] = wave(slotTarget(1, 0), 500);
    m[1] = wave(slotTarget(0, 0), 500);
    m[2] = wave(MTGT_FILTER, 500);
    putLaneEffect(pj, 2, 1, holding(core::unit::LaneChorus, 1, 900).rec[1]);
    ok(m[0].source != MSRC_OFF, "another value of the same effect keeps its mover");
    putLaneEffect(pj, 2, 1, holding(core::unit::LaneDelay, 1, 500).rec[1]);
    ok(m[0].source == MSRC_OFF && m[1].source != MSRC_OFF && m[2].source != MSRC_OFF,
       "another effect takes its movers away, and no others");
    ok(opensSlots(m) == 1, "the first record's WET is opened");
    ok(!ofSound(m[1]) && ofSound(m[2]), "a mover on the lane's effect stays with the lane when its sound changes");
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

// Two held notes struck apart under a mover that runs from each note: together they sound as each does with the lane to
// itself.
struct Pad {
    audio::VoicePool pool;
    audio::EngineLanes lanes;
    audio::MoverHost host;
    audio::MoverHost::Block b{};
    Mover m[cap::kMovers] = {};
    int16_t params[cap::kSoundParams] = {}, colour[engines::colour::kParams] = {};
    const engines::EngineDesc* d = engines::find(core::unit::Prism);
    bool parted = false;
    Pad() {
        pool.init(cap::kVoices);
        lanes.init((float)kRate, &pool, nullptr);
        for (int i = 0; i < d->nParams; ++i) params[i] = d->params[i].def;
        for (int i = 0; i < engines::colour::kParams; ++i) colour[i] = engines::colour::kParamDefs[i].def;
        lanes.bind(0, core::unit::Prism, params, colour, 4, 1);
        lanes.setGain(0, 1.0f);
        for (int i = 0; i < 2; ++i) {   // a vibrato, and the engine's first point
            m[i] = moverOn(moverWave(i ? audio::Wave::Triangle : audio::Wave::Sine),
                           i ? (uint8_t)0 : (uint8_t)MTGT_PITCH, 600);
            m[i].start = (uint8_t)audio::WaveStart::EachNote;
            m[i].rate = -300;
        }
        b.invRate = (float)(1.0 / kRate);
        b.seconds = kBlock * b.invRate;
        b.ticksPerSecond = 192.0f;
    }
    void block(int note, float* l, float* r) {
        if (note >= 0) host.hit(0, 100, 0);
        audio::MoverSum s;
        host.block(0, m, d->listen, true, b, 7, s);
        parted = false;
        for (int j = 0; j < cap::kLaneVoices; ++j)
            if (audio::NoteMove* n = lanes.noteMove(0, j)) parted |= host.note(0, *n, s, b);
        lanes.partNotes(0, parted);
        engines::ModIn in{};
        for (int i = 0; i < cap::kListenPoints; ++i) in.listen[i] = s.point[i];
        in.bend = s.lane[0];
        lanes.setMod(0, in);
        if (note >= 0) {
            core::NoteEvent ev{};
            ev.note = (int8_t)note;
            ev.vel = 100;
            ev.gate = 0xFFFF;
            ev.step = core::kNoStep;
            ev.ratchet = 1;
            host.begin(0, *lanes.noteMove(0, audio::EngineLanes::slotOf(lanes.start(0, ev))));
        }
        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.0f;
        // (the longest it takes)
        for (int i = 0; i < kBlock; i += audio::EngineLanes::kSeg)
            lanes.render(0, l + i, r + i, audio::EngineLanes::kSeg);
    }
};
void eachNote() {
    static Pad both, one, two;
    double off = 0, all = 0;
    bool parted = false;
    float l[3][kBlock], r[3][kBlock];
    for (int k = 0; k < 1200; ++k) {
        both.block(k == 0 ? 48 : k == 130 ? 55 : -1, l[0], r[0]);
        one.block(k == 0 ? 48 : -1, l[1], r[1]);
        two.block(k == 130 ? 55 : -1, l[2], r[2]);
        parted |= both.parted;
        for (int i = 0; i < kBlock; ++i) {
            const double w = l[1][i] + l[2][i];
            off += (l[0][i] - w) * (l[0][i] - w);
            all += w * w;
        }
    }
    ok(parted && !one.parted, "two notes struck apart are rendered apart, one alone is not");
    printf("  each note: %.1f dB off the two alone\n", 10.0 * log10(off / all + 1e-12));
    ok(all > 0 && off < all * 1e-5, "and each sounds as it does alone");
}

}   // namespace

int main() {
    counted();
    fromList();
    eachNote();
    instrument();
    slots();
    printf("mover lanes: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
