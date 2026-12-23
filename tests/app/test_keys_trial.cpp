// The trial of other shift keys (app/KeysTrial.h, option DBOY_KEYS_TRIAL): the knob key, the cards on the double ring, the Grounds on L.
#include <stdio.h>

#include "ScreenStates.h"

static int fails = 0;
static void ok(bool is, const char* what) { if (!is) { ++fails; printf("FAIL %s\n", what); } }

namespace {
void wait(Rig& r, int ms) { for (int i = 0; i < ms; i += 10) { r.sv.now += 10; r.ui->tick(); } }
void start(Rig& r, uint8_t trial) { makeDemo(*r.pj); r.ui->setKeys(trial); wait(r, 100); }
void down(Rig& r, Key k) { r.ui->keyDown(k); }
void up(Rig& r, Key k) { r.ui->keyUp(k); }
void tap(Rig& r, Key k) { down(r, k); wait(r, 80); up(r, k); wait(r, 80); }
void lane(Rig& r, int i) { r.ui->layerDown(i); wait(r, 40); r.ui->layerUp(i); }
std::string knob(Rig& r, int k) { Cell c[8]; r.ui->settle(); r.ui->cells(c); return c[k].label.c_str(); }   // count-ok: the eight knobs
std::string value(Rig& r, int k) { Cell c[8]; r.ui->settle(); r.ui->cells(c); return c[k].value.c_str(); }   // count-ok: the eight knobs

void upALevel() {
    Rig r; start(r, keytrial::kNew);
    r.key(Key::Mixer); for (int i = 0; i < MixPages::SendA; ++i) r.key(Key::Right);
    const std::string below = knob(r, 0);
    tap(r, Key::Spare);
    const std::string above = knob(r, 0);
    ok(above != below, "a tap goes up a level and stays");
    tap(r, Key::Spare); ok(knob(r, 0) == below, "a second tap comes back down");
    down(r, Key::Spare); ok(knob(r, 0) == above, "held: up at once");
    const std::string was = value(r, 0);
    r.ui->turn(0, 1);
    ok(value(r, 0) != was, "... and a turn chooses");
    up(r, Key::Spare); ok(knob(r, 0) != above, "... let go: down again, however quick it was");
    down(r, Key::Spare); wait(r, 600); up(r, Key::Spare); ok(knob(r, 0) != above, "held long and let go: down again");
    tap(r, Key::Ok); ok(knob(r, 0) != above, "three bars does not go up in this way of the keys");
    r.ui->setKeys(keytrial::kNew | keytrial::kBarsUp);
    tap(r, Key::Ok); ok(knob(r, 0) == above, "three bars goes up, when it is asked to");
    tap(r, Key::Ok); tap(r, Key::Spare); ok(knob(r, 0) != above, "... and the knob key only while held");
}
void gold() {
    Rig r; start(r, keytrial::kNew);
    r.key(Key::Mixer);
    const std::string lanes = knob(r, 0);
    down(r, Key::Shift); wait(r, 400); ok(knob(r, 0) == lanes, "nine dots leaves MIX's knobs alone"); up(r, Key::Shift);
    down(r, Key::Spare); wait(r, 400); ok(knob(r, 0) != lanes, "the knob key held: the gold knobs"); up(r, Key::Spare); wait(r, 400);
    ok(knob(r, 0) == lanes, "... and only while held");
    tap(r, Key::Spare); wait(r, 400); ok(knob(r, 0) == lanes, "a tap does not leave them on");
}
void worldLook() {   // going up to look, and down again, gives no lane a World
    Rig r; start(r, keytrial::kNew);
    r.key(Key::Osc1);
    const Project was = *r.pj;
    tap(r, Key::Spare); wait(r, 400); tap(r, Key::Spare); wait(r, 400);
    ok(!memcmp(&was.grounds[0].worlds, &r.pj->grounds[0].worlds, sizeof was.grounds[0].worlds), "looking at the Worlds changes none");
    for (int i = 0; i < kLanes; ++i) ok(was.grounds[0].lanes[i].source == r.pj->grounds[0].lanes[i].source, "... and no lane");
}
void nineDots() {
    Rig r; start(r, keytrial::kNew);
    const int main = r.pj->master;
    down(r, Key::Shift); r.ui->turn(3, -1); up(r, Key::Shift);
    ok(main - r.pj->master == 1, "nine dots and a turn is a turn");
    down(r, Key::Spare); r.ui->turn(3, -1); up(r, Key::Spare);
    ok(main - r.pj->master > 4, "the knob key and a turn goes further");
}
void cards() {
    Rig r; start(r, keytrial::kNew);
    r.key(Key::Mixer);
    r.tp.playing = 1;
    const auto waits = [&] { const WaitingView w = r.ui->waiting(); bool any = w.lifts; for (const auto c : w.card) any = any || c; return any; };
    down(r, Key::Spare); lane(r, 0); up(r, Key::Spare); ok(!waits(), "the knob key and a lane key: no card");
    down(r, Key::Glob); lane(r, 0); up(r, Key::Glob);
    ok(waits(), "the double ring held and a lane key: its card, on the bar");
    ok(r.ui->mode() == Mode::Mixer, "... and the page stays");
    tap(r, Key::Glob); ok(r.ui->mode() == Mode::Song, "a tap opens DECK");
    Rig s; start(s, keytrial::kNew | keytrial::kCardsOnKnob);
    s.tp.playing = 1;
    down(s, Key::Spare); lane(s, 0); up(s, Key::Spare);
    const WaitingView w = s.ui->waiting(); bool any = w.lifts; for (const auto c : w.card) any = any || c;
    ok(any, "asked to: the cards stay on the knob key");
}
void grounds() {
    Rig r; start(r, keytrial::kNew);
    r.key(Key::Mixer);
    down(r, Key::Lane); ok(r.ui->mode() == Mode::Play, "L is HOME on the press");
    lane(r, 2);
    up(r, Key::Lane); ok(r.tp.pat == 0 && r.ui->sel() == 2, "a lane key rolled onto a quick L plays its lane");
    r.key(Key::Mixer);
    down(r, Key::Lane); wait(r, 300); lane(r, 1); up(r, Key::Lane);
    ok(r.tp.pat == 1, "L held and a lane key: that Ground");
    ok(r.ui->mode() == Mode::Mixer, "... and back on the page it was pressed on");
    Rig t; start(t, 0);
    down(t, Key::Lane); wait(t, 300); lane(t, 1); up(t, Key::Lane);
    ok(t.tp.pat == 0, "today's keys: L is HOME and nothing more");
}
void pages() {
    Rig r; start(r, keytrial::kNew);
    for (int v = 0; v < kViewCount; ++v) {   // no page is lost to a tap, a hold, or a hold across a page key
        if (!kViews[v].built || kViews[v].place == Place::Rec) continue;
        r.key(kViews[v].key);
        const Mode m = r.ui->mode();
        tap(r, Key::Spare); ok(r.ui->mode() == m, kViews[v].name); tap(r, Key::Spare);
        down(r, Key::Spare); r.key(Key::Mixer); up(r, Key::Spare); wait(r, 50);
        tap(r, Key::Lane); ok(r.ui->mode() == Mode::Play, "L goes home");
    }
}
}  // namespace

int main() {
    shippedPresets();
    upALevel(); gold(); worldLook(); nineDots(); cards(); grounds(); pages();
    printf(fails ? "keys trial: %d failed\n" : "keys trial: ok\n", fails);
    return fails != 0;
}
