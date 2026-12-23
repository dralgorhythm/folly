// Choosing a World by its place (app/Picker.h, app/modes/WorldMode.h): the names go with each click and the World comes when the hand rests, what is passed
// on the way never starts, going back loses nothing, a visit is one step of UNDO, and a new place is uncovered from the side the knob turned to.
#include <cstdio>

#include "ScreenStates.h"
#include "worlds/Registry.h"

static int checks = 0, fails = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) { ++fails; printf("FAIL %s\n", what.c_str()); }
}

namespace {
constexpr int kWorld = 0, kPreset = 1, kSeed = 2, kMischief = 5, kPictureMs = 33;
struct Open {
    Rig r;
    Open() { r.ui->layerDown(2); r.ui->layerUp(2); r.key(Key::Osc1); }
    WorldSetup& w() { return r.pj->grounds[r.tp.pat].worlds[0]; }
    Cell cell(int i) { Cell c[cap::kPageKnobs]; r.ui->cells(c); return c[i]; }
    std::string value(int i) { return cell(i).value.c_str(); }
    void click(int i, int d) { r.ui->turn(i, d); pass(40); }   // and the next one may follow
    void pass(int ms) { for (int t = 0; t < ms; t += 10) { r.sv.now += 10; r.ui->tick(); } }
    void turn(int i, int d) { for (int k = 0; k < abs(d); ++k) click(i, d > 0 ? 1 : -1); r.rests(); }
    Choices names() { return r.ui->worldPage().choices(); }
    std::string name(int i) { return r.ui->worldPage().choiceName(i); }
    std::string there() { const worlds::WorldDesc* d = worlds::find(w().type); return d ? d->name : ""; }
    UiFrameState frame() { UiFrameState f; r.ui->settle(); r.ui->frame(f); return f; }
};

void namesFirst() {
    Open o;
    ok(o.value(kWorld) == "EMPTY" && o.names().n == worlds::places() + 1 && o.names().on == 0 && o.name(0) == "EMPTY", "an empty slot is choosing, and EMPTY is the first stop");
    for (int i = 1; i <= 3; ++i) {
        o.click(kWorld, 1);
        ok(o.value(kWorld) == worlds::atPlace(i)->name && o.names().on == i, "the name is there with the click");
        ok(o.w().type == core::kNoUnit, "and what is passed never starts");
    }
    o.pass(200);
    ok(o.there() == worlds::atPlace(3)->name && o.value(kWorld) == o.there(), "the hand rests: the World is there");
    ok(!strcmp(o.cell(kWorld).tag.c_str(), "3 OF 8"), "the knob's box counts them");
    o.click(kWorld, 1);
    o.r.key(Key::Ok);
    ok(o.there() == worlds::atPlace(4)->name && o.r.pj->grounds[o.r.tp.pat].lanes[2].source == SRC_WORLD, "a key does not wait for the hand: it acts on the World whose name is on show");
}

void losesNothing() {
    Open o;
    o.turn(kWorld, 2);
    o.turn(kPreset, 2);
    const WorldSetup was = o.w();
    const std::string preset = o.value(kPreset);
    o.turn(kWorld, 3);
    o.turn(kPreset, 1);
    o.turn(kWorld, -3);
    ok(o.w().type == was.type && !memcmp(o.w().knobs, was.knobs, sizeof(was.knobs)) && o.value(kPreset) == preset, "back on a World, its preset is the one it was left on");
}

void yourOwn() {
    Open o;
    o.turn(kWorld, 1);
    o.r.key(Key::Ok);
    o.r.ui->turn(kWorld, 5); o.r.rests();   // (its own first knob now)
    const WorldSetup own = o.w();
    ok(worlds::presetOf(*worlds::find(own.type), own.knobs) < 0, "a knob turned: no preset any more");
    o.r.key(Key::Ok);
    ok(o.names().came == 1 && o.names().on == 1, "opened again, the ring is at the World that is there");
    ok(o.value(kPreset) == "YOUR OWN" && !strcmp(o.cell(kPreset).tag.c_str(), "1 OF 5"), "PRESET stands on YOUR OWN, the first of five: " + std::string(o.cell(kPreset).tag.c_str()));
    o.turn(kPreset, 1);
    ok(o.names().n == 5 && o.name(0) == "YOUR OWN" && o.names().came == 0 && o.names().on == 1, "the presets after it");
    o.turn(kPreset, 2);
    o.turn(kWorld, 4);
    ok(!strcmp(o.cell(kPreset).tag.c_str(), "1 OF 4"), "another World has only its presets");
    o.turn(kWorld, -4);
    o.turn(kPreset, -4);
    ok(!memcmp(o.w().knobs, own.knobs, sizeof(own.knobs)) && o.value(kPreset) == "YOUR OWN", "and your own is still there to go back to");
    Open p;
    p.turn(kWorld, 1);
    p.r.key(Key::Ok); p.r.key(Key::Ok);
    p.turn(kPreset, 1);
    ok(p.names().n == 4 && p.names().came >= 0 && p.names().on == p.names().came + 1, "what is a preset already has the ring, and no name twice");
}

void oneStep() {
    Open o;
    o.turn(kWorld, 1);
    o.r.key(Key::Ok);
    o.r.key(Key::Ok);
    const WorldSetup was = o.w();
    o.turn(kWorld, 3);
    o.turn(kPreset, 2);
    o.turn(kSeed, 5);
    o.turn(kWorld, 1);
    o.r.key(Key::SongK);
    ok(!memcmp(&was, &o.w(), sizeof(was)), "UNDO takes back all of a visit: the World, its preset and its seed");
    o.r.rests();
    ok(o.value(kWorld) == o.there() && o.r.ui->worldPage().choosing() && o.names().came == o.names().on, "and the page shows what is there, with the ring");
    o.turn(kWorld, 1);
    o.r.key(Key::SongK);
    ok(!memcmp(&was, &o.w(), sizeof(was)), "a turn after it is a new visit");
    o.turn(kWorld, 1);
    const WorldSetup world = o.w();
    o.turn(kMischief, 9);
    o.r.key(Key::SongK);
    ok(!memcmp(&world, &o.w(), sizeof(world)), "a knob that does not choose is a step of its own");
    o.r.key(Key::SongK);
    ok(!memcmp(&was, &o.w(), sizeof(was)), "and the visit another");
}

void uncovers() {
    Open o;
    o.turn(kWorld, 1);
    for (const int way : {1, -1}) {
        for (int i = 0; i < 2; ++i) o.click(kWorld, way);
        while (o.names().on != worlds::placeOf(o.w().type)) o.pass(10);
        float was = 0.0f;
        int pictures = 0;
        for (UiFrameState f = o.frame(); f.uncoverWay && f.uncovered < 0.99f && pictures < 20; f = o.frame(), ++pictures) {
            ok(f.uncoverWay == way, "from the side the knob turned to");
            ok(f.uncovered > was && f.uncovered - was < 0.18f, "a sixth of it in a picture at the most");
            was = f.uncovered;
            o.pass(kPictureMs + 7);
        }
        ok(pictures >= 5 && pictures <= 8, "in about six pictures: " + std::to_string(pictures));
        o.r.rests();
        ok(!o.frame().uncoverWay, "then it is just there");
    }
}

// Playing, the World that is there goes on as it was until the bar line, and the one that comes is marked till then
void waitsForTheBar() {
    Open o;
    o.turn(kWorld, 1);
    const auto play = [&o](int blocks) { for (int b = 0; b < blocks; ++b) o.r.seq->process(128, o.r.sv.now); };
    const auto running = [&o] { worlds::SlotView v; int slot; uint8_t channel; o.r.ui->worldView(v, slot, channel); return v; };
    o.r.key(Key::Play);
    play(200);
    const worlds::SlotView was = running();
    ok(was.desc && was.desc->id == o.w().type && !o.frame().wait.worlds, "it plays, and nothing waits");
    o.turn(kWorld, 2);
    play(100);
    const worlds::SlotView still = running();
    ok(o.there() == worlds::atPlace(3)->name && still.desc == was.desc && still.now > was.now, "another chosen: the one before plays on");
    ok(!memcmp(still.knobs, was.knobs, sizeof was.knobs), "with its own settings");
    ok(o.frame().wait.worlds == 1, "and the one that comes is marked");
    o.r.tp.pat = 1;
    ok(!o.frame().wait.worlds, "a Ground of another number has nothing waiting");
    o.r.tp.pat = 0;
    play(700);   // past the bar line
    ok(running().desc && running().desc->id == o.w().type && !memcmp(running().knobs, o.w().knobs, sizeof o.w().knobs) && !o.frame().wait.worlds, "from the bar line on it plays, and the mark is gone");
    o.r.key(Key::Play);
    o.turn(kWorld, 1);
    ok(!o.frame().wait.worlds, "stopped, nothing waits");
}
}  // namespace

int main() {
    shippedPresets();
    namesFirst();
    losesNothing();
    yourOwn();
    oneStep();
    uncovers();
    waitsForTheBar();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
