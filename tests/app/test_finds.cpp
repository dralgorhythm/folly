// FINDS (app/Finds.h): noticed once, from what is heard, told after STOP, kept on the card. The songs that come with
// the instrument find nothing by playing.
#include <memory>
#include <set>

#include "ScreenStates.h"
#include "app/LedRules.h"
#include "board/Lcd.h"
#include "engines/ColourParams.h"
#include "gfx/fonts/Fonts.h"
#include "views/WorldView.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {

enum Row {
    LIGHTHOUSE,
    KITE,
    SAILBOAT,
    TURTLE,
    BUOY,
    JELLYFISH,
    SANDCASTLE,
    FERN,
    BELLS,
    BRIDGE,
    WINDMILL,
    LAST_BUS,
    WHEAT,
    WASHING,
    RUG,
    LUCKY_DIP,
    OWL,
    SWING,
    FIREFLIES,
    TENT,
    CAMPFIRE,
    MILO,
    FROG,
    FOX,
    LIGHTS,
    STARS,
    MOON,
    CABIN,
    STONES,
    TELESCOPE,
    BALLOON,
    HARE
};

std::string toast(Rig& r) {
    const char* t = r.ui->toast();
    return t ? t : "";
}
void wait(Rig& r, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 20) {
        r.sv.now += 20;
        r.ui->tick();
    }
}
int bpm(Rig& r) { return r.pj->grounds[r.tp.pat].bpm ? r.pj->grounds[r.tp.pat].bpm : r.pj->bpm; }
// starts PLAY if it is not on
void bars(Rig& r, double n) { r.play((int)(n * 4 * 60.0 / bpm(r) * 48000 / 128 / 8 + 1) * 8); }
std::set<int> foundIn(Rig& r) {   // STOP, and what it says
    std::set<int> s;
    if (r.tp.playing) r.key(Key::Stop);
    wait(r, 12000);
    for (int i = 0; i < kFinds; ++i)
        if (r.ui->finds().found(i)) s.insert(i);
    return s;
}
std::string names(const std::set<int>& s) {
    std::string o;
    for (int i : s) o += std::string(kFindRows[i].name) + " ";
    return o;
}

std::unique_ptr<Rig> plain() {
    auto r = std::make_unique<Rig>();
    for (int l = 0; l < kLanes; ++l) {
        makeSound(r->sound(l), core::unit::Drum, engines::paramsOf);
        setSource(r->lane(l), SRC_STEPS);
        for (int i = 0; i < cap::kMaxSteps; ++i) setStepOn(r->st(l, i), false);
    }
    for (int i = 0; i < 16; i += 4) setStepOn(r->st(0, i), true);
    r->lane(0).len = 16;
    makeSound(r->sound(1), core::unit::Prism, engines::paramsOf);   // a lane that can go to DRUM
    r->pj->fx.slots[0] = SLOT_DELAY;
    r->pj->fx.slots[1] = SLOT_REVERB;
    memcpy(r->pj->name, "NIGHT BUS", 10);
    r->ui->startedOn({(int16_t)kNoSlot, false});
    return r;
}

void bendAndLetGo(Rig& r, double held) {
    r.key(Key::Grit);
    r.ui->keyDown(Key::StepK);
    r.ui->turn(1, 5);
    r.ui->turn(2, 5);
    bars(r, held);
    r.ui->keyUp(Key::StepK);
    bars(r, 1);
}

void toWorld(Rig& r, int lane, int slot, core::UnitId world) {
    WorldSetup& w = r.pj->grounds[0].worlds[slot];
    w.type = world;
    for (uint8_t& k : w.knobs) k = 100;
    r.lane(lane).over = 1;
    r.lane(lane).world = (uint8_t)slot;
    r.lane(lane).channel = 0;
}
void printed(Rig& r) {
    toWorld(r, 0, 0, core::unit::Fireflies);
    bars(r, r.pj->grounds[0].bars + 1);
    r.key(Key::Add);
    ok(heardFrom(r.lane(0)) == SRC_STEPS, "PRINT made steps of it: " + toast(r));
}

void playSong(Rig& r, double n) {
    if (r.tp.playing) r.key(Key::Stop);
    r.ui->debugFirstPages();
    r.shiftKey(Key::Play);
    bars(r, n);
    r.key(Key::Lane);
}
void twoSlots(Rig& r) {
    r.pj->grounds[1] = r.pj->grounds[0];
    r.pj->row[0] = RowSlot{0, 1, 0, 0};
    r.pj->row[1] = RowSlot{1, 1, 0, 0};
    r.pj->rowLen = 2;
    r.pj->rowLoop = 0;
}

void does(Rig& r, int row) {
    switch (row) {
        case LIGHTHOUSE:
            r.pj->grounds[0].worlds[0].type = core::unit::Fireflies;
            r.sound(0).movers[0] = moverOn(moverWorld(0, 0), 0, 500);
            break;
        case KITE: bendAndLetGo(r, 0.5); break;
        case SAILBOAT:
            r.ui->keyDown(Key::ModK);
            r.ui->layerDown(0);
            bars(r, 0.5);
            r.ui->layerUp(0);
            r.ui->keyUp(Key::ModK);
            break;
        case TURTLE:
            r.pj->fx.slots[1] = SLOT_CHORUS;
            r.sound(0).colour[engines::colour::REVERB] = 600;
            break;
        case BUOY: makeSound(r.sound(0), core::unit::Modal, engines::paramsOf); break;
        case JELLYFISH: makeSound(r.sound(0), core::unit::Fm, engines::paramsOf); break;
        case SANDCASTLE: toWorld(r, 0, 0, core::unit::Sandpile); break;
        case FERN: {
            SampleItem& it = r.lib->items[r.lib->count];
            it = r.lib->items[0];
            it.cat = (uint8_t)r.lib->addCategory("REC");
            makeSound(r.sound(0), core::unit::Sampler, engines::paramsOf);
            r.sound(0).params[0] = (int16_t)r.lib->count++;
            break;
        }
        case BELLS: toWorld(r, 0, 0, core::unit::Ringing); break;
        case BRIDGE:
            printed(r);
            for (int i = 0; i < 16; i += 4) setStepOn(r.st(0, i), !stepOn(r.st(0, i)));
            setStepOn(r.st(0, 1), true);
            break;
        case WINDMILL:
            toWorld(r, 0, 0, core::unit::Loom);
            toWorld(r, 1, 1, core::unit::Loom);
            break;
        case LAST_BUS: toWorld(r, 0, 0, core::unit::Traffic); break;
        case WHEAT: makeSound(r.sound(0), core::unit::Grain, engines::paramsOf); break;
        case WASHING: makeSound(r.sound(0), core::unit::String, engines::paramsOf); break;
        case RUG: toWorld(r, 0, 0, core::unit::Loom); break;
        case LUCKY_DIP: toWorld(r, 0, 0, core::unit::Tombola); break;
        case OWL:
            toWorld(r, 0, 0, core::unit::Owls);
            for (uint8_t& k : r.pj->grounds[0].worlds[0].knobs) k = 60;
            r.pj->grounds[0].worlds[0].hear = 1;
            setStepOn(r.st(1, 0), true);
            break;
        case SWING:
            r.key(Key::Lane);
            r.ui->turn(1, 3);
            bars(r, 0.2);
            r.key(Key::SongK);
            bars(r, 0.2);
            r.shiftKey(Key::SongK);
            break;
        case FIREFLIES: toWorld(r, 0, 0, core::unit::Fireflies); break;
        case TENT:
            shippedPresets();   // a copy of the library, to write in
            r.key(Key::Grit);
            r.ui->keyDown(Key::Add);
            wait(r, 400);
            r.key(Key::Ok);
            r.ui->keyUp(Key::Add);
            wait(r, 400);
            r.ui->turn(1, 1);
            r.key(Key::Ok);
            ok(toast(r).find("SAVED") != std::string::npos, "a sound is kept: " + toast(r));
            break;
        case CAMPFIRE:
            r.stepNext();
            for (const int i : {1, 2, 3, 5}) {
                r.ui->layerDown(i);
                r.ui->layerUp(i);
            }
            r.key(Key::Lane);
            break;
        case MILO:
            toWorld(r, 0, 0, core::unit::Fireflies);
            r.pj->grounds[0].worlds[0].mischief = 110;
            break;
        case FROG:
            setStepOn(r.st(1, 0), true);
            r.lane(1).len = 12;
            break;
        case FOX:
            r.pj->scale = 1;
            r.lane(0).pitch = (uint8_t)Follow::Chord;
            r.pj->grounds[0].prog.slots[0].flags = kSlotBorrow;
            break;
        case LIGHTS: makeSound(r.sound(0), core::unit::Prism, engines::paramsOf); break;
        case STARS: toWorld(r, 0, 0, core::unit::Constellation); break;
        case MOON: break;   // toItsEnd()
        case CABIN: makeSound(r.sound(0), core::unit::Metal, engines::paramsOf); break;
        case STONES:
            toWorld(r, 0, 0, core::unit::Aftershock);
            for (uint8_t& k : r.pj->grounds[0].worlds[0].knobs) k = 40;   // at 100 its walls swallow everything
            r.pj->grounds[0].worlds[0].hear = 1;
            setStepOn(r.st(1, 0), true);
            break;
        case TELESCOPE:
            r.key(Key::Grit);
            r.ui->keyDown(Key::StepK);
            r.ui->turn(1, 5);
            r.key(Key::Glob);
            r.key(Key::Ok);
            r.ui->keyUp(Key::StepK);
            bars(r, 0.2);
            r.key(Key::Ok);
            ok(isMinted(r.pj->minted[0].id), "a card is made: " + toast(r));
            break;
        case BALLOON:
            setLock(r.pj->grounds[0], stepPos(0, 0), (uint8_t)(kLockColour + engines::colour::FILTER), 300);
            break;
        case HARE: {
            r.key(Key::PartK);
            for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1);
            static Kit staged;   // main() gives it a place at start-up
            r.tp.kit.staged = &staged;
            ok(r.ui->browseKits(), "KITS is left of all sounds");
            r.key(Key::Right);
            r.key(Key::Ok);
            break;
        }
    }
}

void eachOnce() {
    for (int row = 0; row < kFinds; ++row) {
        if (row == MOON) continue;
        const std::string n = kFindRows[row].name;
        auto r = plain();
        std::set<int> with;   // what it takes is a find too; a kit brings any engine
        if (row == WINDMILL) with = {RUG};
        if (row == BRIDGE || row == MILO) with = {FIREFLIES};
        if (row == HARE)
            for (int i = 0; i < kFinds; ++i)
                if (i != row) with.insert(i);
        std::string known;
        for (const int i : with) known += std::to_string(kFindRows[i].id) + " BEFORE\n";
        r->sv.finds = known;
        r->ui->readControllers();
        bars(*r, 1.5);
        does(*r, row);
        if (kFindRows[row].steps == cap::kStepsPerBar) {
            bars(*r, 0.4);
            ok(!r->ui->finds().untold(row), n + " takes a bar, not a moment");
        }
        bars(*r, 7);
        ok(r->ui->finds().untold(row) && !r->ui->finds().found(row) && toast(*r).find("FOUND") == std::string::npos,
           n + " is noticed, and says nothing over the music");
        ok(r->sv.findsWrites == 0, n + ": no card work while it plays");
        r->key(Key::Stop);
        bool said = false;
        for (int i = 0; i < 100 && !said; ++i) {
            wait(*r, 20);
            said = toast(*r) == n + " FOUND";
        }
        ok(said, n + " is told after STOP: " + toast(*r));
        std::set<int> got = foundIn(*r);
        for (const int i : with) got.erase(i);
        ok(got == std::set<int>{row}, n + " alone, got " + names(got));
        ok(std::string(r->ui->finds().song(row)) == "NIGHT BUS", n + " knows its song");
        ok(r->sv.finds == known + std::to_string(kFindRows[row].id) + " NIGHT BUS\n" && r->sv.findsWrites == 1,
           n + " is on the card, written once: " + r->sv.finds);
        bars(*r, 4);
        ok(foundIn(*r).size() == 1 + with.size() && r->sv.findsWrites == 1, n + " is found once");
        r->ui->startedOn({(int16_t)kNoSlot, false});
        ok(r->ui->finds().found(row), n + " outlives its song");
        Rig later;
        later.sv.finds = r->sv.finds;
        later.ui->readControllers();
        ok(later.ui->finds().found(row) && !later.ui->finds().untold(row), n + " is there after a start");
    }
}

void notForNothing() {
    {
        auto r = plain();
        does(*r, JELLYFISH);
        does(*r, LIGHTHOUSE);
        r->ui->startedOn({(int16_t)kNoSlot, false});
        bars(*r, 5);
        ok(foundIn(*r).empty(), "a song that came with FM and a World on a knob finds nothing");
        makeSound(r->sound(1), core::unit::Fm, engines::paramsOf);
        r->lane(1).len = 16;
        bars(*r, 3);
        ok(foundIn(*r).empty(), "nor does a lane that is silent");
        setStepOn(r->st(1, 0), true);
        bars(*r, 3);
        ok(foundIn(*r) == std::set<int>{JELLYFISH}, "another lane on FM does");
    }
    {
        auto r = plain();
        does(*r, BUOY);
        r->sound(0).mute = 1;
        bars(*r, 4);
        ok(foundIn(*r).empty(), "a muted lane finds nothing");
    }
    {
        auto r = plain();
        for (int i = 0; i < 16; ++i) setStepOn(r->st(0, i), true);
        does(*r, TURTLE);
        bars(*r, 5);
        ok(foundIn(*r).empty(), "CHORUS on sixteenths is not the slow thing");
    }
    {   // a lane's own CHORUS, from the FX page
        for (const bool busy : {false, true}) {
            auto r = plain();
            if (busy)
                for (int i = 0; i < 16; ++i) setStepOn(r->st(0, i), true);
            r->sound(0).slots.rec[1].effect = core::unit::LaneChorus;
            r->sound(0).slots.rec[1].v[fx::lane::WET] = 500;
            bars(*r, 5);
            const std::set<int> got = foundIn(*r);
            ok(got == (busy ? std::set<int>{} : std::set<int>{TURTLE}),
               std::string("a lane's own CHORUS on ") +
                   (busy ? "sixteenths finds nothing: " : "a slow part is the turtle: ") + names(got));
        }
    }
    {   // a Ground the machine wrote
        for (const char* const how : {"PASTE", "KEEP THAT", "CHORUS", "BREAKDOWN", "DROP", "BRIDGE"}) {
            auto r = plain();
            toWorld(*r, 0, 0, core::unit::Fireflies);
            toWorld(*r, 1, 1, core::unit::Loom);
            for (int i = 0; i < 16; i += 4) {
                setStepOn(r->st(2, i), true);
                setStepOn(r->st(3, i), true);
            }
            r->pj->grounds[0].prog.slots[0].flags = kSlotBorrow;
            r->ui->startedOn({(int16_t)kNoSlot, false});
            bars(*r, r->pj->grounds[0].bars * 2 + 1);
            ok(foundIn(*r).empty(), std::string("the song finds nothing before ") + how);
            bars(*r, r->pj->grounds[0].bars * 2 + 1);
            const std::string what = how;
            if (what == "PASTE") {
                r->shiftKey(Key::Copy);
                r->key(Key::Stop);
                r->tp.pat = 5;
                r->shiftKey(Key::Paste);
            } else {
                r->ui->debugFirstPages();
                if (what == "KEEP THAT") r->shiftKey(Key::Add);
                else {
                    r->shiftKey(Key::Lane);
                    for (int i = 0; i < 60; ++i) r->ui->turn(3, -1);
                    for (int i = 0; i < 4 && std::string(kNextPartNames[i]) != what; ++i) r->ui->turn(3, 1);
                    r->key(Key::Ok);
                }
            }
            int to = -1;
            for (int g = 1; g < cap::kGrounds; ++g)
                if (!groundEmpty(*r->pj, r->pj->grounds[g])) to = g;
            ok(to > 0, what + " made a Ground: " + toast(*r));
            r->key(Key::Lane);
            r->key(Key::Stop);
            r->tp.pat = to;
            bars(*r, 8);
            const std::set<int> got = foundIn(*r);
            ok(got.empty(), "a Ground made by " + what + " finds nothing, got " + names(got));
        }
    }
    {
        auto r = plain();
        bars(*r, 1);
        bendAndLetGo(*r, 0.05);
        r->ui->keyDown(Key::StepK);
        r->ui->turn(1, 5);
        bars(*r, 1);
        r->ui->keyUp(Key::StepK);
        bars(*r, 1);
        ok(foundIn(*r).empty(), "a tap on TEMP, or one knob under it, is not a bend");
    }
    {
        auto r = plain();
        bars(*r, 1);
        printed(*r);
        bars(*r, 4);
        r->key(Key::SongK);
        bars(*r, 4);
        ok(!foundIn(*r).count(BRIDGE),
           "a World's pass printed and not changed is not the bridge, nor is UNDO of it: " + names(foundIn(*r)));
    }
    {
        auto r = plain();
        bars(*r, 1);
        toWorld(*r, 0, 0, core::unit::Fireflies);
        toWorld(*r, 1, 0, core::unit::Fireflies);
        r->pj->grounds[0].worlds[1].type = core::unit::Loom;
        bars(*r, 5);
        ok(!foundIn(*r).count(WINDMILL), "one World is not two");
    }
    {   // a chord on a step is kept as a knob's lock is
        auto r = plain();
        setLock(r->pj->grounds[0], stepPos(0, 0), (uint8_t)(kLockStep + LS_CHORD), 2);
        bars(*r, 5);
        ok(foundIn(*r).empty(), "a chord on a step is not a knob of its own");
    }
    {
        auto r = plain();
        does(*r, JELLYFISH);
        wait(*r, 10000);
        ok(foundIn(*r).empty() && r->sv.findsWrites == 0, "nothing is found while nothing plays");
    }
}

void toItsEnd() {
    auto r = plain();
    twoSlots(*r);
    r->ui->startedOn({(int16_t)kDemoRow, false});
    playSong(*r, 6);
    ok(!r->tp.playing && r->tp.songEnds == 1 && foundIn(*r).empty(),
       "a song that came as it is, played to its end, is not the player's");
    r->pj->row[1].times = 2;
    playSong(*r, 2);
    ok(r->tp.playing && r->tp.songPlaying && foundIn(*r).empty(), "nor is their own one stopped half way");
    playSong(*r, 8);
    ok(!r->tp.playing && foundIn(*r) == std::set<int>{MOON} && r->sv.finds == "27 NIGHT BUS\n",
       "with a slot of it changed, played to its end, it is: " + r->sv.finds);
    auto mine = plain();
    twoSlots(*mine);
    mine->sv.saveSlot(0, *mine->pj);
    mine->ui->startedOn({0, false});
    playSong(*mine, 6);
    ok(foundIn(*mine) == std::set<int>{MOON}, "and so is one from the card, as it was saved");
}

void songsAlone() {
    for (int i = 0; i < kFactoryProjects; ++i) {
        Rig r;
        makeFactoryProject(i, *r.pj, nullptr);
        r.ui->startedOn({(int16_t)(kDemoRow + i), false});
        bars(r, 6);
        const std::set<int> got = foundIn(r);
        ok(got.empty(), std::string(r.pj->name) + " finds nothing by playing, got " + names(got));
    }
    Rig r;
    makeDemo(*r.pj);
    makeDemoSong(*r.pj);
    r.ui->startedOn({(int16_t)kDemoRow, false});
    playSong(r, 48);
    ok(r.tp.playing && r.tp.songPlaying, "the demo's song plays");
    const std::set<int> got = foundIn(r);
    ok(got.empty(), "nor does the demo's song: " + names(got));
}

void songsLoaded() {   // while playing, the song lands on a bar line
    for (const bool playing : {false, true}) {
        auto r = plain();
        const std::unique_ptr<Project> other(new Project);
        r->tp.song.other = other.get();
        makeSound(r->sound(1), core::unit::Fm, engines::paramsOf);   // heard for no bar yet, and silent
        if (playing) bars(*r, 1);
        r->key(Key::File);
        int row = kDemoRow;
        while (row < 0 && strcmp(factoryProjectName(row - kDemoRow), "NIGHT MAP")) ++row;
        toRow(*r->ui, row);
        r->key(Key::Ok);
        wait(*r, 100);
        bars(*r, 6);
        const std::string how = playing ? "playing" : "stopped";
        ok(!strcmp(r->pj->name, "NIGHT MAP") && r->tp.playing, "NIGHT MAP is loaded " + how + ": " + r->pj->name);
        ok(foundIn(*r).empty(), "a Starter with MODAL and FM, loaded " + how + ", finds nothing");
        makeSound(r->sound(0), core::unit::Modal, engines::paramsOf);
        for (int l = 1; l < kLanes; ++l)
            if (r->sound(l).engine != core::unit::Modal) makeSound(r->sound(l), core::unit::Modal, engines::paramsOf);
        bars(*r, 5);
        ok(foundIn(*r).count(BUOY), "until the player puts another lane on MODAL");
    }
}

void keysAlone() {
    uint32_t seed = 7;
    Rig r;
    dealDemo(*r.pj);
    r.ui->startedOn({(int16_t)kDemoRow, false});
    bars(r, 1);
    const Key safe[] = {Key::Osc1, Key::Sub,  Key::ModK, Key::Rec,  Key::Left,  Key::Right,
                        Key::Up,   Key::Down, Key::Lane, Key::Fill, Key::StepK, Key::Info};
    for (int i = 0; i < 400; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const int k = (int)(seed >> 16) % 24;
        if (k < 12) r.key(safe[k]);
        else {
            r.ui->layerDown(k % kLanes);
            r.ui->layerUp(k % kLanes);
        }
        bars(r, 0.1);
    }
    const std::set<int> got = foundIn(r);
    ok(got.empty(), "keys alone find nothing: " + names(got));
}

void theFile() {
    Finds f;
    f.parse(
        "7 PORCH LIGHT\n200 A LATER THING\n0 NO\nrubbish\n6\n999 NO\n7 AGAIN\n2 A NAME THAT IS MUCH TOO LONG TO BE ONE\n5 LAST");
    Str<Finds::kText> t;
    f.print(t);
    ok(std::string(t.c_str()) == "7 PORCH LIGHT\n200 A LATER THING\n2 A NAME THAT IS \n5 LAST\n",
       std::string("what can be read is kept, a later build's too: ") + t.c_str());
    ok(!f.due(), "reading asks for no write");
    std::string full;
    for (int i = 1; i < 256; ++i) full += std::to_string(i) + " ABCDEFGHIJKLMNO\n";
    Finds g;
    g.parse(full.c_str());
    g.print(t);
    ok(t.size() < Finds::kText - 1 && std::count(t.s, t.s + t.size(), '\n') == Finds::kKept,
       "a full file fits its room");
}

void theTable() {
    std::set<int> ids;
    for (int i = 0; i < kFinds; ++i) ok((int)kFindRows[i].place == i / kFindsAPlace, "a place's things stand together");
    for (const FindRow& r : kFindRows) {
        ok(ids.insert(r.id).second && r.id > 0, std::string(r.name) + " has its own id");
        ok((int)strlen(r.hint) <= kHintMax, std::string(r.name) + "'s hint fits");
        bool there = !r.page;
        for (int v = 0; r.page && v < kViewCount; ++v) {
            there = there || !strcmp(kViews[v].name, r.page);
            for (int f = 0; f < facesOf(kViews[v].place, core::unit::Prism); ++f)
                there = there || !strcmp(faceOf(kViews[v].place, core::unit::Prism, f).name, r.page);
        }
        ok(there, std::string(r.name) + " names a page there is: " + (r.page ? r.page : ""));
    }
}

// ---- the page
using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, size_t* used = nullptr) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows)
        cv.raster(&px[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
    ok(!cv.overflowed(), "the page fits its list");
    if (used) *used = cv.used();
    return px;
}
std::string keep;   // a folder to write the shots to (the first argument)
void write(const std::string& name, const Shot& px) {
    if (keep.empty()) return;
    std::ofstream f(keep + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
    for (const uint16_t p : px) {
        f.put((char)((p >> 11) * 255 / 31));
        f.put((char)((p >> 5 & 63) * 255 / 63));
        f.put((char)((p & 31) * 255 / 31));
    }
}
// pixels, between the knobs and the pill
int differ(const Shot& a, const Shot& b, int x0 = 0, int y0 = 60, int x1 = gfx::kWidth, int y1 = 440) {
    int n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n;
}
void toFinds(Rig& r) {
    r.ui->debugFirstPages();
    r.shiftKey(Key::Glob);
}
std::unique_ptr<Rig> opened(const std::string& file) {
    auto r = std::make_unique<Rig>();
    r->sv.finds = file;
    r->ui->readControllers();
    toFinds(*r);
    wait(*r, 1500);
    return r;
}
std::string all(int but = -1) {
    std::string s;
    for (int i = 0; i < kFinds; ++i)
        if (i != but) s += std::to_string(kFindRows[i].id) + " NIGHT BUS\n";
    return s;
}

// from the shore
void goTo(Rig& r, int place) {
    for (int i = 0; i < 8; ++i) r.ui->turn(0, -1);
    for (int i = 0; i <= place; ++i) r.ui->turn(0, 1);
    wait(r, 1500);
}

void aPlace(int place) {
    const int first = place * kFindsAPlace;
    const std::string where = std::to_string(place) + "_";
    auto none = opened(""), full = opened(all()),
         some = opened(std::to_string(first + 2) + " VELVET\n" + std::to_string(first + 8) + " PORCH LIGHT\n" +
                       std::to_string(first + 3) + " NIGHT BUS\n");
    ok(none->ui->onFinds() && none->ui->face() == none->ui->faces() - 2,
       "FINDS is nine dots and top M, and CREDITS after it");
    for (Rig* r : {none.get(), full.get(), some.get()}) goTo(*r, place);
    ok(none->ui->findsPage().picked() == first, "PLACE goes there");
    size_t used = 0;
    const Shot empty = shot(*none);
    write(where + "none", empty);
    write(where + "some", shot(*some));
    const Shot whole = shot(*full, &used);
    write(where + "full", whole);
    printf("  FINDS, place %d with all of it found: %zu bytes of display list\n", place, used);
    ok(used < gfx::kFrameArenaBytes / 2, "and well within the board's");
    {
        int most = 0;
        for (int k = 0; k < 20; ++k) {
            wait(*none, 500);
            most = std::max(most, differ(empty, shot(*none)));
        }
        ok(most > 0 && most < 1000, "with nothing found only the water moves: " + std::to_string(most) + " pixels");
    }
    // FIND picks each thing, and three bars plays it; there it is, and it moves at once
    for (int k = 0; k < kFindsAPlace; ++k) {
        const int i = first + k;
        const std::string n = kFindRows[i].name;
        for (Rig* r : {none.get(), full.get()}) {
            if (k) r->ui->turn(1, 1);
            r->key(Key::Ok);
        }
        ok(none->ui->findsPage().picked() == i && full->ui->findsPage().picked() == i, "FIND picks " + n);
        const Shot dim = shot(*none), lit = shot(*full);
        ok(differ(dim, lit) > 200, n + " found is another picture");
        ok(k == 0 || differ(dim, empty) > 60, n + " picked has its outline");
        write(where + "dim_" + n, dim);
        Shot was = lit;
        int moved = 0;
        for (int j = 0; j < 20; ++j) {
            wait(*full, 100);
            const Shot now = shot(*full);
            moved += differ(was, now) > 0;
            was = now;
        }
        ok(moved > 3, n + " moves at once: " + std::to_string(moved));
        ok(gfx::Canvas::measure(gfx::fonts::kMono400_16, kFindRows[i].hint) <= 365, n + "'s hint fits its plate");
    }
    {
        Shot was = shot(*full);
        int most = 0;
        for (int hour = 0; hour < 3; ++hour) {
            full->sv.now += 3600000;
            was = shot(*full);
            for (int k = 0; k < 60; ++k) {
                wait(*full, 40);
                const Shot now = shot(*full);
                const int d = differ(was, now);
                most = d > most ? d : most;
                was = now;
            }
        }
        ok(most < 45000, "from one picture to the next only what moves changes: " + std::to_string(most));
        write(where + "later", was);
    }
    {
        for (int i = 0; i < 12; ++i) full->ui->turn(1, -1);
        ok(full->ui->findsPage().picked() == first, "FIND stops at the first");
        for (int i = 0; i < 12; ++i) full->ui->turn(1, 1);
        ok(full->ui->findsPage().picked() == first + kFindsAPlace - 1, "and at the last");
    }
}

void theShore() {
    auto none = opened(""), some = opened("5 VELVET\n9 PORCH LIGHT\n21 NIGHT BUS\n28 RINK\n"), full = opened(all());
    ok(none->ui->findsPage().onShore(), "FINDS opens on the shore");
    size_t used = 0;
    const Shot dark = shot(*none);
    write("shore_none", dark);
    write("shore_some", shot(*some));
    write("shore_full", shot(*full, &used));
    printf("  FINDS, the shore with every light on: %zu bytes of display list\n", used);
    ok(used < gfx::kFrameArenaBytes / 2, "and well within the board's");
    std::set<std::pair<int, int>> places;
    for (int i = 0; i < kFinds; ++i) {
        const std::string n = kFindRows[i].name;
        auto one = opened(std::to_string(kFindRows[i].id) + " NIGHT BUS\n"), nothing = opened("");
        // the line round the picked one is elsewhere, or on it in both
        for (Rig* r : {one.get(), nothing.get()}) r->ui->turn(1, i ? -1 : 1);
        const Shot lit = shot(*one), was = shot(*nothing);
        int x0 = gfx::kWidth, x1 = -1, y0 = gfx::kHeight, y1 = -1;
        for (int y = 60; y < 440; ++y)
            for (int x = 0; x < gfx::kWidth; ++x)
                if (lit[(size_t)y * gfx::kWidth + x] != was[(size_t)y * gfx::kWidth + x]) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        ok(x1 >= x0 && x1 - x0 < 90 && y1 - y0 < 90, n + " is one light on the shore");
        ok(places.insert({(x0 + x1) / 2, (y0 + y1) / 2}).second, n + "'s light is nobody else's");
        ok(none->ui->findsPage().picked() == i, n + " is where FIND is after " + std::to_string(i) + " steps");
        const Shot at = shot(*none);
        none->ui->turn(1, 1);
        ok(i == kFinds - 1 || differ(at, shot(*none)) > 20, n + " picked has a line round it");
    }
    ok(none->ui->findsPage().picked() == kFinds - 1, "FIND stops at the last");
    // PLACE and three bars open a place, and PLACE comes back with the same thing picked
    for (int p = 0; p < (int)FindPlace::Count; ++p) {
        for (int i = 0; i < kFinds; ++i) some->ui->turn(1, -1);
        for (int i = 0; i < p * kFindsAPlace; ++i) some->ui->turn(1, 1);
        some->key(Key::Ok);
        const int row = some->ui->findsPage().picked();
        ok(!some->ui->findsPage().onShore() && (int)kFindRows[row].place == p,
           "three bars opens place " + std::to_string(p + 1));
        for (int i = 0; i <= p; ++i) some->ui->turn(0, -1);
        ok(some->ui->findsPage().onShore(), "and PLACE goes back to the shore");
    }
    some->ui->layerDown(1);
    some->ui->layerUp(1);
    ok(some->ui->findsPage().onShore() && some->ui->sel() == 1, "a lane key is its lane, as on every page");
    int stops = 0;
    for (; stops < 9 && (stops == 0 || !some->ui->findsPage().onShore()); ++stops)
        some->ui->turn(0, stops < 4 ? 1 : -1);
    ok(stops == 8, "PLACE goes from the shore through the four and back");
}

void theCredits() {
    auto r = opened("");
    const CreditsMode& page = r->ui->credits();
    r->key(Key::Right);
    ok(r->ui->onCredits() && page.who() == -1, "CREDITS is the page after FINDS, and opens on the word");
    wait(*r, 500);
    write("credits_title", shot(*r));
    const uint32_t began = r->sv.now;
    int most = 0;
    for (int i = 0; i < kThankCount; ++i) {
        for (int k = 0; k < 500 && page.who() < i; ++k) wait(*r, 20);
        ok(page.who() == i && page.out(i) && (i == kThankCount - 1 || !page.out(i + 1)),
           std::string(kThanks[i].name) + " has a boat, in turn");
        ok(gfx::Canvas::measure(gfx::fonts::kDisplay600_16, kThanks[i].knob, 0) < 132,
           std::string(kThanks[i].knob) + " fits its knob");
        ok(gfx::Canvas::measure(gfx::fonts::kDisplay700_22, kThanks[i].name, 15) <= 384 &&
               gfx::Canvas::measure(gfx::fonts::kMono400_16, kThanks[i].what) <= 384,
           std::string(kThanks[i].name) + " fits its bubble, beside another");
        int up = 0;
        for (int b = 0; b < kThankPlaces; ++b) {
            const auto& one = page.bubble(b);
            up += one.who >= 0 && one.leftMs(r->sv.now) > 0;
            ok(one.who <= i, "no bubble comes before its turn");
            ok(one.who < 0 || one.leftMs(r->sv.now) == 0 || kThanks[one.who].part == kThanks[i].part,
               "no bubble stands under another part's heading");
        }
        if (up > most) most = up;
        if (i % 5 == 4 || i == kThankCount - 1) {
            wait(*r, 420);
            write("credits_" + std::to_string(i), shot(*r));
        }
    }
    ok(most == kThanksAtOnce, "as many bubbles as there is room for are up together");
    ok(r->sv.now - began < 45000, "YOU comes within 45 seconds");
    ok(page.allOut(), "every boat is out");
    wait(*r, 12000);
    for (int b = 0; b < kThanksAtOnce; ++b)
        ok(page.bubble(b).leftMs(r->sv.now) == 0, "the others have made way for the last");
    size_t used = 0;
    write("credits_end", shot(*r, &used));
    ok(page.who() == kThankCount - 1, "and the last stays");
    ok(used < gfx::kFrameArenaBytes / 2, "all of them well within the board's list");
    r->ui->turn(0, -1);
    ok(page.who() == kThankCount - 2 && page.out(kThankCount - 1),
       "THANKS goes back to a name, and its boat stays out");
    r->key(Key::Left);
    ok(r->ui->onFinds() && r->ui->findsPage().onShore(), "and back is FINDS");
    r->key(Key::Right);
    r->key(Key::Ok);
    r->key(Key::Ok);
    ok(page.who() == 1 && page.out(0) && page.out(1) && !page.out(2),
       "opened again they are ashore, and three bars sends the next at once");
    r->ui->layerDown(9);
    r->ui->layerUp(9);
    ok(page.who() == 1 && r->ui->sel() == 9, "a lane key is its lane, as on every page");
    wait(*r, 3000);
    ok(page.out(2) && page.out(3), "the ones after them still go, by themselves");
    r->key(Key::Lane);
    r->shiftKey(Key::Glob);
    if (!r->ui->onCredits()) r->key(Key::Right);
    r->ui->turn(0, kThankCount);
    ok(page.who() == kThankCount - 1, "THANKS turned to the end shows the last");
    r->shiftKey(Key::Glob);
    wait(*r, 3000);
    r->shiftKey(Key::Glob);
    r->key(Key::Right);
    ok(r->ui->onCredits() && page.who() == -1 && !page.out(0), "opened again, it starts over");
    for (int i = 0; i < kThankCount; ++i) r->ui->turn(0, 1);
    for (int i = 1; i < kThankCount; ++i)
        ok(page.outMs(i - 1, r->sv.now + 30000) == page.outMs(i, r->sv.now + 30000) + 300,
           "and swept, the boats still go one behind the other");
    ok(r->sv.findsWrites == 0, "nothing of it goes to the card");
}

void thePage() {
    theShore();
    theCredits();
    for (int p = 0; p < (int)FindPlace::Count; ++p) aPlace(p);
    {
        auto r = plain();
        does(*r, BUOY);
        bars(*r, 5);
        toFinds(*r);
        r->key(Key::Stop);
        for (int i = 0; i < 100 && toast(*r).find("FOUND") == std::string::npos; ++i) wait(*r, 20);
        ok(r->ui->onFinds() && r->ui->findsPage().onShore() && toast(*r) == "BUOY FOUND",
           "the buoy is told on the shore: " + toast(*r));
        const Shot told = shot(*r);
        write("told", told);
        while (!toast(*r).empty()) wait(*r, 20);
        const int moved = differ(told, shot(*r), 330, 335, 600, 442);
        // the lid of a toast is over 5,000
        ok(moved < 1500, "and its words lie clear of you and Fern: " + std::to_string(moved) + " pixels moved there");
    }
    {
        auto r = plain();
        does(*r, BUOY);
        bars(*r, 5);
        ok(foundIn(*r) == std::set<int>{BUOY}, "the buoy is found");
        toFinds(*r);
        const uint32_t now = r->sv.now;
        const FindsMode& page = r->ui->findsPage();
        ok(page.onShore() && page.picked() == BUOY && page.fresh(BUOY, now) > 0.9f &&
               page.fresh(BUOY, now + 2000) == 0.0f,
           "its light comes on on the shore, picked, when FINDS is opened");
        wait(*r, 3000);
        r->key(Key::Ok);
        const uint32_t then = r->sv.now;
        ok(!page.onShore() && page.picked() == BUOY && page.shown(BUOY, then) < 0.2f &&
               page.shown(BUOY, then + 1000) == 1.0f,
           "and it comes up on the beach once that is opened");
        wait(*r, 1500);
        r->ui->turn(0, -1);
        r->ui->turn(0, 1);
        ok(page.shown(BUOY, r->sv.now) == 1.0f, "once");
    }
}

}   // namespace

int main(int argc, char** argv) {   // finds_test [folder for pictures of the page]
    if (argc > 1) keep = argv[1];
    theTable();
    theFile();
    thePage();
    eachOnce();
    notForNothing();
    toItsEnd();
    keysAlone();
    songsAlone();
    songsLoaded();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
