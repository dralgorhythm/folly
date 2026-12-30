// FX, a lane's three effects (app/modes/SlotPages.h), from the keys: what lands and when, what is heard, and what UNDO
// takes back.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ScreenStates.h"
#include "audio/Instrument.h"

static int checks = 0, fails = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) {
        ++fails;
        printf("FAIL %s\n", what.c_str());
    }
}

namespace {
constexpr int kBass = 3, kOther = 5;
constexpr int kEffect = 0, kModel = 1, kPreset = 2, kPlace = 3, kWet = cap::kPageKnobs - 1;
using core::unit::LaneAmp;
using core::unit::LaneCrush;
using core::unit::LaneDelay;
using core::unit::LaneRoom;

struct Player {
    Rig r;
    int presses = 0, clicks = 0;
    Player() { tapLane(kBass); }
    void rest(int ms) {
        r.sv.now += ms;
        r.ui->tick();
    }
    void tapLane(int l) {
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        rest(400);
    }
    void press(Key k) {
        r.key(k);
        ++presses;
        rest(400);
    }
    void turn(int knob, int by) {
        r.ui->turn(knob, by);
        clicks += by < 0 ? -by : by;
        rest(20);
    }
    std::string value(int i) {
        Cell c[cap::kPageKnobs];
        r.ui->cells(c);
        return c[i].value.c_str();
    }
    std::string toast() {
        const char* t = r.ui->toast();
        return t ? t : "";
    }
    Cell cell(int i) {
        Cell c[cap::kPageKnobs];
        r.ui->cells(c);
        return c[i];
    }
    void choose(const std::string& name) {
        for (int i = 0; i <= fx::lane::count() && value(kEffect) != "EMPTY"; ++i) turn(kEffect, -1);
        for (int i = 0; i <= fx::lane::count() && value(kEffect) != name; ++i) turn(kEffect, 1);
        rest(400);
    }
    fx::lane::Settings& slots(int lane = kBass) { return r.pj->sounds[lane].slots; }
    fx::lane::Record& in(int place, int lane = kBass) { return slots(lane).rec[slots(lane).places()[place]]; }
    Ground& ground() { return r.pj->grounds[r.tp.pat]; }
};

// Two seconds through the whole instrument, the left ear
std::vector<float> render(const Project& from) {
    constexpr int kBlock = 32, kRate = 44100;
    static SampleLib lib;
    static std::vector<int16_t> store;
    if (store.empty()) {
        store.resize(kFactoryFrames);
        buildFactorySamples(lib, store.data(), store.size());
    }
    const auto pj = std::make_unique<Project>(from);
    const auto inst = std::make_unique<audio::Instrument>();
    Transport tp;
    inst->init(kRate, *pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    std::vector<float> out;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < 2 * kRate / kBlock; ++b) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        out.insert(out.end(), l, l + kBlock);
    }
    return out;
}
// In dB of a: nothing in common is 0 or more
float apart(const std::vector<float>& a, const std::vector<float>& b) {
    double d = 0.0, s = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        d += (a[i] - b[i]) * (a[i] - b[i]);
        s += a[i] * a[i];
    }
    return s > 0.0 ? (float)(10.0 * log10((d + 1e-20) / s)) : -999.0f;
}

void bassSong(Player& p) {
    for (int l = 0; l < cap::kLanes; ++l)
        for (int i = 0; i < cap::kMaxSteps; ++i) setStepOn(p.r.st(l, i), false);
    makeSound(p.r.sound(kBass), core::unit::Prism, engines::paramsOf);
    setSource(p.r.lane(kBass), SRC_STEPS);
    for (int i = 0; i < p.r.lane(kBass).len; i += 4) setStepOn(p.r.st(kBass, i), true);
}

void delayBeforeACrush() {
    Player p;
    bassSong(p);
    const std::vector<float> dry = render(*p.r.pj);
    p.press(Key::ModK);
    ok(p.r.ui->slotPages().choosing() && p.value(kEffect) == "EMPTY", "an empty place opens choosing");
    p.choose("DELAY");
    p.press(Key::Spare);
    p.press(Key::Right);
    p.choose("CRUSH");
    ok(p.in(0).effect == LaneDelay && p.in(1).effect == LaneCrush, "a delay before a crush");
    const std::vector<float> first = render(*p.r.pj);
    p.turn(kPlace, -1);
    ok(p.in(0).effect == LaneCrush && p.in(1).effect == LaneDelay && p.r.ui->slotPages().place() == 0,
       "PLACE swaps them, and the page goes along");
    const std::vector<float> second = render(*p.r.pj);
    const float heard = apart(dry, first), swapped = apart(first, second);
    printf(
        "delay, crush, swapped: %d presses and %d clicks. The two change the bass by %.1f dB, their order by %.1f dB\n",
        p.presses, p.clicks, heard, swapped);
    ok(heard > -20.0f, "the two are heard");
    ok(swapped > -30.0f, "and their order is");
    ok(p.presses <= 4 && p.clicks <= 12, "in 4 presses and 12 clicks at the most");
}

void landsAtRest() {
    Player p;
    p.press(Key::ModK);
    p.r.ui->turn(kEffect, 1);
    p.r.ui->turn(kEffect, 1);
    ok(p.value(kEffect) != "EMPTY" && p.in(0).effect == core::kNoUnit,
       "the name goes ahead, the place waits for the hand");
    p.rest(400);
    ok(p.in(0).effect != core::kNoUnit, "and holds it once the hand rests");
    p.choose("ROOM");
    p.press(Key::Spare);
    p.turn(0, 9);
    const fx::lane::Record mine = p.in(0);
    p.press(Key::Spare);
    p.choose("CRUSH");
    ok(p.in(0).effect == LaneCrush, "another one");
    p.choose("ROOM");
    ok(!memcmp(&p.in(0), &mine, sizeof mine), "turned back before it is closed, its values are as they were");
}

void undoTakesItBack() {
    Player p;
    p.press(Key::ModK);
    p.choose("DELAY");
    p.press(Key::Spare);
    const fx::lane::Settings was = p.slots();
    p.turn(1, 5);
    ok(memcmp(&was, &p.slots(), sizeof was) != 0, "a knob turns");
    p.press(Key::SongK);
    ok(!memcmp(&was, &p.slots(), sizeof was), "and UNDO puts it back");
    p.press(Key::Spare);
    p.choose("CRUSH");
    p.press(Key::SongK);
    ok(!memcmp(&was, &p.slots(), sizeof was), "UNDO takes back an effect that landed after the hand rested");
    p.turn(kPlace, 2);
    p.press(Key::SongK);
    ok(!memcmp(&was, &p.slots(), sizeof was), "and a swap");
}

// All of a visit is one UNDO.
void oneVisit() {
    Player p;
    p.press(Key::ModK);
    p.choose("ROOM");
    p.press(Key::Spare);
    p.turn(kWet, 11);
    p.press(Key::Spare);
    ok(p.r.ui->slotPages().preset() == 0, "WET alone moves nothing away from its preset");
    const int16_t wet = p.in(0).v[fx::lane::WET];
    p.turn(kPreset, 1);
    ok(p.r.ui->slotPages().preset() == 1 && p.in(0).v[fx::lane::WET] == wet,
       "PRESET leaves WET where the player has it");
    p.press(Key::Spare);
    p.turn(0, 3);
    const fx::lane::Settings mine = p.slots();
    p.press(Key::Spare);
    ok(p.value(kPreset) == "YOUR OWN", "knobs of no preset are YOUR OWN");
    p.turn(kPreset, 2);
    p.rest(2000);
    ok(p.value(kPreset) != "YOUR OWN" &&
           std::string(p.cell(kPreset).tag.c_str()) ==
               "2 OF " + std::to_string(p.r.ui->slotPages().desc()->nPresets + 1),
       "ours come after it: " + std::string(p.cell(kPreset).tag.c_str()));
    p.turn(kPreset, -9);
    ok(p.value(kPreset) == "YOUR OWN" && !memcmp(&mine, &p.slots(), sizeof mine), "and going back brings it back");
    p.turn(kPreset, 1);
    p.rest(2000);
    p.turn(kEffect, 2);
    p.rest(2000);
    p.turn(kPlace, 1);
    ok(p.in(1).effect != LaneRoom && p.in(1).effect != core::kNoUnit,
       "a preset, two effects on, another place, with rests between");
    p.press(Key::SongK);
    ok(!memcmp(&mine, &p.slots(), sizeof mine), "one UNDO takes back the visit");
}

// An effect that can't be had is shown dark, and the one before it plays on.
void darkOnes() {
    Player p;
    bassSong(p);
    p.r.holds(1, 0, LaneAmp);
    p.r.holds(kOther, 0, LaneAmp);
    p.r.holds(kBass, 0, LaneCrush);
    p.press(Key::ModK);
    p.press(Key::Spare);
    const fx::lane::Settings was = p.slots();
    const SlotPages& s = p.r.ui->slotPages();
    p.turn(kEffect, 1);
    p.rest(400);
    ok(p.value(kEffect) == "AMP" && s.darkFor().id == Toast::AmpsTaken && s.onShow()->id == LaneAmp,
       "a third amp is shown, and dark");
    ok(!memcmp(&was, &p.slots(), sizeof was), "and the crush plays on");
    ok(p.cell(kPreset).dis && p.cell(kModel).dis && p.cell(kPreset).why == Toast::AmpsTaken, "its presets say why too");
    p.turn(kPlace, 1);
    ok(!memcmp(&was, &p.slots(), sizeof was), "PLACE does not move the one that is not on show");
    p.press(Key::SongK);
    ok(!s.darkFor() && p.value(kEffect) == "CRUSH" && !memcmp(&was, &p.slots(), sizeof was),
       "UNDO: back at the crush, and nothing before it is undone");
    p.turn(kEffect, 1);
    p.rest(400);
    p.press(Key::Spare);
    ok(!s.choosing() && !s.darkFor() && p.toast() == "BOTH AMPS IN USE: LANES 2 6",
       "three bars on it: the crush's own knobs, and why: " + p.toast());
    p.r.pj->sounds[1].slots.rec[0].effect = core::kNoUnit;
    p.press(Key::Spare);
    p.turn(kEffect, 1);
    p.rest(400);
    ok(p.in(0).effect == LaneAmp, "an amp given back can be had");
}

void refusedLeavesNothing() {
    Player p;
    p.r.holds(1, 0, LaneAmp);
    p.r.holds(kOther, 0, LaneAmp);
    p.press(Key::ModK);
    const fx::lane::Settings was = p.slots();
    p.choose("CRUSH");
    ok(p.in(0).effect == LaneCrush, "a crush on the way");
    p.choose("AMP");
    ok(p.r.ui->slotPages().darkFor() && !memcmp(&was, &p.slots(), sizeof was),
       "an amp that can't be had: the place is as it was found");
    p.press(Key::Spare);
    ok(!memcmp(&was, &p.slots(), sizeof was), "and stays so");
}

void undoSaysEffect() {
    Player p;
    p.r.holds(kBass, 0, LaneDelay);
    p.press(Key::ModK);
    p.press(Key::Spare);
    p.choose("CRUSH");
    p.turn(kPreset, 1);
    p.press(Key::Spare);
    p.press(Key::SongK);
    ok(p.toast().find("EFFECT") != std::string::npos && p.in(0).effect == LaneDelay, "UNDO: " + p.toast());
}

void readsInTheWorld() {
    Player p;
    bassSong(p);
    p.r.holds(kBass, 0, LaneRoom);
    int16_t* const v = p.in(0).v;
    p.press(Key::ModK);
    const fx::lane::EffectDesc& d = *fx::lane::find(LaneRoom);
    v[3] = 1000;
    v[4] = 0;
    v[7] = 1000;   // DECAY, DAMP, LOW CUT
    ok(p.value(1) == "4.0 s" && p.value(5) == "900 Hz" && p.value(6) == "900 Hz",
       "ROOM in seconds and Hz: " + p.value(1) + ", " + p.value(5) + ", " + p.value(6));
    ok(d.real(v, 3).x > 3.99f && d.real(v, 3).x < 4.01f && p.value(0).back() == '%',
       "the same number, and SIZE has none");
}

void tempKeepsSetup() {
    Player p;
    p.press(Key::ModK);
    p.choose("DELAY");
    const int16_t wet = p.in(0).v[fx::lane::WET], model = p.in(0).v[fx::lane::MODEL];
    p.r.ui->keyDown(Key::StepK);
    p.rest(400);
    p.turn(kWet, wet > 500 ? -9 : 9);
    ok(p.in(0).v[fx::lane::WET] != wet, "TEMP: WET turned");
    p.turn(kModel, 1);
    ok(p.toast() == "TEMP: CHOICES STAY", "TEMP leaves a choice alone, and says so: " + p.toast());
    p.turn(kPlace, 1);
    p.r.ui->keyUp(Key::StepK);
    p.rest(400);
    ok(p.in(1).effect == LaneDelay && p.in(1).v[fx::lane::MODEL] != model,
       "let go, MODEL and PLACE stay where they were put");
    ok(p.in(1).v[fx::lane::WET] == wet, "and WET goes home, wherever its effect stands");
}

void offInAGround() {
    Player p;
    bassSong(p);
    const std::vector<float> dry = render(*p.r.pj);
    p.r.holds(kBass, 0, LaneCrush);
    p.press(Key::ModK);
    ok(apart(dry, render(*p.r.pj)) > -20.0f, "a crush is heard");
    p.r.key(Key::Ok);
    ok(p.r.ui->slotPages().offHere() && apart(dry, render(*p.r.pj)) < -60.0f,
       "the three bars: off in this Ground, and the bass is dry");
    p.turn(kPlace, 0);
    p.press(Key::Spare);
    p.turn(kPlace, 1);
    ok(p.r.ui->slotPages().offHere(), "moved, it stays off");
    p.choose("DELAY");
    ok(!p.r.ui->slotPages().offHere(), "another effect in its place is heard");
    p.choose("CRUSH");
    ok(p.r.ui->slotPages().offHere(), "and turned back, it is off again");
}

void restsUnderLoad() {
    Player p;
    for (int i = 0; i < 3; ++i) p.r.holds(kBass, i, i == 1 ? LaneRoom : LaneCrush);
    p.press(Key::ModK);
    const auto title = [&] {
        app::Text t;
        p.r.ui->slotPages().title(t);
        return std::string(t.c_str());
    };
    const std::string before = title();
    ok(before.find("RESTING") == std::string::npos && !p.r.ui->slotPages().rests(0),
       "an effect that is heard does not rest");
    p.r.sv.restingNow[kBass] = 1;
    ok(title().find("RESTING") != std::string::npos,
       "held off by the load control, its title says RESTING: " + title());
    ok(p.r.ui->slotPages().rests(0) && !p.r.ui->slotPages().rests(1), "and only it");
    p.turn(kPlace, 0);
    p.r.key(Key::Ok);
    ok(title().find("OFF") != std::string::npos && title().find("RESTING") == std::string::npos,
       "switched off by the player, OFF is the word: " + title());
    p.r.key(Key::Ok);
    p.r.sv.restingNow[kBass] = 0;
    ok(title() == before, "and with room again the title is as it was");

    // stopped, nothing else asks for a new picture
    p.rest(400);
    const auto redraws = [&] {
        const uint32_t was = p.r.ui->revision();
        p.rest(20);
        return p.r.ui->revision() != was;
    };
    ok(!p.r.tp.playing && !redraws(), "stopped, with nothing new to say the page stands still");
    p.r.sv.restingNow[kBass] = 1;
    ok(redraws(), "an effect held off after STOP: the page is drawn again");
    ok(!redraws(), "once");
    p.r.sv.restingNow[kBass] = 0;
    ok(redraws(), "and once more when it is back");
    p.r.sv.restingNow[kOther] = 1;
    ok(!redraws(), "another lane's rest is not on this page");
}

void stepLocks() {
    Player p;
    bassSong(p);
    p.r.holds(kBass, 1, LaneCrush);
    const std::vector<float> same = render(*p.r.pj);
    p.press(Key::ModK);
    const fx::lane::Record song = p.in(1);
    p.r.ui->ps.openLock(p.r.tp.pat, kBass, 0);
    p.turn(kWet, song.v[fx::lane::WET] > 500 ? -90 : 90);
    ok(p.cell(kWet).lock && !p.cell(0).lock, "a step's lock: the knob it holds is marked");
    ok(!memcmp(&song, &p.in(1), sizeof song), "the song's own value stays");
    ok(p.ground().nLocks == 1 && p.ground().locks[0].key == slotLockKey(p.slots().places()[1], fx::lane::WET),
       "one lock, the record's");
    ok(apart(same, render(*p.r.pj)) > -40.0f, "and it is heard");
    p.press(Key::Spare);
    ok(!p.r.ui->slotPages().choosing(),
       "which effect, its model, preset and place are the lane's, no step's: the knob key stays on this level");
    p.r.ui->ps.closeLock();
    p.press(Key::Spare);
    ok(p.r.ui->slotPages().choosing(), "with the lock closed it goes up");
    p.turn(kPlace, 1);
    ok(p.in(2).effect == LaneCrush && p.ground().locks[0].key == slotLockKey(p.slots().places()[2], fx::lane::WET),
       "a lock goes along when its effect moves");
    p.choose("ROOM");
    ok(p.ground().nLocks == 0, "another effect: the old one's locks are gone");
    p.press(Key::SongK);
    ok(p.in(1).effect == LaneCrush && p.ground().nLocks == 1 &&
           p.ground().locks[0].key == slotLockKey(p.slots().places()[1], fx::lane::WET),
       "and UNDO brings both back, to the place the visit began at");
}

// An effect's locks in any Ground, its movers and where it is off are there again when the hand comes back to it.
void comesBackWhole() {
    Player p;
    p.r.holds(kBass, 1, LaneRoom);
    p.r.holds(kBass, 0, LaneCrush);
    p.press(Key::ModK);
    p.press(Key::Right);
    const int record = p.slots().places()[1];
    for (const int g : {0, 2})
        for (int step = 0; step < 16; step += 4)
            for (const int value : {(int)fx::lane::WET, 2})
                setLock(p.r.pj->grounds[g], stepPos(kBass, step), slotLockKey(record, value),
                        (int16_t)(100 + step + value));
    setLock(p.r.pj->grounds[2], stepPos(kBass, 4), slotLockKey(p.slots().places()[0], 2), 7);
    p.r.pj->grounds[1].laneFxOff |= laneFxBit(kBass, record);
    Mover& m = p.r.pj->sounds[kBass].movers[1];
    m.source = moverWave((audio::Wave)0);
    m.target = slotTarget(record, 1);
    m.depth = 500;
    m.rate = 96;
    p.r.ui->undoing().start();   // written here, not by a hand
    p.press(Key::Spare);
    const auto was = std::make_unique<Project>(*p.r.pj);
    const auto same = [&] { return !memcmp(was.get(), p.r.pj, sizeof(Project)); };
    const int undos = p.r.ui->undoing().undos();
    p.turn(kEffect, 1);
    p.rest(400);
    ok(p.in(1).effect != LaneRoom && !moved(p.r.pj->sounds[kBass].movers, cap::kMovers, slotTarget(record, 1)) &&
           p.r.pj->grounds[2].nLocks == 1,
       "another effect: none of what was the first one's");
    p.turn(kEffect, 1);
    p.rest(400);
    p.turn(kEffect, -2);
    p.turn(kEffect, -1);
    p.rest(400);
    p.choose("ROOM");
    ok(same(), "and back at the first: the song as it was, its locks, movers and marks with it");
    p.turn(kEffect, 1);
    p.rest(200);
    ok(p.in(1).effect != LaneRoom, "landed");
    p.r.key(Key::Spare);
    const auto then = std::make_unique<Project>(*p.r.pj);
    p.rest(2000);
    ok(p.r.ui->undoing().undos() == undos + 1 && p.r.ui->undoing().late() == 0,
       "a key straight after is no step of UNDO");
    p.press(Key::SongK);
    ok(same(), "one UNDO brings all of it back");
    p.r.shiftKey(Key::SongK);
    p.rest(400);
    ok(!memcmp(then.get(), p.r.pj, sizeof(Project)), "and one REDO");
}

void severalLanes() {
    Player p;
    p.r.holds(kBass, 0, LaneCrush);
    p.r.holds(kOther, 2, LaneCrush);
    p.r.holds(1, 0, LaneDelay);
    p.press(Key::ModK);
    const fx::lane::Record delay = p.in(0, 1);
    const int16_t bass = p.in(0).v[2], other = p.in(2, kOther).v[2];
    for (const int l : {kBass, kOther, 1}) p.r.ui->layerDown(l);
    ok(p.r.ui->sel() == kBass && p.toast() == "LANE 2: NO CRUSH", "the first lane held stays on show: " + p.toast());
    p.rest(400);
    p.turn(0, 5);
    ok(p.in(0).v[2] != bass && p.in(2, kOther).v[2] != other,
       "several lanes held: a knob turns each that holds the effect, wherever it stands");
    ok(!memcmp(&delay, &p.in(0, 1), sizeof delay), "and leaves the others");
    const int16_t together = p.in(2, kOther).v[2];
    p.press(Key::Spare);
    p.turn(kPreset, 1);
    ok(p.in(2, kOther).v[2] == together, "PRESET turns only the lane on show");
    for (const int l : {1, kOther, kBass}) p.r.ui->layerUp(l);
    p.press(Key::Spare);
    p.turn(0, -5);
    ok(p.in(2, kOther).v[2] == together, "let go, a knob is one lane's again");
    p.r.ui->layerDown(kBass);
    p.r.ui->layerDown(kOther);
    p.r.ui->layerUp(kBass);
    ok(p.r.ui->sel() == kOther, "a finger that walks from one key to the next takes the page with it");
    p.r.ui->layerUp(kOther);
}

void copiesToAnotherLane() {
    Player p;
    p.r.holds(kBass, 0, LaneAmp);
    p.press(Key::ModK);
    p.turn(0, 7);
    const fx::lane::Record amp = p.in(0);
    p.r.markedKey(Key::Copy);
    p.tapLane(kOther);
    p.press(Key::Paste);
    ok(p.in(0, kOther).effect != amp.effect, "P alone is the lane, here too");
    p.press(Key::SongK);
    p.r.markedKey(Key::Paste);
    ok(!memcmp(&amp, &p.in(0, kOther), sizeof amp), "C and P with three bars take an effect to another lane");
}

void moversByHand() {
    for (int e = 0; e < fx::lane::count(); ++e) {
        const fx::lane::EffectDesc& d = *fx::lane::at(e);
        const int place = e % cap::kLaneFx;
        Player p;
        p.slots().swap(0, 2);   // the records don't lie in the order of the places
        const int record = p.slots().places()[place];
        p.r.holds(kBass, place, d.id);
        p.press(Key::ModK);
        ok(p.r.ui->slotPages().place() == place, std::string(d.name) + ": the page opens on its place");
        const fx::lane::Record was = p.in(place);
        Mover* const mv = p.r.pj->sounds[kBass].movers;
        std::set<int> reached;
        p.r.ui->keyDown(Key::Amp);
        for (int i = 0; i < cap::kPageKnobs; ++i) {
            const int value = d.pages[was.v[fx::lane::MODEL]][i];
            if (value == fx::lane::kNoValue) continue;
            int k = value == fx::lane::WET ? 0 : -1;
            for (int n = 0; n < cap::kFxPoints; ++n)
                if (d.points[n].value == value) k = 1 + n;
            for (int m = 0; m < cap::kMovers; ++m) mv[m] = Mover{};
            p.turn(p.r.ui->placeOfKnob(i), 7);
            const std::string what = std::string(d.name) + " " + d.params[value].name + ": " + p.toast();
            const auto on = [&] {
                int n = 0;
                for (int m = 0; m < cap::kMovers; ++m) n += mv[m].source != MSRC_OFF;
                return n;
            };
            if (k < 0) {
                ok(on() == 0 && p.toast().find("NO MOD ON") != std::string::npos, what);
                continue;
            }
            ok(on() == 1 && mv[0].target == slotTarget(record, k) && mv[0].depth == 70, what);
            ok(p.toast().find(d.name) != std::string::npos, what);
            reached.insert(k);
        }
        p.r.ui->keyUp(Key::Amp);
        int points = 1;
        for (const fx::lane::Point& pt : d.points) points += pt.value != fx::lane::kNoValue;
        printf("%s: %d of its %d reached from its first model's page\n", d.name, (int)reached.size(), points);
        ok(reached.size() >= 2, std::string(d.name) + ": WET and more");
        ok(!memcmp(&was, &p.in(place), sizeof was) && p.r.ui->mode() == Mode::Fx,
           std::string(d.name) + ": its own knobs stay, and so does the page");
    }

    Player p;
    p.r.holds(kBass, 0, LaneDelay);
    p.r.holds(kBass, 1, LaneCrush);
    p.press(Key::ModK);
    Mover* const mv = p.r.pj->sounds[kBass].movers;
    for (int m = 0; m < cap::kMovers; ++m) mv[m] = Mover{};
    p.r.ui->keyDown(Key::Amp);
    p.turn(kWet, 3);
    p.press(Key::Right);
    p.turn(kWet, 4);
    p.r.ui->keyUp(Key::Amp);
    ok(mv[0].target == slotTarget(0, 0) && mv[0].depth == 30 && mv[1].target == slotTarget(1, 0) && mv[1].depth == 40,
       "an arrow under MOD: WET is the next effect's");

    // a controller may have it
    const fx::lane::Record still = p.in(1);
    p.r.ui->keyDown(Key::Info);
    p.turn(kWet, 1);
    ok(p.toast().find("CONTROLLER") != std::string::npos && !memcmp(&still, &p.in(1), sizeof still),
       "WET can be learned: " + p.toast());
    p.r.ui->keyUp(Key::Info);

    // they have no mover, and don't choose either
    p.press(Key::Spare);
    ok(p.r.ui->slotPages().choosing(), "(choosing)");
    const fx::lane::Record crush = p.in(1);
    for (const Key held : {Key::Amp, Key::Info}) {
        p.r.ui->keyDown(held);
        for (int i = kEffect; i <= kPlace; ++i) p.turn(i, 1);
        p.rest(400);
        p.r.ui->keyUp(held);
        ok(!memcmp(&crush, &p.in(1), sizeof crush) && p.value(kEffect) == "CRUSH" && p.r.ui->slotPages().place() == 1,
           "the choosing knobs stay under a held MOD or HARMONY");
    }
}

// Only TUNE moves the lane's PITCH, not another knob that reads in notes.
void onlyTuneIsPitch() {
    int tunes = 0;
    for (const core::UnitId id : {core::unit::Prism, core::unit::Metal, core::unit::Modal, core::unit::Fm}) {
        Player p;
        Sound& s = p.r.pj->sounds[kBass];
        makeSound(s, id, engines::paramsOf);
        p.tapLane(kBass);
        for (const Key page : {Key::Flt1, Key::Flt2})
            for (int face = 0; face < 5; ++face) {
                p.press(page);
                for (int i = 0; i < cap::kPageKnobs; ++i) {
                    for (Mover& m : s.movers) m = Mover{};
                    const std::string label = p.cell(i).label.c_str();
                    p.r.ui->keyDown(Key::Amp);
                    p.turn(i, 3);
                    p.r.ui->keyUp(Key::Amp);
                    bool pitch = false;
                    for (const Mover& m : s.movers) pitch |= m.source != MSRC_OFF && m.target == MTGT_PITCH;
                    ok(!pitch || label == "TUNE",
                       std::string(engines::find(id)->name) + ": " + label + " does not move PITCH");
                    tunes += pitch;
                }
            }
    }
    ok(tunes > 0, "TUNE does: " + std::to_string(tunes));
}
}   // namespace

// LEVEL with HARMONY off: dim, says what it waits for while the hand is on it, and still turns
void waitsForAnother() {
    Player p;
    bassSong(p);
    p.press(Key::ModK);
    p.choose("VOICE TUNE");
    p.press(Key::Spare);
    int harmony = -1, level = -1;
    for (int i = 0; i < cap::kPageKnobs; ++i) {
        if (!strcmp(p.cell(i).label.c_str(), "HARMONY")) harmony = i;
        if (!strcmp(p.cell(i).label.c_str(), "LEVEL")) level = i;
    }
    ok(harmony >= 0 && level >= 0 && p.cell(level).idle && !p.cell(level).dis, "LEVEL is dim while HARMONY is OFF");
    const std::string was = p.value(level);
    p.turn(level, 1);
    const char* const what = p.r.ui->slotPages().waitsFor(level);
    ok(what && !strcmp(what, "HARMONY") && p.value(level) != was, "it says what it waits for, and turns");
    p.turn(harmony, 1);
    ok(!p.cell(level).idle && !p.r.ui->slotPages().waitsFor(level), "with HARMONY on it is lit");
}

int main() {
    ok(fx::lane::count() < 16, "room in the picker for every effect (SlotPages.h kMostEffects)");
    delayBeforeACrush();
    landsAtRest();
    undoTakesItBack();
    oneVisit();
    darkOnes();
    refusedLeavesNothing();
    undoSaysEffect();
    readsInTheWorld();
    tempKeepsSetup();
    offInAGround();
    restsUnderLoad();
    stepLocks();
    comesBackWhole();
    severalLanes();
    copiesToAnotherLane();
    moversByHand();
    onlyTuneIsPitch();
    waitsForAnother();
    printf("slot pages: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
