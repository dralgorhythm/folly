// What a block of a song costs on the board, for tools/board_cost.py: the stress song, the same as a full mix (every
// shared effect), the demo song and every Starter, every lane sounding.
//   board FIRST LAST BLOCKS [LANES UNIT UNIT UNIT [LOAD [KNOBS [FILL]]]]    plays rows FIRST..LAST-1
// For each row it writes "song <name> <part cycles, the mean of a block>...", "blocks <cycles / 16, a block each>",
// "control <the mean rung, in tenths> <the deepest> <the cost of the lanes' own effects that ran, in thousandths of a
// voice, the mean of a block>" and "lane <each lane's part cycles, the mean of a block>". LANES lanes hold the three
// effects (core/Id.h; 0: none). LOAD: the load control is 0 off, 1 fed as main.cpp feeds it, 2 as with
// DBOY_AUDIO_AHEAD. KNOBS 1: allKnobs(), 2: liveLanes(), 3: both. FILL: the block in which the FILL key goes down, for
// 13 s, as in a card's SONGS part (board/SessionParts.cpp, fillHalf); 0: never.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>
#include <new>

#include "../app/HostServices.h"
#include "../app/KitSpec.h"
#include "../engines/EngineDump.h"
#include "app/Landings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Slicer.h"
#include "app/Spelling.h"
#include "app/Starters.h"
#include "audio/Hearing.h"
#include "audio/Instrument.h"
#include "engines/Live.h"
#include "worlds/Registry.h"
#include "BoardClock.h"

namespace {
#define IN_SDRAM __attribute__((section(".sdram")))
// kWarm: blocks before the means start; kPlay: before PLAY, where the load control is on; kFillHeld: 13 s
constexpr int kBlock = I2S_BLOCK_SIZE, kWarm = 600, kMost = 60000, kPlay = 300, kFillHeld = 17915;
enum Row { STRESS, FULL_MIX, DEMO_SONG, STARTERS, kRows = STARTERS + cap::kStarters };

// where main.cpp has it: the instrument in RAM_D1, the project and the samples in SDRAM
app::SampleLib lib IN_SDRAM;
app::Project pj IN_SDRAM;
int16_t store[app::kFactoryFrames] IN_SDRAM;
uint16_t took[kMost] IN_SDRAM;
uint32_t laneLines[cap::kLaneFxRunning * (cap::kFxLineBytes / sizeof(uint32_t))] IN_SDRAM;
int withSlots;   // lanes that hold `put`, over their own effects
core::UnitId put[cap::kLaneFx];
int control, knobs, fill;
audio::LineIn lineIn;
audio::Hearing hearing;
int16_t stripOwn[audio::Strip::kOwn] IN_SDRAM, stripRoom[20 * 44100] IN_SDRAM;
uint32_t lineWords[8][2 * kBlock];
float load01;   // of the block before
audio::AheadLoad aheadLoad;
app::Transport tp;
float outL[kBlock], outR[kBlock];
alignas(audio::Instrument) unsigned char room[sizeof(audio::Instrument)];

const char* load(int row) {
    if (row == DEMO_SONG) {
        app::makeDemo(pj);
        app::makeDemoSong(pj);
        return "DEMO SONG";
    }
    if (row >= STARTERS) {
        app::makeFactoryProject(2 + row - STARTERS, pj);   // after DEMO and the empty song
        for (app::Sound& s : pj.sounds) s.mute = 0;
        return pj.name;
    }
    app::makeStressProject(pj);
    if (row == STRESS) return "STRESS";
    pj.fx.comp[0] = 1;
    pj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    pj.fx.amp[0][0] = 2;   // CRUNCH
    pj.fx.amp[0][1] = 50;
    return "FULL MIX";
}

// The knobs no Starter turns, all up.
void allKnobs() {
    namespace col = engines::colour;
    constexpr int kDiffusion = 8;   // ROOM's ninth value (tests/core/ids/lane_fx.ids)
    for (int p = 0; p < app::kSounds; ++p) {
        app::Sound& s = pj.sounds[p];
        s.colour[col::LOW_CUT] = (int16_t)(90 + 10 * p);
        s.colour[col::TILT] = p & 1 ? 30 : -25;
        s.colour[col::WIDTH] = 140;
        for (auto& rec : s.slots.rec)
            if (rec.effect == core::unit::LaneRoom) rec.v[kDiffusion] = 500;
        if (s.engine != core::unit::Sampler) continue;
        s.params[3] = 2;   // SAMPLE's PLAY on LOOP
        int16_t* const loop = audio::sounds::pagesOf(s)[app::lanePageIndex(app::PG_LOOP)];
        loop[app::LP_XFADE] = 30;
        loop[app::LP_IN] = 50;
    }
    constexpr app::MixTarget kTo[] = {app::MIX_FILTER, app::MIX_LOW, app::MIX_MID, app::MIX_HIGH};
    for (int i = 0; i < cap::kMovers; ++i)
        pj.mixMovers[i] =
            app::Mover{(uint8_t)(app::MSRC_WAVE + i), kTo[i], 0, 0, 500, (int16_t)(-70 - 30 * i), 0, 0, 0};
}

// The last two lanes play what comes in, each its open sound and on every other step the last one on top, tuned: LIVE's
// dearest. One holds SHORTWAVE and is PAWNSHOP's, which hears it. What this build lacks is left out.
void liveLanes() {
    namespace live = engines::live;
    if (!engines::find(core::unit::Live)) {
        printf("no LIVE in this build: -DDBOY_LIVE=ON\n");
        exit(1);
    }
    constexpr int kFirst = app::kSounds - 2;
    for (int p = kFirst; p < app::kSounds; ++p) {
        app::setEngine(pj, p, core::unit::Live, engines::paramsOf);
        app::Sound& s = pj.sounds[p];
        s.mute = 0;
        s.params[live::PLAYS] = live::ALWAYS;
        s.params[live::WHEN] = live::BEAT;
        s.params[live::TUNE] = 70;
        for (app::Ground& g : pj.grounds) {
            app::setSource(g.lanes[p], app::SRC_STEPS);
            for (int i = p & 1; i < cap::kStepsPerBar; i += 2) {
                app::StepCore& st = app::stepAt(g, p, i);
                app::setStepOn(st, true);
                st.vel = 110;
                st.gate = app::gateOf(2 * app::kGatePerStep);
                app::setLock(g, app::stepPos(p, i),
                             (uint8_t)app::lockKeyOf({core::unit::Live, live::WHEN}, core::unit::Live), live::HIT1);
            }
        }
    }
    if (const fx::lane::EffectDesc* d = fx::lane::find(core::unit::LaneShortwave)) {
        fx::lane::Settings& s = pj.sounds[kFirst].slots;
        fx::lane::Record& r = s.rec[s.places()[0]];
        r.effect = d->id;
        fx::lane::defaults(*d, r.v);
    }
    if (const worlds::WorldDesc* d = worlds::find(core::unit::Pawnshop))
        for (app::Ground& g : pj.grounds) {
            app::WorldSetup& w = g.worlds[cap::kWorldSlots - 1];
            w.type = d->id;
            w.hear = kFirst;
            for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->knob[k].def;
            app::intoWorld(g.lanes[kFirst], cap::kWorldSlots - 1, 0, app::COMB_BOTH);
        }
    // what comes in: a burst of noise four times a second (hear())
    uint32_t r = 1;
    for (auto& block : lineWords)
        for (uint32_t& w : block) w = (uint32_t)((int32_t)(r = r * 1664525u + 1013904223u) >> 2);
}
void hear(const audio::Instrument& in, int b) {   // as AudioEngine::renderBlock
    static uint32_t silence[2 * kBlock];
    lineIn.block(b % 344 < 90 ? lineWords[b % 8] : silence, kBlock);
    hearing.block(lineIn, nullptr, kBlock, in.barNow(kBlock), 120);
}

void holdFill(bool down) {   // as Ui does with the key
    tp.fill = down;
    app::postLanding(
        tp, core::Landing{core::LandKind::Fill, core::LandGrid::Step, down ? app::FH_FILL : app::FH_NONE, 0, 0});
}

void play(const char* name, const app::SampleLib& lib, bool song, int blocks) {
    tp.~Transport();
    new (&tp) app::Transport();
    for (int p = 0; p < withSlots; ++p) {
        fx::lane::Settings& s = pj.sounds[p].slots;
        for (int i = 0; i < cap::kLaneFx; ++i) {
            s.rec[i].effect = put[i];
            if (!put[i]) continue;
            fx::lane::defaults(*fx::lane::find(put[i]), s.rec[i].v);
            s.rec[i].v[fx::lane::WET] = 500;
        }
    }
    if (knobs & 1) allKnobs();
    const bool live = knobs & 2;
    if (live) liveLanes();
    auto* in = new (room) audio::Instrument;
    in->setLaneLines(laneLines, cap::kLaneFxRunning);
    in->init(44100.0, pj, tp, lib);
    if (live) {
        hearing.init(stripOwn, 44100);
        hearing.strip.lend(stripRoom, sizeof stripRoom / sizeof stripRoom[0]);
        lineIn.want(audio::LineIn::Strip, true);
        hearing.listen(audio::Hearing::Line, audio::Hearing::Both);
        in->setStrip(&hearing.strip, 120);
    }
    in->setAutoDegrade(control);
    in->setLoadSource([] { return load01; });
    aheadLoad = {};
    if (control == 2) in->setAhead([] { return aheadLoad.steady(); });
    uint32_t behind = 0;
    const uint32_t budget = (uint32_t)(520e6f * (float)kBlock / 44100.0f);
    in->setCycleCounter(boardClock);
    tp.songPlaying = song;
    audio::Instrument::SectionCycles was;
    fx::FxSection::Cycles fxWas;
    double rungs = 0, ran = 0;
    int deepest = 0;
    for (int b = 0; b < blocks; ++b) {
        if (b == kWarm) {
            was = in->sectionCycles();
            fxWas = in->effects().cycles();
        }
        // with the load control on, a cold first block would thin the song for seconds
        if (b == (control ? kPlay : 0)) {
            tp.playing = 1;
            tp.playGen = tp.playGen + 1;
        }
        if (fill && b == fill) holdFill(true);
        if (fill && b == fill + kFillHeld) holdFill(false);
        in->watch();
        in->prebuild();
        boardMark();
        const uint32_t from = boardClock();
        in->beginBlock();   // the interrupt's as well
        in->render(outL, outR, kBlock);
        if (live) hear(*in, b);
        const uint32_t cycles = boardClock() - from;
        boardRest();
        behind = (behind > budget ? behind - budget : 0) + cycles;
        aheadLoad.add(cycles, behind, budget);
        load01 = control == 2 ? aheadLoad.block() : (float)cycles / (float)budget;
        if (b >= kWarm) {
            const int rung = in->degradeLevel();
            rungs += rung;
            deepest = rung > deepest ? rung : deepest;
            for (int p = 0; p < app::kSounds; ++p) ran += in->effects().lanes().cost(p);
        }
        took[b] = (uint16_t)(cycles >> 4);   // so a block of up to a million fits
    }
    const auto& now = in->sectionCycles();
    const auto& fx = in->effects().cycles();
    const double n = blocks - kWarm;
    double lanes = 0;
    for (int p = 0; p < app::kSounds; ++p) lanes += now.part[p] - was.part[p];
    printf("song %s|lanes %.0f|sampler %.0f|effects %.0f|reverb %.0f|sequencer %.0f\nblocks", name, lanes / n,
           (now.sampler - was.sampler) / n, (now.fx - was.fx) / n, (fx.eff[1] - fxWas.eff[1]) / n,
           (now.seq - was.seq) / n);
    for (int b = kWarm; b < blocks; ++b) printf(" %x", took[b]);
    printf("\ncontrol %.0f %d %.0f\n", 10 * rungs / n, deepest, 1000 * ran / n);
    printf("lane");
    for (int p = 0; p < app::kSounds; ++p) printf(" %.0f", (now.part[p] - was.part[p]) / n);
    printf("\n");
    in->~Instrument();
}

// `board dump`: the engines as JSON. `board kits FILE BLOCKS`: FILE's lines (tests/app/KitSpec.h) and, after each
// kit's, `starter <card> <name>`: that Starter as a card with this kit starts it, `demo 0 <name>`: the demo song with
// the samples named, `over <card> <name>`: that Starter with the kit chosen over it, or `voice <note> <name>`: lane 1
// alone, struck every two beats and held for all but the last step of them.
void cutSlices(const app::SampleLib& lib) {   // as Ui::cutSlices
    for (const app::Sound& s : pj.sounds) {
        if (s.engine != core::unit::Sampler || s.params[0] < 0 || s.params[0] >= lib.count) continue;
        const int16_t* slc = audio::sounds::pagesOf(s)[app::lanePageIndex(app::PG_SLC)];
        const app::SampleItem& it = lib.items[s.params[0]];
        app::SliceMap* const to =
            slc[app::SLC_MODE] == app::SLICE_OFF || !it.data ? nullptr : app::sliceMapFor(pj, s.params[0]);
        if (!to) continue;
        static app::SliceMap m;
        m = app::SliceMap{};
        m.sample = s.params[0];
        app::detectSlices(it.data, it.length, it.rate, slc[app::SLC_SENS], app::kSliceGrid[slc[app::SLC_GRID]], m);
        *to = m;
    }
}
bool playKits(const char* path, int blocks) {
    auto spec = std::make_unique<kitspec::Spec>();
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string op, name;
        int a = 0;
        in >> op;
        if (const auto did = spec->take(op, in)) {
            if (*did) continue;
            printf("cannot do: %s\n", line.c_str());
            return false;
        }
        in >> a;
        std::getline(in >> std::ws, name);
        app::makeNewProject(pj);
        if (op == "demo") {
            app::makeDemo(pj);
            if (fill)
                for (app::Sound& s : pj.sounds) s.mute = 0;   // the set, every lane on: the card's DEMO part
            else app::makeDemoSong(pj);
        } else if (op == "starter") {
            app::KitBank bank;
            bank.init(&spec->kit, 1);
            bank.add();
            if (!app::dealStarter(pj, (uint16_t)a, 0, true, &bank)) return false;
            if (pj.kit) {
                printf("%s names another card kit\n", name.c_str());
                return false;
            }
            for (app::Sound& s : pj.sounds) s.mute = 0;
        } else if (op == "over") {
            if (!app::dealStarter(pj, (uint16_t)a, 0, true)) return false;
            app::applyKit(pj, spec->kit);
            for (app::Sound& s : pj.sounds) s.mute = 0;
        } else {
            constexpr int kEvery = 8;
            app::applyKit(pj, spec->kit);
            app::Ground& g = pj.grounds[0];
            app::makeGround(g);
            app::LaneHead& h = g.lanes[0];
            app::setSource(h, app::SRC_STEPS);
            h.len = cap::kStepsPerBar;
            h.pitch = (uint8_t)app::Follow::InKey;   // semitones over the root, on the scale's nearest note
            for (int i = 0; i < cap::kStepsPerBar; i += kEvery) {
                app::StepCore& st = app::stepAt(g, 0, i);
                app::setStepNotch(pj, g, 0, i, (int8_t)a);
                app::setStepOn(st, true);
                st.vel = 100;   // a plain hit, as a Starter's x
                st.gate = app::gateOf((kEvery - 1) * app::kGatePerStep);
            }
        }
        cutSlices(spec->lib->lib);
        app::refreshIdle(pj);
        play(name.c_str(), spec->lib->lib, op == "demo" && !fill, blocks);
    }
    return true;
}

const char* kits;
int first, last, blocks;
extern "C" void onStack() {
    if (kits) exit(playKits(kits, blocks) ? 0 : 1);
    app::buildFactorySamples(lib, store, app::kFactoryFrames);
    app::setSampleLib(&lib);
    for (int r = first; r < last && r < kRows; ++r) {
        const char* const name = load(r);
        play(name, lib, r == DEMO_SONG, blocks);
    }
    exit(0);
}
}   // namespace

int main(int argc, char** argv) {
    if (argc == 2 && !strcmp(argv[1], "dump")) return enginedump::dump();
    if (argc > 3 && !strcmp(argv[1], "kits")) kits = argv[2];
    if (argc < 4) {
        printf("%d\n", kRows);
        return 0;
    }   // how many rows there are
    first = atoi(argv[1]);
    last = atoi(argv[2]);
    blocks = atoi(argv[3]);
    if (argc > 4) withSlots = atoi(argv[4]);
    for (int i = 0; i < cap::kLaneFx && argc > 5 + i; ++i) put[i] = (core::UnitId)atoi(argv[5 + i]);
    control = argc > 5 + cap::kLaneFx ? atoi(argv[5 + cap::kLaneFx]) : 0;
    knobs = argc > 6 + cap::kLaneFx ? atoi(argv[6 + cap::kLaneFx]) : 0;
    fill = argc > 7 + cap::kLaneFx ? atoi(argv[7 + cap::kLaneFx]) : 0;
    if (blocks <= kWarm || blocks > kMost) return 1;
    toBoardStack();
}
