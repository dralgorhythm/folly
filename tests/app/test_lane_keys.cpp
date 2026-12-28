// The ten lane keys are the lanes, on every page. Every key on every page of every key, stopped and playing, with REC
// and without: a plain press picks the lane and plays it (on the mix it only picks, but for SCOPE), nine dots and a
// press picks it in silence, and neither writes anything without REC. They change only while another key is held, or
// when nine dots with STEPS, the fork, I or the wave turns them: on any page, which stays, until the same again or
// HOME.
//   ctest --test-dir tests/build -R '^lane_keys$'
#include <stdio.h>

#include <string>

#include "app/KeyMap.h"
#include "app/LedRules.h"
#include "app/ProjectMark.h"
#include "app/StepNote.h"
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
        for (int i = 0; i < ms / 20; ++i) {
            sv.now += 20;
            ui->tick();
        }
    }
    void press(Key k) {
        key(k);
        rest();
    }
    void with(Key held, Key k) {
        ui->keyDown(held);
        key(k);
        ui->keyUp(held);
        rest();
    }
    // the lane that was struck since the last look, 1 to 10; 0: none; 99: something else, or more than one
    int struck() {
        int got = 0;
        for (LiveHit h; tp.live.pop(h);) {
            if (h.up) continue;
            got = got || h.lane >= cap::kLanes || h.notch != kLiveBase ? 99 : h.lane + 1;
        }
        return got;
    }
    void lane(int i) {
        ui->layerDown(i);
        ui->layerUp(i);
    }
    uint32_t mark() { return projectMark(ui->clean()); }
};

std::string nameOfPage(const ViewRow& row, int face, bool playing) {
    return std::string(row.name) + " page " + std::to_string(face + 1) + (playing ? ", playing" : "");
}

bool open(Hands& r, const ViewRow& row, int face, bool playing) {
    makeDemo(*r.pj);
    r.press(Key::Lane);
    if (playing) r.play(40);
    if (!r.openFace(row, face)) return false;
    r.rest();
    r.struck();
    return true;
}

void page(const ViewRow& row, int face, bool playing) {
    for (int i = 0; i < cap::kLanes; ++i) {
        Hands r;
        if (!open(r, row, face, playing)) return;
        const std::string who = nameOfPage(row, face, playing) + ": key " + std::to_string(i + 1);
        const Place at = r.ui->place();
        const uint32_t song = r.mark();
        const bool mix =
            (r.ui->mode() == Mode::Mixer && r.ui->mixPages().page() != MixPages::Scope) || r.ui->wholeMix();
        r.lane(i);
        const int heard = r.struck();
        ok(r.ui->sel() == i, who + " picks its lane");
        ok(heard == (mix ? 0 : i + 1),
           who + (mix ? " is silent" : " plays its lane") + ", not " + std::to_string(heard));
        ok(r.ui->place() == at && r.mark() == song, who + " changes nothing else");
        ok(leds::laneKeys(leds::ledView(*r.ui, r.sv.now)) >> i & 1 || r.ui->mode() == Mode::Movers, who + " is lit");
        const int next = (i + 3) % cap::kLanes;
        r.ui->keyDown(Key::Shift);
        r.lane(next);
        r.ui->keyUp(Key::Shift);
        ok(r.ui->sel() == next && !r.struck() && r.mark() == song,
           who + ", then another with nine dots: picked, and not a sound");
    }
}

// Turned on and off again with nine dots, on every page there is: the page never changes
void stays() {
    static constexpr struct {
        Key key;
        KeysAre are;
    } kTurns[] = {{Key::Sub, KeysAre::Steps}, {Key::Osc2, KeysAre::Notes}, {Key::Info, KeysAre::Chords}};
    for (int v = 0; v < kViewCount; ++v)
        for (int face = 0; face < 8; ++face)
            for (const bool playing : {false, true}) {
                if (kViews[v].place == Place::Rec) continue;
                for (const auto& t : kTurns) {
                    Hands r;
                    if (!open(r, kViews[v], face, playing)) break;
                    const Place at = r.ui->place();
                    const int on = r.ui->face();
                    const bool gold = r.ui->wholeMix();
                    const auto here = [&] {
                        return r.ui->place() == at && r.ui->face() == on && r.ui->wholeMix() == gold;
                    };
                    const std::string who =
                        nameOfPage(kViews[v], face, playing) + ": nine dots + " + app::keymap::capOf(t.key);
                    r.with(Key::Shift, t.key);
                    ok(here() && r.ui->keysAre() == t.are, who + " turns the keys, and the page stays");
                    const int was = r.ui->sel();
                    const bool stepsOwn = ownsSteps(r.ui->lane());
                    r.struck();
                    const uint32_t song = r.mark();
                    r.lane(2);
                    r.rest();
                    ok(r.ui->sel() == was && here(), who + ": a key picks no lane and opens nothing");
                    ok(t.are == KeysAre::Notes       ? r.struck() == 99
                           : t.are == KeysAre::Steps ? r.mark() != song || !stepsOwn
                                                     : r.mark() == song,
                       who + ": and it does what it says");
                    r.with(Key::Shift, t.key);
                    ok(here() && r.ui->keysAre() == KeysAre::Lanes, who + " again: lanes, and the page stays");
                }
            }
}

// Doors: from any page, if a World of the Ground has some
void doors() {
    for (const Place p : {Place::Home, Place::Excite, Place::Mix, Place::Step}) {
        Hands r;
        open(r, viewOf(p), 0, false);
        const std::string who = std::string(viewOf(p).name) + ": nine dots + the wave";
        for (WorldSetup& w : r.pj->grounds[r.tp.pat].worlds) w.type = core::kNoUnit;
        r.with(Key::Shift, Key::Osc1);
        ok(r.ui->place() == p && r.ui->keysAre() == KeysAre::Lanes, who + ", no World: nothing turns, the page stays");
        r.pj->grounds[r.tp.pat].worlds[1].type = core::unit::Switchyard;
        r.with(Key::Shift, Key::Osc1);
        ok(r.ui->place() == p && r.ui->keysAre() == KeysAre::Doors, who + ": its doors, and the page stays");
        r.with(Key::Shift, Key::Osc1);
        ok(r.ui->place() == p && r.ui->keysAre() == KeysAre::Lanes, who + " again: lanes, and the page stays");
        r.with(Key::Shift, Key::Osc1);
        r.pj->grounds[r.tp.pat].worlds[1].type = core::kNoUnit;
        r.rest();
        ok(r.ui->keysAre() == KeysAre::Lanes, who + ": the World gone, lanes");
    }
}

void turned() {
    static constexpr struct {
        Key key;
        KeysAre are;
        Place at;
    } kTurns[] = {{Key::Sub, KeysAre::Steps, Place::Step},
                  {Key::Osc2, KeysAre::Notes, Place::Notes},
                  {Key::Info, KeysAre::Chords, Place::Info}};
    for (const auto& t : kTurns)
        for (const bool playing : {false, true}) {
            const std::string who = std::string("nine dots + ") + viewOf(t.at).name + (playing ? ", playing" : "");
            const auto start = [&](Hands& r) {
                open(r, viewOf(Place::Home), 0, playing);
                r.with(Key::Shift, t.key);
            };
            {
                Hands r;
                start(r);
                ok(r.ui->keysAre() == t.are && r.ui->place() == Place::Home, who + ": its keys, on HOME");
                r.with(Key::Shift, t.key);
                ok(r.ui->keysAre() == KeysAre::Lanes && r.ui->place() == Place::Home, who + " again: lanes");
            }
            {
                Hands r;
                start(r);
                r.press(Key::Lane);
                ok(r.ui->keysAre() == KeysAre::Lanes, who + ", L: lanes");
                r.press(viewOf(t.at).key);
                ok(r.ui->keysAre() == KeysAre::Lanes, who + ", L, and its page again: still lanes");
            }
            {
                Hands r;
                start(r);
                r.press(Key::Mixer);
                r.press(viewOf(t.at).key);
                ok(r.ui->keysAre() == t.are, who + ": it goes along to other pages");
            }
            {
                Hands r;
                start(r);
                r.ui->keyDown(Key::Lane);
                r.rest();
                r.lane(2);
                r.ui->keyUp(Key::Lane);
                r.rest();
                ok(r.ui->keysAre() == t.are, who + ": L held for a Ground doesn't");
            }
            {
                Hands r;
                start(r);
                r.press(playing ? Key::Stop : Key::Play);
                ok(r.ui->keysAre() == t.are, who + ": nor does PLAY or STOP");
                r.press(Key::Rec);
                ok(r.ui->keysAre() == t.are, who + ": nor REC");
            }
            {
                Hands r;
                start(r);
                r.struck();
                r.ui->keyDown(Key::Mute);
                r.lane(4);
                r.ui->keyUp(Key::Mute);
                ok(!r.struck() && r.ui->keysAre() == t.are, who + ": M held has them meanwhile");
            }
            {   // the first key counts at once, with nine dots still down
                Hands r;
                open(r, viewOf(Place::Home), 0, playing);
                const int was = r.ui->sel();
                r.ui->keyDown(Key::Shift);
                r.key(t.key);
                r.lane(4);
                r.ui->keyUp(Key::Shift);
                ok(r.ui->sel() == was, who + ", not let go, and a key: no lane is picked");
            }
            if (t.are != KeysAre::Notes) {
                Hands r;
                start(r);
                r.struck();
                r.ui->keyDown(Key::Shift);
                r.lane(6);
                r.ui->keyUp(Key::Shift);
                ok(r.ui->sel() == 6 && !r.struck() && r.ui->keysAre() == t.are,
                   who + ": nine dots picks a lane in silence there too");
            }
        }
    Hands r;
    open(r, viewOf(Place::Excite), 0, false);
    r.with(Key::Shift, Key::Osc2);
    ok(r.ui->place() == Place::Excite && r.ui->keysOn(), "nine dots + the fork on EXCITE: the page stays");
    for (const Key k : {Key::Flt2, Key::Grit, Key::Amp, Key::ModK, Key::PartK, Key::Osc2, Key::Mixer}) {
        r.press(k);
        ok(r.ui->keysOn(), std::string("notes come along to ") + viewOf(r.ui->place()).name);
    }
}

void held() {
    {
        Hands r;
        open(r, viewOf(Place::Home), 0, false);
        const uint32_t song = r.mark();
        r.ui->keyDown(Key::Sub);
        r.rest();
        r.lane(2);
        ok(r.mark() != song && !r.struck() && r.ui->sel() == 0, "STEPS held: a step, and no lane");
        r.ui->keyUp(Key::Sub);
        r.rest();
        ok(r.ui->place() == Place::Home && r.ui->keysAre() == KeysAre::Lanes, "let go: HOME, and lanes");
    }
    {
        Hands r;
        open(r, viewOf(Place::Step), 0, false);
        const uint32_t song = r.mark();
        r.ui->keyDown(Key::Sub);
        r.lane(2);
        r.ui->keyUp(Key::Sub);
        r.rest();
        ok(r.mark() != song && r.ui->place() == Place::Step && r.ui->keysAre() == KeysAre::Lanes,
           "on STEPS too, and it stays there");
    }
    {
        Hands r;
        open(r, viewOf(Place::Excite), 0, false);
        r.ui->keyDown(Key::Osc2);
        r.rest();
        r.lane(2);
        ok(r.struck() == 99 && r.ui->sel() == 0 && r.ui->place() == Place::Excite,
           "the fork held on EXCITE: a note, over its own knobs");
        r.ui->keyUp(Key::Osc2);
        r.rest();
        ok(r.ui->place() == Place::Excite && r.ui->keysAre() == KeysAre::Lanes, "let go: still EXCITE, and lanes");
        r.press(Key::Osc2);
        ok(r.ui->place() == Place::Notes, "tapped, the fork opens NOTES");
    }
    {
        Hands r;
        open(r, viewOf(Place::Deck), 0, false);
        r.ui->keyDown(Key::Glob);
        r.lane(1);
        ok(r.tp.cards.idAt(CardSlot::When) || r.tp.cards.idAt(CardSlot::What) || r.tp.cards.idAt(CardSlot::Where) ||
               !r.pj->hand[1],
           "top M held: a card");
        r.ui->keyUp(Key::Glob);
    }
}

// What is written: nothing without REC but steps
void written() {
    for (const bool rec : {false, true}) {
        Hands r;
        open(r, viewOf(Place::Info), 0, false);
        const uint32_t song = r.mark();
        if (rec) r.press(Key::Rec);
        r.with(Key::Shift, Key::Info);
        r.lane(3);
        ok((r.mark() != song) == rec,
           rec ? "a chord with REC on, stopped: written" : "a chord without REC: heard, not written");
        r.lane(8);
        r.lane(9);
        ok(
            r.pj->key == Hands().pj->key ||
                r.pj->key ==
                    [] {
                        Hands d;
                        makeDemo(*d.pj);
                        return d.pj->key;
                    }(),
            "keys 9 and 10 leave the song's key alone");
    }
    for (const Place p : {Place::Home, Place::World, Place::Memory, Place::Step}) {
        Hands r;
        open(r, viewOf(p), 0, true);
        r.press(Key::Rec);
        r.struck();
        r.ui->layerDown(2);
        LiveHit h;
        ok(r.tp.live.pop(h) && h.lane == 2 && h.rec,
           std::string("REC on, playing: a lane is recorded on ") + viewOf(p).name);
        ok(r.ui->recWritesHere(), std::string("and the strip says so on ") + viewOf(p).name);
    }
}

// A note under a finger while the ten keys turn to something else: its key up still ends it, on its own lane
void letGo() {
    static constexpr struct {
        Key key;
        const char* name;
    } kThen[] = {{Key::Sub, "STEPS"}, {Key::Mixer, "MIX"},  {Key::Osc2, "NOTES"}, {Key::Info, "HARMONY"},
                 {Key::Glob, "HAND"}, {Key::Lane, "L"},     {Key::Rec, "REC"},    {Key::Stop, "STOP"},
                 {Key::Play, "PLAY"}, {Key::Spare, "KNOBS"}};
    for (const bool playing : {false, true})
        for (const bool rec : {false, true})
            for (const auto& then : kThen)
                for (const bool dots : {false, true}) {
                    Hands r;
                    open(r, viewOf(Place::Home), 0, playing);
                    r.with(Key::Shift, Key::Osc2);
                    if (rec) r.press(Key::Rec);
                    r.struck();
                    r.ui->layerDown(3);
                    LiveHit down, up;
                    const std::string who = std::string("a note held, then ") + (dots ? "nine dots + " : "") +
                        then.name + (rec ? ", REC" : "") + (playing ? ", playing" : "");
                    if (!r.tp.live.pop(down) || down.key == LiveHit::kNoKey) {
                        ok(false, who + ": it sounds until the key is up");
                        continue;
                    }
                    if (dots) r.with(Key::Shift, then.key);
                    else r.press(then.key);
                    r.ui->layerUp(3);
                    bool ended = false;
                    while (r.tp.live.pop(up)) ended |= up.up && up.key == down.key && up.lane == down.lane;
                    ok(ended, who + ": it ends");
                }
}
}   // namespace

int main() {
    int pages = 0;
    for (int v = 0; v < kViewCount; ++v)
        for (int face = 0; face < 8; ++face) {
            if (kViews[v].place == Place::Rec) continue;
            {
                Hands r;
                if (!open(r, kViews[v], face, false)) break;
            }
            ++pages;
            for (const bool playing : {false, true}) page(kViews[v], face, playing);
        }
    ok(pages > 30, "every page was opened: " + std::to_string(pages));
    stays();
    doors();
    turned();
    held();
    written();
    letGo();
    printf("lane_keys: %d checks on %d pages, %d failed\n", checks, pages, fails);
    return fails ? 1 : 0;
}
