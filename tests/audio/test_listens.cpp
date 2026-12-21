// LISTEN, the host's half (firmware/src/audio/Listens.h, U05 #160): a lane's four columns into its engine's ModIn::listen[]. The unit half
// drives ListenHost with a row of its own; the instrument half renders the demo set with its DRUM lane listening to world zero's bar
// position (and velocity, and its MODAL lane per hit) and checks it is heard, replays exactly, and that a column with DEPTH 0 changes nothing. Also the FROM knob's list (app/ListenFrom.h).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "app/ListenFrom.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "audio/Listens.h"
#include "engines/Registry.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
int failed = 0, checks = 0;
void ok(bool c, const char* what) { ++checks; if (!c) { printf("FAIL %s\n", what); ++failed; } }
bool near(float a, float b) { return fabsf(a - b) < 1e-4f; }

engines::EngineDesc row() {   // points: 0 all modes, 1 per hit or bar (a modal body's), 2 smooth only, 3 not there
    engines::EngineDesc d{};
    d.listen[0] = {"ALL", engines::kSmooth | engines::kPerHit | engines::kPerBar};
    d.listen[1] = {"HIT", engines::kPerHit | engines::kPerBar};
    d.listen[2] = {"GLIDE", engines::kSmooth};
    d.listen[3] = {nullptr, 0};
    return d;
}

audio::ListenHost::Reads reads(uint16_t a0, uint16_t bar, bool line) {
    audio::ListenHost::Reads r{};
    r.world[0][0] = a0;
    r.zero[0] = bar;
    r.bar = line;
    return r;
}

void unitHalf() {
    using audio::listenMode;
    ok(listenMode(LM_SMOOTH, engines::kPerHit | engines::kPerBar) == LM_PER_HIT, "SMOOTH on a per-hit point plays per hit");
    ok(listenMode(LM_PER_BAR, engines::kSmooth) == LM_SMOOTH, "a mode the point lacks falls to one it has");
    ok(listenMode(LM_PER_BAR, engines::kPerHit | engines::kPerBar) == LM_PER_BAR, "an allowed mode is kept");
    ok(listenMode(LM_SMOOTH, 0) < 0, "a point with no modes is off");

    const engines::EngineDesc d = row();
    Listen cols[cap::kListenPoints] = {};
    audio::ListenHost h;
    float v[cap::kListenPoints];
    ok(!h.block(0, cols, &d, nullptr, v) && h.quiet(0), "no column: nothing moves, the lane is quiet");

    // column 0: world A reading 0, PER HIT, DEPTH -500
    cols[0] = {LSRC_WORLD, 0, 0, LM_PER_HIT, -500};
    audio::ListenHost::Reads r = reads(65535, 0, false);
    ok(h.block(0, cols, &d, &r, v) && near(v[0], -0.5f), "a column takes its first value at once (DEPTH -500 x 1.0)");
    r = reads(0, 0, false);
    ok(!h.block(0, cols, &d, &r, v) && near(v[0], -0.5f), "PER HIT holds between hits");
    h.hit(0, 100, 0);
    ok(h.block(0, cols, &d, &r, v) && near(v[0], 0.0f), "a hit takes the source again");
    cols[0].depth = 1000;
    r = reads(65535, 0, false);
    h.block(0, cols, &d, &r, v);
    ok(near(v[0], 0.0f), "DEPTH moves at once, the held source does not");

    // column 1 on the per-hit point, set to SMOOTH: plays per hit. VEL source.
    cols[0] = {};
    cols[1] = {LSRC_VEL, 0, 0, LM_SMOOTH, 1000};
    h.hit(0, 127, 0);
    h.block(0, cols, &d, &r, v);
    ok(near(v[1], 1.0f) && near(v[0], 0.0f), "VEL reads the latest hit; a column turned off goes to 0");
    h.hit(0, 1, 0);   // velocity moves only with a hit, so this is the hit
    h.block(0, cols, &d, &r, v);
    ok(near(v[1], 1.0f / 127.0f), "a later hit's velocity");

    // column 2: smooth only, world zero bar position, glides
    cols[1] = {};
    cols[2] = {LSRC_ZERO, 0, 0, LM_PER_BAR, 1000};   // PER BAR on a smooth-only point: smooth
    r = reads(0, 0, false);
    h.block(0, cols, &d, &r, v);
    ok(near(v[2], 0.0f), "first value");
    r = reads(0, 65535, false);
    h.block(0, cols, &d, &r, v);
    ok(v[2] > 0.1f && v[2] < 0.2f, "SMOOTH glides toward a jump");
    for (int i = 0; i < 200; ++i) h.block(0, cols, &d, &r, v);
    ok(v[2] > 0.999f, "and arrives");

    // column 0 PER BAR: holds until a bar line
    cols[2] = {};
    cols[0] = {LSRC_ZERO, 0, 2, LM_PER_BAR, 1000};   // Energy
    r = reads(0, 0, false);
    r.zero[2] = 32768;
    h.block(0, cols, &d, &r, v);
    const float first = v[0];
    r.zero[2] = 65535;
    h.hit(0, 90, 0);
    h.block(0, cols, &d, &r, v);
    ok(near(v[0], first), "PER BAR ignores hits");
    r.bar = true;
    h.block(0, cols, &d, &r, v);
    ok(near(v[0], 1.0f), "PER BAR takes the source on the bar line");

    // a point the engine lacks, and a silent lane
    cols[0] = {};
    cols[3] = {LSRC_VEL, 0, 0, LM_PER_HIT, 1000};
    h.block(0, cols, &d, &r, v);
    ok(near(v[3], 0.0f) && !audio::ListenHost::anyLive(cols, &d), "a point the engine lacks gives 0");
    cols[3] = {};
    cols[0] = {LSRC_VEL, 0, 0, LM_PER_HIT, 1000};
    h.block(0, cols, nullptr, &r, v);
    ok(near(v[0], 0.0f) && h.quiet(0), "a silent lane: 0, and quiet");
    ok(h.quiet(1), "lanes are separate");

    // FROM list round trip
    for (int f = 0; f < kListenFroms; ++f) {
        Listen c{};
        c.depth = 300;
        c.mode = LM_PER_BAR;
        setListenFrom(c, f);
        ok(listenFrom(c) == f && c.depth == 300 && c.mode == LM_PER_BAR, "FROM entry round trips, DEPTH and mode kept");
    }
    Listen c{};
    setListenFrom(c, kListenWorldFrom + cap::kReadings + 1);
    ok(c.source == LSRC_WORLD && c.slot == 1 && c.index == 1, "slot B's second reading");
    setListenFrom(c, 999);
    ok(c.source == LSRC_VALUE, "past the end clamps to the last entry");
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

// Four bars of the demo set; `col` goes in LISTEN column `point` of its kick lane (DRUM: PITCH is 0, DECAY 1), its sound changed to engine `e`
// at its defaults if not DRUM (the kick plays every beat; MODAL: DECAY is 0).
// `own`: the column goes on the demo's own first lane on `e` instead, as it is.
std::vector<float> play(const Listen& col, core::UnitId e = core::unit::Drum, int point = 0, bool own = false) {
    static Project pj;
    makeDemo(pj);
    const int lane = laneOf(pj, own ? e : core::unit::Drum);
    if (lane >= 0 && !own && e != core::unit::Drum) {
        const engines::EngineDesc* d = engines::find(e);
        pj.sounds[lane].engine = e;
        for (int i = 0; d && i < d->nParams; ++i) pj.sounds[lane].params[i] = d->params[i].def;
    }
    ok(lane >= 0, "the demo set has the engine");
    if (lane >= 0) pj.sounds[lane].listens[point] = col;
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

void instrument() {
    const std::vector<float> plain = play(Listen{});
    const Listen bar{LSRC_ZERO, 0, 0, LM_SMOOTH, 1000};
    const std::vector<float> a = play(bar), b = play(bar);
    ok(a != plain, "a DRUM lane's PITCH listening to the bar position is heard");
    ok(a == b, "and replays the same samples");
    const Listen none{LSRC_ZERO, 0, 0, LM_SMOOTH, 0};
    ok(play(none) == plain, "a column with DEPTH 0 changes nothing");
    const Listen hit{LSRC_VEL, 0, 0, LM_PER_HIT, -1000};
    ok(play(hit, core::unit::Drum, 1) != plain, "DRUM DECAY per hit from velocity is heard");
    const Listen value{LSRC_VALUE, 0, 0, LM_PER_HIT, 1000};   // the demo's METAL hat is played by Fireflies too: its hits carry a value
    ok(play(value, core::unit::Metal, 0, true) != play(Listen{}, core::unit::Metal, 0, true), "METAL DECAY from a world hit's value is heard");
    const Listen smoothOnHit{LSRC_VEL, 0, 0, LM_SMOOTH, 800};
    ok(play(smoothOnHit, core::unit::Modal, 0) != play(Listen{}, core::unit::Modal, 0), "MODAL DECAY (per hit only) set to SMOOTH still plays, per hit");
}

}  // namespace

int main() {
    unitHalf();
    instrument();
    printf("listens: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
