// Choosing a World by its place (app/Picker.h, app/modes/WorldMode.h): the names go with each click, the World comes
// when the hand rests.
#include <cstdio>

#include "ScreenStates.h"
#include "worlds/Registry.h"

static int checks = 0, fails = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) {
        ++fails;
        printf("FAIL %s\n", what.c_str());
    }
}

namespace {
// LANE IN, PART; the level above: PRESET, SEED, MISCHIEF; the World's own first knob
constexpr int kWorld = 0, kPart = 1, kPreset = 1, kSeed = 2, kMischief = 5, kOwn = 4, kPictureMs = 33;
struct Open {
    Rig r;
    Open() {
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.key(Key::Osc1);
    }
    LaneHead& lane() { return r.pj->grounds[r.tp.pat].lanes[2]; }
    WorldSetup& w() { return r.pj->grounds[r.tp.pat].worlds[lane().over ? lane().world : 0]; }
    void level() { r.key(Key::Spare); }   // what the World runs by, and back
    Cell cell(int i) {
        Cell c[cap::kPageKnobs];
        r.ui->cells(c);
        return c[i];
    }
    std::string value(int i) { return cell(i).value.c_str(); }
    void click(int i, int d) {
        r.ui->turn(i, d);
        pass(40);
    }
    void pass(int ms) {
        for (int t = 0; t < ms; t += 10) {
            r.sv.now += 10;
            r.ui->tick();
        }
    }
    void turn(int i, int d) {
        for (int k = 0; k < abs(d); ++k) click(i, d > 0 ? 1 : -1);
        r.rests();
    }
    Choices names() { return r.ui->worldPage().choices(); }
    std::string name(int i) { return r.ui->worldPage().choiceName(i); }
    // a capsule's names are in capitals
    static std::string caps(const char* s) {
        Str<32> t;
        t.upper(s);
        return t.c_str();
    }
    std::string there() {
        const worlds::WorldDesc* d = worlds::find(w().type);
        return d ? caps(d->name) : "";
    }
    UiFrameState frame() {
        UiFrameState f;
        r.ui->settle();
        r.ui->frame(f);
        return f;
    }
};

void namesFirst() {
    Open o;
    ok(o.value(kWorld) == "NO WORLD" && o.names().n == worlds::places() + 1 && o.names().on == 0 &&
           o.name(0) == "NO WORLD",
       "a lane in no World: the names are on show, NO WORLD the first stop");
    for (int i = 1; i <= 3; ++i) {
        o.click(kWorld, 1);
        ok(o.value(kWorld) == Open::caps(worlds::atPlace(i)->name) && o.names().on == i,
           "the name is there with the click");
        ok(o.w().type == core::kNoUnit && !o.lane().over, "and what is passed never starts");
    }
    o.pass(200);
    ok(o.there() == Open::caps(worlds::atPlace(3)->name) && o.value(kWorld) == o.there() && o.lane().over,
       "the hand rests: the World is there, and the lane in it");
    o.click(kWorld, 1);
    ok(o.cell(kWorld).tag.c_str() == "4 OF " + std::to_string(worlds::places()),
       "the knob's box counts them as they go");
    o.level();
    ok(o.there() == Open::caps(worlds::atPlace(4)->name) && o.r.ui->worldPage().choosing(),
       "a key does not wait for the hand: it acts on the World whose name is on show");
    int left = 0;
    for (const WorldSetup& one : o.r.pj->grounds[o.r.tp.pat].worlds) left += one.type != core::kNoUnit;
    ok(left == 1, "and the ones walked past left nothing");
}

void losesNothing() {
    Open o;
    o.turn(kWorld, 2);
    o.level();
    o.turn(kPreset, 2);
    const WorldSetup was = o.w();
    const std::string preset = o.value(kPreset);
    o.turn(kWorld, 3);
    o.turn(kPreset, 1);
    o.turn(kWorld, -3);
    ok(o.w().type == was.type && !memcmp(o.w().knobs, was.knobs, sizeof(was.knobs)) && o.value(kPreset) == preset,
       "back on a World, its preset is the one it was left on");
}

void yourOwn() {
    Open o;
    o.turn(kWorld, 1);
    o.r.ui->turn(kOwn, 5);
    o.r.rests();
    const WorldSetup own = o.w();
    ok(worlds::presetOf(*worlds::find(own.type), own.knobs) < 0, "a knob turned: no preset any more");
    o.level();
    ok(o.value(kPreset) == "YOUR OWN" && !strcmp(o.cell(kPreset).tag.c_str(), "1 OF 5"),
       "PRESET stands on YOUR OWN, the first of five: " + std::string(o.cell(kPreset).tag.c_str()));
    o.turn(kPreset, 1);
    ok(o.names().n == 5 && o.name(0) == "YOUR OWN" && o.names().came == 0 && o.names().on == 1, "the presets after it");
    o.turn(kPreset, 2);
    o.turn(kWorld, 4);
    ok(!strcmp(o.cell(kPreset).tag.c_str(), "1 OF 4"), "another World has only its presets");
    o.turn(kWorld, -4);
    o.turn(kPreset, -4);
    ok(!memcmp(o.w().knobs, own.knobs, sizeof(own.knobs)) && o.value(kPreset) == "YOUR OWN",
       "and your own is still there to go back to");
    Open p;
    p.turn(kWorld, 1);
    p.level();
    p.turn(kPreset, 1);
    ok(p.names().n == 4, "what is a preset already is listed once");
}

void oneStep() {
    Open o;
    o.turn(kWorld, 1);
    o.pass(5000);
    o.r.key(Key::Osc1);
    o.r.key(Key::Osc1);   // a new visit
    const Ground was = o.r.pj->grounds[o.r.tp.pat];
    const auto same = [&](const Ground& g) { return !memcmp(&was, &g, sizeof g); };
    o.turn(kWorld, 3);
    o.turn(kWorld, 1);
    ok(!same(o.r.pj->grounds[o.r.tp.pat]), "another World");
    o.r.key(Key::SongK);
    ok(same(o.r.pj->grounds[o.r.tp.pat]), "UNDO takes back all of a visit: the World, and the lane's place in it");
    o.r.rests();
    ok(o.value(kWorld) == o.there() && o.names().on == worlds::placeOf(o.w().type), "and the page shows what is there");
    o.turn(kWorld, 1);
    o.r.key(Key::SongK);
    ok(same(o.r.pj->grounds[o.r.tp.pat]), "a turn after it is a new visit");
    o.r.rests();
    o.level();
    o.turn(kPreset, 2);
    o.turn(kSeed, 5);
    const WorldSetup world = o.w();
    o.turn(kMischief, 9);
    o.r.key(Key::SongK);
    ok(!memcmp(&world, &o.w(), sizeof(world)), "a knob that does not choose is a step of its own");
    o.r.key(Key::SongK);
    ok(same(o.r.pj->grounds[o.r.tp.pat]), "and the visit another: its preset and its seed");
}

// The names are on show before a knob is touched, so the first World is part of the visit.
void fromEmpty() {
    Open o;
    o.pass(10);
    const Ground was = o.r.pj->grounds[o.r.tp.pat];
    o.turn(kWorld, 1);
    o.pass(3000);
    o.turn(kWorld, 1);
    o.r.key(Key::SongK);
    ok(!memcmp(&was, &o.r.pj->grounds[o.r.tp.pat], sizeof was), "a visit that began at NO WORLD is one step too");
    o.turn(kWorld, 2);
    o.turn(kWorld, -2);
    ok(!memcmp(&was, &o.r.pj->grounds[o.r.tp.pat], sizeof was),
       "and walking back leaves the song byte for byte as it was");
}

void uncovers() {
    Open o;
    o.turn(kWorld, 1);
    for (const int way : {1, -1}) {
        for (int i = 0; i < 2; ++i) o.click(kWorld, way);
        while (o.names().on != worlds::placeOf(o.w().type)) o.pass(10);
        float was = 0.0f;
        int pictures = 0;
        for (UiFrameState f = o.frame(); f.uncoverWay && f.uncovered < 0.99f && pictures < 20;
             f = o.frame(), ++pictures) {
            ok(f.uncoverWay == way, "from the side the knob turned to");
            ok(f.uncovered > was && f.uncovered - was < 0.18f, "a sixth of it in a picture at the most");
            was = f.uncovered;
            o.pass(kPictureMs + 7);
        }
        ok(pictures >= 5 && pictures <= 8, "in about six pictures: " + std::to_string(pictures));
        o.r.rests();
        ok(!o.frame().uncoverWay, "then it is just there");
    }
    for (int i = 0; i < 2; ++i) o.click(kWorld, 1);
    while (o.names().on != worlds::placeOf(o.w().type)) o.pass(10);
    const uint32_t id = o.frame().uncoverId;
    o.pass(13);
    ok(o.frame().uncoverWay && o.frame().uncoverId == id, "the same picture, opened further");
    ok(o.r.ui->pictureEveryMs() < 20, "and in small steps");
    o.click(kPart, 1);
    ok(o.frame().uncoverId != id, "a knob turned meanwhile is a new picture: it shows at once");
    o.r.rests();
    ok(o.r.ui->pictureEveryMs() == 33, "at rest a picture comes as often as ever");
}

constexpr int kBar = 3072, kBeat = kBar / 4;   // about the board's audio blocks a bar at 118 BPM

void play(Rig& r, int blocks) { r.play(blocks, 32); }

worlds::SlotView running(Open& o) {
    worlds::SlotView v;
    int slot;
    uint8_t channel;
    o.r.ui->worldView(v, slot, channel);
    return v;
}

void waitsForTheBar() {
    Open o;
    const auto wait = [&] { return o.frame().wait; };
    const auto waits = [&] {
        const WaitingView w = wait();
        return w.worlds || w.into || w.outOf;
    };
    const auto lands = [&] {
        for (int i = 0; i < 2 * kBar && waits(); ++i) play(o.r, 1);
        ok(o.r.tp.gstep % cap::kStepsPerBar == 0, "on the bar line: step " + std::to_string(o.r.tp.gstep));
    };
    play(o.r, kBar / 2);
    o.turn(kWorld, 1);
    ok(wait().into == 4 && !wait().outOf, "a lane that goes into its first World waits, and the page marks it");
    lands();
    play(o.r, kBar + kBeat);
    const worlds::SlotView was = running(o);
    ok(was.desc && was.desc->id == o.w().type && !waits(), "it plays, and nothing waits");
    o.turn(kWorld, 2);
    play(o.r, 20);
    ok(o.there() == Open::caps(worlds::atPlace(3)->name) && waits(), "another chosen: it is marked");
    lands();
    const worlds::SlotView v = running(o);
    ok(v.desc && v.desc->id == o.w().type && o.r.tp.seat[2] == o.lane().world + 1, "World and lane come together");
    play(o.r, kBeat);
    o.turn(kWorld, -3);
    ok(wait().outOf == 4 && o.r.tp.seat[2], "taken out, it plays on to the bar line");
    lands();
    ok(!o.r.tp.seat[2], "and is out");
    o.r.key(Key::Play);
    o.turn(kWorld, 1);
    ok(!waits(), "stopped, nothing waits");
}

// WorldDesc::glides: knobs of a few settings that lie on one line
void glidesUnderTheHand() {
    Rig r;
    owlsAt(r, worlds::owls::kFirstAnswer);
    const auto shown = [&](int knob) {
        worlds::SlotView v;
        int slot = 0;
        uint8_t ch = 0;
        views::worldOnShow(*r.ui, v, slot, ch);
        r.ui->easedWorld(v);
        return (int)v.knobs[knob];
    };
    const auto look = [&](int knob) {
        r.sv.now += kPictureMs;
        r.ui->tick();
        return shown(knob);
    };
    for (int k = 0; k < cap::kWorldKnobs; ++k) {
        for (int i = 0; i < 30; ++i) look(k);
        const int from = shown(k), to = [&] {
            r.ui->turn(kOwn + k, 1);
            return (int)r.pj->grounds[0].worlds[0].knobs[k];
        }();
        int pictures = 0, most = 0;
        for (int was = from, i = 0; i < 60; ++i) {
            const int at = look(k);
            pictures += at != was;
            most = std::max(most, abs(at - was));
            was = at;
        }
        const std::string what = std::string(worlds::owls::kDesc.knob[k].name) + ": " + std::to_string(pictures) +
            " pictures from " + std::to_string(from) + " to " + std::to_string(to) + ", the longest step " +
            std::to_string(most);
        ok(to > from && shown(k) == to, "a click arrives, " + what);
        if (worlds::owls::kDesc.glides >> k & 1)
            ok(pictures >= 4 && most * 2 <= to - from, "and glides under the hand, " + what);
        else if (worlds::stopOf(worlds::owls::kDesc, r.pj->grounds[0].worlds[0].knobs, k).word)
            ok(pictures == 1, "and jumps, " + what);
    }
}
}   // namespace

int main() {
    glidesUnderTheHand();
    shippedPresets();
    namesFirst();
    losesNothing();
    yourOwn();
    oneStep();
    fromEmpty();
    uncovers();
    waitsForTheBar();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
