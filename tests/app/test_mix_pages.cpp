// The pages beside MIX (app/modes/MixPages.h): every value they hold has a knob that moves it.
#include <cstdio>
#include <set>

#include "ScreenStates.h"
#include "app/FxKinds.h"
#include "app/FxParams.h"
#include "app/FxPresets.h"

static int checks = 0, fails = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) {
        ++fails;
        printf("FAIL %s\n", what.c_str());
    }
}

namespace {
constexpr int kLane = 3, kLast = FxMode::kKnobs - 1, kModel = 0, kFilterModel = 2, kPreset = 1, kTime = 0;
struct Open {
    Rig r;
    explicit Open(int page) {
        r.sv.readsWork = false;
        r.ui->layerDown(kLane);
        r.ui->layerUp(kLane);
        r.mixPage(page);
    }
    Cell cell(int i) {
        Cell c[FxMode::kKnobs];
        r.ui->cells(c);
        return c[i];
    }
    std::string label(int i) { return cell(i).label.c_str(); }
    std::string value(int i) { return cell(i).value.c_str(); }
    void turn(int i, int d) {
        r.ui->turn(i, d);
        r.sv.now += 1000;
        r.ui->tick();
    }
    FxSettings& fx() { return r.pj->fx; }
    std::string toast() {
        const char* const t = r.ui->toast();
        return t ? t : "";
    }
    std::string title() {
        Text t;
        r.ui->mixPages().title(t);
        return t.c_str();
    }
};
constexpr int kPages[] = {MixPages::Filter, MixPages::SendA, MixPages::SendB};

std::string wordOf(int view, int i) { return std::string(fxViewName(view)) + " " + fxDef(view, i).name; }

void goesThrough() {
    Rig r;
    r.sv.readsWork = false;
    r.key(Key::Mixer);
    ok(r.ui->faces() == 3 && r.ui->face() == 0, "MIX opens on itself");
    r.key(Key::Right);
    ok(r.ui->mixPages().page() == MixPages::Scope, "the right arrow goes to SCOPE");
    r.key(Key::Right);
    ok(r.ui->mixPages().page() == MixPages::LaneEq, "then to the lane's EQ");
    r.key(Key::Right);
    ok(r.ui->mixPages().page() == MixPages::Theatre, "and round");
    r.key(Key::Left);
    ok(r.ui->mixPages().page() == MixPages::LaneEq, "and the left one the other way");
    r.key(Key::Mixer);
    r.key(Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer && r.ui->mixPages().page() == MixPages::LaneEq,
       "MIX opens again on the page it was left on");
    r.key(Key::Right);
    for (const int page : kPages) {
        Open o(page);
        const std::string first = o.label(0);
        if (page == MixPages::Filter) {   // MODEL is one of its eight
            ok(o.label(kFilterModel) == "MODEL", "FILTER has its MODEL");
            o.r.key(Key::Spare);
            ok(o.label(0) == first && !o.r.ui->mixPages().choosing(), "... and nothing above");
            continue;
        }
        const std::string low = o.label(5);
        o.r.key(Key::Spare);
        ok(o.label(5) == low, "a level up the lower row is still the effect's own");
        ok(o.label(kModel) == "MODEL" && o.r.ui->mixPages().choosing(), "the knob key goes up to MODEL");
        o.r.key(Key::Spare);
        ok(o.label(0) == first && o.r.ui->mixPages().page() == page, "and back to " + first);
        o.r.ui->layerDown(5);
        o.r.ui->layerUp(5);
        ok(o.r.ui->mixPages().page() == page && o.r.ui->sel() == 5, "a lane key picks the lane, and the page stays");
    }
}

// Its lane keys strike, as on every page of one lane; MIX and EQ only pick. Stopped, its picture moves as the note
// sounds.
void scopePlaysByHand() {
    static uint8_t arena[gfx::kFrameArenaBytes];
    for (const int page : {(int)MixPages::Theatre, (int)MixPages::Scope, (int)MixPages::LaneEq}) {
        Rig r;
        r.sv.readsWork = false;
        r.mixPage(page);
        r.ui->layerDown(3);
        r.ui->layerUp(3);
        LiveHit h;
        ok(r.ui->sel() == 3 && r.tp.live.pop(h) == (page == MixPages::Scope),
           "a lane key on page " + std::to_string(page) + " of MIX");
    }
    Rig r;
    r.sv.readsWork = false;
    r.mixPage(MixPages::Scope);
    const int lane = r.ui->sel();
    const auto land = [&] {   // art pixels that differ over the water from the last look
        static std::vector<uint16_t> was((size_t)gfx::kWidth * 249), now(was.size());
        gfx::Canvas cv(arena, sizeof arena);
        gfx::drawScreen(cv, *r.ui);
        cv.raster(now.data(), 0, 249);
        int n = 0;
        for (size_t i = 0; i < now.size(); ++i) n += now[i] != was[i];
        was = now;
        return n / 9;
    };
    const auto wait = [&](int ms) {
        const uint32_t from = r.ui->revision();
        for (int i = 0; i < ms; i += 11) {
            r.sv.now += 11;
            r.ui->tick();
            if (i % 33) continue;
            gfx::Canvas cv(arena, sizeof arena);
            gfx::drawScreen(cv, *r.ui);
        }
        return r.ui->revision() - from;
    };
    wait(6000);
    land();
    wait(500);
    ok(land() == 0, "stopped and silent, SCOPE lies still");
    r.tp.hitAtMs[lane] = r.tp.handAtMs[lane] = r.sv.now;
    r.sv.active[lane] = 1;
    r.sv.laneNow[lane] = 0.5f;
    ok(wait(500) > 10, "a note by hand draws it again and again");
    const int moved = [&] {
        land();
        wait(300);
        return land();
    }();
    ok(moved > 60, "and its land moves: " + std::to_string(moved) + " art px");
}

// In two bars whatever the Ground's length: on one of a bar, step 9 of the second time round is half the page further
// on
void crossesInTwoBars() {
    static uint8_t arena[gfx::kFrameArenaBytes];
    const auto boatAt = [&](int gstep) {
        Rig r;
        r.sv.readsWork = false;
        r.mixPage(MixPages::Scope);
        r.tp.playing = 1;
        r.tp.gstep = gstep;
        r.tp.shownStep = (int16_t)(gstep % cap::kStepsPerBar);
        r.tp.pstep = (uint16_t)(gstep % cap::kStepsPerBar);
        gfx::Canvas cv(arena, sizeof arena);
        gfx::drawScreen(cv, *r.ui);
        std::vector<uint16_t> row(gfx::kWidth);
        for (int y = 220; y < 255; ++y) {
            cv.raster(row.data(), y, 1);
            for (int x = 0; x < gfx::kWidth; ++x)
                if (row[(size_t)x] == gfx::rgb565(0xc83c30)) return x;
        }
        return -1;
    };
    const int once = boatAt(8), again = boatAt(24), third = boatAt(40);
    ok(once > 0 && again - once > gfx::kWidth / 3,
       "on a Ground of one bar the boat goes on over the page: " + std::to_string(once) + ", " + std::to_string(again));
    ok(third == once, "and comes in again after two");
}

// A little of FILTER would be a loop of REPEAT's or a stopped tape of TAPE's; one undo has the old one back.
void aModelStartsAtOff() {
    for (int to = 1; to < kPunchModels; ++to) {
        Open o(MixPages::Filter);
        for (int k = 0; k < 20; ++k) o.turn(0, -1);
        const int16_t amount = o.fx().punch[kPunchAmount];
        ok(punchAmount(amount) < 0, "FILTER is turned to the left");
        for (int k = 0; k < to; ++k) o.r.ui->turn(kFilterModel, 1);
        ok(o.fx().punch[kPunchModel] == to && punchAmount(o.fx().punch[kPunchAmount]) == 0,
           "MODEL " + o.value(kFilterModel) + " starts at OFF");
        o.r.sv.now += 5000;
        o.r.ui->tick();
        o.r.key(Key::SongK);
        ok(o.fx().punch[kPunchModel] == 0 && o.fx().punch[kPunchAmount] == amount,
           "and one undo has FILTER back where it was: " + std::to_string(o.fx().punch[kPunchModel]) + " " +
               std::to_string(o.fx().punch[kPunchAmount]));
    }
}

// Every knob of a page and of the level above it, end to end; `moved`: what changed of all that the effects store
void turnsEvery(int page, void (*set)(FxSettings&), std::set<std::string>& moved) {
    for (const bool up : {false, true})
        for (int i = 0; i < FxMode::kKnobs; ++i) {
            Open o(page);
            set(o.fx());
            if (up && !o.r.ui->mixPages().level()) continue;
            if (up) o.r.key(Key::Spare);
            if (o.label(i).empty()) continue;
            const FxSettings was = o.fx();
            const std::string first = o.value(i), name = o.label(i);
            bool shown = false;
            for (const int d : {-1, 1})
                for (int k = 0; k < 140; ++k) {
                    o.turn(i, d);
                    shown = shown || o.value(i) != first;
                    for (int v = 0; v < FX_VIEWS; ++v)
                        if (v != FX_SENDS)
                            for (int n = 0; n < fxValueCount(v); ++n)
                                if (fxValues(o.fx(), v, kLane)[n] != fxValues(was, v, kLane)[n])
                                    moved.insert(wordOf(v, n));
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
            // WIDTH is on MIX itself, INTO REVERB on its gold layer
            if (v != FX_PUNCH || (k != kPunchWidth && k != kPunchInto))
                ok(have.count(wordOf(v, k)), wordOf(v, k) + " has a knob");
}

void models() {
    for (const int page : kPages) {
        Open o(page);
        const int n = o.r.ui->mixPages().models(), slot = page == MixPages::SendB, other = o.fx().slots[slot ^ 1];
        o.r.key(Key::Spare);
        for (int k = 0; k < n; ++k) o.turn(kModel, -1);
        std::set<std::string> seen;
        for (int k = 0; k < n; ++k) {
            seen.insert(o.value(kModel));
            o.turn(kModel, 1);
        }
        ok(n > 1 && (int)seen.size() == n && o.fx().slots[slot ^ 1] == other,
           "MODEL goes through each of them, and the other send stays");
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
        o.r.key(Key::Spare);
        ok(o.label(kPreset) == "PRESET" && o.value(kPreset) == "YOUR OWN" && p.choices() == p.models(),
           name + ": the names are the models' until PRESET turns");
        std::set<std::string> seen;
        std::set<int> kinds;
        for (int i = 0; i < n; ++i) {
            o.turn(kPreset, 1);
            seen.insert(o.value(kPreset));
            kinds.insert(p.model());
            ok(o.value(kPreset) == fxPresetName(view, i) && p.choices() == n && p.choice() == i,
               name + ": PRESET " + fxPresetName(view, i));
        }
        o.turn(kPreset, 1);
        ok(p.choice() == n - 1 && (int)seen.size() == n &&
               (view == FX_CHORUS || (int)kinds.size() == fxMax(fxDef(view, kFxModel)) + 1),
           name + ": it ends at the last, with every model among them");
        ok(fxValues(o.fx(), view, 0)[back] == 90, name + ": RETURN stays");
        o.r.key(Key::Spare);
        ok(o.value(kLast) == send, name + ": and so does the lane's send");
        o.turn(3, 3);
        o.r.key(Key::Spare);
        ok(o.value(kPreset) == "YOUR OWN", name + ": a knob turned makes it your own");
        o.turn(kPreset, -1);
        ok(p.choice() == n - 1, name + ": to the left, the wildest comes first");
        ok(o.fx().slots[0] == was.slots[0] && o.fx().slots[1] == was.slots[1],
           name + ": the sends hold what they held");
    }
    Open o(MixPages::SendA);
    o.turn(1, 9);
    const FxSettings mine = o.fx();
    o.r.key(Key::Spare);
    for (int i = 0; i < 3; ++i) o.r.ui->turn(kPreset, 1);
    o.r.key(Key::SongK);
    ok(!memcmp(mine.delay, o.fx().delay, sizeof(mine.delay)), "UNDO brings your own knobs back after a run of presets");
}

// At every tempo and from any time a song holds; a fast turn stops at the first length
void time() {
    const auto ms = [](DelayTime t, int bpm) { return delayMs(t.mode, t.time, bpm); };
    for (const int bpm : {40, 59, 60, 61, 100, 118, 180, 300})
        for (const int way : {1, -1}) {
            DelayTime t = {0, (int16_t)(way > 0 ? 0 : 127)};
            if (way < 0) t = delayTimeTurned(delayTimeTurned({1, 0}, 1, bpm), 127, bpm);
            int seen = 0, turns = 0;
            bool only = true;
            for (;; ++turns) {
                seen |= 1 << t.mode;
                const DelayTime to = delayTimeTurned(t, way, bpm);
                if (to.mode == t.mode && to.time == t.time) break;
                only = only && (ms(to, bpm) > ms(t, bpm)) == (way > 0) &&
                    (delayTimeBar(to, bpm) > delayTimeBar(t, bpm)) == (way > 0) && turns < 200;
                if (!only) break;
                t = to;
            }
            ok(only && (seen & 0xfe) == 0xfe,
               std::to_string(bpm) + " BPM, " + (way > 0 ? "longer" : "shorter") +
                   " at every click and past all seven lengths, " + std::to_string(turns) + " clicks");
            const float end = delayTimeBar(t, bpm);
            ok(std::fabs(end - (way > 0 ? 1.0f : 0.0f)) < 1e-4f, "and it ends at the end: " + std::to_string(end));
        }
    for (int v = 0; v < 128; ++v)
        for (const int way : {1, -1}) {
            const DelayTime t = {0, (int16_t)v}, to = delayTimeTurned(t, way, 118);
            if (to.mode || to.time != v)
                if ((ms(to, 118) > ms(t, 118)) != (way > 0))
                    ok(false, "from a stored " + std::to_string(v) + " the wrong way");
        }
    Open o(MixPages::SendA);
    o.r.pj->bpm = 118;
    o.r.pj->grounds[o.r.tp.pat].bpm = kFollowBpm;
    o.fx().delay[0] = 7;
    float bar = -1.0f;
    for (const char* l : {"1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/8.", "1/4"}) {
        ok(o.value(kTime) == l && o.cell(kTime).bar > bar, std::string("TIME: ") + l + ", shown " + o.value(kTime));
        bar = o.cell(kTime).bar;
        o.turn(kTime, 1);
    }
    ok(std::atoi(o.value(kTime).c_str()) > 508 && std::atoi(o.value(kTime).c_str()) < 540,
       "past 1/4 (508 ms) it goes on longer: " + o.value(kTime));
    o.turn(kTime, 200);
    ok(o.value(kTime) == "1000 ms" && o.cell(kTime).bar > 0.9999f, "TIME ends at a second: " + o.value(kTime));
    o.turn(kTime, -127);
    ok(o.value(kTime) == "1/4", "a fast turn down stops at the longest length: " + o.value(kTime));
    for (int k = 0; k < 7; ++k) o.turn(kTime, -1);
    ok(o.value(kTime).find(" ms") != std::string::npos && o.fx().delay[0] == 0,
       "before 1/16T (85 ms) a shorter one: " + o.value(kTime));
    o.turn(kTime, -127);
    ok(o.value(kTime) == "20 ms" && o.cell(kTime).bar == 0.0f, "down to 20 ms: " + o.value(kTime));
    o.turn(kTime, 127);
    ok(o.value(kTime) == "1/16T", "a fast turn up stops at the shortest length: " + o.value(kTime));
}

void clearAndOff() {
    {
        Open o(MixPages::Filter);
        o.turn(0, 30);
        o.fx().punch[kPunchWidth] = 20;
        const int16_t was = o.fx().punch[kPunchAmount];
        o.r.markedKey(Key::Clear);
        ok(punchAmount(o.fx().punch[kPunchAmount]) == 0 && o.fx().punch[kPunchWidth] == 20,
           "CLEAR on FILTER leaves MIX's WIDTH");
        o.r.key(Key::SongK);
        ok(o.fx().punch[kPunchAmount] == was, "UNDO brings it back");
    }
    {
        Open o(MixPages::Filter);
        int16_t* const p = o.fx().punch;
        for (const int i : {4, 5, 6}) o.turn(i, 40);   // DRIVE, BITS, RATE: AMOUNT stays at rest
        p[kPunchLow] = 90;
        const int16_t was[] = {p[kPunchDrive], p[kPunchBits], p[kPunchRate]};
        auto rest = [&] {
            return p[kPunchDrive] == fxDefault(FX_PUNCH, kPunchDrive) &&
                p[kPunchBits] == fxDefault(FX_PUNCH, kPunchBits) && p[kPunchRate] == fxDefault(FX_PUNCH, kPunchRate);
        };
        ok(!rest(), "DRIVE, BITS and RATE turned");
        o.r.markedKey(Key::Clear);
        ok(rest() && p[kPunchLow] == 90, "CLEAR on FILTER puts DRIVE, BITS and RATE back too, and leaves EQ's LOW");
        o.r.key(Key::SongK);
        ok(!memcmp(was, p + kPunchDrive, sizeof(was)), "UNDO brings all three back");
    }
    Open o(MixPages::SendA);
    o.r.key(Key::Spare);
    o.turn(kModel, 1);
    o.r.key(Key::Spare);
    o.turn(1, 9);
    o.turn(kLast, 30);
    const std::string model = o.r.ui->mixPages().modelName(o.r.ui->mixPages().model()), send = o.value(kLast);
    o.r.markedKey(Key::Clear);
    ok(o.r.ui->mixPages().modelName(o.r.ui->mixPages().model()) == model && o.value(kLast) == send &&
           o.fx().delay[2] == fxDefault(FX_DELAY, 2),
       "CLEAR on DELAY keeps its MODEL and the lane's send");
    o.r.sv.now += 400;   // (a press of its own)
    o.r.key(Key::Ok);
    ok(o.r.pj->grounds[o.r.tp.pat].fxOff == 1u << OFF_DELAY && o.r.ui->mixPages().page() == MixPages::SendA,
       "the three bars: off in this Ground, and the page stays");
    o.r.key(Key::Ok);
    ok(!o.r.pj->grounds[o.r.tp.pat].fxOff, "and on again");
}

void lanesTogether() {
    Open o(MixPages::SendA);
    const auto send = [&](int lane) { return o.r.pj->sounds[lane].colour[engines::colour::DELAY]; };
    const int16_t was[] = {send(1), send(2), send(5)};
    const int16_t feedback = o.fx().delay[2];
    o.r.ui->layerDown(1);
    o.r.ui->layerDown(2);
    o.r.ui->turn(kLast, 5);
    o.r.ui->turn(1, 3);
    o.r.ui->layerUp(1);
    o.r.ui->layerUp(2);
    ok(send(1) > was[0] && send(2) > was[1] && send(5) == was[2],
       "two lane keys held: the last knob turns both sends, and no other");
    ok(o.fx().delay[2] != feedback, "and FEEDBACK is still the one that every lane shares");
}

void pump() {
    Open o(MixPages::Pump);
    const auto title = [&] {
        Text t;
        o.r.ui->mixPages().title(t);
        return std::string(t.c_str());
    };
    int16_t& far = o.r.pj->sounds[kLane].colour[engines::colour::DUCK];
    o.turn(kLast, 10);
    ok(far > 0 && title().rfind("PUMP", 0) == 0, "the last knob is how far the lane goes down");
    o.r.ui->layerDown(0);
    o.r.ui->layerUp(0);
    ok(title() == "LANE 1 PUMPS OTHERS" && o.cell(kLast).idle,
       "the lane that pushes has no PUMP itself, and the title says what it does: " + title());
    o.turn(0, 1);
    ok(title().rfind("PUMP", 0) == 0 && !o.cell(kLast).idle, "PUSHED BY another lane: now it has one");
    o.r.key(Key::Ok);
    ok(o.r.pj->grounds[o.r.tp.pat].fxOff == 1u << OFF_DUCK && o.r.ui->mixPages().page() == MixPages::Pump,
       "the three bars: no pumping in this Ground");
    o.r.key(Key::Ok);
    o.r.key(Key::Spare);
    ok(!o.r.ui->mixPages().choosing(), "there is no level above");
}

void comp() {
    Open o(MixPages::Comp);
    o.turn(kLast, 20);
    ok(o.fx().comp[0] && o.fx().comp[6] == 20, "the last knob is how much, and switches it on");
    o.turn(0, -9);
    const int16_t was = o.fx().comp[1];
    o.r.markedKey(Key::Clear);
    ok(o.fx().comp[1] == fxDefault(FX_COMP, 1), "CLEAR puts the page back");
    ok(o.fx().comp[kFxDuckDepth] == fxDefault(FX_COMP, kFxDuckDepth), "and PUMP's knobs stay as they were");
    o.r.key(Key::SongK);
    ok(o.fx().comp[1] == was, "UNDO brings it back");
}
// A knob not heard while another is at rest says which to turn first
void saysWhatToTurn() {
    const auto word = [](Open& o, int i, int d = 1) {
        o.r.sv.now += 3000;
        o.r.ui->tick();
        o.turn(i, d);
        return o.toast();
    };
    const struct {
        int page, opens;
        uint32_t wait;
        void (*shut)(FxSettings&);
        const char* says;
    } kWaits[] = {
        {MixPages::Filter, 0, 1u << 1 | 1u << 3,
         [](FxSettings& fx) { fx.punch[kPunchAmount] = fxDefault(FX_PUNCH, kPunchAmount); }, "TURN FILTER FIRST"},
        {MixPages::Comp, kLast, 0x7f, [](FxSettings& fx) { fx.comp[0] = 0; }, "TURN COMP FIRST"},
        {MixPages::Pump, 3, 0x77, [](FxSettings& fx) { fx.comp[kFxDuckDepth] = 0; }, "TURN DEPTH FIRST"},
    };
    for (const auto& w : kWaits) {
        Open o(w.page);
        o.r.pj->sounds[kLane + 1].colour[engines::colour::DUCK] = 500;
        w.shut(o.fx());
        for (int i = 0; i < FxMode::kKnobs; ++i) {
            if (i == w.opens || o.label(i).empty()) continue;
            const std::string said = word(o, i);
            ok(said == (w.wait >> i & 1u ? w.says : ""), o.label(i) + " says what it waits for, or nothing: " + said);
        }
        o.turn(w.opens, 20);
        for (int i = 0; i < FxMode::kKnobs; ++i)
            if (!o.label(i).empty() && o.label(i) != "MODEL")
                ok(word(o, i).empty(), o.label(i) + ": and then nothing waits: " + o.toast());
    }
    {
        Open o(MixPages::Filter);
        o.fx().punch[kPunchAmount] = fxDefault(FX_PUNCH, kPunchAmount);
        ok(setLock(o.r.pj->grounds[o.r.tp.pat], 0, (uint8_t)(kLockFx + fxLockKey(FX_PUNCH, kPunchAmount) - kRtFxLock),
                   100) &&
               word(o, 1).empty(),
           "a step turns FILTER: RESO is heard there, and says nothing: " + o.toast());
    }
    {
        Open o(MixPages::Pump);
        for (Sound& s : o.r.pj->sounds) s.colour[engines::colour::DUCK] = 0;
        o.fx().comp[kFxDuckDepth] = 80;
        for (const int i : {0, 1, 2, 3, 4, 5, 6})
            ok(word(o, i, i ? 1 : -1) == "NO LANE HAS PUMP" || o.toast().empty() == (i == 0),
               o.label(i) + ": no lane goes down: " + o.toast());
        Open c(MixPages::Comp);
        for (Sound& s : c.r.pj->sounds) s.colour[engines::colour::DUCK] = 0;
        for (int i = 0; i < FxMode::kKnobs; ++i)
            if (c.label(i) == "MOST") {
                word(c, i, -20);
                ok(c.toast() != "NO LANE HAS PUMP", "MOST is COMP's, whoever pumps");
            }
    }
    {   // a lane the same left and right: WIDTH says what it needs, and turns once it has it
        Open o(MixPages::LaneEq);
        Sound& s = o.r.pj->sounds[kLane];
        s.engine = core::unit::Fm;
        s.slots = {};
        s.colour[engines::colour::PAN] = 0;
        ok(word(o, 7) == "NEEDS A STEREO SOUND" && s.colour[engines::colour::WIDTH] == 100,
           "WIDTH on a lane in the middle stays: " + o.toast());
        s.colour[engines::colour::PAN] = 300;
        ok(word(o, 7).empty() && s.colour[engines::colour::WIDTH] != 100, "WIDTH turns on a lane with PAN");
        s.colour[engines::colour::PAN] = 0;
        s.colour[engines::colour::WIDTH] = 100;
        s.slots.rec[1].effect = core::unit::LaneRoom;
        ok(word(o, 7).empty() && s.colour[engines::colour::WIDTH] != 100, "WIDTH turns on a lane with ROOM");
        s.colour[engines::colour::WIDTH] = 100;
        s.slots.rec[1].effect = core::unit::LaneCrush;
        ok(word(o, 7) == "NEEDS A STEREO SOUND" && s.colour[engines::colour::WIDTH] == 100,
           "CRUSH leaves a mono lane mono: " + o.toast());
    }
    for (const int page : {(int)MixPages::SendA, (int)MixPages::SendB}) {
        Open o(page);
        const int e = page == MixPages::SendA ? engines::colour::DELAY : engines::colour::REVERB;
        for (Sound& s : o.r.pj->sounds) s.colour[engines::colour::DELAY] = s.colour[engines::colour::REVERB] = 0;
        o.fx().punch[kPunchInto] = 0;
        for (int i = 0; i < kLast; ++i)
            if (!o.label(i).empty())
                ok(word(o, i) == "NO LANE SENDS HERE", o.label(i) + " with no lane sending: " + o.toast());
        if (page == MixPages::SendB) {
            o.r.pj->sounds[2].colour[engines::colour::DELAY] = 400;
            o.fx().punch[kPunchInto] = 60;
            ok(word(o, 1).empty(), "DELAY goes INTO REVERB: its knobs are heard");
            o.fx().punch[kPunchInto] = 0;
        }
        ok(setLock(o.r.pj->grounds[o.r.tp.pat], 0, (uint8_t)(kLockColour + e), 300) && word(o, 1).empty(),
           "a step sends: heard");
        clearLocks(o.r.pj->grounds[o.r.tp.pat], 0);
        ok(word(o, 1) == "NO LANE SENDS HERE", "and without it not");
        o.turn(kLast, 30);
        ok(word(o, 1).empty(), "the lane sends: nothing to say: " + o.toast());
    }
}

void bothEqs() {
    Open lane(MixPages::LaneEq), all(MixPages::Eq);
    for (int i = 0; i < 3; ++i) {
        ok(lane.label(i).substr(0, all.label(i).size()) == all.label(i),
           "the same name in the same place: " + lane.label(i) + ", " + all.label(i));
        const FxSettings fx = lane.fx();
        const Sound was = all.r.pj->sounds[kLane];
        lane.turn(i, 5);
        all.turn(i, 5);
        ok(!memcmp(&fx, &lane.fx(), sizeof fx) && lane.r.pj->sounds[kLane].colour[engines::colour::LOW + i],
           "the lane's turns the lane alone");
        ok(!memcmp(&was, &all.r.pj->sounds[kLane], sizeof was) && memcmp(&fx, &all.fx(), sizeof fx),
           "the gold one turns the mix alone");
    }
    for (const int i : {4, 6}) {
        Open l(MixPages::LaneEq), a(MixPages::Eq);
        ok(l.label(i).substr(0, a.label(i).size()) == a.label(i) && a.label(i) == (i == 4 ? "LOW FREQ" : "HIGH FREQ"),
           "the same name in the same place: " + l.label(i));
        ok(l.value(i) == a.value(i) && a.value(i) == (i == 4 ? "220 Hz" : "3.2 kHz"),
           "and it starts where it always was: " + l.value(i) + ", " + a.value(i));
        l.r.ui->turn(i, 1);
        a.r.ui->turn(i, 1);
        ok(l.toast() == a.toast() && a.toast() == (i == 4 ? "TURN LOW FIRST" : "TURN HIGH FIRST"),
           "with every level at 0 it says why nothing is heard: " + l.toast());
        for (const int way : {-1, 1}) {
            for (int k = 0; k < 140; ++k) {
                l.turn(i, way);
                a.turn(i, way);
            }
            ok(l.value(i) == a.value(i), "the same end: " + l.value(i) + ", " + a.value(i));
        }
        const float half = l.cell(i).bar;
        ok(half > 0.99f, "its bar is full at the top");
    }
    lane.turn(4, 9);
    lane.turn(6, 9);
    lane.r.markedKey(Key::Clear);
    ok(lane.value(4) == "220 Hz" && lane.value(6) == "3.2 kHz", "CLEAR puts the corners back too");
    for (int i = 0; i < 3; ++i)
        ok(!lane.r.pj->sounds[kLane].colour[engines::colour::LOW + i], "CLEAR on the lane's puts its three back");
    lane.r.key(Key::SongK);
    ok(lane.r.pj->sounds[kLane].colour[engines::colour::LOW], "and UNDO brings them back");
}

void everyPageSwitchesOff() {
    constexpr int kOff[MixPages::PAGES] = {-1,         -1, OFF_EQ, OFF_PUNCH, OFF_DELAY,
                                           OFF_REVERB, -1, OFF_EQ, OFF_COMP,  OFF_DUCK};
    for (int page = 1; page < MixPages::PAGES; ++page) {
        if (kOff[page] < 0) continue;   // the stages, and SCOPE
        Open o(page);
        Ground& g = o.r.pj->grounds[o.r.tp.pat];
        o.r.key(Key::Ok);
        ok(g.fxOff == 1u << kOff[page] && o.r.ui->mixPages().page() == page &&
               o.title().find("OFF IN G") != std::string::npos && o.toast().empty(),
           std::to_string(page) + ": off in this Ground, and its title says so: " + o.title());
        o.r.key(Key::Ok);
        ok(!g.fxOff, "and on again");
    }
}
}   // namespace

int main() {
    saysWhatToTurn();
    everyPageSwitchesOff();
    bothEqs();
    goesThrough();
    crossesInTwoBars();
    scopePlaysByHand();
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
