// The LED rules (app/LedRules.h, design L18 and T14): what the ten lane keys and the two bars show, on a real Ui for the lane keys (the rows a page
// or a held key picks) and as pure functions for the bars. The board and the web page both light what these return.
// Run: ctest --test-dir tests/build -R leds
#include <stdio.h>
#include <string.h>

#include <string>

#include "ScreenStates.h"
#include "app/Energy.h"
#include "app/LedRules.h"
#include "app/Deck.h"

using namespace app::leds;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}
static int count(uint16_t b) { int n = 0; for (; b; b &= (uint16_t)(b - 1)) ++n; return n; }
static std::string bin(uint16_t b, int n) { std::string s; for (int i = 0; i < n; ++i) s += (b >> i) & 1 ? '1' : '0'; return s; }

// a time on the clock where both blinks are in their lit (true) or dark (false) half
static uint32_t at(bool slowOn, bool fastOn) {
    for (uint32_t ms = 1000;; ms += 10)
        if ((((ms / kSlowMs) & 1) != 0) == slowOn && (((ms / kFastMs) & 1) != 0) == fastOn) return ms;
}

static void laneRules() {
    Rig r;
    const uint32_t t = 5000;
    // HOME: the selected lane, nothing else
    LedView v = ledView(*r.ui, t);
    ok(!strcmp(laneQuestion(v), "WHICH LANE") && laneKeys(v) == 1u, "HOME lights the selected lane: " + bin(laneKeys(v), 10));
    r.ui->layerDown(3); r.ui->layerUp(3);
    v = ledView(*r.ui, t);
    ok(laneKeys(v) == 1u << 3, "selecting lane 4 moves the light: " + bin(laneKeys(v), 10));
    // a hit flips a lane for kHitMs while playing, the selected one goes dark
    r.tp.playing = 1;
    r.tp.hitAtMs[5] = t - 10; r.tp.hitAtMs[3] = t - 10; r.tp.hitAtMs[6] = t - kHitMs;
    v = ledView(*r.ui, t);
    ok(laneKeys(v) == 1u << 5, "a hit flips its lane (5 on, selected 3 off, 6's flip is over): " + bin(laneKeys(v), 10));
    r.tp.playing = 0;
    v = ledView(*r.ui, t);
    ok(laneKeys(v) == 1u << 3, "stopped, no flips: " + bin(laneKeys(v), 10));
    for (int i = 0; i < app::kLanes; ++i) r.tp.hitAtMs[i] = 0;

    // STEP's grid: steps that play, the cursor slow, keys 9/10 the pages
    r.key(Key::Lane);
    r.ui->layerDown(0); r.ui->layerUp(0);
    r.lane(0).len = 16; r.lane(0).source = SRC_STEPS;
    for (int i = 0; i < 16; ++i) r.st(0, i).flags = 0;
    r.st(0, 1).flags = kStepOn; r.st(0, 4).flags = kStepOn; r.st(0, 9).flags = kStepOn;
    r.stepNext();
    ok(r.ui->mode() == Mode::Step && !r.ui->tracker(), "STEP's grid is on screen");
    const int cur = r.ui->cursor();
    v = ledView(*r.ui, at(false, false));
    const uint16_t dark = laneKeys(v);
    ok(!strcmp(laneQuestion(v), "WHICH STEPS"), std::string("the grid asks which steps: ") + laneQuestion(v));
    ok((dark & 0xFF & ~(1u << cur)) == ((1u << 1 | 1u << 4) & ~(1u << cur)), "steps 2 and 5 lit on page one: " + bin(dark, 10));
    ok(!(dark & 1u << 8) && (dark & 1u << 9), "page one: key 10 says a page after, key 9 dark: " + bin(dark, 10));
    v = ledView(*r.ui, at(true, false));
    ok((laneKeys(v) ^ dark) == 1u << cur, "the cursor blinks slowly, nothing else moves");
    // page two
    r.ui->layerDown(9); r.ui->layerUp(9);
    v = ledView(*r.ui, at(false, false));
    ok(r.ui->stepPage() == 1, "key 10 pages forward");
    ok((laneKeys(v) & 1u << 8) && !(laneKeys(v) & 1u << 9), "page two of two: key 9 lit, key 10 dark: " + bin(laneKeys(v), 10));
    ok((laneKeys(v) & 1u << 1) || r.ui->cursor() == 9, "step 10 is key 2 on page two: " + bin(laneKeys(v), 10));
    r.ui->layerDown(8); r.ui->layerUp(8);

    // a lock: held past the long press, let go; it blinks fast on the grid and on a sound page, where the keys pick the locked step
    r.ui->layerDown(2); r.sv.now += 2000; r.ui->tick(); r.ui->layerUp(2);
    ok(r.ui->lockOpen() && r.ui->lockIdx() == 2, "holding step 3 opens its lock");
    v = ledView(*r.ui, at(false, true)); const uint16_t on = laneKeys(v);
    v = ledView(*r.ui, at(false, false)); const uint16_t off = laneKeys(v);
    ok((on & 1u << 2) && !(off & 1u << 2), "the open lock blinks fast on the grid");
    r.soundPage(faceOf(Place::Excite, r.ui->project().sounds[r.ui->sel()].engine, 0).page);   // (EXCITE's first face: the engine's oscillator)
    ok(r.ui->mode() == Mode::Sound && r.ui->lockOpen(), "a sound page keeps the lock open");
    v = ledView(*r.ui, at(true, true));
    const uint16_t lon = laneKeys(v);
    ok(!strcmp(laneQuestion(v), "WHICH STEP IS LOCKED"), std::string("a sound page with a lock asks which step: ") + laneQuestion(v));
    ok(lon == (1u << 1 | 1u << 2 | 1u << 4), "steps lit, the lock on in its fast half, no cursor, no paging: " + bin(lon, 10));
    v = ledView(*r.ui, at(true, false));
    ok(laneKeys(v) == (1u << 1 | 1u << 4), "and off in the other half: " + bin(laneKeys(v), 10));

    // the tracker's keys are lanes
    r.key(Key::Lane);
    for (int i = 0; i < 3; ++i) r.stepNext();
    ok(r.ui->tracker(), "the tracker is on screen");
    v = ledView(*r.ui, t);
    ok(!strcmp(laneQuestion(v), "WHICH LANE") && laneKeys(v) == 1u << r.ui->sel(), "the tracker lights the selected lane: " + bin(laneKeys(v), 10));
}

static void clockRules() {
    const uint32_t lit = at(false, true), dark = at(false, false);
    ok(clockBar(-1, app::EN_PEAK, lit) == 0, "stopped: dark");
    // the phrase line: the Ground's first beat blinks the whole bar
    for (int s = 0; s < cap::kStepsPerBeat; ++s) {
        ok(clockBar(s, app::EN_GROUND, lit) == (1u << kBarSegs) - 1u, "the phrase line, lit half: all " + std::to_string(s));
        ok(clockBar(s, app::EN_GROUND, dark) == 0, "the phrase line, dark half " + std::to_string(s));
    }
    // a later bar's first beat is not the phrase line: its head is the bottom segment
    ok(clockBar(cap::kStepsPerBar, app::EN_LIFT, dark) == 1u, "bar two's one: the bottom segment " + bin(clockBar(cap::kStepsPerBar, app::EN_LIFT, dark), 12));
    // the head reaches the top on the bar's last step, at every Energy, and a beat later at Lift fills solid
    const int last = 2 * cap::kStepsPerBar - 1;
    for (int e = app::EN_BREAK; e <= app::EN_PEAK; ++e)
        ok((clockBar(last, (uint8_t)e, dark) >> (kBarSegs - 1)) & 1, "the head on the top segment at the bar's end, Energy " + std::to_string(e));
    ok(clockBar(last, app::EN_LIFT, dark) == (1u << kBarSegs) - 1u, "Lift: solid at the bar's end");
    // Energy is how solid the fill is: Break < Ground < Lift <= Peak, at every step
    for (int s = cap::kStepsPerBar; s < 2 * cap::kStepsPerBar; ++s) {
        const int b = count(clockBar(s, app::EN_BREAK, dark)), g = count(clockBar(s, app::EN_GROUND, dark));
        const int l = count(clockBar(s, app::EN_LIFT, dark)), p = count(clockBar(s, app::EN_PEAK, dark));
        ok(b <= g && g <= l && l <= p, "Energy never thins the fill, step " + std::to_string(s));
        const uint16_t lift = clockBar(s, app::EN_LIFT, dark), peak = clockBar(s, app::EN_PEAK, dark);
        ok((lift & ~peak) == 0, "Peak lights everything Lift does, step " + std::to_string(s));
    }
    // the shapes at the start of beat three (step 8 of bar two: head on segment 6)
    const int s3 = cap::kStepsPerBar + 2 * cap::kStepsPerBeat;
    ok(clockBar(s3, app::EN_BREAK, dark) == 0b0000001001001, "Break: each beat's first and the head " + bin(clockBar(s3, app::EN_BREAK, dark), 12));
    ok(clockBar(s3, app::EN_GROUND, dark) == 0b0000001011011, "Ground: two of each three " + bin(clockBar(s3, app::EN_GROUND, dark), 12));
    ok(clockBar(s3, app::EN_LIFT, dark) == 0b0000001111111, "Lift: solid to the head " + bin(clockBar(s3, app::EN_LIFT, dark), 12));
    ok(clockBar(s3, app::EN_PEAK, dark) == 0b0001001111111, "Peak: solid, and the next beat's first already lit " + bin(clockBar(s3, app::EN_PEAK, dark), 12));
    // the head moves up as the bar goes, never down
    int prev = -1;
    for (int s = cap::kStepsPerBar; s < 2 * cap::kStepsPerBar; ++s) {
        int top = 0;
        for (uint16_t b = clockBar(s, app::EN_LIFT, dark); b > 1; b >>= 1) ++top;
        ok(top >= prev, "the head never goes down, step " + std::to_string(s));
        prev = top;
    }
}

static void peakRules() {
    ok(peakBar(0) == 0, "silence: dark");
    ok(peakBar(1.0f) == (1u << kBarSegs) - 1u, "full scale: all twelve");
    ok(peakBar(207 / 32767.0f + 1e-6f) == 1u, "-44 dB: the bottom segment");
    ok(peakBar(16422 / 32767.0f + 1e-6f) == 0xFF && peakBar(16000 / 32767.0f) == 0x7F, "-6 dB: the eighth segment at 16422");
}

// HAND held (P05): the keys answer "which cards": a slot with a card is on, a card on the table blinks slowly, an empty slot is dark
static void handRules() {
    Rig r;
    r.pj->hand[0] = app::cardId("D01");
    r.pj->hand[1] = app::cardId("M13");
    r.pj->hand[4] = app::cardId("M01");
    r.ui->keyDown(Key::Spare);
    const uint32_t on = at(true, false), off = at(false, false);
    LedView v = ledView(*r.ui, off);
    ok(!strcmp(laneQuestion(v), "WHICH CARDS") && laneKeys(v) == 0x13u, "HAND lights the slots with a card: " + bin(laneKeys(v), 10));
    r.ui->layerDown(1); r.ui->layerUp(1);   // (stopped: Chop It Up is down at once)
    ok(laneKeys(ledView(*r.ui, on)) == 0x13u && laneKeys(ledView(*r.ui, off)) == 0x11u, "a card on the table blinks its key slowly");
    r.ui->keyUp(Key::Spare);
    ok(!strcmp(laneQuestion(ledView(*r.ui, off)), "WHICH LANE"), "let go, the keys are lanes again");
}

// left M held: the keys answer "which lanes sound", a flip that waits for the bar line blinking; SHIFT on MIX: which lanes are solo
static void muteRules() {
    Rig r;
    const uint32_t on = at(true, false), off = at(false, false);
    const auto tap = [&](int l) { r.ui->layerDown(l); r.ui->layerUp(l); };
    r.pj->sounds[2].mute = 1;
    r.ui->keyDown(Key::Mute);
    LedView v = ledView(*r.ui, off);
    ok(!strcmp(laneQuestion(v), "WHICH LANES SOUND") && laneKeys(v) == 0x3FBu, "M held lights the lanes that are not muted: " + bin(laneKeys(v), 10));
    tap(4);   // (stopped: at once)
    ok(laneKeys(ledView(*r.ui, off)) == 0x3EBu && laneKeys(ledView(*r.ui, on)) == 0x3EBu, "stopped, a lane muted goes dark at once");
    r.ui->keyUp(Key::Mute);
    r.play(40);
    r.ui->keyDown(Key::Mute);
    tap(1); tap(2);
    ok(laneKeys(ledView(*r.ui, on)) == 0x3EFu && laneKeys(ledView(*r.ui, off)) == 0x3E9u, "playing, both lanes that wait for the bar blink, the one going and the one coming back: "
       + bin(laneKeys(ledView(*r.ui, off)), 10));
    tap(1);
    ok(laneKeys(ledView(*r.ui, off)) == 0x3EBu, "pressed again, lane 2 waits for nothing");
    r.play(1000);   // (past the bar line)
    ok(laneKeys(ledView(*r.ui, on)) == 0x3EFu && laneKeys(ledView(*r.ui, off)) == 0x3EFu, "landed, lane 3 sounds and nothing blinks: " + bin(laneKeys(ledView(*r.ui, off)), 10));
    r.ui->keyUp(Key::Mute);
    ok(!strcmp(laneQuestion(ledView(*r.ui, off)), "WHICH LANE"), "let go, the keys are lanes again");
    r.key(Key::Mixer);
    r.ui->keyDown(Key::Shift);
    v = ledView(*r.ui, off);
    ok(!strcmp(laneQuestion(v), "WHICH LANES ARE SOLO") && laneKeys(v) == 0, "SHIFT on MIX, no solo: dark");
    tap(0); tap(5);
    ok(laneKeys(ledView(*r.ui, off)) == 0x21u, "two lanes solo: " + bin(laneKeys(ledView(*r.ui, off)), 10));
    r.ui->keyUp(Key::Shift);
}

int main() {
    laneRules();
    handRules();
    muteRules();
    clockRules();
    peakRules();
    printf("leds: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
