// How many tiles a view sends to the panel per frame while playing, against docs/LEDGER.md ("Screens"), counted by the
// board's own presenter. Budgets ratchet down only: raising one takes a reason in the pull request. `--print` gives the
// table alone.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <map>
#include <regex>

#include "../board/FakeLcdBus.h"
#include "../play/LivePlace.h"
#include "ScreenStates.h"
#include "app/Sequencer.h"
#include "audio/Strip.h"
#include "board/Lcd.h"
#include "fx/lane/Shortwave.h"
#include "fx/lane/VoiceTune.h"

namespace {

constexpr int kFps = 30, kRate = 48000, kBars = 2;

struct NullSink : app::NoteSink {
    int32_t noteOn(const app::NoteStart&, int) override { return 0; }
    void noteOff(int, int32_t, int) override {}
};

// Somebody drums with their mouth into the line input, a sound every eighth
struct Heard {
    audio::Strip strip;
    std::vector<int16_t> own = std::vector<int16_t>(audio::Strip::kOwn), ring = std::vector<int16_t>(20 * kRate);
    Mouth mouth{kRate};
    double at = 0;
    bool tunes = false;   // or turns a string's peg: 90 cents a bar, a note further every bar
    void open(Rig& r) {
        views::setBackdrops(&shelf());
        strip.init(own.data(), kRate);
        strip.lend(ring.data(), (uint32_t)ring.size());
        r.sv.heard = &strip;
        mouth = Mouth{kRate}, at = 0, tunes = false;
    }
    void picture(Rig& r) {
        constexpr int kBlock = 32;
        const double eighth = kRate * 30.0 / r.pj->bpm, bar = 8 * eighth;
        for (int n = 0; n < kRate / kFps; n += kBlock, at += kBlock) {
            if (tunes)
                mouth.bows = true, mouth.hz = 110 * exp2(floor(at / bar) / 12 + (fmod(at / bar, 1) - 0.5) * 0.075);
            else if (fmod(at, eighth) < kBlock) mouth.what = "BtKtbtKB"[(int)(at / eighth) % 8], mouth.t = 0;
            float x[kBlock];
            for (float& v : x) v = mouth.next();
            BarNow now;
            now.playing = true, now.at = fmod(at, bar) < kBlock ? 0 : -1, now.bar = (int)(at / bar);
            strip.block(x, kBlock, now, 0);
        }
    }
};
Heard& heard() {
    static Heard h;
    return h;
}

struct View {
    const char* name;
    std::function<void(Rig&)> open;   // its frames are exempt
    std::function<void(Rig&, int)> each;   // null: the playhead alone
};

// Every lane struck twice a second, ringing a quarter of a second
void loudThenQuiet(Rig& r, int f) {
    for (float& l : r.sv.laneNow) l = expf(-(float)(f % 15) * 33.0f / 90.0f);
}
// as loud as the limiter lets a mix be
void mixThenQuiet(Rig& r, int f) {
    loudThenQuiet(r, f);
    for (float& l : r.sv.laneNow) l *= 0.2f;
}

const std::vector<View>& budgetViews() {
#if BUDGET_HOUSE   // STEP as a house, by itself (screen_budget_house_test)
    // until the room has opened: HOUSE lanes counts that
    static const auto lane = [](Rig& r, int l) {
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        r.key(Key::Sub);
        r.sv.now += 300;
        r.ui->tick();
    };
    static const auto full = [](Rig& r) {   // 64 steps, chords among them, over nine lanes that play every step
        makeDemo(*r.pj);
        for (int l = 0; l < kLanes; ++l) {
            setSource(r.lane(l), SRC_STEPS);
            r.lane(l).len = l == 3 ? 64 : 16;
            for (int i = 0; i < r.lane(l).len; ++i) {
                StepCore& s = r.st(l, i);
                setStepOn(s, true);
                s.vel = 110;
                if (l == 3) r.setNotch(l, i, i * 5 % 13);
            }
        }
        for (int i = 0; i < 64; i += 8) r.chord(3, i, 2);
    };
    static const std::vector<View> v = {
        {"HOUSE new song", [](Rig& r) { r.stepNext(); }, nullptr},
        {"HOUSE demo",
         [](Rig& r) {
             makeDemo(*r.pj);
             lane(r, 0);
         },
         nullptr},
        {"HOUSE full",
         [](Rig& r) {
             full(r);
             lane(r, 3);
         },
         nullptr},
        {"HOUSE stairs",
         [](Rig& r) {
             full(r);
             r.lane(3).arp = {1, 3, 3, 80};
             r.pj->sounds[3].colour[engines::colour::SLIDE] = 90;
             lane(r, 3);
         },
         nullptr},
        // the other lanes' windows move on each time it begins again
        {"HOUSE short",
         [](Rig& r) {
             full(r);
             r.lane(3).len = 11;
             lane(r, 3);
         },
         nullptr},
        // a loop that plays its slices by itself
        {"HOUSE slices",
         [](Rig& r) {
             full(r);
             r.page(8, lanePageIndex(PG_SLC))[SLC_MODE] = SLICE_SYNC;
             lane(r, 8);
             for (int i = 0; i < 300; ++i) {
                 r.sv.now += 11;
                 r.ui->tick();
             }
         },
         nullptr},
        {"HOUSE notes",
         [](Rig& r) {
             full(r);
             lane(r, 3);
             r.key(Key::Osc2);
         },
         nullptr},
        {"HOUSE phrase",
         [](Rig& r) {
             phraseLane(r, 49);
             r.key(Key::Sub);
         },
         nullptr},
        {"HOUSE lanes",
         [](Rig& r) {
             makeDemo(*r.pj);
             lane(r, 0);
         },
         [](Rig& r, int f) {
             if (f % 15 == 14) r.key(Key::Down);
         }},
    };
    return v;
#else
    static const std::vector<View> v = {
        {"PLAY playhead", [](Rig&) {}, nullptr},
        {"HOME ALL FILTER", [](Rig& r) { makeDemo(*r.pj); }, [](Rig& r, int f) { r.ui->turn(1, f / 40 % 2 ? 1 : -1); }},
        {"HOME DELAY", [](Rig& r) { makeDemo(*r.pj); }, [](Rig& r, int f) { r.ui->turn(4, f / 40 % 2 ? -1 : 1); }},
        {"HOME lanes", [](Rig& r) { makeDemo(*r.pj); },
         [](Rig& r, int f) {   // the sine held, and four lanes tapped
             if (f % (int)(4 * 60.0 / r.pj->bpm * kFps) != 10) return;
             r.ui->keyDown(Key::Osc1);
             for (int l : {3, 4, 5, 8}) {
                 r.ui->layerDown(l);
                 r.ui->layerUp(l);
             }
             r.ui->keyUp(Key::Osc1);
             r.key(Key::Lane);
         }},
        {"WORLD list",
         [](Rig& r) {
             makeDemo(*r.pj);
             r.ui->layerDown(2);
             r.ui->layerUp(2);
             r.key(Key::Osc1);
             r.key(Key::Spare);
         },
         [](Rig& r, int f) {
             if (f % 4 == 0) r.ui->turn(0, f / 80 % 2 ? -1 : 1);
         }},
        {"PLAY worlds",
         [](Rig& r) {
             makeDemo(*r.pj);
             for (int i = 0; i < kSounds; ++i) r.pj->sounds[i].mute = 0;
         },
         nullptr},
        // Lanes are asked back once a bar: sooner, the second press takes the first one back before it lands.
        {"PLAY TEMP", [](Rig& r) { makeDemo(*r.pj); },
         [](Rig& r, int f) {
             if (f == 10) r.ui->keyDown(Key::StepK);
             if (f == 60) r.ui->keyUp(Key::StepK);
         }},
        {"NEXT lanes", [](Rig& r) { makeDemo(*r.pj); },
         [](Rig& r, int f) {
             if (f % (int)(4 * 60.0 / r.pj->bpm * kFps) == 10) r.muteKeys({1, 3, 6});
         }},
        {"NEXT ground", [](Rig& r) { makeDemo(*r.pj); },
         [](Rig& r, int f) {
             if (f == 10) r.key(Key::Right);
         }},
        {"FILTER turn", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 400}, {px::RESO, 600}}); },
         [](Rig& r, int f) { r.ui->turn(0, (f / 8) % 2 ? -1 : 1); }},
        // the pictures move with each note
        {"PRISM osc",
         [](Rig& r) {
             r.prism(Key::Flt1, 0, {{px::O2_LEVEL, 500}, {px::SUB, 400}, {px::DECAY, 400}, {px::SUSTAIN, 0}});
         },
         nullptr},
        {"PRISM osc 2",
         [](Rig& r) {
             r.prism(Key::Flt1, 1, {{px::O2_LEVEL, 500}, {px::SUB, 400}, {px::DECAY, 400}, {px::SUSTAIN, 0}});
         },
         nullptr},
        {"PRISM voice",
         [](Rig& r) {
             r.prism(Key::Flt1, 2, {{px::MODEL, px::kSupersaw}, {px::STACK, 4}, {px::DECAY, 400}, {px::SUSTAIN, 0}});
         },
         nullptr},
        {"PRISM filter", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 400}, {px::RESO, 600}, {px::FENV, 500}}); },
         nullptr},
        {"PRISM amp", [](Rig& r) { r.prism(Key::Flt2, 1, {{px::DECAY, 400}, {px::SUSTAIN, 0}}); }, nullptr},
        {"PRISM filter 2",
         [](Rig& r) {
             r.prism(Key::Flt2, 2,
                     {{px::CUTOFF, 400}, {px::RESO, 600}, {px::FENV, 500}, {px::F2_TYPE, 2}, {px::F2_RESO, 600}});
         },
         nullptr},
        {"PRISM grit",
         [](Rig& r) { r.prism(Key::Grit, 1, {{px::BITS, 4}, {px::RATE, 60}, {px::DECAY, 400}, {px::SUSTAIN, 0}}); },
         nullptr},
        {"DRUM excite", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt1, 0); }, nullptr},
        {"DRUM body", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt2, 0); }, nullptr},
        {"MODAL body", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt2, 0); }, nullptr},
        {"FM excite", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt1, 0); }, nullptr},
        {"METAL body", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt2, 0); }, nullptr},
        {"GRAIN cloud", [](Rig& r) { r.engine(core::unit::Grain, Key::Flt1, 0); }, nullptr},
        {"BOW hand", [](Rig& r) { r.engine(core::unit::Bow, Key::Flt1, 0); }, nullptr},
        {"BOW bright", [](Rig& r) { r.engine(core::unit::Bow, Key::Flt2, 0); },
         [](Rig& r, int f) {
             if (f % 8 == 0) r.ui->turn(1, f / 40 % 2 ? 1 : -1);
         }},
        {"STRING body", [](Rig& r) { r.engine(core::unit::String, Key::Flt2, 0); }, nullptr},
        {"SAMPLER sample",
         [](Rig& r) {
             r.ui->layerDown(8);
             r.ui->layerUp(8);
             r.soundPage(PG_SMP);
         },
         nullptr},
        {"SAMPLER filter",
         [](Rig& r) {
             r.ui->layerDown(8);
             r.ui->layerUp(8);
             r.soundPage(PG_SFLT);
             r.page(8, lanePageIndex(PG_SFLT))[1] = 70;
             r.page(8, lanePageIndex(PG_SFLT))[4] = 90;
         },
         nullptr},
        {"SAMPLER loop",
         [](Rig& r) {
             r.ui->layerDown(8);
             r.ui->layerUp(8);
             r.page(8, lanePageIndex(PG_SMP))[3] = 2;
             r.page(8, lanePageIndex(PG_LOOP))[LP_XFADE] = 30;
             r.soundPage(PG_LOOP);
         },
         nullptr},
        // it cuts when the hand has rested
        {"SAMPLER slice",
         [](Rig& r) {
             r.ui->layerDown(8);
             r.ui->layerUp(8);
             int16_t* s = r.page(8, lanePageIndex(PG_SLC));
             s[SLC_MODE] = SLICE_STEP;
             s[SLC_GRID] = 2;
             s[SLC_RANDOM] = 60;
             r.soundPage(PG_SLC);
             for (int i = 0; i < 300; ++i) {
                 r.sv.now += 11;
                 r.ui->tick();
             }
         },
         [](Rig& r, int f) { r.tp.hitSlice[8] = (uint8_t)(f / 15 % 8); }},
        {"DRUM more", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt1, 1); }, nullptr},
        {"SONG roll",
         [](Rig& r) {
             makeDemo(*r.pj);
             for (int i = 0; i < 4; ++i) app::rowSlotInsert(*r.pj, i, i);
             r.shiftKey(Key::Lane);
         },
         nullptr},
        {"SOUNDS trial",
         [](Rig& r) {
             r.key(Key::PartK);
             r.ui->turn(6, 1);
             r.sv.now += 400;
             r.ui->tick();
         },
         nullptr},
        {"SOUNDS turn", [](Rig& r) { r.key(Key::PartK); },
         [](Rig& r, int f) {
             if (f % 8 == 0) r.ui->turn(f / 40 % 2 ? 7 : 6, f / 80 % 2 ? -1 : 1);
         }},
        // the numbers are the test's, not the engine's
        {"MOD movers",
         [](Rig& r) {
             fourMovers(r);
             for (Mover& m : r.pj->sounds[0].movers) m.depth = 1000;
             r.key(Key::Amp);
         },
         // a cycle in two seconds
         [](Rig& r, int f) {
             for (int i = 0; i < cap::kMovers; ++i) r.sv.moverNows[i].out = sinf((float)(f + i * 7) * 0.105f);
         }},
        {"MOD one mover",
         [](Rig& r) {
             fourMovers(r);
             r.pj->sounds[0].movers[0].depth = 1000;
             r.key(Key::Amp);
             r.key(Key::Right);
         },
         [](Rig& r, int f) { r.sv.moverNows[0].out = sinf((float)f * 0.21f); }},
        {"MOD mix movers",
         [](Rig& r) {
             mixMovers(r);
             for (Mover& m : r.pj->mixMovers) m.depth = 1000;
             r.shiftKey(Key::Amp);
         },
         [](Rig& r, int f) {
             for (int i = 0; i < cap::kMovers; ++i) r.sv.moverNows[i].out = sinf((float)(f + i * 7) * 0.105f);
         }},
        {"MIX pump",
         [](Rig& r) {
             for (int i = 1; i < kSounds; ++i) r.sound(i).colour[engines::colour::DUCK] = 600;
             r.key(Key::Mixer);
         },
         nullptr},
        {"COLOUR hits",
         [](Rig& r) {
             namespace col = engines::colour;
             int16_t* c = r.sound(0).colour;
             c[col::FILTER] = -550;
             c[col::RESO] = 450;
             c[col::ENV] = 500;
             c[col::DRIVE] = 600;
             c[col::DELAY] = 400;
             c[col::REVERB] = 700;
             r.key(Key::Grit);
         },
         nullptr},
        {"MIX theatre",
         [](Rig& r) {
             r.pj->sounds[0].colour[engines::colour::DELAY] = 500;
             r.pj->sounds[0].colour[engines::colour::REVERB] = 500;
             r.key(Key::Mixer);
         },
         loudThenQuiet},
        {"MIX scope",
         [](Rig& r) {
             r.pj->sounds[0].colour[engines::colour::DELAY] = 500;
             r.pj->sounds[0].colour[engines::colour::REVERB] = 500;
             r.mixPage(MixPages::Scope);
         },
         loudThenQuiet},
        {"MIX filter",
         [](Rig& r) {
             r.mixPage(MixPages::Filter);
             r.ui->turn(0, -40);
         },
         [](Rig& r, int f) {
             if (f % 8 == 0) r.ui->turn(0, f / 40 % 2 ? 1 : -1);
         }},
        {"MIX eq", [](Rig& r) { r.mixPage(MixPages::Eq); },
         [](Rig& r, int f) {
             mixThenQuiet(r, f);
             if (f % 8 == 0) r.ui->turn(f / 80 % 3, f / 40 % 2 ? 1 : -1);
         }},
        {"MIX comp",
         [](Rig& r) {
             r.mixPage(MixPages::Comp);
             r.ui->turn(7, 100);
             r.ui->turn(0, -40);
         },
         loudThenQuiet},
        {"MIX pump page",
         [](Rig& r) {
             for (int i = 1; i < kSounds; ++i) r.sound(i).colour[engines::colour::DUCK] = 600;
             r.ui->layerDown(3);
             r.ui->layerUp(3);
             r.mixPage(MixPages::Pump);
         },
         loudThenQuiet},
        {"MIX delay",
         [](Rig& r) {
             r.mixPage(MixPages::SendA);
             r.ui->turn(1, 60);
         },
         nullptr},
        {"MIX reverb", [](Rig& r) { r.mixPage(MixPages::SendB); }, nullptr},
        {"FX delay",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneDelay);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX room",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneRoom);
             r.pj->sounds[0].slots.rec[0].v[fx::lane::WET] = 1000;
             r.key(Key::ModK);
         },
         nullptr},
        {"FX chorus",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneChorus);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX crush",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneCrush);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX amp",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneAmp);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX phaser",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LanePhaser);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) { r.sv.sweepNow = 0.5f + 0.5f * sinf((float)f * 0.0823f); }},
        {"FX stutter",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneStutter);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX resonator",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneResonator);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) { r.sv.levelNow = 0.3f * expf(-(float)(f % 15) * 33.0f / 150.0f); }},
        {"FX bad line",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneBadLine);
             r.key(Key::ModK);
         },
         nullptr},
        // over the dearest page
        {"FX bad line, TEMP",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneBadLine);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) {
             if (f == 10) r.ui->keyDown(Key::StepK);
             if (f == 60) r.ui->keyUp(Key::StepK);
         }},
        {"FX ice",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneIce);
             r.key(Key::ModK);
         },
         nullptr},
        {"FX lamp",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneLamp);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) { r.sv.sweepNow = fmodf((float)f * 33.0f / 1000.0f * 1.2f, 1.0f); }},
        {"FX crease",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneCrease);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) { r.sv.levelNow = 0.45f * expf(-(float)(f % 15) * 33.0f / 260.0f); }},
        // the vowel goes on with each hit
        {"FX singer",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneSinger);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) {
             const float loud = 0.4f * expf(-(float)(f % 15) * 33.0f / 260.0f);
             r.sv.levelsNow = {loud,        loud,          loud, loud, fmodf((float)(f / 15) * 0.16f, 1.0f),
                               0.5f * loud, 60.0f / 128.0f};
         }},
        // a word a step, one valve after another
        {"FX shortwave",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneShortwave);
             r.key(Key::ModK);
         },
         [](Rig& r, int f) {
             const float loud = 0.8f * expf(-(float)(f % 15) * 33.0f / 260.0f);
             for (int k = 0; k < fx::lane::kVoiceBands; ++k)
                 r.sv.levelsNow[(size_t)k] = (k + f / 15) % 3 ? loud : 0.2f * loud;
             r.sv.levelsNow[(size_t)fx::lane::kVoiceNotes] = 60.0f / 128.0f;
         }},
        // sung in short words, one voice on each side; the hill goes up a fifth every other bar and back
        {"FX voice tune",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneVoiceTune);
             r.pj->sounds[0].slots.rec[0].v[5] = 3;   // HARMONY
             r.key(Key::ModK);
         },
         [](Rig& r, int f) {
             constexpr float kNote = 1.0f / 128.0f;
             static constexpr float kWords[] = {60, 64, 62, 67, 65};
             const float to = kWords[f / 12 % 5] + (f / 60 % 4 > 1 ? 7.0f : 0.0f);
             if (f % 12 > 9) {
                 r.sv.levelsNow = {};
                 return;
             }
             const float sung = to + 0.7f * expf(-(float)(f % 12) * 0.5f) - 0.3f;
             r.sv.levelsNow = {};
             const std::pair<int, float> now[] = {{fx::lane::kTuneHeard, sung * kNote},
                                                  {fx::lane::kTuneLead, to * kNote},
                                                  {fx::lane::kTuneOther, (to + 4.0f) * kNote},
                                                  {fx::lane::kTuneOther2, (to - 3.0f) * kNote},
                                                  {fx::lane::kTuneTo, to * kNote},
                                                  {fx::lane::kTuneLoud, 0.2f},
                                                  {fx::lane::kTuneMay, 0xab5 / 4096.0f}};
             for (const auto& n : now) r.sv.levelsNow[(size_t)n.first] = n.second;
         }},
        {"FX comb",
         [](Rig& r) {
             r.holds(0, 0, core::unit::LaneChorus);
             r.pj->sounds[0].slots.rec[0].v[fx::lane::MODEL] = 2;
             r.key(Key::ModK);
         },
         nullptr},
        {"FX empty", [](Rig& r) { r.key(Key::ModK); }, loudThenQuiet},
        // a bar line moves the panel, the pad and the keys at once
        {"HARMONY keys",
         [](Rig& r) {
             Progression& pg = r.pj->grounds[0].prog;
             pg.length = 8;
             pg.rate = 1;
             pg.stack = 2;
             for (int i = 0; i < 8; ++i) pg.slots[i].degree = (uint8_t)(i * 3 % 7);
             r.key(Key::Info);
             r.ui->tick();
         },
         nullptr},
        // Fireflies is in slot A, Sandpile in B
        {"WORLD fireflies",
         [](Rig& r) {
             makeDemo(*r.pj);
             r.ui->layerDown(3);
             r.ui->layerUp(3);
             r.key(Key::Osc1);
         },
         nullptr},
        {"WORLD sandpile",
         [](Rig& r) {
             makeDemo(*r.pj);
             r.ui->layerDown(4);
             r.ui->layerUp(4);
             r.key(Key::Osc1);
         },
         nullptr},
        // each from the Starter that plays it, with the lane on its first channel selected
        {"WORLD aftershock", [](Rig& r) { r.starter("S02", 3, 0); }, nullptr},
        {"WORLD ringing", [](Rig& r) { r.starter("S03", 2, 0); }, nullptr},
        {"WORLD loom", [](Rig& r) { r.starter("S05", 3, 0); }, nullptr},
        {"WORLD constellation",
         [](Rig& r) {
             r.starter("S06", 3, 0);
             r.ui->tick();
         },
         nullptr},
        {"WORLD tombola", [](Rig& r) { r.starter("S07", 3, 0); }, nullptr},
        {"WORLD traffic", [](Rig& r) { r.starter("S08", 1, 0); }, nullptr},
        {"WORLD owls", [](Rig& r) { r.starter("S28", 6, 0); }, nullptr},
        {"WORLD switchyard", [](Rig& r) { r.starter("S33", 0, 0); }, nullptr},
        {"WORLD pawnshop", [](Rig& r) { pawnshopAt(r); }, [](Rig& r, int) { shopHears(r, *r.sv.seq, 4); }},
        {"WORLD owls wait", [](Rig& r) { r.starter("S28", 6, 0); },
         [](Rig& r, int f) {
             if (f % 15 == 0) r.ui->turn(1, f / 15 % 6 < 3 ? 1 : -1);
         }},
        // last: their room takes another's place on the host's shelf
        {"LIVE excite",
         [](Rig& r) {
             heard().open(r);
             makeSound(r.sound(0), core::unit::Live, engines::paramsOf);
             for (int i = 0; i < 16; i += 4) setStepOn(r.st(0, i), true), r.st(0, i).vel = 110;
             r.key(Key::Flt1);
         },
         [](Rig& r, int f) {
             heard().picture(r);
             r.sv.active[0] = f % 20 < 9;
         }},
        {"LIVE tunes",
         [](Rig& r) {
             heard().open(r);
             heard().tunes = true;
             makeSound(r.sound(0), core::unit::Live, engines::paramsOf);
             r.key(Key::Flt1);
         },
         [](Rig& r, int) { heard().picture(r); }},
        {"REC line",
         [](Rig& r) {
             heard().open(r);
             r.sv.recOn = true;
             r.shiftKey(Key::Rec);
             r.sv.now += 100;
             r.ui->tick();
         },
         [](Rig& r, int) { heard().picture(r); }},
    };
    return v;
#endif
}

struct Result {
    int maxTiles = 0, maxRastered = 0, maxWindows = 0;
    double meanTiles = 0;
};

size_t gMostUsed = 0;   // SIZE_MAX: one overflowed even the test's arena

// A changed tile costs the pixels sent plus the window's set-up (9 commands and 8 data words, about the bus stores of
// 24 pixels).
constexpr int kWindowPx = 24;
int busTiles(const board::Lcd& lcd) {
    const int tile = board::Lcd::kTileW * board::Lcd::kStripRows + kWindowPx;
    return (int)((lcd.pixelsSent + (uint32_t)kWindowPx * lcd.tilesSent + (uint32_t)tile - 1) / (uint32_t)tile);
}

// {bus cost in tiles, tiles rastered}; windows: the changed tiles
std::pair<int, int> frame(Rig& r, board::Lcd& lcd, int* windows = nullptr) {
    static uint8_t arena[192 * 1024];
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    gMostUsed = cv.overflowed() ? (size_t)-1 : cv.used() > gMostUsed ? cv.used() : gMostUsed;
    lcd.present(cv);
    gLcdBus.writes.clear();
    if (windows) *windows = (int)lcd.tilesSent;
    return {busTiles(lcd), (int)lcd.tilesRastered};
}

Result measure(const View& v) {
    Rig r;
    NullSink sink;
    app::Sequencer seq(*r.pj, r.tp, sink);
    seq.setSampleRate(kRate);
    r.sv.seq = &seq;
    seq.setHitRing(&r.ring);
    r.sv.ring = &r.ring;
    board::Lcd lcd;
    lcd.init();
    v.open(r);
    const auto uncovering = [&] {
        app::UiFrameState f;
        r.ui->frame(f);
        return f.uncoverWay != 0;
    };
    // a page uncovers a sixth a picture (Ui::uncovered): exempt
    while (uncovering()) {
        frame(r, lcd);
        r.sv.now += 1000 / kFps;
        r.ui->tick();
    }
    r.key(Key::Play);
    for (int& voices : r.sv.active) voices = 1;   // every lane sounds, so what moves with a sound does
    // read after open, which may bring its own tempo
    const int frames = (int)(kBars * 16 * 60.0 / r.pj->bpm / 4.0 * kFps);
    Result res;
    long sum = 0;
    frame(r, lcd);   // exempt
    for (int f = 0; f < frames; ++f) {
        seq.process(kRate / kFps, r.sv.now);
        r.sv.now += 1000 / kFps;
        if (v.each) v.each(r, f);
        r.ui->tick();
        int windows = 0;
        const auto [tiles, rastered] = frame(r, lcd, &windows);
        res.maxTiles = std::max(res.maxTiles, tiles);
        res.maxWindows = std::max(res.maxWindows, windows);
        res.maxRastered = std::max(res.maxRastered, rastered);
        sum += tiles;
    }
    res.meanTiles = frames ? (double)sum / frames : 0;
    return res;
}

// "| <view> | <budget> | ..." rows under "## Screens"
std::map<std::string, int> budgets() {
    std::map<std::string, int> b;
    std::ifstream in(DBOY_LEDGER);
    std::string line;
    bool on = false;
    const std::regex row(R"(^\|\s*([^|]+?)\s*\|\s*(\d+)\s*\|)");
    while (std::getline(in, line)) {
        if (line.rfind("## ", 0) == 0) on = line == "## Screens";
        std::smatch m;
        if (on && std::regex_search(line, m, row)) b[m[1]] = atoi(m[2].str().c_str());
    }
    return b;
}

}   // namespace

int main(int argc, char** argv) {
    const bool print = argc > 1 && !strcmp(argv[1], "--print");
    shippedPresets();
    const auto b = budgets();
    int fails = 0;
    printf("%-20s %6s %6s %8s %7s %6s\n", "view", "tiles", "mean", "rastered", "changed", "budget");
    for (const View& v : budgetViews()) {
        const Result r = measure(v);
        const auto it = b.find(v.name);
        const int budget = it == b.end() ? -1 : it->second;
        printf("%-20s %6d %6.1f %8d %7d %6d\n", v.name, r.maxTiles, r.meanTiles, r.maxRastered, r.maxWindows, budget);
        if (print) continue;
        if (budget < 0) {
            printf("FAIL %s: no budget row in docs/LEDGER.md (## Screens)\n", v.name);
            ++fails;
        } else if (r.maxTiles > budget) {
            printf("FAIL %s: %d tiles in a frame, budget %d\n", v.name, r.maxTiles, budget);
            ++fails;
        } else if (r.maxTiles < budget)
            printf("  %s is under its budget: lower it to %d in docs/LEDGER.md (budgets ratchet down)\n", v.name,
                   r.maxTiles);
    }
    printf("largest display list while playing: %zu B of the %zu B frame arena (gfx::kFrameArenaBytes)\n", gMostUsed,
           gfx::kFrameArenaBytes);
    if (gMostUsed > gfx::kFrameArenaBytes) {
        printf("FAIL a frame's display list does not fit the board's frame arena\n");
        ++fails;
    }
    if (!print)
        printf(fails ? "screen budget: %d view(s) over\n" : "screen budget: every view within its budget\n", fails);
    return fails ? 1 : 0;
}
