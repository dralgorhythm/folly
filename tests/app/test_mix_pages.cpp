// The pages beside MIX (app/modes/MixPages.h): how the arrows and the three bars go through them, that every value they hold has a knob that moves
// it, what MODEL and TIME go through, what CLEAR and SHIFT + the three bars do, and whose the last knob is.
#include <cstdio>
#include <set>

#include "ScreenStates.h"
#include "app/FxKinds.h"
#include "app/FxPresets.h"

static int checks = 0, fails = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) { ++fails; printf("FAIL %s\n", what.c_str()); }
}

namespace {
constexpr int kLane = 3, kLast = FxMode::kKnobs - 1, kModel = 0, kPreset = 1, kTime = 0;
struct Open {
    Rig r;
    explicit Open(int page) {
        r.ui->layerDown(kLane); r.ui->layerUp(kLane);
        r.mixPage(page);
    }
    Cell cell(int i) { Cell c[FxMode::kKnobs]; r.ui->cells(c); return c[i]; }
    std::string label(int i) { return cell(i).label.c_str(); }
    std::string value(int i) { return cell(i).value.c_str(); }
    void turn(int i, int d) { r.ui->turn(i, d); r.sv.now += 1000; r.ui->tick(); }
    FxSettings& fx() { return r.pj->fx; }
};
constexpr int kPages[] = {MixPages::Filter, MixPages::SendA, MixPages::SendB};   // those with a level above them

std::string wordOf(int view, int i) { return std::string(fxViewName(view)) + " " + fxDef(view, i).name; }

void goesThrough() {
    Rig r;
    r.key(Key::Mixer);
    ok(r.ui->faces() == MixPages::PAGES && r.ui->face() == 0, "MIX opens on itself");
    for (int i = 1; i <= MixPages::PAGES; ++i) { r.key(Key::Right); ok(r.ui->face() == i % MixPages::PAGES, "the right arrow goes round"); }
    r.key(Key::Left);
    ok(r.ui->face() == MixPages::SendB, "and the left one the other way");
    r.key(Key::Mixer); r.key(Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer && r.ui->face() == 0, "left on another page, MIX still opens on itself");
    for (const int page : kPages) {
        Open o(page);
        const std::string first = o.label(0);
        o.r.key(Key::Ok);
        ok(o.label(kModel) == "MODEL" && o.r.ui->mixPages().choosing(), "the three bars go up to MODEL");
        o.r.key(Key::Ok);
        ok(o.label(0) == first && o.r.ui->face() == page, "and back to " + first);
        o.r.ui->layerDown(5); o.r.ui->layerUp(5);
        ok(o.r.ui->face() == page && o.r.ui->sel() == 5, "a lane key picks the lane, and the page stays");
    }
}

// A little of FILTER is a loop of REPEAT's, and a stopped tape of TAPE's: a new MODEL starts at OFF (#1203), and one undo has the old one back as it was
void aModelStartsAtOff() {
    for (int to = 1; to < kPunchModels; ++to) {
        Open o(MixPages::Filter);
        for (int k = 0; k < 20; ++k) o.turn(0, -1);
        const int16_t amount = o.fx().punch[kPunchAmount];
        ok(punchAmount(amount) < 0, "FILTER is turned to the left");
        o.r.key(Key::Ok);
        o.r.ui->tick();
        for (int k = 0; k < to; ++k) o.r.ui->turn(kModel, 1);
        ok(o.fx().punch[kPunchModel] == to && punchAmount(o.fx().punch[kPunchAmount]) == 0, "MODEL " + o.value(kModel) + " starts at OFF");
        o.r.sv.now += 5000;
        o.r.ui->tick();
        o.r.key(Key::SongK);
        ok(o.fx().punch[kPunchModel] == 0 && o.fx().punch[kPunchAmount] == amount, "and one undo has FILTER back where it was: " + std::to_string(o.fx().punch[kPunchModel]) + " " + std::to_string(o.fx().punch[kPunchAmount]));
    }
}

// Every knob of a page and of the level above it, turned from end to end: its reading moves, and what moved, of all that the effects store
void turnsEvery(int page, void (*set)(FxSettings&), std::set<std::string>& moved) {
    for (const bool up : {false, true})
        for (int i = 0; i < FxMode::kKnobs; ++i) {
            Open o(page);
            set(o.fx());
            if (up) o.r.key(Key::Ok);
            if (o.label(i).empty()) continue;
            const FxSettings was = o.fx();
            const std::string first = o.value(i), name = o.label(i);
            bool shown = false;
            for (const int d : {-1, 1})
                for (int k = 0; k < 140; ++k) {
                    o.turn(i, d);
                    shown = shown || o.value(i) != first;
                    for (int v = 0; v < FX_VIEWS; ++v)
                        if (v != FX_SENDS) for (int n = 0; n < fxValueCount(v); ++n) if (fxValues(o.fx(), v, kLane)[n] != fxValues(was, v, kLane)[n]) moved.insert(wordOf(v, n));
                }
            ok(shown && !o.cell(i).dis, std::to_string(page) + " " + name + ": its reading moves");
        }
}

void everyValueHasAKnob() {
    std::set<std::string> have;
    for (int m = 0; m < kPunchModels; ++m) {
        static int model;
        model = m;
        turnsEvery(MixPages::Filter, [](FxSettings& fx) { fx.punch[kPunchModel] = (int16_t)model; }, have);
        turnsEvery(MixPages::SendA, [](FxSettings& fx) { setFxModel(fx, FX_DELAY, model); }, have);
        turnsEvery(MixPages::SendB, [](FxSettings& fx) { setFxModel(fx, FX_REVERB, model); }, have);
    }
    turnsEvery(MixPages::SendA, [](FxSettings& fx) { fx.slots[0] = SLOT_CHORUS; }, have);
    turnsEvery(MixPages::Eq, [](FxSettings&) {}, have);
    turnsEvery(MixPages::Comp, [](FxSettings& fx) { fx.comp[0] = 1; }, have);
    turnsEvery(MixPages::Pump, [](FxSettings&) {}, have);
    for (const int v : {FX_DELAY, FX_REVERB, FX_CHORUS, FX_PUNCH, FX_COMP})
        for (int k = 0; k < fxValueCount(v); ++k)
            if (v != FX_PUNCH || (k != kPunchWidth && k != kPunchInto)) ok(have.count(wordOf(v, k)), wordOf(v, k) + " has a knob");   // (WIDTH is on MIX itself, INTO REVERB on its gold layer)
}

void models() {
    for (const int page : kPages) {
        Open o(page);
        const int n = o.r.ui->mixPages().models(), slot = page == MixPages::SendB, other = o.fx().slots[slot ^ 1];
        o.r.key(Key::Ok);
        for (int k = 0; k < n; ++k) o.turn(kModel, -1);
        std::set<std::string> seen;
        for (int k = 0; k < n; ++k) { seen.insert(o.value(kModel)); o.turn(kModel, 1); }
        ok(n > 1 && (int)seen.size() == n && o.fx().slots[slot ^ 1] == other, "MODEL goes through each of them, and the other send stays");
    }
}

void presets() {
    for (const int view : {FX_DELAY, FX_REVERB, FX_CHORUS}) {
        Open o(view == FX_REVERB ? MixPages::SendB : MixPages::SendA);
        if (view == FX_CHORUS) o.fx().slots[0] = SLOT_CHORUS;
        const MixPages& p = o.r.ui->mixPages();
        const std::string name = fxViewName(view);
        const int n = fxPresets(view), back = kFxParams - 1;
        const FxSettings was = o.fx();
        const std::string send = o.value(kLast);
        fxValues(o.fx(), view, 0)[back] = 90;
        o.r.key(Key::Ok);
        ok(o.label(kPreset) == "PRESET" && o.value(kPreset) == "YOUR OWN" && p.choices() == p.models(), name + ": the names are the models' until PRESET turns");
        std::set<std::string> seen;
        std::set<int> kinds;
        for (int i = 0; i < n; ++i) {
            o.turn(kPreset, 1);
            seen.insert(o.value(kPreset));
            kinds.insert(p.model());
            ok(o.value(kPreset) == fxPresetName(view, i) && p.choices() == n && p.choice() == i, name + ": PRESET " + fxPresetName(view, i));
        }
        o.turn(kPreset, 1);
        ok(p.choice() == n - 1 && (int)seen.size() == n && (view == FX_CHORUS || (int)kinds.size() == fxMax(fxDef(view, kFxModel)) + 1), name + ": it ends at the last, with every model among them");
        ok(fxValues(o.fx(), view, 0)[back] == 90, name + ": RETURN stays");
        o.r.key(Key::Ok);
        ok(o.value(kLast) == send, name + ": and so does the lane's send");
        o.turn(2, 3); o.r.key(Key::Ok);
        ok(o.value(kPreset) == "YOUR OWN", name + ": a knob turned makes it your own");
        o.turn(kPreset, -1);
        ok(p.choice() == n - 1, name + ": to the left, the wildest comes first");
        ok(o.fx().slots[0] == was.slots[0] && o.fx().slots[1] == was.slots[1], name + ": the sends hold what they held");
    }
    Open o(MixPages::SendA);
    o.turn(1, 9);
    const FxSettings mine = o.fx();
    o.r.key(Key::Ok);
    for (int i = 0; i < 3; ++i) o.r.ui->turn(kPreset, 1);
    o.r.key(Key::SongK);
    ok(!memcmp(mine.delay, o.fx().delay, sizeof(mine.delay)), "UNDO brings your own knobs back after a run of presets");
}

void time() {
    Open o(MixPages::SendA);
    for (int k = 0; k < 10; ++k) o.turn(kTime, -1);
    float bar = -1.0f;
    for (const char* l : {"1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/8.", "1/4", "20 ms", "21 ms"}) {
        ok(o.value(kTime) == l && o.cell(kTime).bar > bar, std::string("TIME: ") + l + ", shown " + o.value(kTime));
        bar = o.cell(kTime).bar;
        o.turn(kTime, 1);
    }
    o.turn(kTime, 200);
    ok(o.value(kTime) == "1000 ms" && o.cell(kTime).bar == 1.0f, "TIME ends at a second: " + o.value(kTime));
    o.turn(kTime, -127); o.turn(kTime, -50);
    ok(o.value(kTime) == "1/4", "a fast turn down stops at the longest length: " + o.value(kTime));
}

void clearAndOff() {
    {
        Open o(MixPages::Filter);
        o.turn(0, 30); o.fx().punch[kPunchWidth] = 20;
        const int16_t was = o.fx().punch[kPunchAmount];
        o.r.key(Key::Clear);
        ok(punchAmount(o.fx().punch[kPunchAmount]) == 0 && o.fx().punch[kPunchWidth] == 20, "CLEAR on FILTER leaves MIX's WIDTH");
        o.r.key(Key::SongK);
        ok(o.fx().punch[kPunchAmount] == was, "UNDO brings it back");
    }
    {
        Open o(MixPages::Filter);
        int16_t* const p = o.fx().punch;
        for (const int i : {4, 5, 6}) o.turn(i, 40);   // DRIVE, BITS, RATE, and AMOUNT stands at rest
        p[kPunchLow] = 90;
        const int16_t was[] = {p[kPunchDrive], p[kPunchBits], p[kPunchRate]};
        auto rest = [&] { return p[kPunchDrive] == fxDefault(FX_PUNCH, kPunchDrive) && p[kPunchBits] == fxDefault(FX_PUNCH, kPunchBits) && p[kPunchRate] == fxDefault(FX_PUNCH, kPunchRate); };
        ok(!rest(), "DRIVE, BITS and RATE turned");
        o.r.key(Key::Clear);
        ok(rest() && p[kPunchLow] == 90, "CLEAR on FILTER puts DRIVE, BITS and RATE back too, and leaves EQ's LOW");
        o.r.key(Key::SongK);
        ok(!memcmp(was, p + kPunchDrive, sizeof(was)), "UNDO brings all three back");
    }
    Open o(MixPages::SendA);
    o.r.key(Key::Ok); o.turn(kModel, 1); o.r.key(Key::Ok);
    o.turn(1, 9); o.turn(kLast, 30);
    const std::string model = o.r.ui->mixPages().modelName(o.r.ui->mixPages().model()), send = o.value(kLast);
    o.r.key(Key::Clear);
    ok(o.r.ui->mixPages().modelName(o.r.ui->mixPages().model()) == model && o.value(kLast) == send && o.fx().delay[2] == fxDefault(FX_DELAY, 2), "CLEAR on DELAY keeps its MODEL and the lane's send");
    o.r.shiftKey(Key::Ok);
    ok(o.r.pj->grounds[o.r.tp.pat].fxOff == 1u << OFF_DELAY && o.r.ui->face() == MixPages::SendA, "SHIFT + the three bars: off in this Ground, and the page stays");
    o.r.shiftKey(Key::Ok);
    ok(!o.r.pj->grounds[o.r.tp.pat].fxOff, "and on again");
}

void lanesTogether() {
    Open o(MixPages::SendA);
    const auto send = [&](int lane) { return o.r.pj->sounds[lane].colour[engines::colour::DELAY]; };
    const int16_t was[] = {send(1), send(2), send(5)};
    const int16_t feedback = o.fx().delay[2];
    o.r.ui->layerDown(1); o.r.ui->layerDown(2);
    o.r.ui->turn(kLast, 5);
    o.r.ui->turn(1, 3);
    o.r.ui->layerUp(1); o.r.ui->layerUp(2);
    ok(send(1) > was[0] && send(2) > was[1] && send(5) == was[2], "two lane keys held: the last knob turns both sends, and no other");
    ok(o.fx().delay[2] != feedback, "and FEEDBACK is still the one that every lane shares");
}

void pump() {
    Open o(MixPages::Pump);
    const auto title = [&] { Text t; o.r.ui->mixPages().title(t); return std::string(t.c_str()); };
    int16_t& far = o.r.pj->sounds[kLane].colour[engines::colour::DUCK];
    o.turn(kLast, 10);
    ok(far > 0 && title().rfind("PUMP", 0) == 0, "the last knob is how far the lane goes down");
    o.r.ui->layerDown(0); o.r.ui->layerUp(0);
    ok(title() == "LANE 1 PUMPS OTHERS" && o.cell(kLast).idle, "the lane that pushes has no PUMP itself, and the title says what it does: " + title());
    o.turn(0, 1);
    ok(title().rfind("PUMP", 0) == 0 && !o.cell(kLast).idle, "PUSHED BY another lane: now it has one");
    o.r.shiftKey(Key::Ok);
    ok(o.r.pj->grounds[o.r.tp.pat].fxOff == 1u << OFF_DUCK && o.r.ui->face() == MixPages::Pump, "SHIFT + the three bars: no pumping in this Ground");
    o.r.shiftKey(Key::Ok);
    o.r.key(Key::Ok);
    ok(!o.r.ui->mixPages().choosing(), "there is no level above");
}

void comp() {
    Open o(MixPages::Comp);
    o.turn(kLast, 20);
    ok(o.fx().comp[0] && o.fx().comp[6] == 20, "the last knob is how much, and switches it on");
    o.turn(0, -9);
    const int16_t was = o.fx().comp[1];
    o.r.key(Key::Clear);
    ok(o.fx().comp[1] == fxDefault(FX_COMP, 1), "CLEAR puts the page back");
    ok(o.fx().comp[kFxDuckDepth] == fxDefault(FX_COMP, kFxDuckDepth), "and PUMP's knobs stay as they were");
    o.r.key(Key::SongK);
    ok(o.fx().comp[1] == was, "UNDO brings it back");
}
// A page whose one knob keeps others from being heard is at 0: each of those, turned, names that knob, and a knob that is heard all the same (DRIVE,
// BITS and RATE with the filter off) says nothing; once it is up, none does
void saysWhatToTurn() {
    constexpr uint32_t kAll = ~0u;
    const struct { int page, opens; uint32_t wait; void (*shut)(FxSettings&); } kWaits[] = {
        {MixPages::Filter, 0, 1u << 1, [](FxSettings& fx) { fx.punch[kPunchAmount] = fxDefault(FX_PUNCH, kPunchAmount); }},
        {MixPages::Comp, kLast, kAll, [](FxSettings& fx) { fx.comp[0] = 0; }},
        {MixPages::Pump, 3, kAll, [](FxSettings& fx) { fx.comp[kFxDuckDepth] = 0; }},
    };
    for (const auto& w : kWaits) {
        Open o(w.page);
        w.shut(o.fx());
        const std::string first = "TURN " + o.label(w.opens) + " ";
        const auto said = [&](int i) { const char* const s = o.r.ui->mixPages().waitsFor(i); return std::string(s ? s : ""); };
        for (int i = 0; i < FxMode::kKnobs; ++i)
            if (!o.label(i).empty()) ok(i == w.opens || !(w.wait >> i & 1u) ? said(i).empty() : said(i).rfind(first, 0) == 0, o.label(i) + " says what it waits for, or nothing: " + said(i));
        o.turn(w.opens, 20);
        for (int i = 0; i < FxMode::kKnobs; ++i) ok(said(i).empty(), std::to_string(w.page) + ": and then nothing waits: " + said(i));
    }
}
}  // namespace

int main() {
    saysWhatToTurn();
    goesThrough();
    aModelStartsAtOff();
    everyValueHasAKnob();
    models();
    presets();
    time();
    clearAndOff();
    lanesTogether();
    pump();
    comp();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
