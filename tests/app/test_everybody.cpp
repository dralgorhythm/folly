// Nine dots means everybody, on every page: each key that has a job for all ten lanes or the whole song is pressed with
// nine dots on every page of every key, stopped and playing, and does that same job. Then the break: all ten out on the
// bar line and back, over mutes, FILL and Worlds, and nothing written.
//   ctest --test-dir tests/build -R '^everybody$'
#include <stdio.h>

#include <string>

#include "app/ProjectMark.h"
#include "ScreenStates.h"

using namespace app;

namespace {
int fails = 0, checks = 0;
void ok(bool b, const std::string& what) {
    ++checks;
    if (!b) {
        printf("FAIL %s\n", what.c_str());
        ++fails;
    }
}

struct Hands : Rig {
    void rest(int ms = 400) {
        if (tp.playing) play(ms * 375 / 1000);
        else
            for (int i = 0; i < ms / 20; ++i) {
                sv.now += 20;
                ui->tick();
            }
    }
    void press(Key k) {
        key(k);
        rest();
    }
    void all(Key k) {
        ui->keyDown(Key::Shift);
        key(k);
        ui->keyUp(Key::Shift);
        rest();
    }
    void bar() {
        const int to = (tp.gstep / cap::kStepsPerBar + 1) * cap::kStepsPerBar;
        for (int i = 0; i < 20000 && tp.playing && tp.gstep < to; ++i) play(8);
        play(8);
    }
    uint32_t mark() { return projectMark(ui->clean()); }
    std::string said() { return ui->toast() ? ui->toast() : ""; }
    bool open(const ViewRow& row, int face, bool playing) {
        makeDemo(*pj);
        rowSlotInsert(*pj, 0, 0);
        press(Key::Lane);
        if (playing) {
            press(Key::Play);
            bar();
        }
        if (!openFace(row, face)) return false;
        rest();
        return true;
    }
};

// `page`: it opens one, so on that page it goes back
struct Job {
    const char* name;
    Key key;
    bool (*done)(Hands&);
    bool page = true;
};
const Job kJobs[] = {
    // whatever page it is pressed on
    {"L: the song", Key::Lane, [](Hands& r) { return r.ui->place() == Place::Song; }},
    {"D: kits", Key::PartK, [](Hands& r) { return r.ui->mode() == Mode::Browse && r.ui->browseKits(); }},
    {"top right M: finds", Key::Glob, [](Hands& r) { return r.ui->onFinds(); }},
    {"top right F: the sockets", Key::File, [](Hands& r) { return r.ui->onWires(); }},
    {"FILTER of everything", Key::Grit,
     [](Hands& r) { return r.ui->wholeMix() && r.ui->mixPages().page() == MixPages::Filter; }},
    {"the shared effects", Key::ModK,
     [](Hands& r) { return r.ui->wholeMix() && r.ui->mixPages().page() == MixPages::SendA; }},
    {"the whole mix", Key::Mixer,
     [](Hands& r) { return r.ui->wholeMix() && r.ui->mixPages().page() == MixPages::Whole; }},
    {"the mix's movers", Key::Amp, [](Hands& r) { return r.ui->wholeMix() && r.ui->place() == Place::Movers; }},
    {"STEPS: the keys", Key::Sub, [](Hands& r) { return r.ui->keysAre() == KeysAre::Steps; }, false},
    {"NOTES: the keys", Key::Osc2, [](Hands& r) { return r.ui->keysAre() == KeysAre::Notes; }, false},
    {"HARMONY: the keys", Key::Info, [](Hands& r) { return r.ui->keysAre() == KeysAre::Chords; }, false},
    {"REC: sound", Key::Rec,
     [](Hands& r) { return r.ui->mode() == Mode::Record || r.said().find("REC") != std::string::npos; }, false},
    {"C: the Ground", Key::Copy, [](Hands& r) { return r.ui->clipboard().hasPattern(); }, false},
    {"PLAY: the song", Key::Play, [](Hands& r) { return r.tp.songPlaying || r.tp.rowNext == RowNext::Song; }, false},
    {"three bars: saved", Key::Ok, [](Hands& r) { return !r.sv.card[0].empty(); }, false},
    {"M: the break", Key::Mute,
     [](Hands& r) {
         return r.tp.playing ? r.tp.breakWant == (1u << kLanes) - 1u : !r.ui->breaking() && !r.said().empty();
     },
     false},
    {"the ring: asks for the Ground", Key::Clear,
     [](Hands& r) {
         if (groundEmpty(*r.pj, r.pj->grounds[r.tp.pat])) return false;
         r.all(Key::Clear);
         return groundEmpty(*r.pj, r.pj->grounds[r.tp.pat]);
     },
     false},
    {"the dot: a Ground of what was played", Key::Add,
     [](Hands& r) {
         return !r.tp.playing || r.said().find("KEPT") != std::string::npos ||
             r.said().find("GROUND") != std::string::npos;
     },
     false},
};

void everyPage() {
    int pages = 0;
    for (int v = 0; v < kViewCount; ++v)
        for (int face = 0; face < 8; ++face) {
            if (kViews[v].place == Place::Rec) continue;   // (a page to fill in: its keys are its own)
            {
                Hands r;
                if (!r.open(kViews[v], face, false)) break;
            }
            ++pages;
            for (const bool playing : {false, true})
                for (const Job& j : kJobs) {
                    Hands r;
                    r.open(kViews[v], face, playing);
                    const ViewRow& on = viewOf(r.ui->keyPlace());
                    const bool there = j.page && on.key == j.key && (on.behind || r.ui->wholeMix());
                    r.all(j.key);
                    ok(j.done(r) != there,
                       std::string(kViews[v].name) + " page " + std::to_string(face + 1) +
                           (playing ? ", playing" : "") + ", nine dots + " + j.name + "   [" + r.said() + "]");
                }
        }
    ok(pages > 30, "every page was opened: " + std::to_string(pages));
}

// C, then P: into the next empty Ground, never over one, and there. One UNDO.
void groundsOn() {
    for (const Place p : {Place::Home, Place::Mix, Place::Step, Place::Memory}) {
        Hands r;
        r.open(viewOf(p), 0, false);
        const std::string at = std::string("on ") + viewOf(p).name;
        int first = 0;
        while (first < kGrounds && !groundEmpty(*r.pj, r.pj->grounds[first])) ++first;
        const uint32_t song = r.mark();
        r.all(Key::Copy);
        ok(r.mark() == song, at + ": C writes nothing");
        r.all(Key::Paste);
        ok(r.tp.pat == first && !groundEmpty(*r.pj, r.pj->grounds[first]),
           at + ": P fills the first empty Ground, and goes there: " + std::to_string(r.tp.pat + 1));
        r.press(Key::SongK);
        ok(r.mark() == song, at + ": one UNDO");
    }
}

int shown(Hands& r) {
    int n = 0;
    for (int g = 0; g < kGrounds; ++g) n += !groundEmpty(*r.pj, r.pj->grounds[g]);
    return n;
}

// UNDO of a Ground made on the way: the band goes back to the one before, and never plays an empty one
void groundsBack() {
    for (const Key made : {Key::Paste, Key::Add})
        for (const bool stops : {false, true}) {
            Hands r;
            r.open(viewOf(Place::Home), 0, true);
            const std::string at = std::string(made == Key::Paste ? "P" : "the dot") + (stops ? ", then STOP" : "");
            for (int i = 0; i < 9; ++i) r.bar();
            const int from = r.tp.pat, had = shown(r);
            r.all(Key::Copy);
            r.all(made);
            const int to = r.tp.nextPat;
            for (int i = 0; i < 9 && r.tp.pat == from; ++i) r.bar();
            ok(to >= 0 && r.tp.pat == to && shown(r) == had + 1, at + ": the new Ground plays");
            r.key(Key::SongK);
            r.ui->tick();
            ok(shown(r) == had + 1 && r.said().find("BACK TO GROUND") != std::string::npos,
               at + ", UNDO: it plays on to the line: " + r.said());
            if (stops) r.press(Key::Stop);
            else r.bar();
            r.rest(100);
            ok(r.tp.pat == from && shown(r) == had && (stops || r.tp.playing),
               at + ", UNDO: back where the hand was, and it is gone");
            if (stops) continue;
            r.all(Key::SongK);
            ok(shown(r) == had + 1 && r.tp.pat == from, at + ", REDO: it is there again");
        }
    Hands r;
    r.open(viewOf(Place::Home), 0, false);
    const int had = shown(r);
    r.all(Key::Copy);
    r.ui->keyDown(Key::Shift);
    r.key(Key::Paste);
    r.sv.now += 60;
    r.key(Key::Paste);
    r.ui->keyUp(Key::Shift);
    r.rest();
    ok(shown(r) == had + 1, "a bounced P makes one Ground");
    r.all(Key::Paste);
    r.press(Key::SongK);
    r.press(Key::SongK);
    ok(shown(r) == had && r.tp.pat == 0, "two made, two UNDOs: back on the first");
}

// Nothing is written over by a key nobody aimed at it
void saves() {
    Hands r;
    r.open(viewOf(Place::Memory), 0, false);
    toRow(*r.ui, kCardSlots);
    r.all(Key::Ok);
    ok(!r.sv.card[0].empty() && r.ui->slot() == 0,
       "on EXPORT's row the song goes where it would from any page: " + r.said());
    r.pj->bpm = 99;
    r.all(Key::Ok);
    ok(r.said().find("SAVED: ") != std::string::npos && !r.sv.before[0].empty(),
       "its own earlier save, changed since: that one stays as the save before: " + r.said());
    r.rest(7000);
    const std::string was((const char*)r.sv.card[0].data(), r.sv.card[0].size());
    const auto same = [&] { return was == std::string((const char*)r.sv.card[0].data(), r.sv.card[0].size()); };
    r.press(Key::Ok);
    r.press(Key::Ok);
    ok(same(), "a question nobody answered is over: three bars alone writes nothing");
    if (r.ui->mode() != Mode::ProjectM) r.press(Key::File);
    makeDemo(*r.pj);
    toRow(*r.ui, 1);
    r.all(Key::Ok);
    toRow(*r.ui, 0);
    r.all(Key::Ok);
    ok(same() && r.said().find("REPLACES") != std::string::npos, "over another song it asks: " + r.said());
    r.press(Key::Mixer);
    r.press(Key::File);
    toRow(*r.ui, 0);
    r.ui->keyDown(Key::Shift);
    r.key(Key::Ok);
    r.sv.now += 200;
    r.key(Key::Ok);
    ok(same(), "a double tap is no answer");
    r.sv.now += 400;
    r.key(Key::Ok);
    r.ui->keyUp(Key::Shift);
    ok(!same(), "a press after it is");
}

int heard(Hands& r) {
    int n = 0;
    for (int l = 0; l < kLanes; ++l) n += r.ui->laneHeard(l);
    return n;
}
uint32_t lastHit(Hands& r) {
    uint32_t at = 0;
    for (int l = 0; l < kLanes; ++l) at = at > r.tp.hitAtMs[l] ? at : (uint32_t)r.tp.hitAtMs[l];
    return at;
}

void theBreak() {
    constexpr uint16_t kAll = (1u << kLanes) - 1u;
    Hands r;
    r.open(viewOf(Place::Home), 0, true);
    const int all = heard(r);
    const uint32_t song = r.mark();
    r.all(Key::Mute);
    ok(all > 5 && !r.tp.breakOut && heard(r) == all, "the bar plays on to its end");
    r.bar();
    ok(r.tp.breakOut == kAll && !heard(r), "all ten are out from the line on");
    r.rest(100);
    const uint32_t from = r.sv.now;
    r.ui->keyDown(Key::Fill);
    r.bar();
    r.bar();
    r.ui->keyUp(Key::Fill);
    ok(lastHit(r) < from, "and not one plays, under FILL and with Worlds on the lanes");
    ok(r.mark() == song, "nothing is written");
    r.ui->keyDown(Key::Mute);
    r.ui->layerDown(0);
    r.ui->layerUp(0);
    r.ui->keyUp(Key::Mute);
    r.bar();
    ok(r.tp.breakOut == (kAll & ~(1u)) && r.ui->laneHeard(0), "M held and lane 1: that one is back, alone");
    r.press(Key::Mute);
    r.bar();
    ok(!r.ui->breaking() && heard(r) == all, "M: everybody");
    r.press(Key::Mute);
    r.bar();
    ok(laneMuted(*r.pj, r.tp, r.ui->sel()) && heard(r) == all - 1, "after it M is the lane's mute again");
    r.all(Key::Mute);
    r.bar();
    r.press(Key::SongK);
    r.bar();
    ok(!r.ui->breaking() && heard(r) == all - 1, "UNDO ends it, and a lane you muted stays muted");
    r.all(Key::Mute);
    r.all(Key::Mute);
    r.bar();
    ok(heard(r) == all - 1, "twice before the line: nothing happens");
    r.all(Key::Mute);
    r.bar();
    r.press(Key::Stop);
    ok(!r.ui->breaking(), "STOP ends it");
    r.all(Key::Mute);
    ok(!r.ui->breaking(), "stopped, there is none to have");
}
}   // namespace

int main() {
    everyPage();
    groundsOn();
    groundsBack();
    saves();
    theBreak();
    printf("everybody: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
