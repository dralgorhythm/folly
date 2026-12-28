// Keys one hand holds while the other plays (app/KeyFeel.h).
#include <stdio.h>

#include "ScreenStates.h"
#include "app/KeyMap.h"

static int fails = 0;
static void ok(bool is, const char* what) {
    if (!is) {
        ++fails;
        printf("FAIL %s\n", what);
    }
}
void ok(bool is, const std::string& what) { ok(is, what.c_str()); }

namespace {
void wait(Rig& r, int ms) {
    for (int i = 0; i < ms; i += 10) {
        r.sv.now += 10;
        r.ui->tick();
    }
}
void start(Rig& r) {
    makeDemo(*r.pj);
    wait(r, 100);
}
void down(Rig& r, Key k) { r.ui->keyDown(k); }
void up(Rig& r, Key k) { r.ui->keyUp(k); }
void tap(Rig& r, Key k) {
    down(r, k);
    wait(r, 80);
    up(r, k);
    wait(r, 80);
}
void lane(Rig& r, int i) {
    r.ui->layerDown(i);
    wait(r, 40);
    r.ui->layerUp(i);
}
std::string knob(Rig& r, int k) {
    Cell c[8];
    r.ui->settle();
    r.ui->cells(c);
    return c[k].label.c_str();
}
std::string value(Rig& r, int k) {
    Cell c[8];
    r.ui->settle();
    r.ui->cells(c);
    return c[k].value.c_str();
}

void whole(Rig& r, Key k) {
    down(r, Key::Shift);
    tap(r, k);
    up(r, Key::Shift);
}   // everything's half of a page
void upALevel() {
    Rig r;
    start(r);
    whole(r, Key::ModK);
    const std::string below = knob(r, 0);
    tap(r, Key::Spare);
    const std::string above = knob(r, 0);
    ok(above != below, "a tap goes up a level and stays");
    tap(r, Key::Spare);
    ok(knob(r, 0) == below, "a second tap comes back down");
    down(r, Key::Spare);
    ok(knob(r, 0) == above, "held: up at once");
    const std::string was = value(r, 0);
    r.ui->turn(0, 1);
    ok(value(r, 0) != was, "... and a turn chooses");
    up(r, Key::Spare);
    ok(knob(r, 0) != above, "... let go: down again, however quick it was");
    down(r, Key::Spare);
    wait(r, 600);
    up(r, Key::Spare);
    ok(knob(r, 0) != above, "held long and let go: down again");
    tap(r, Key::Ok);
    ok(knob(r, 0) != above, "three bars does not go up");
}
void gold() {
    Rig r;
    start(r);
    r.key(Key::Mixer);
    down(r, Key::Shift);
    wait(r, 400);
    ok(knob(r, 1) == "PAN 1", "nine dots leaves MIX's knobs alone");
    up(r, Key::Shift);
    down(r, Key::Spare);
    wait(r, 400);
    ok(knob(r, 0) == "REVERB 1" && knob(r, 1) == "WIDTH 1" && knob(r, 2) == "LOW FREQ 1" &&
           knob(r, 3) == "HIGH FREQ 1" && knob(r, 7) == "LEVEL 1",
       "the knob key on MIX: the lane's own, behind PAN, LOW and HIGH");
    const int corner = r.sound(0).colour[engines::colour::HIGH_FREQ], high = r.sound(0).colour[engines::colour::HIGH];
    r.ui->handTurn(3, -1);
    up(r, Key::Spare);
    r.ui->handTurn(3, -1);
    ok(r.sound(0).colour[engines::colour::HIGH_FREQ] != corner && r.sound(0).colour[engines::colour::HIGH] == high,
       "let go in the middle of the turn: the rest of it does not go to HIGH");
    wait(r, 400);
    ok(knob(r, 1) == "PAN 1", "... and it is PAN again");
    whole(r, Key::Mixer);
    const std::string gold = knob(r, 1);
    down(r, Key::Spare);
    ok(knob(r, 1) == gold && strstr(r.ui->toast(), "NOTHING BEHIND"),
       "the gold page has nothing behind it, and says so");
    up(r, Key::Spare);
}
// (CREDITS' roll by)
std::string eight(Rig& r) {
    std::string s;
    for (int k = 0; k < 8; ++k) s += knob(r, k) + "=" + (r.ui->onCredits() ? "" : value(r, k)) + "|";
    return s;
}
// held: while held. Tapped: until tapped again, or another page. Nothing behind: it says so and changes nothing
void everyPage() {
    int have = 0, none = 0;
    for (int v = 0; v < kViewCount; ++v) {
        if (!kViews[v].built || kViews[v].place == Place::Rec) continue;
        Rig probe;
        start(probe);
        probe.openRow(kViews[v]);
        const int faces = probe.ui->faces() + wholeFacesOf(kViews[v].place);
        for (int f = 0; f < faces; ++f) {
            Rig r;
            start(r);
            r.openFace(kViews[v], f);
            wait(r, 6000);
            const std::string name = std::string(kViews[v].name) + " " + std::to_string(f), own = eight(r);
            const Mode m = r.ui->mode();
            down(r, Key::Spare);
            const std::string held = eight(r);
            const bool says = r.ui->toast() && strstr(r.ui->toast(), "NOTHING BEHIND"), other = r.ui->knobsBehind();
            wait(r, 600);
            up(r, Key::Spare);
            wait(r, 400);
            ok(eight(r) == own && r.ui->mode() == m,
               name + ": held and let go, the page's own again: " + own + " / " + eight(r));
            if (says) {
                ++none;
                ok(held == own, name + ": nothing behind changes nothing");
                tap(r, Key::Spare);
                ok(eight(r) == own && !r.ui->ps.knobKey, name + ": ... tapped neither");
                continue;
            }
            ok(other, name + ": the line says KNOBS");
            ++have;
            tap(r, Key::Spare);
            ok(r.ui->toast() && strstr(r.ui->toast(), " STAYS"), name + ": a tap says they stay");
            wait(r, 1000);
            ok(eight(r) == held && r.ui->knobsBehind(),
               name + ": a tap leaves the knobs behind on show: " + held + " / " + eight(r));
            down(r, Key::Spare);
            wait(r, 600);
            up(r, Key::Spare);
            ok(eight(r) == held, name + ": held once more, they stay");
            tap(r, Key::Spare);
            ok(eight(r) == own && !r.ui->ps.knobKey, name + ": a second tap brings the page's own back");
            tap(r, Key::Spare);
            tap(r, Key::Spare);
            ok(!r.ui->toast() || !strstr(r.ui->toast(), " STAYS"),
               name + ": ... and takes the words down, however soon");
            tap(r, Key::Spare);
            r.key(kViews[v].place == Place::Home ? Key::Mixer : Key::Lane);
            wait(r, 50);
            ok(!r.ui->ps.knobKey, name + ": another page, and they are put away: " + held + " / " + eight(r));
            wait(r, 6000);
            if (kViews[v].place == Place::Home) r.key(Key::Lane);
            else r.openFace(kViews[v], f);
            wait(r, 6000);
            ok((eight(r) == own || kViews[v].place == Place::Fx) && !r.ui->knobsBehind(),
               name + ": ... and back on it they are the page's own: " + own + " / " + eight(r));
        }
    }
    ok(have >= 12 && none >= 6,
       "pages with knobs behind " + std::to_string(have) + ", with none " + std::to_string(none));
    Rig r;
    start(r);
    tap(r, Key::Spare);
    const std::string was = knob(r, 7);
    r.key(Key::Down);
    ok(r.ui->knobsBehind() && knob(r, 0) == "SWING" && knob(r, 7) != was, "from lane to lane they stay: " + knob(r, 7));
    down(r, Key::Shift);
    tap(r, Key::Spare);
    up(r, Key::Shift);
    ok(!r.ui->ps.knobKey, "nine dots changes no knob: the key does what it does alone");
}
void stays() {   // TEMP held: a knob that will not go home says so, once
    Rig r;
    start(r);
    down(r, Key::StepK);
    wait(r, 100);
    r.ui->turn(0, 1);
    wait(r, 100);
    r.ui->turn(0, 1);
    wait(r, 100);
    ok(r.ui->toast() && !strcmp(r.ui->toast(), "TEMPO STAYS"),
       std::string("TEMPO under TEMP: ") + (r.ui->toast() ? r.ui->toast() : ""));
    wait(r, 6000);
    r.ui->turn(0, 1);
    ok(!r.ui->toast(), "... and not again while it turns");
    r.ui->turn(2, -1);
    ok(r.ui->toast() && strstr(r.ui->toast(), "ENERGY STAYS"), "ENERGY too");
    wait(r, 6000);
    r.ui->turn(7, -3);
    ok(!r.ui->toast() || !strstr(r.ui->toast(), "STAYS"), "LEVEL goes home, and says nothing of it");
    up(r, Key::StepK);
}
void worldLook() {
    Rig r;
    start(r);
    r.key(Key::Osc1);
    const Project was = *r.pj;
    tap(r, Key::Spare);
    wait(r, 400);
    tap(r, Key::Spare);
    wait(r, 400);
    ok(!memcmp(&was.grounds[0].worlds, &r.pj->grounds[0].worlds, sizeof was.grounds[0].worlds),
       "looking at the Worlds changes none");
    for (int i = 0; i < kLanes; ++i)
        ok(was.grounds[0].lanes[i].under == r.pj->grounds[0].lanes[i].under, "... and no lane");
}
void nineDots() {
    Rig r;
    start(r);
    const int main = r.pj->master, width = r.pj->fx.punch[kPunchWidth];
    down(r, Key::Shift);
    r.ui->turn(3, -1);
    up(r, Key::Shift);
    ok(main - r.pj->master == 1, "nine dots and a turn is a turn");
    wait(r, 400);
    down(r, Key::Spare);
    r.ui->turn(3, -1);
    up(r, Key::Spare);
    r.sv.now += 1000;
    ok(main - r.pj->master == 1 && r.pj->fx.punch[kPunchWidth] == width - 1,
       "the knob key and a turn: the knob behind it, one step");
    down(r, Key::Shift);
    ok(knob(r, 0) == "TEMPO", "nine dots changes no knob of HOME's");
    up(r, Key::Shift);
    wait(r, 400);
    const int swing = r.pj->swing, tempo = r.pj->bpm;
    down(r, Key::Spare);
    ok(knob(r, 0) == "SWING", "the knob key: TEMPO's is SWING");
    r.ui->handTurn(0, 1);
    ok(r.pj->swing == swing + 1, "... one a click");
    up(r, Key::Spare);
    r.ui->handTurn(0, 1);
    ok(r.pj->bpm == tempo && r.pj->swing == swing + 1,
       "let go in the middle of the turn: the rest of it does not go to TEMPO");
    wait(r, 400);
    r.ui->handTurn(0, 1);
    ok(r.pj->bpm == tempo + 1, "... and the next turn does");
}
void cards() {
    Rig r;
    start(r);
    r.key(Key::Mixer);
    r.tp.playing = 1;
    const auto waits = [&] {
        const WaitingView w = r.ui->waiting();
        bool any = w.lifts;
        for (const auto c : w.card) any = any || c;
        return any;
    };
    down(r, Key::Spare);
    lane(r, 0);
    up(r, Key::Spare);
    ok(!waits(), "the knob key and a lane key: no card");
    down(r, Key::Glob);
    lane(r, 0);
    up(r, Key::Glob);
    ok(waits(), "DECK's key held and a lane key: its card, on the bar");
    ok(r.ui->mode() == Mode::Mixer, "... and the page stays");
    tap(r, Key::Glob);
    ok(r.ui->mode() == Mode::Song, "a tap opens DECK");
}
void grounds() {
    Rig r;
    start(r);
    r.key(Key::Mixer);
    down(r, Key::Lane);
    ok(r.ui->mode() == Mode::Play, "L is HOME on the press");
    r.ui->layerDown(2);
    wait(r, 30);
    up(r, Key::Lane);
    wait(r, 60);
    r.ui->layerUp(2);
    ok(r.tp.pat == 0 && r.ui->sel() == 2, "a lane key rolled onto a quick L, L up first: that lane");
    r.key(Key::Mixer);
    down(r, Key::Lane);
    wait(r, 20);
    lane(r, 3);
    wait(r, 20);
    up(r, Key::Lane);
    ok(r.tp.pat == 3 && r.ui->sel() == 2 && r.ui->mode() == Mode::Mixer,
       "L and a lane key at once, the lane key up first: that Ground, and back");
    down(r, Key::Lane);
    wait(r, 20);
    r.ui->layerDown(0);
    wait(r, 400);
    ok(r.tp.pat == 0, "both held on: the Ground, without waiting for a key to come up");
    r.ui->layerUp(0);
    up(r, Key::Lane);
    ok(r.ui->mode() == Mode::Mixer && r.ui->sel() == 2, "... once");
    down(r, Key::Lane);
    wait(r, 300);
    lane(r, 1);
    up(r, Key::Lane);
    ok(r.tp.pat == 1, "L held and a lane key: that Ground");
    ok(r.ui->mode() == Mode::Mixer, "... and back on the page it was pressed on");
}
void pages() {
    Rig r;
    start(r);
    for (int v = 0; v < kViewCount; ++v) {
        if (!kViews[v].built || kViews[v].place == Place::Rec) continue;
        r.key(kViews[v].key);
        const Mode m = r.ui->mode();
        tap(r, Key::Spare);
        ok(r.ui->mode() == m, kViews[v].name);
        tap(r, Key::Spare);
        down(r, Key::Spare);
        r.key(Key::Mixer);
        up(r, Key::Spare);
        wait(r, 50);
        tap(r, Key::Lane);
        ok(r.ui->mode() == Mode::Play, "L goes home");
    }
}
void longHolds() {
    Rig r;
    start(r);
    r.key(Key::Mixer);
    down(r, Key::Lane);
    wait(r, 300);
    lane(r, 1);
    wait(r, 900);
    ok(r.ui->mode() == Mode::Mixer, "L held on after a Ground: the page stays");
    up(r, Key::Lane);
    down(r, Key::Glob);
    wait(r, 900);
    up(r, Key::Glob);
    ok(r.ui->mode() == Mode::Mixer, "DECK's key held to look at the cards: the page stays");
    down(r, Key::Glob);
    r.ui->turn(0, 1);
    up(r, Key::Glob);
    ok(r.ui->mode() == Mode::Mixer, "... and a knob turned meanwhile is not a tap");
    r.shiftKey(Key::Lane);
    ok(r.ui->mode() == Mode::Song, "DECK's SONG");
    down(r, Key::Lane);
    wait(r, 900);
    ok(r.ui->mode() == Mode::Song, "L held there: HOME waits");
    lane(r, 1);
    up(r, Key::Lane);
    ok(r.ui->mode() == Mode::Song, "... and typed, it stays");
    down(r, Key::Lane);
    r.key(Key::Mixer);
    up(r, Key::Lane);
    ok(r.ui->mode() == Mode::Mixer, "another page opened meanwhile: not HOME");
}
void chordsOnTheirPage() {
    Rig r;
    start(r);
    r.turnedOnPage(Key::Info, KeysAre::Chords);
    const int sel = r.ui->sel();
    const auto slots = [&] {
        const app::Progression& p = r.pj->grounds[0].prog;
        std::string s;
        for (const auto& c : p.slots) s += (char)('0' + c.degree);
        return s;
    };
    const std::string was = slots();
    down(r, Key::Lane);
    wait(r, 300);
    lane(r, 1);
    lane(r, 0);
    up(r, Key::Lane);
    wait(r, 100);
    ok(slots() == was, "L held there: Grounds, not chords");
    lane(r, 4);
    ok(slots() == was && r.ui->sel() == sel, "a lane key plays its chord, picks no lane and writes nothing");
    r.key(Key::Rec);
    lane(r, 4);
    ok(slots() != was && r.ui->sel() == sel, "with REC on it writes it");
    r.key(Key::Rec);
    r.key(Key::SongK);
    ok(slots() == was, "... and UNDO takes it back");
}
void handKnobs() {   // HAND has HOME's upper row
    Rig r;
    start(r);
    std::string home, hand;
    for (int k = 0; k < 4; ++k) home += knob(r, k) + " ";
    r.key(Key::Glob);
    for (int k = 0; k < 4; ++k) hand += knob(r, k) + " ";
    ok(home == hand, "HAND's top knobs are HOME's");
    const std::string was = value(r, 2);
    r.ui->turn(2, 1);
    ok(value(r, 2) != was, "ENERGY turns there");
}
void thoughtBetter() {
    const Key keys[] = {Key::ModK, Key::Amp, Key::Info};
    const char* const names[] = {"FX", "MOD", "I"};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; ++i) {
        Rig r;
        start(r);
        down(r, keys[i]);
        wait(r, 1500);
        up(r, keys[i]);
        if (r.ui->mode() != Mode::Play) printf("%s: ", names[i]);
        ok(r.ui->mode() == Mode::Play, "held long with nothing used: the page stays");
        down(r, keys[i]);
        wait(r, 700);
        up(r, keys[i]);
        ok(r.ui->mode() != Mode::Play, "a slow tap opens its page");
    }
    Rig r;
    start(r);
    const auto muted = [&] { return r.pj->sounds[r.ui->sel()].mute; };
    const auto was = muted();
    down(r, Key::Mute);
    wait(r, 1500);
    up(r, Key::Mute);
    wait(r, 100);
    ok(muted() == was, "left M held long with nothing used mutes nothing");
}
void deadKnob() {   // the player used the hold
    const Key keys[] = {Key::Amp, Key::Info};
    int found = 0;
    for (const Key k : keys) {
        bool tried = false;
        for (int page = 0; page < (int)Key::Count && !tried; ++page) {   // the first page that has one
            if (!viewOfKey((Key)page)) continue;
            Rig r;
            start(r);
            r.key((Key)page);
            for (int f = 0; f < r.ui->faces() && !tried; ++f, r.key(Key::Right)) {
                Cell c[8];
                r.ui->settle();
                r.ui->cells(c);
                int dead = -1;
                for (int e = 0; e < 8; ++e)
                    if (c[e].dis && c[e].why != Toast::None) dead = e;
                if (dead < 0) continue;
                tried = true;
                const Mode here = r.ui->mode();
                down(r, k);
                wait(r, 200);
                r.ui->turn(dead, 1);
                wait(r, 200);
                up(r, k);
                ok(r.ui->mode() == here, "MOD or I held and a knob greyed: the page stays");
            }
        }
        found += tried;
    }
    ok(found == 2, "some page has a greyed knob to try");
}
void worldFace() {
    Rig r;
    start(r);
    r.key(Key::Osc1);
    const int a = r.ui->worldPage().slot();
    r.key(Key::Right);
    const int b = r.ui->worldPage().slot();
    ok(a != b, "the Ground's other World");
    down(r, Key::Mixer);
    wait(r, 400);
    r.ui->turn(0, 1);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::World && r.ui->worldPage().slot() == b, "MIX borrowed from the other World: back on it");
    wait(r, 400);
    tap(r, Key::Mixer);
    tap(r, Key::Mixer);
    ok(r.ui->mode() == Mode::World && r.ui->worldPage().slot() == b, "MIX opened and closed again: back on it");
}
void wholeMix() {
    Rig r;
    start(r);
    r.key(Key::Osc1);
    whole(r, Key::ModK);
    ok(r.ui->wholeMix() && r.ui->keyPlace() == Place::Fx, "nine dots + FX: the shared effects");
    r.key(Key::Right);
    const int b = r.ui->mixPages().page();
    ok(b == MixPages::SendB, "EFFECT B");
    down(r, Key::Mixer);
    wait(r, 400);
    ok(!r.ui->wholeMix(), "MIX held: the lane's");
    r.ui->turn(0, 1);
    up(r, Key::Mixer);
    ok(r.ui->wholeMix() && r.ui->mixPages().page() == b, "... let go: back on EFFECT B");
    whole(r, Key::ModK);
    ok(r.ui->mode() == Mode::World, "the same twice: the page before");
    down(r, Key::Shift);
    down(r, Key::Grit);
    wait(r, 400);
    up(r, Key::Shift);
    ok(r.ui->wholeMix(), "COLOUR's half held");
    r.ui->turn(0, 3);
    up(r, Key::Grit);
    ok(r.ui->mode() == Mode::World, "... let go: back on WORLD");
    whole(r, Key::Mixer);
    r.key(Key::Mixer);
    ok(!r.ui->wholeMix() && r.ui->mode() == Mode::Mixer, "from the whole mix to the lane");
    r.key(Key::Mixer);
    ok(r.ui->mode() == Mode::World, "... and again: still the way back");
    whole(r, Key::Mixer);
    down(r, Key::Shift);
    lane(r, 3);
    up(r, Key::Shift);
    ok(r.ui->sel() == 3 && r.ui->wholeMix(), "nine dots + a lane key picks it, and the gold page stays");
}
void ontoAnotherPage() {
    Rig r;
    start(r);
    whole(r, Key::Grit);
    down(r, Key::Spare);
    wait(r, 50);
    whole(r, Key::ModK);
    wait(r, 50);
    const std::string up_ = knob(r, 0);
    up(r, Key::Spare);
    wait(r, 50);
    ok(knob(r, 0) != up_, "the knob key held onto another page: up a level there, and down on release");
}
void oneAtATime() {
    Rig r;
    start(r);
    r.key(Key::File);
    r.ui->turn(4, -1);
    for (int i = 0; i < 60; ++i) r.ui->turn(4, -1);
    std::string was = value(r, 4);
    down(r, Key::Spare);
    int stops = 0;
    for (int i = 0; i < 9; ++i) {
        r.sv.now += 300;
        r.ui->handTurn(4, 1);
        if (value(r, 4) != was) ++stops;
        was = value(r, 4);
    }
    up(r, Key::Spare);
    ok(stops >= 3, "ROW with the knob key stops at each part of the shelf");
}
void tempo() {
    Rig r;
    start(r);
    r.tp.playing = 1;
    const int was = r.pj->bpm;
    for (int i = 0; i < 10; ++i) {
        r.sv.now += 20;
        r.ui->handTurn(0, 1);
    }
    ok(r.pj->bpm - was <= 20 && r.pj->bpm - was > 10, "TEMPO turned quickly while it plays bends, 2 BPM a click");
}
int written(Rig& r, int l) {
    int n = 0;
    for (int i = 0; i < kMaxSteps; ++i) n += stepOn(stepAt(r.pj->grounds[0], l, i)) != 0;
    return n;
}
void verbs() {
    Rig r;
    start(r);
    Ground& g = r.pj->grounds[0];
    for (int l = 0; l < kLanes; ++l) {
        setSource(g.lanes[l], SRC_STEPS);
        for (int i = 0; i < kMaxSteps; ++i) setStepOn(stepAt(g, l, i), false);
    }
    for (int i = 0; i < 3; ++i) setStepOn(stepAt(g, 2, i), true);
    const int sel = r.ui->sel();
    down(r, Key::Copy);
    lane(r, 2);
    up(r, Key::Copy);
    down(r, Key::Paste);
    lane(r, 4);
    lane(r, 6);
    up(r, Key::Paste);
    ok(written(r, 4) == 3 && written(r, 6) == 3, "C + 3, P + 5 and 7: both have lane 3's steps");
    ok(written(r, sel) == 0 && r.ui->sel() == sel, "... and the lane picked got none, and stays picked");
    tap(r, Key::Paste);
    ok(written(r, sel) == 3, "a tap of P: the lane picked");
    down(r, Key::Clear);
    lane(r, 4);
    up(r, Key::Clear);
    ok(written(r, 4) == 0 && written(r, 6) == 3 && written(r, sel) == 3, "the small ring + 5: that lane alone");
    r.key(Key::SongK);
    ok(written(r, 4) == 3, "... and UNDO brings it back");
    down(r, Key::Clear);
    wait(r, 1500);
    up(r, Key::Clear);
    ok(written(r, 6) == 3 && written(r, sel) == 3, "the small ring held long, nothing used: nothing");
    down(r, Key::Shift);
    r.key(Key::Clear);
    ok(written(r, 6) == 3, "nine dots and the small ring asks");
    wait(r, 300);
    r.key(Key::Clear);
    up(r, Key::Shift);
    ok(written(r, 6) == 0 && written(r, 2) == 0, "... twice, the Ground is empty");
    r.key(Key::SongK);
    ok(written(r, 6) == 3 && written(r, 2) == 3, "... and UNDO brings it back");
    down(r, Key::Copy);
    down(r, Key::Paste);
    up(r, Key::Copy);
    lane(r, 8);
    up(r, Key::Paste);
    ok(written(r, 8) == 3 && r.ui->sel() == sel, "C rolled into P: P has the lane keys");
    // C up before the lane key is a tap.
    for (int i = 3; i < 5; ++i) setStepOn(stepAt(g, sel, i), true);
    down(r, Key::Copy);
    wait(r, 60);
    r.ui->layerDown(9);
    wait(r, 30);
    up(r, Key::Copy);
    wait(r, 60);
    r.ui->layerUp(9);
    ok(r.ui->sel() == 9, "a lane key rolled onto a quick C picks its lane");
    tap(r, Key::Paste);
    ok(written(r, 9) == written(r, sel) && written(r, 9) > 3, "... and P puts there the lane that was copied");
    down(r, Key::Paste);
    wait(r, 20);
    r.ui->layerDown(5);
    r.ui->layerDown(7);
    r.ui->layerUp(5);
    r.ui->layerUp(7);
    up(r, Key::Paste);
    ok(written(r, 5) == written(r, sel) && written(r, 7) == written(r, sel) && r.ui->sel() == 9,
       "P and two lane keys at once: both");
    down(r, Key::Paste);
    wait(r, 20);
    r.ui->layerDown(4);
    wait(r, 400);
    ok(written(r, 4) == written(r, sel), "P and a lane key held on: pasted, without waiting for a key to come up");
    r.ui->layerUp(4);
    up(r, Key::Paste);
}
void eachLaneAtOnce() {
    Rig r;
    start(r);
    Ground& g = r.pj->grounds[0];
    for (int l = 2; l < 4; ++l) {
        setSource(g.lanes[l], SRC_FOLLOW);
        g.lanes[l].follow = 1;
        setStepOn(stepAt(g, l, 0), true);
    }
    setSource(g.lanes[1], SRC_STEPS);
    setStepOn(stepAt(g, 1, 0), true);
    down(r, Key::Clear);
    lane(r, 2);
    lane(r, 3);
    up(r, Key::Clear);
    ok(!r.ui->laneHasContent(2) && !r.ui->laneHasContent(3) && r.ui->laneHasContent(1),
       "the small ring and two lane keys: both empty, what they followed too, and the next one as it was");
}
void borrowed() {
    Rig r;
    start(r);
    r.key(Key::Sub);
    r.key(Key::Right);
    wait(r, 50);
    const Mode m = r.ui->mode();
    const int f = r.ui->face();
    const auto back = [&] { return r.ui->mode() == m && r.ui->face() == f; };
    down(r, Key::Mixer);
    wait(r, 400);
    const std::string was = value(r, 7);
    r.ui->turn(7, -3);
    ok(r.ui->mode() == Mode::Mixer && value(r, 7) != was, "MIX held: it is on show and its knobs turn");
    up(r, Key::Mixer);
    ok(back(), "... let go: the page and face it was pressed on");
    down(r, Key::Mixer);
    wait(r, 900);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer, "held long with nothing touched: it is a tap");
    tap(r, Key::Mixer);
    ok(back(), "the same key again: back there, not HOME");
    down(r, Key::Mixer);
    wait(r, 120);
    r.ui->handTurn(0, 1);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer, "a tap with a knob on the move is a tap");
    tap(r, Key::Mixer);
    r.key(Key::Lane);
    wait(r, 400);
    const std::string tempo = value(r, 0);
    down(r, Key::Mixer);
    wait(r, 260);
    r.ui->handTurn(0, 1);
    up(r, Key::Mixer);
    for (int i = 0; i < 4; ++i) {
        wait(r, 50);
        r.ui->handTurn(0, 1);
    }
    ok(r.ui->mode() == Mode::Play && value(r, 0) == tempo, "the end of a turn does not reach the page that comes back");
    wait(r, 400);
    r.ui->turn(0, 1);
    ok(value(r, 0) != tempo, "... the next one does");
    r.key(Key::Sub);
    r.key(Key::Right);
    wait(r, 50);
    down(r, Key::Mixer);
    r.ui->turn(0, 1);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer, "a turn still running as the key is tapped: a tap");
    tap(r, Key::Mixer);
    down(r, Key::Mixer);
    wait(r, 60);
    lane(r, 3);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer, "a lane key rolled onto a quick tap: the page stays");
    tap(r, Key::Lane);
    ok(r.ui->mode() == Mode::Play, "L is HOME");
    down(r, Key::Mixer);
    wait(r, 300);
    r.key(Key::Osc1);
    up(r, Key::Mixer);
    ok(r.ui->mode() == Mode::World, "another page opened meanwhile stays");
}
void prismLane(Rig& r) {
    start(r);
    makeSound(r.sound(3), core::unit::Prism, engines::paramsOf);
    down(r, Key::Shift);
    lane(r, 3);
    up(r, Key::Shift);
    wait(r, 50);
}
void behindTheKnobs() {
    Rig r;
    prismLane(r);
    auto& p = r.sound(3).params;
    r.key(Key::Flt2);
    const int page = r.ui->page(), cut = p[engines::prism::CUTOFF], cut2 = p[engines::prism::F2_CUT];
    down(r, Key::Spare);
    wait(r, 50);
    ok(knob(r, 7) == "BALANCE" && r.ui->page() == page, "PRISM's FILTER: the second one's knobs, on the same scene");
    ok(p[engines::prism::F2_TYPE] == 0, "(FILTER 2 is off)");
    r.ui->handTurn(0, -1);
    wait(r, 50);
    ok(r.ui->page() == page, "a knob that waits for another moves nothing there: the scene stays");
    p[engines::prism::F2_TYPE] = 1;
    r.ui->handTurn(0, -1);
    ok(r.ui->page() != page && knob(r, 7) == "BALANCE", "turned: the scene of the page they are on");
    up(r, Key::Spare);
    ok(r.ui->page() == page, "let go: the first one's again");
    ok(p[engines::prism::F2_CUT] < cut2 && p[engines::prism::CUTOFF] == cut && knob(r, 3) == "DECAY",
       "... turned, and let go: the first again");
    r.ui->handTurn(0, -1);
    ok(p[engines::prism::CUTOFF] == cut, "what is left of the turn does not reach the first");
    wait(r, 400);
    r.ui->handTurn(0, -1);
    ok(p[engines::prism::CUTOFF] < cut, "... the next one does");
    r.key(Key::Right);
    r.key(Key::Right);
    down(r, Key::Spare);
    ok(knob(r, 3) == "DECAY", "on FILTER 2 the first one's are behind");
    wait(r, 400);
    up(r, Key::Spare);
    wait(r, 400);
    r.ui->handTurn(0, -1);
    const int left = p[engines::prism::F2_CUT], mine = p[engines::prism::CUTOFF];
    down(r, Key::Spare);
    r.ui->handTurn(0, -1);
    ok(p[engines::prism::F2_CUT] == left && p[engines::prism::CUTOFF] == mine,
       "the key in the middle of a turn: what is left of it reaches neither");
    up(r, Key::Spare);
    wait(r, 400);
    r.key(Key::Lane);
    down(r, Key::Spare);
    ok(knob(r, 0) == "SWING" && knob(r, 7) == "PAN 4", "HOME's");
    r.key(Key::Flt1);
    wait(r, 50);
    ok(knob(r, 0) == "TYPE" && knob(r, 1) == "OSC2 SHAPE", "held onto EXCITE: what is behind OSC, and TYPE");
    makeSound(r.sound(5), core::unit::Metal, engines::paramsOf);
    down(r, Key::Shift);
    lane(r, 5);
    up(r, Key::Shift);
    wait(r, 50);
    ok(knob(r, 0) == "TYPE" && knob(r, 1) != "OSC2 SHAPE", "onto a lane whose page has nothing behind it: its own");
    down(r, Key::Shift);
    lane(r, 3);
    up(r, Key::Shift);
    wait(r, 50);
    up(r, Key::Spare);
    wait(r, 50);
    ok(knob(r, 0) == "MODEL", "let go on PRISM again: OSC, not what is behind it");
    r.key(Key::Lane);
    wait(r, 400);
    down(r, Key::Spare);
    down(r, Key::Amp);
    r.ui->handTurn(7, 1);
    up(r, Key::Amp);
    up(r, Key::Spare);
    bool pan = false;
    for (const Mover& m : r.sound(3).movers) pan = pan || (m.target == MTGT_PAN && m.depth);
    ok(pan, "MOD + the knob key: a mover on PAN");
    r.mixPage(MixPages::LaneEq);
    wait(r, 400);
    const int low = r.pj->fx.punch[kPunchLow], own = r.sound(3).colour[engines::colour::LOW];
    down(r, Key::Spare);
    down(r, Key::Copy);
    up(r, Key::Copy);
    r.ui->turn(0, 3);
    up(r, Key::Spare);
    ok(r.pj->fx.punch[kPunchLow] > low && r.sound(3).colour[engines::colour::LOW] == own &&
           r.ui->mixPages().page() == MixPages::LaneEq,
       "the lane's EQ: everything's behind it");
}
// A hand still turns as another knob takes the place of the one it is on: what is left of the turn reaches nothing, on
// every page and by every key that opens one
void turnsStay() {
    const Key pages[] = {Key::Lane, Key::Osc1, Key::Osc2,  Key::Sub,  Key::Flt1,  Key::Flt2, Key::Grit,
                         Key::ModK, Key::Amp,  Key::Mixer, Key::Info, Key::SongK, Key::PartK};
    int took = 0, kept = 0, later = 0;
    const auto turned = [&](Rig& r, int k, const std::string& was, const std::string& how) {
        if (knob(r, k) == was) return;   // (the same knob still: MIX's wait for the hand)
        const Project before = *r.pj;
        r.ui->handTurn(k, 2);
        r.ui->tick();
        const bool same = !memcmp(&before, r.pj, sizeof(Project));
        kept += same;
        if (!same && ++took < 12)
            printf("   %s, knob %d: %s took what was left of %s's turn\n", how.c_str(), k + 1, knob(r, k).c_str(),
                   was.c_str());
        wait(r, 400);
        const Project rested = *r.pj;
        r.ui->handTurn(k, 2);
        r.ui->tick();
        later += memcmp(&rested, r.pj, sizeof(Project)) != 0;
    };
    for (const bool all : {false, true})
        for (const Key from : pages)
            for (int k = 0; k < 8; ++k) {
                const std::string at = std::string(keymap::capRow(from)->words) + (all ? " of everything" : "");
                const auto open = [&](Rig& r) {
                    start(r);
                    down(r, Key::Shift);
                    lane(r, 3);
                    up(r, Key::Shift);
                    if (all) whole(r, from);
                    else tap(r, from);
                    wait(r, 400);
                };
                {
                    Rig r;
                    open(r);
                    const std::string was = knob(r, k);
                    r.ui->handTurn(k, 1);
                    wait(r, 30);
                    down(r, Key::Spare);
                    turned(r, k, was, at + ", the knob key down");
                }
                {
                    Rig r;
                    open(r);
                    down(r, Key::Spare);
                    wait(r, 400);
                    const std::string was = knob(r, k);
                    r.ui->handTurn(k, 1);
                    wait(r, 30);
                    up(r, Key::Spare);
                    turned(r, k, was, at + ", the knob key up");
                }
                for (const Key to : pages)
                    if (to != from) {
                        Rig r;
                        open(r);
                        const std::string was = knob(r, k);
                        r.ui->handTurn(k, 1);
                        wait(r, 30);
                        down(r, to);
                        wait(r, 10);
                        up(r, to);
                        turned(r, k, was, at + " to " + keymap::capRow(to)->words);
                    }
            }
    ok(!took, "what is left of a turn reaches no other knob");
    ok(kept > 500 && later > 500, "... and after a rest that knob turns");
    // another lane is picked: a lane's own knob is another one there, and one of everything's goes on
    for (const bool plus : {false, true})
        for (const Key from : {Key::Lane, Key::Flt1, Key::Flt2, Key::Grit, Key::Sub, Key::ModK, Key::Amp, Key::Mixer})
            for (int k = 0; k < 8; ++k) {
                Rig r;
                start(r);
                down(r, Key::Shift);
                lane(r, 3);
                up(r, Key::Shift);
                tap(r, from);
                wait(r, 400);
                for (int i = 0; i < 3; ++i) {
                    r.ui->handTurn(k, 1);
                    wait(r, 20);
                }
                if (plus) {
                    down(r, Key::Up);
                    wait(r, 10);
                    up(r, Key::Up);
                } else {
                    down(r, Key::Shift);
                    r.ui->layerDown(5);
                    r.ui->layerUp(5);
                    up(r, Key::Shift);
                }
                const Project before = *r.pj;
                r.ui->handTurn(k, 2);
                r.ui->tick();
                const bool still = !memcmp(&before, r.pj, sizeof before);
                if (from != Key::Lane || k >= 4) {
                    ok(still, "a lane's own knob stops as another lane is picked");
                    if (!still) printf("   %s, knob %d: %s\n", keymap::capRow(from)->words, k + 1, knob(r, k).c_str());
                } else if (k == 0) ok(r.pj->bpm > before.bpm, "... and TEMPO goes on");
            }
    // a step's key goes down in the middle of a lane knob's turn, and comes up again
    for (int k = 0; k < 8; ++k) {
        Rig r;
        start(r);
        down(r, Key::Shift);
        lane(r, 8);
        tap(r, Key::Sub);
        up(r, Key::Shift);
        wait(r, 400);
        r.ui->handTurn(k, 1);
        wait(r, 30);
        r.ui->layerDown(2);
        wait(r, 90);
        const Project before = *r.pj;
        r.ui->handTurn(k, 2);
        wait(r, 200);
        r.ui->handTurn(k, 2);
        r.ui->tick();
        ok(!memcmp(&before, r.pj, sizeof before),
           "a step pressed in the middle of a turn: what is left is not that step's");
        if (k == 5) {
            wait(r, 400);
            r.ui->handTurn(k, 2);
            r.ui->tick();
            ok(memcmp(&before, r.pj, sizeof before) != 0, "... and after a rest it is");
        }
        r.ui->layerUp(2);
    }
    {
        Rig r;
        start(r);
        tap(r, Key::Lane);
        wait(r, 400);
        const auto told = [](Rig& r) {
            const char* const t = r.ui->toast();
            return t && !strncmp(t, "ANOTHER KNOB NOW", 16);
        };
        r.ui->handTurn(0, 1);
        wait(r, 30);
        tap(r, Key::Mixer);
        r.ui->handTurn(0, 1);
        ok(!told(r), "the end of a turn is dropped without a word");
        for (int i = 0; i < 40; ++i) {
            wait(r, 20);
            r.ui->handTurn(0, 1);
        }
        ok(told(r), "a hand that goes on turning is told");
    }
    printf("turns: %d reached another knob, %d didn't, %d turned after a rest\n", took, kept, later);
}
void oneNameOnePlace() {
    for (const auto e : {core::unit::Prism, core::unit::Drum, core::unit::Sampler})
        for (const Key k : {Key::Flt1, Key::Flt2, Key::Grit}) {
            Rig r;
            start(r);
            makeSound(r.sound(3), e, engines::paramsOf);
            down(r, Key::Shift);
            lane(r, 3);
            up(r, Key::Shift);
            r.key(k);
            wait(r, 50);
            Cell a[8], b[8];
            r.ui->cells(a);
            down(r, Key::Spare);
            r.ui->settle();
            r.ui->cells(b);
            for (int i = 0; i < 8; ++i)
                for (int j = 0; j < 8; ++j)
                    if (i != j && a[i].label.n && a[i].label == b[j].label.c_str()) {
                        printf("%s at %d and %d\n", a[i].label.c_str(), i, j);
                        ok(false, "one name, one place");
                    }
        }
}
void borrowedUnderALock() {
    Rig r;
    start(r);
    Ground& g = r.pj->grounds[0];
    setSource(g.lanes[r.ui->sel()], SRC_STEPS);
    r.turnedOnPage(Key::Sub, KeysAre::Steps);
    r.ui->layerDown(0);
    wait(r, 50);
    r.key(Key::Flt1);
    r.ui->layerUp(0);
    ok(r.ui->lockOpen(), "(a step held and a page: its lock)");
    down(r, Key::Osc1);
    wait(r, 400);
    r.ui->turn(0, 1);
    up(r, Key::Osc1);
    ok(r.ui->lockOpen(), "a page borrowed under an open lock: the lock is open again");
}
void stepKept() {
    Rig r;
    start(r);
    r.key(Key::Lane);
    setSource(r.pj->grounds[0].lanes[r.ui->sel()], SRC_STEPS);
    r.turnedOnPage(Key::Sub, KeysAre::Steps);
    r.ui->layerDown(7);
    wait(r, 50);
    r.ui->layerUp(7);
    wait(r, 400);
    const int at = r.ui->cursor();
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "HOME");
    r.key(Key::Sub);
    ok(at == 7 && r.ui->cursor() == at, "STEP once more: the step it was left on");
}
void strip() {
    Rig r;
    start(r);
    for (int l = 0; l < kLanes; ++l) {
        down(r, Key::Shift);
        lane(r, l);
        up(r, Key::Shift);
        for (const Key k : {Key::Flt1, Key::Flt2, Key::Grit, Key::Mixer, Key::ModK}) {
            r.key(Key::Lane);
            r.key(k);
            const Place at = r.ui->keyPlace();
            const int n = r.ui->faces();
            bool stays = true;
            for (int i = 1; i <= n; ++i) {
                r.key(Key::Right);
                stays = stays && r.ui->keyPlace() == at && r.ui->sel() == l && r.ui->face() == i % n;
            }
            ok(stays,
               (std::string("the arrows go round the pages of one key, on one lane: ") + viewOf(at).name).c_str());
            if (n == 1)
                ok(r.ui->toast() && strstr(r.ui->toast(), "ONE PAGE"),
                   (std::string("... or say there is one: ") + viewOf(at).name).c_str());
        }
    }
}
void knobHome() {
    Rig r;
    start(r);
    r.key(Key::Grit);
    wait(r, 50);
    down(r, Key::Clear);
    r.ui->turn(0, 1);
    const std::string home = value(r, 0);
    r.ui->turn(0, 1);
    ok(value(r, 0) == home, "one start a hold");
    up(r, Key::Clear);
    r.ui->turn(0, 9);
    ok(value(r, 0) != home, "a turn moves it");
    down(r, Key::Clear);
    r.ui->turn(0, 1);
    up(r, Key::Clear);
    ok(value(r, 0) == home, "the small ring and a turn: its start");
}

}   // namespace

int main() {
    shippedPresets();
    verbs();
    eachLaneAtOnce();
    borrowed();
    borrowedUnderALock();
    stepKept();
    strip();
    knobHome();
    upALevel();
    gold();
    everyPage();
    stays();
    wholeMix();
    behindTheKnobs();
    oneNameOnePlace();
    turnsStay();
    worldLook();
    nineDots();
    cards();
    grounds();
    pages();
    longHolds();
    chordsOnTheirPage();
    handKnobs();
    thoughtBetter();
    deadKnob();
    worldFace();
    ontoAnotherPage();
    oneAtATime();
    tempo();
    printf(fails ? "two hands: %d failed\n" : "two hands: ok\n", fails);
    return fails != 0;
}
