// Mode controllers over a stub app::Panel, with no app::Ui: their knob bindings, keys and cells.
#include <algorithm>
#include <stdio.h>
#include <string.h>

#include <string>
#include <set>
#include <vector>

#include "app/Learned.h"
#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/ListenFrom.h"
#include "app/MoverTrail.h"
#include "app/modes/MoversMode.h"
#include "app/Toasts.h"
#include "app/modes/SourceMode.h"
#include "app/modes/WorldMode.h"
#include "worlds/Registry.h"
#include "app/modes/MixerMode.h"
#include "app/modes/PlayMode.h"
#include "app/modes/SlotPages.h"
#include "app/modes/RecordMode.h"
#include "app/modes/SoundMode.h"
#include "app/modes/BrowseMode.h"
#include "app/modes/SaveMode.h"
#include "app/modes/FxMode.h"
#include "app/modes/ProjectMode.h"
#include "app/modes/StepMode.h"
#include "fx/lane/LaneFx.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

// The least a Services must be to build a Panel: no card, no engine, and a clock only the test moves.
struct FakeServices : Services {
    uint32_t now = 0;
    uint32_t nowMs() override { return now; }
    uint32_t random() override { return 0; }
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int, const Project&) override { return false; }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    Project& draft() override {
        static Project p;
        return p;
    }
    bool deleteSlot(int) override { return false; }
    bool dims = false;
    Brightness light;
    const Brightness* brightness() override { return dims ? &light : nullptr; }
    void setBrightness(const Brightness& b) override { light = b; }
    bool phones = false;
    bool hasPhones() const override { return phones; }
};

struct StubPanel : Panel {
    StubPanel(Project& pj, Transport& tp, const SampleLib& lib, Services& sv) : Panel(pj, tp, lib, sv) {}
    int modeSet = -1, patternPicked = -1, backs = 0, saveOpened = 0;
    bool keyPressed = false;
    void setMode(Mode m, int) override { modeSet = (int)m; }
    void goBack() override { ++backs; }
    bool recKeeps() const override { return false; }
    void selectLane(int i) override { ps.sel = i; }
    void selectPattern(int p) override { patternPicked = p; }
    void settle() override {}
    void ensurePage() override {}
    void pressKey(Key) override { keyPressed = true; }
    void loadSlot() override {}
    void saveSlot() override {}
    void deleteSlot() override {}
    void copySlot() override {}
    void pasteSlot() override {}
    void exportSong() override {}
    void openSong(const char*) override {}
    void playHand(int) override {}
    void playShow() override {}
    void openSaveMode() override { ++saveOpened; }
    void refreshSlices() override {}
    const Ladder& ladder() const override {
        static Ladder l;
        return l;
    }
    int degradeLevel() const override { return 0; }
    bool cables = false;
    bool taught = false;
    int taughtRows = 0, forgot = -1;
    bool onCables() const override { return cables; }
    bool onTaught() const override { return taught; }
    int taughtCount() const override { return taughtRows; }
    void forgetTaught(int i) override {
        forgot = i;
        taughtRows--;
    }
    LearnedList learned;
    const LearnedList& controllers() const override { return learned; }
    void clearCables() override { cleared = true; }
    bool cleared = false;
    int browseCat() const override { return 0; }
    int shownSample() override { return -1; }
    void browseReselect(int) override {}
    void soundKept(int) override {}
    void kitPosted() override {}
    void goToMade(int) override {}
    void groundCame(int) override {}
};

static Bind bindAt(ModeController& mc, int i) {
    Bind b[8];
    for (int k = 0; k < 8; ++k) b[k] = Bind();
    mc.bindings(b);
    return b[i];
}

// BRIGHT and LENGTH (app/NearField.h)
static void testNearField() {
    uint32_t seed = 1;
    const auto rnd = [&seed](int n) {
        seed = seed * 1664525u + 1013904223u;
        return (int)((seed >> 8) % (uint32_t)n);
    };
    int worst = 0;
    std::string lost;
    bool reached = true, back = true, inOrder = true;
    for (const int n : {1, 2, 3, 14, 31}) {
        for (const int spread : {5, 255}) {   // 5: many sounds share a number
            std::vector<int> b(n), l(n);
            for (int i = 0; i < n; ++i) {
                b[i] = 1 + rnd(spread);
                l[i] = 1 + rnd(spread);
            }
            NearField f;
            f.build(n, [&](int r) { return b[r]; }, [&](int r) { return l[r]; });
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < i; ++j)
                    inOrder =
                        inOrder && (b[i] == b[j] ? f.at(i).x > f.at(j).x : (b[i] > b[j]) == (f.at(i).x > f.at(j).x));
            // all that two knobs can reach from a sound's own place, a click at a time
            for (int from = 0; from < n; from += 1 + n / 2) {
                std::vector<int> clicks(n, -1);
                struct At {
                    NearField f;
                    int row, n;
                };
                std::vector<At> todo{{f, from, 0}};
                clicks[from] = 0;
                std::set<std::string> seen;
                for (size_t k = 0; k < todo.size(); ++k)
                    for (const NearField::Axis a : {NearField::Bright, NearField::Length})
                        for (const int d : {-1, 1}) {
                            At to = todo[k];
                            to.row = to.f.step(to.row, a, d);
                            if (!seen.insert(std::string((const char*)&to.f, sizeof to.f)).second) continue;
                            ++to.n;
                            if (clicks[to.row] < 0) {
                                clicks[to.row] = to.n;
                                worst = worst > to.n ? worst : to.n;
                            }
                            todo.push_back(to);
                        }
                for (int r = 0; r < n; ++r)
                    if (clicks[r] < 0) {
                        reached = false;
                        lost += " " + std::to_string(r) + " of " + std::to_string(n) + "/" + std::to_string(spread);
                    }
            }
            for (int go = 0; go < 50; ++go) {
                const NearField::Axis a = rnd(2) ? NearField::Bright : NearField::Length;
                std::vector<int> way{rnd(n)};
                const int d = rnd(2) ? 1 : -1;
                f.build(n, [&](int r) { return b[r]; }, [&](int r) { return l[r]; });
                for (int k = 0; k < n; ++k) {
                    const int to = f.step(way.back(), a, d);
                    if (to == way.back()) break;
                    way.push_back(to);
                }
                for (size_t k = way.size(); k-- > 1;) back = back && f.step(way[k], a, -d) == way[k - 1];
            }
        }
    }
    ok(inOrder, "a sound's place is its rank, ties in the list's order");
    ok(reached, "every sound can be reached from every other (at most " + std::to_string(worst) + " clicks)" + lost);
    ok(back, "turning back goes over the same sounds");
    NearField f;
    const int none[] = {0, 9, 200};
    f.build(3, [&](int r) { return none[r]; }, [&](int r) { return none[r]; });
    ok(f.count() == 2 && f.find(0) < 0 && f.step(0, NearField::Bright, 1) != 0,
       "a sound with no place is outside the field, and one click goes in");
    f.build(0, [](int) { return 0; }, [](int) { return 0; });
    ok(f.step(4, NearField::Length, 1) == 4, "an empty field moves nothing");
}

// FX, a lane's places for effects (app/modes/SlotPages.h)
static void testSlotPages(StubPanel& p, FakeServices& sv) {
    namespace fl = fx::lane;
    constexpr int kPreset = 2, kPlace = 3, kWet = 7;
    p.selectLane(2);
    SlotPages s(p);
    p.ps.mode = Mode::Fx;
    const auto slots = [&](int l) -> fl::Settings& { return p.project().sounds[l].slots; };
    s.entered();
    // the hand rests before and after
    const auto turn = [&](int i, int d) {
        const Bind b = bindAt(s, i);
        sv.now += 1000;
        const bool took = s.apply(b, d);
        sv.now += 200;
        s.settle();
        s.tick();
        return took;
    };
    const auto cell = [&](int i) {
        Cell c;
        s.describe(bindAt(s, i), i, c);
        return std::string(c.value.c_str());
    };
    ok(s.choosing() && cell(0) == "EMPTY" && bindAt(s, kWet).id == B::None,
       "an empty place is choosing, and has no knobs of its own");
    for (int e = 0; e < fl::count(); ++e) {
        turn(0, 1);
        const fl::EffectDesc& d = *fl::at(e);
        ok(s.desc() == &d && s.choosing() && s.preset() == 0,
           std::string("EFFECT goes on to ") + d.name + ", on its first preset");
        for (int i = 0; i < d.nPresets; ++i) {
            turn(kPreset, i ? 1 : -1);
            for (int k = 0; !i && k < d.nPresets; ++k) turn(kPreset, -1);
            ok(s.preset() == i && cell(kPreset) == d.presets[i].name, std::string("PRESET ") + d.presets[i].name);
        }
        s.key(Key::Ok);
        ok(!s.choosing(), "three bars: the effect's own knobs");
        for (int m = 0; m < d.nModels; ++m) {
            slots(2).rec[0].v[fl::MODEL] = (int16_t)m;
            for (int i = 0; i < cap::kPageKnobs; ++i) {
                const Bind b = bindAt(s, i);
                if (b.id == B::None) continue;
                const std::string was = cell(i);
                const float at = s.bar(b);
                turn(i, at > 0.5f ? -20 : 20);
                ok(cell(i) != was && s.bar(b) != at && at >= 0.0f && at <= 1.0f,
                   std::string(d.name) + ": knob " + std::to_string(i) + " moves what it says");
            }
            ok(bindAt(s, kWet).id == SlotPages::Value + fl::WET, "WET is the last knob");
        }
        s.key(Key::Clear);
        const fl::Preset* first = d.presets;
        while (first->v[fl::MODEL] != d.nModels - 1) ++first;
        ok(!memcmp(slots(2).rec[0].v, first->v, sizeof(int16_t) * d.nParams),
           "the small ring: the first preset of its model");
        s.level(true);
    }
    s.key(Key::Ok);
    slots(2).rec[0].v[fl::WET] = 123;
    s.level(true);
    turn(0, -1);
    turn(0, 1);
    ok(slots(2).rec[0].v[fl::WET] == 123, "EFFECT turned back brings the values back");
    {   // the sound waits for the hand to rest: what is passed on the way never starts
        const Bind b = bindAt(s, 0);
        const auto* const was = s.desc();
        sv.now += 1000;
        s.apply(b, -1);
        sv.now += 50;
        s.apply(b, -1);
        sv.now += 100;
        s.settle();
        s.tick();
        ok(s.desc() == was && cell(0) == fl::at(fl::count() - 3)->name, "still turning: the name alone");
        ok(cell(2) == fl::at(fl::count() - 3)->presets[0].name, "and its first preset's with it: " + cell(2));
        sv.now += 60;
        s.settle();
        s.tick();
        ok(s.desc() == fl::at(fl::count() - 3), "rested: the effect");
        turn(0, 1);
        turn(0, 1);
    }
    turn(0, -1);
    s.key(Key::Ok);
    s.level(true);
    turn(0, 1);
    ok(slots(2).rec[0].v[fl::WET] != 123, "not once the choice is closed");
    turn(kPlace, 1);
    ok(s.place() == 1 && s.inPlace(1) && !s.inPlace(0) && slots(2).places()[1] == 0, "PLACE");
    s.key(Key::Right);
    ok(s.place() == 2 && s.choosing(), "the arrows: the next place");
    s.key(Key::Right);
    s.key(Key::Left);
    s.key(Key::Left);
    ok(s.place() == 1, "and round");
    // to another lane, which opens on its own place
    s.key(Key::Copy);
    p.selectLane(5);
    s.settle();
    s.tick();
    ok(s.place() == 0 && s.choosing(), "a lane with nothing opens on its first place");
    s.key(Key::Paste);
    ok(slots(5).rec[0].effect == slots(2).rec[0].effect && !s.choosing(), "P puts the effect into the place on show");
    // a knob still in the hand does nothing on the new lane's page until it has rested
    s.level(true);
    s.key(Key::Ok);
    turn(kWet, -3);
    p.selectLane(2);
    s.settle();
    s.tick();
    ok(s.place() == 1, "back on lane 3: the place it was left on");
    const int16_t wet = slots(2).rec[0].v[fl::WET];
    sv.now += 50;
    s.apply(bindAt(s, kWet), -1);
    ok(slots(2).rec[0].v[fl::WET] == wet, "the turn goes on: not on this lane");
    sv.now += 400;
    s.apply(bindAt(s, kWet), -1);
    ok(slots(2).rec[0].v[fl::WET] != wet, "after a rest it does");
    Bind other = bindAt(s, kWet);
    other.arg = 5;
    const int16_t five = slots(5).rec[0].v[fl::WET];
    sv.now += 1000;
    s.apply(other, -2);
    ok(slots(5).rec[0].v[fl::WET] < five, "a held lane with the same effect turns too");
    other.arg = 7;
    s.apply(other, -2);
    ok(slots(7).rec[0].effect == core::kNoUnit, "one without it does not");
    // all the units taken
    for (int i = 0, n = 0; i < cap::kLanes; ++i)
        for (auto& r : slots(i).rec) {
            const bool in = n++ < cap::kLaneFxRunning;
            r.effect = in ? fl::at(0)->id : core::kNoUnit;
        }
    p.selectLane(9);
    s.settle();
    s.tick();
    turn(0, 1);
    ok(!s.desc() && s.onShow() == fl::at(0) && s.darkFor().id == Toast::EffectsAllTaken &&
           s.darkFor().a == cap::kLaneFxRunning && !strcmp(s.darkFor().name, "LANES 1-4"),
       "no unit left: the effect is dark, why, and which lanes have them");
    turn(0, -1);
    slots(9).rec[0].effect = 60000;
    ok(cell(0) == "UNKNOWN" && s.choosing(), "an effect of a later build");
    for (int i = 0; i < cap::kLanes; ++i) slots(i) = fl::Settings();
}

int main() {
    testNearField();
    SampleLib lib;
    Project pj;
    makeDefaultProject(pj);
    Transport tp;
    FakeServices sv;
    StubPanel panel(pj, tp, lib, sv);
    testSlotPages(panel, sv);
    panel.ps.mode = Mode::Play;
    sv.now = 0;
    panel.selectLane(0);

    SourceMode laneKnobs(panel);
    StepMode step(panel, laneKnobs);
    FxMode fx(panel);
    PlayMode play(panel, fx);
    MixerMode mix(panel, fx);
    RecordMode rec(panel);
    BrowseMode browse(panel);
    SoundMode sound(panel, browse);
    SaveMode save(panel);
    ProjectMode project(panel);

    ok(bindAt(play, 2).bd == BD::Energy, "PLAY T3 is ENERGY");
    ok(bindAt(play, 3).bd == BD::Master, "PLAY T4 is MAIN");

    ok(!play.key(Key::Down) && !play.key(Key::Up), "+ and - are the panel's on HOME, as on every page: the lane");

    ok(bindAt(mix, 0).bd == BD::SendB && bindAt(mix, 1).bd == BD::LanePan && bindAt(mix, 5).bd == BD::LanePump &&
           bindAt(mix, 6).bd == BD::SendA && bindAt(mix, 7).bd == BD::PartLevel,
       "MIX, the lane's: REVERB PAN . . / . PUMP DELAY LEVEL");
    ok(bindAt(mix, 2).bd == BD::LaneLow && bindAt(mix, 3).bd == BD::LaneHigh && bindAt(mix, 4).bd == BD::LaneComp,
       "and between them LOW, HIGH, COMP");
    panel.ps.knobKey = true;
    ok(bindAt(mix, 0).bd == BD::SendB && bindAt(mix, 1).bd == BD::LaneWidth && bindAt(mix, 2).bd == BD::LaneLowFreq &&
           bindAt(mix, 3).bd == BD::LaneHighFreq && bindAt(mix, 7).bd == BD::PartLevel,
       "behind them: WIDTH, LOW FREQ, HIGH FREQ; the rest stay");
    panel.ps.knobKey = false;
    mix.open(MixPages::Whole);
    const auto fxAt = [&](int i, int16_t v) { return bindAt(mix, i).id == FxMode::FxParam && bindAt(mix, i).arg == v; };
    ok(fxAt(0, FxMode::pack(FX_PUNCH, kPunchAmount)) && fxAt(1, FxMode::pack(FX_PUNCH, kPunchWidth)) &&
           fxAt(2, FxMode::pack(FX_PUNCH, kPunchLow)) && fxAt(3, FxMode::pack(FX_PUNCH, kPunchHigh)) &&
           bindAt(mix, 4).id == MixerMode::MixComp && fxAt(5, FxMode::pack(FX_COMP, kFxDuckRelease)) &&
           fxAt(6, FxMode::pack(FX_PUNCH, kPunchInto)) && bindAt(mix, 7).bd == BD::Master,
       "MIX, everything's: FILTER WIDTH LOW HIGH / COMP LENGTH INTO MAIN");
    {   // COMP is one amount: turning it switches the compressor on and off
        pj.fx.comp[0] = 0;
        Cell cc;
        ok(mix.describe(bindAt(mix, 4), 4, cc) && std::string(cc.value.c_str()) == "OFF",
           "COMP reads OFF while the compressor is off");
        mix.apply(bindAt(mix, 4), 10);
        ok(pj.fx.comp[0] == 1 && pj.fx.comp[6] == 10, "COMP up: the compressor on, MIX 10");
        mix.apply(bindAt(mix, 4), -20);
        ok(pj.fx.comp[0] == 0, "COMP back to 0: off");
        Cell cw;
        ok(mix.describe(bindAt(mix, 1), 1, cw) && !cw.dis && std::string(cw.label.c_str()) == "WIDTH" &&
               std::string(cw.value.c_str()) == "100%",
           "WIDTH is the master's, at 100%");
        mix.apply(bindAt(mix, 1), -64);
        ok(mixWidth(pj.fx.punch[kPunchWidth]) == 0.0f, "WIDTH down: mono");
    }
    const int backsBefore = panel.backs;
    ok(!mix.key(Key::File) && !mix.key(Key::Mixer) && mix.sub() == 0 && panel.backs == backsBefore,
       "MIX takes no key: the panel map answers for it");

    Cell c;
    ok(rec.describe(Bind::of(RecordMode::RecSource), 0, c) && std::string(c.value.c_str()) == "LINE IN",
       "REC SOURCE reads the session's settings");

    // its first turn on an empty step switches the step on (StepMode::touch)
    panel.ps.mode = Mode::Step;
    ok(bindAt(step, 0).id == SourceMode::Src && bindAt(step, 5).id == B::Length,
       "no step picked: the lane's own knobs");
    step.pick(0);
    ok(bindAt(step, 0).id != SourceMode::Src && bindAt(step, 4).bd == BD::Note && bindAt(step, 7).bd == BD::Prob,
       "a step picked: its own");
    for (int i = 0; i < 8; ++i) {
        const Bind b = bindAt(step, i);
        if (b.id == B::Table)
            ok((bindDesc(b.bd).flags & BF_STEP_EDIT) != 0, "STEPS knob " + std::to_string(i + 1) + " is a step edit");
    }
    step.unpick();
    panel.ps.mode = Mode::Play;

    for (int i = 0; i < 8; ++i)
        ok(bindAt(sound, i).id == B::Param && bindAt(sound, i).arg == i,
           "SOUND knob " + std::to_string(i + 1) + " is its page's parameter");
    ok(!sound.key(Key::Ok) && panel.saveOpened == 0, "SOUND OK without SHIFT falls through");

    ok(bindAt(browse, 0).id == BrowseMode::Bank && bindAt(browse, 6).id == BrowseMode::Bright &&
           bindAt(browse, 7).id == BrowseMode::Length,
       "BROWSE T1 is BANK, B3 and B4 BRIGHT and LENGTH");
    ok(browse.key(Key::PartK) && panel.backs == backsBefore + 1, "BROWSE FILE goes back through Panel::goBack");

    ok(save.cursor() == 0, "SAVE starts at the first character");
    save.key(Key::Left);
    ok(save.cursor() == 0, "SAVE LEFT stops at the first character");
    save.key(Key::Right);
    ok(save.cursor() == 1, "SAVE RIGHT moves the cursor");
    ok(save.key(Key::Lane) && panel.backs == backsBefore + 2, "SAVE L cancels, back through the panel");

    panel.ps.mode = Mode::ProjectM;
    ok(bindAt(project, 4).id == ProjectMode::CardSlot, "MEMORY B1 is the row");
    const int slot = panel.slot_;
    project.key(Key::Right);
    ok(panel.slot_ == slot + 1 && !project.key(Key::Down), "MEMORY RIGHT moves to the next row; + and - are the lane");
    panel.ps.mode = Mode::Info;
    panel.cables = true;
    ok(project.sub() == 1 && bindAt(project, 0).id == ProjectMode::Cable &&
           bindAt(project, 0).arg == (int)Wire::ClockIn,
       "CABLES T1 is CLOCK IN");
    {   // only on hardware that can dim; the instrument's own, in no song
        panel.ps.knobKey = true;
        ok(bindAt(project, 2).id != ProjectMode::ScreenLight, "no SCREEN knob where nothing dims");
        sv.dims = true;
        const Project was = pj;
        ok(bindAt(project, 2).id == ProjectMode::ScreenLight && bindAt(project, 3).id == ProjectMode::KeyLights,
           "CABLES, KNOBS held: T3 SCREEN, T4 KEY LIGHTS");
        for (int i = 0; i < 3 * Brightness::kSteps; ++i) project.apply(bindAt(project, 2), -1);
        project.apply(bindAt(project, 3), -1);
        Cell a, b;
        ok(project.describe(bindAt(project, 2), 2, a) && std::string(a.value.c_str()) == "10%" &&
               sv.light.permille() > 0,
           "SCREEN stops above dark");
        ok(project.describe(bindAt(project, 3), 3, b) && std::string(b.value.c_str()) == "DIM", "KEY LIGHTS down: DIM");
        ok(bindAt(project, 4).id == B::None, "no PHONES knob where the headphones have no level of their own");
        sv.phones = true;
        ok(bindAt(project, 4).id == ProjectMode::PhonesLevel, "CABLES, KNOBS held: B1 PHONES");
        const auto phones = [&] {
            Cell c;
            project.describe(bindAt(project, 4), 4, c);
            return std::string(c.value.c_str());
        };
        int at = 1, lo = 0, hi = 0;
        ok(phones() == "0 dB" && project.place(bindAt(project, 4), at, lo, hi) && at == 0 && lo == -40 && hi == 6,
           "PHONES starts as loud as it always was");
        for (int i = 0; i < 60; ++i) project.apply(bindAt(project, 4), 1);
        ok(phones() == "+6 dB", "PHONES stops 6 dB up");
        for (int i = 0; i < 60; ++i) project.apply(bindAt(project, 4), -1);
        ok(phones() == "-40 dB" && sv.light.screen == 1 && sv.light.dimKeys,
           "PHONES stops at -40 and turns nothing else");
        ok(memcmp(&was, &pj, sizeof(pj)) == 0, "the instrument's own settings are not the song's");
        sv.phones = false;
        Brightness r;
        Str<Brightness::kText> t;
        for (int s = 1, last = 0; s <= Brightness::kSteps; ++s) {
            Brightness w;
            w.screen = (uint8_t)s;
            w.dimKeys = s % 2;
            w.print(t);
            r = Brightness{};
            r.parse(t.c_str());
            ok(r == w && t.size() < Brightness::kText - 1, "LIGHT.TXT reads back as written");
            ok(w.permille() > last, "each step is brighter");
            last = w.permille();
        }
        for (int db = Brightness::kPhonesLow; db <= Brightness::kPhonesTop; ++db) {
            Brightness w;
            w.phones = (int8_t)db;
            w.print(t);
            r = Brightness{};
            r.parse(t.c_str());
            ok(r == w && t.size() < Brightness::kText - 1, "LIGHT.TXT brings PHONES back");
        }
        Brightness{}.print(t);
        ok(!strstr(t.c_str(), "PHONES"), "LIGHT.TXT is as before until PHONES is turned");
        for (const char* bad : {"", "SCREEN", "SCREEN 0\nKEYS 9", "SCREEN 11", "SCREEN 99999999999", "KEYS x",
                                "PHONES 47", "PHONES -1"}) {
            r = Brightness{};
            r.parse(bad);
            ok(r == Brightness{}, std::string("a damaged LIGHT.TXT changes nothing: ") + bad);
        }
        sv.dims = false;
        panel.ps.knobKey = false;
    }
    panel.cables = false;
    ok(bindAt(project, 0).bd == BD::SendsTo && bindAt(project, 3).bd == BD::Patch &&
           bindAt(project, 4).bd == BD::MidiCh,
       "LANES: what the lane sends, over what it hears");
    ok(!project.key(Key::Down), "LANE DOWN is the next lane, as anywhere");
    panel.taught = true;
    panel.taughtRows = 3;
    ok(bindAt(project, 4).id == ProjectMode::TaughtAt && bindAt(project, 5).id == ProjectMode::TaughtKnob &&
           bindAt(project, 0).id == B::None,
       "TAUGHT: the row and its own knob, and nothing else");
    ok(!project.key(Key::Down), "+ and - are the lane there too");
    for (int i = 0; i < 5; ++i) project.apply(bindAt(project, 4), 1);
    ok(project.taughtRow() == 2, "TAUGHT's knob is the next row, and stops at the last");
    ok(project.key(Key::Clear) && panel.forgot == 2 && project.taughtRow() == 1,
       "the small ring forgets it, and the row stays on the list");
    panel.taughtRows = 0;
    project.key(Key::Clear);
    ok(panel.forgot == 2 && project.taughtRow() == -1, "with none left it forgets nothing");
    panel.taught = false;
    panel.ps.mode = Mode::Play;

    PanelState& s = panel.ps;
    s.openLock(2, 3, 5);
    ok(s.lockOn && s.lockPat == 2 && s.lockLane == 3 && s.lockIdx == 5, "openLock sets the lock");
    ok(s.lockedHere(2) && !s.lockedHere(1), "lockedHere is the lock on this pattern");
    s.moveLock(2, 4, 6);
    ok(s.lockOn && s.lockLane == 4 && s.lockIdx == 6, "moveLock moves the open lock");
    s.closeLock();
    ok(!s.lockOn, "closeLock drops the lock");

    s.held.start(1, 7, 100);
    ok(s.held.on && s.held.i == 1 && s.held.idx == 7 && s.held.at == 100, "Hold::start sets the held cell");
    s.held.off();
    ok(!s.held.on, "Hold::off lets it go");

    PanelState n;
    n.enterMode(Mode::Step, -1);
    ok(n.mode == Mode::Step && n.backMode == Mode::Play, "enterMode from PLAY: BACK goes to PLAY");
    n.openLock(0, 0, 0);
    n.enterMode(Mode::Sound, PG_FLT1);
    ok(n.mode == Mode::Sound && n.page == PG_FLT1 && n.backMode == Mode::Step && n.lockOn,
       "STEP to SOUND keeps the lock, BACK is STEP");
    n.enterMode(Mode::Sound, PG_AMP);
    ok(n.backMode == Mode::Step, "a page change within SOUND leaves the BACK target");
    int pg = -1;
    const Mode bm = n.backTarget(pg);
    n.goBack(bm, pg);
    ok(n.mode == Mode::Step && n.backMode == Mode::Play && n.lockOn, "BACK to STEP keeps the lock; behind it is PLAY");
    n.enterMode(Mode::Mixer, -1);
    ok(n.lockOn, "MIX keeps it too");
    n.enterMode(Mode::Play, -1);
    ok(!n.lockOn, "a mode that does not carry the lock closes it");

    {
        MoversMode mm(panel);
        panel.ps.sel = 0;
        Sound& s = pj.sounds[panel.curSound()];
        s.engine = core::unit::Modal;   // its points take a value per hit or per bar, never smoothly
        for (Mover& m : s.movers) m = Mover{};
        const auto value = [&](int knob) {
            Cell c;
            mm.describe(bindAt(mm, knob), knob, c);
            return std::string(c.value.c_str());
        };
        const auto label = [&](int knob) {
            Cell c;
            mm.describe(bindAt(mm, knob), knob, c);
            return std::string(c.label.c_str());
        };
        ok(bindAt(mm, 0).id == MoversMode::Depth && bindAt(mm, 4).id == MoversMode::Rate && bindAt(mm, 7).arg == 3,
           "MOD: four DEPTHs over four RATEs");
        ok(label(0) == "TO FILTER" && value(0) == "OFF" && value(4) == "1 BAR",
           "the first stands ready as a slow sweep of FILTER");
        ok(s.movers[0].source == MSRC_OFF, "looking stores nothing");
        mm.apply(bindAt(mm, 0), 25);
        ok(s.movers[0].source == moverWave(audio::Wave::Sine) && s.movers[0].depth == 250 &&
               s.movers[0].target == MTGT_FILTER && value(0) == "+25%",
           "one turn of DEPTH and it sweeps");
        mm.apply(bindAt(mm, 1), 20);
        ok(s.movers[1].target == MTGT_PITCH && s.movers[1].start == (uint8_t)audio::WaveStart::EachNote &&
               value(1) == "+48 ct",
           "the second is a vibrato on each note, in cents");
        ok(mm.picked() == 1 && mm.reaching() == 1, "the mover turned last is the picked one");
        for (int up = 1; up >= -1; up -= 2) {   // every click is another value, both ways, and the ends hold
            int16_t was = 0;
            int clicks = 0;
            mm.apply(bindAt(mm, 4), -100 * up);
            for (; s.movers[0].rate != was; ++clicks) {
                was = s.movers[0].rate;
                mm.apply(bindAt(mm, 4), up);
            }
            ok(clicks == 66, "RATE has 66 stops, " + std::to_string(clicks));
            ok(value(4) == (up > 0 ? "36.2 Hz" : "8 BARS"), "RATE ends at " + value(4));
        }
        mm.setFace(MoversMode::ONE);
        ok(label(0) == "TO" && label(1) == "DEPTH" && label(2) == "RATE" && label(3) == "SOURCE" &&
               label(4) == "SKEW" && label(7) == "START",
           "ONE MOVER: TO DEPTH RATE SOURCE over SKEW PHASE FADE START");
        {   // FADE needs a note to begin from
            const uint8_t was = s.movers[0].start;
            for (int i = 0; i < audio::kWaveStarts; ++i) {
                s.movers[0].start = (uint8_t)i;
                Cell c;
                mm.describe(bindAt(mm, 6), 6, c);
                const bool note = i == (int)audio::WaveStart::EachNote || i == (int)audio::WaveStart::Once;
                ok(std::string(c.label.c_str()) == "FADE" && c.dis != note && (note || c.why == Toast::FadeNeedsNote),
                   "FADE with START on " + value(7));
            }
            s.movers[0].start = was;
        }
        {   // Every click of RATE is faster, but the one from the tempo's rates to the slowest in Hz.
            const Mover was = s.movers[0];
            s.movers[0].depth = 0;
            MoverTrail t;
            const float none[cap::kMovers] = {};
            uint32_t now = 1000;
            const auto wave = [&] {
                const int at = (int)t.wave();
                now += 16;
                t.tick(now, 0, none, 0, -1, false, mm.cycleMs(120));
                return ((int)t.wave() - at + (int)MoverTrail::kWaveMs) % (int)MoverTrail::kWaveMs;
            };
            t.tick(now, 0, none, 0, -1, false, mm.cycleMs(120));
            for (int i = 0; i < 200; ++i) mm.apply(bindAt(mm, 2), -1);
            float last = mm.cycleMs(120);
            int clicks = 0, slowest = wave(), most = 0;
            for (bool on = true; on;) {
                const bool tempo = s.movers[0].rate > 0;
                mm.apply(bindAt(mm, 2), 1);
                on = mm.cycleMs(120) != last;
                ok(!on || mm.cycleMs(120) < last || (tempo && s.movers[0].rate < 0),
                   "RATE up is a shorter cycle: " + value(2));
                last = mm.cycleMs(120);
                clicks += on;
                const int w = wave();
                if (w > most) most = w;
            }
            ok(clicks > 20 && slowest <= 5 && most >= 80 && most < (int)MoverTrail::kWaveMs / 8,
               "the flag goes " + std::to_string(slowest) + " to " + std::to_string(most) + " of its 1050 in a tick");
            s.movers[0] = was;
        }
        for (int i = 0; i < 100; ++i) mm.apply(bindAt(mm, 3), -1);
        ok(value(3) == "SINE", "SOURCE begins with the waves");
        mm.apply(bindAt(mm, 3), 3);
        ok(value(3) == "SQUARE" && label(4) == "WIDTH" && value(4) == "50%", "a square's SKEW is its WIDTH");
        for (int i = 0; i < 100; ++i) mm.apply(bindAt(mm, 0), 1);
        const engines::ListenPoint* const points = engines::find(s.engine)->listen;
        int last = cap::kListenPoints - 1;
        while (!points[last].name) --last;
        ok(s.movers[0].target == last && value(0) == points[last].name,
           "TO ends with the engine's own points, by name");
        {
            fx::lane::Record& held = s.slots.rec[1];
            held.effect = core::unit::LaneRoom;
            fx::lane::defaults(*fx::lane::find(held.effect), held.v);
            std::string all;
            for (int i = 0; i < 100; ++i) {
                const uint8_t was = s.movers[0].target;
                mm.apply(bindAt(mm, 0), 1);
                if (s.movers[0].target != was) all += value(0) + ", ";
            }
            ok(all == "ROOM WET, ROOM DECAY, ROOM DAMP, ROOM DIFFUSION, " && s.movers[0].target == slotTarget(1, 3),
               "then what the lane's effects have: " + all);
            held = fx::lane::Record{};
            ok(value(0) == "-", "the effect gone, there is nothing to name");
            mm.apply(bindAt(mm, 0), -1);
            ok(value(0) != "-", "and TO leads back to what is there: " + value(0));
            for (int i = 0; i < 100; ++i) mm.apply(bindAt(mm, 0), 1);
        }
        mm.apply(bindAt(mm, 3), audio::kWaves + kListenZeroFrom - 4);   // from SQUARE to the first of world zero's
        ok(s.movers[0].source == MSRC_ZERO && value(3) == "BAR" && label(2) == "FOLLOW",
           "a reading follows, it has no RATE");
        ok(value(2) != "SMOOTH", "a point that only takes a value per hit never says SMOOTH");
        Cell off;
        mm.describe(bindAt(mm, 4), 4, off);
        ok(off.dis && off.why == Toast::OnlyAWave, "SKEW is off for a reading, and says why");
        {   // a lane's hits have a FALL in time, a smooth reading a GLIDE
            const Mover was = s.movers[0];
            s.movers[0] = moverOn(MSRC_ZERO + 2, MTGT_FILTER, 500);
            mm.apply(bindAt(mm, 6), 3);
            ok(label(6) == "GLIDE" && s.movers[0].fade > 0, "ENERGY can glide: " + value(6));
            s.movers[0].follow = MFOL_PER_HIT;
            Cell c;
            mm.describe(bindAt(mm, 6), 6, c);
            ok(c.dis && c.why == Toast::GlideNeedsSmooth, "not once a hit, and it says why");
            for (int i = 0; i < 100; ++i) mm.apply(bindAt(mm, 3), 1);
            ok(s.movers[0].source == MSRC_LOUD + cap::kLanes - 1 && value(3) == "LOUD 10" && label(2) == "FALL",
               "SOURCE ends with how loud the lanes sound: " + value(3));
            mm.apply(bindAt(mm, 3), -cap::kLanes);
            ok(s.movers[0].source == MSRC_LANE + cap::kLanes - 1 && value(3) == "LANE 10" && label(2) == "FALL",
               "after their hits: " + value(3));
            for (int i = 0; i < 100; ++i) mm.apply(bindAt(mm, 2), 1);
            ok(value(2) == "1/32" && s.movers[0].rate > 0, "FALL ends with the song's shortest, never Hz: " + value(2));
            s.movers[0] = was;
        }
        s.engine = core::unit::String;
        s.movers[0] = Mover{};
        mm.setFace(MoversMode::ALL);
        ok(label(1) == "TO PITCH", "what is set stays named");
        s.movers[1] = Mover{};
        ok(label(1) == "TO LEVEL", "STRING does not bend: its second stands ready as a tremolo");
    }

    // PHRASE scrolls within its KIND; KIND jumps to the next kind's first phrase
    {
        SourceMode sm(panel);
        panel.ps.mode = Mode::Step;
        panel.ps.sel = 2;
        LaneHead& h = pj.grounds[tp.pat].lanes[2];
        setSource(h, SRC_STEPS);
        h.phrase = 0;
        for (int i = 0; i < 2; ++i) sm.apply(bindAt(sm, 0), 1);
        sm.rest();   // the lane takes it once the hand rests
        ok(heardFrom(h) == SRC_PHRASE && h.phrase != 0 && phraseAt(pj, h.phrase),
           "PATTERN to PHRASE takes a phrase into the project");
        ok(bindAt(sm, 1).id == SourceMode::Kind && bindAt(sm, 2).id == SourceMode::Pick &&
               bindAt(sm, 3).id == SourceMode::OnFill && bindAt(sm, 4).id == SourceMode::Rate &&
               bindAt(sm, 5).id == B::Length,
           "a phrase lane's knobs: KIND PHRASE FILL, RATE LENGTH");
        const uint16_t first = h.phrase;
        const uint8_t kind = phraseAt(pj, first)->kind;
        sm.apply(bindAt(sm, 2), 1);
        ok(h.phrase != first && phraseAt(pj, h.phrase) && phraseAt(pj, h.phrase)->kind == kind,
           "PHRASE scrolls to the next of its KIND");
        ok(h.len == phraseAt(pj, h.phrase)->len || h.len == Panel::kLenMax, "LENGTH is the phrase's");
        sm.apply(bindAt(sm, 2), -1);
        ok(h.phrase == first, "and back");
        sm.apply(bindAt(sm, 1), 1);
        ok(phraseAt(pj, h.phrase) && phraseAt(pj, h.phrase)->kind != kind, "KIND moves to another kind's phrase");
        const int n = phraseAt(pj, h.phrase)->len;
        h.rotate = 0;
        panel.ps.knobKey = true;
        ok(bindAt(sm, 3).id == SourceMode::Rotate, "the knob key held: FILL's knob is ROTATE");
        sm.apply(bindAt(sm, 3), -1);
        panel.ps.knobKey = false;
        ok(h.rotate == n - 1, "ROTATE wraps at the phrase's length");
        Cell c;
        sm.describe(bindAt(sm, 2), 2, c);
        ok(std::string(c.value.c_str()) == phraseAt(pj, h.phrase)->name, "PHRASE shows the phrase's name");
        panel.ps.mode = Mode::Notes;
        ok(bindAt(sm, 0).id == SourceMode::Pitch && bindAt(sm, 2).id == SourceMode::Base &&
               bindAt(sm, 3).id == SourceMode::Stray,
           "NOTES: PITCH ROOT BASE STRAY");
        sm.describe(bindAt(sm, 2), 2, c = Cell());
        ok(c.dis, "BASE is off on a FREE lane");
        panel.ps.mode = Mode::Step;
        {   // a fast turn stops in the middle
            auto lilt = [&](int d) {
                if (d) sm.apply(bindAt(sm, 6), d);
                sm.describe(bindAt(sm, 6), 6, c = Cell());
                return std::string(c.label.c_str()) + " " + c.value.c_str() + " " + c.dest.c_str();
            };
            ok(lilt(0) == "LILT OFF ", "LILT starts off: " + lilt(0));
            ok(lilt(12) == "LILT 60% THREES" && h.accent == 60, "to the right, every third step: " + lilt(0));
            ok(lilt(-40) == "LILT OFF " && h.accent == 0, "a fast turn back stops at off: " + lilt(0));
            ok(lilt(-40) == "LILT 100% BEATS" && h.accent == app::lim::kAccent.lo,
               "to the left, the beats: " + lilt(0));
            int v = 0, lo = 0, hi = 0;
            ok(sm.place(bindAt(sm, 6), v, lo, hi) && v == lo && hi == -lo, "it has a place between its ends");
            h.accent = 0;
        }
        // half a step each way, and a fast turn stops on the grid
        auto lean = [&](int d) {
            if (d) sm.apply(bindAt(sm, 7), d);
            sm.describe(bindAt(sm, 7), 7, c = Cell());
            return std::string(c.value.c_str()) + " " + c.dest.c_str();
        };
        ok(lean(0) == "ON GRID ", "LEAN starts on the grid: " + lean(0));
        ok(lean(6) == "+25% LATE" && h.lean == 6, "a quarter step late: " + lean(0));
        ok(lean(-40) == "ON GRID ", "a fast turn back stops on the grid: " + lean(0));
        ok(lean(-40) == "-50% EARLY" && h.lean == app::lim::kLean.lo, "and goes on to half a step early: " + lean(0));
        {   // a sampler loop in SYNC leans late only
            const uint8_t source = heardFrom(h);
            const app::Sound was = pj.sounds[2];
            setSource(h, SRC_STEPS);
            pj.sounds[2].engine = core::unit::Sampler;
            pj.sounds[2].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_SYNC;
            int v = 0, lo = 0, hi = 0;
            ok(lean(0) == "ON GRID " && sm.place(bindAt(sm, 7), v, lo, hi) && lo == 0 && hi == app::lim::kLean.hi,
               "a loop in SYNC has no early side");
            ok(lean(-3) == "ON GRID " && lean(3) == "+13% LATE", "and leans late: " + lean(0));
            pj.sounds[2] = was;
            setSource(h, source);
            h.lean = 0;
        }
        // the knob key + PHRASE while playing
        core::Landing l;
        while (tp.landings.pop(l)) {}
        tp.playing = 1;
        panel.ps.knobKey = true;
        sm.apply(bindAt(sm, 2), 1);
        ok(tp.landings.pop(l) && l.kind == core::LandKind::PhraseNow && l.grid == core::LandGrid::Step && l.a == 2,
           "the knob key + PHRASE lands it now");
        panel.ps.knobKey = false;
        sm.apply(bindAt(sm, 2), -1);
        ok(tp.landings.empty(), "PHRASE alone waits for the bar line");
        tp.playing = 0;
        // a lane goes into a World over its own pattern, and lifts off again
        WorldMode wm(panel);
        Ground& gr = pj.grounds[tp.pat];
        WorldSetup& w = gr.worlds[0];
        for (LaneHead& l : gr.lanes) {
            l.over = 0;
            setSource(l, SRC_STEPS);
            l.channel = 0;
        }
        for (WorldSetup& one : gr.worlds) {
            one.type = core::kNoUnit;
            one.hear = kHearNone;
        }
        for (int l = 0; l < 2; ++l) setStepOn(stepAt(gr, l, 0), true);
        const int lane = panel.ps.sel;
        h.under = SRC_EUCLID;
        const uint8_t steps = h.len;
        const auto pick = [&](int d) {
            wm.apply(bindAt(wm, 0), d);
            wm.rest();
        };
        const auto cell = [&](int i) {
            wm.describe(bindAt(wm, i), i, c = Cell());
            return std::string(c.value.c_str());
        };
        wm.entered();
        ok(!wm.choosing() && wm.listing() && cell(0) == "NO WORLD" &&
               std::string(c.label.c_str()) == "LANE " + std::to_string(lane + 1) + " IN",
           "a Ground with no World lists them");
        for (int i = 1; i < cap::kPageKnobs; ++i) {
            cell(i);
            ok(c.dis && c.why != Toast::None,
               std::string("nothing turns ") + c.label.c_str() + " there, and it says so");
        }
        wm.key(Key::Ok);
        ok(!wm.choosing() && !h.over, "and there is nothing to set up yet");
        pick(1);
        const worlds::WorldDesc* d = worlds::find(w.type);
        ok(d && d->id == core::unit::Fireflies && w.knobs[0] == d->knob[0].def && h.over && h.world == 0,
           "one click: the lane is in the first World, at its knob defaults");
        ok(h.under == SRC_EUCLID && h.len == steps && h.combine == COMB_WORLD,
           "its own pattern is as it was, underneath");
        ok(h.channel == d->first, "it has the part the World leads with");
        wm.apply(bindAt(wm, 1), 1);
        ok(h.channel == d->first + 1 && cell(1) == "FLY " + std::to_string(d->first + 2) &&
               std::string(c.label.c_str()) == "PART",
           "PART turns it, named by the World");
        ok(cell(2) == "REST", "its own steps rest");
        wm.apply(bindAt(wm, 2), 1);
        ok(cell(2) == "PLAY TOO" && h.combine == COMB_BOTH, "or play too");
        pick(-1);
        ok(!h.over && w.type == core::kNoUnit && h.under == SRC_EUCLID,
           "back to NO WORLD: the lane has its own pattern, and the World is gone with it");
        int offered = 0, presets = 0, named = 0;
        bool transport = false;
        for (int i = 0; i < worlds::places() + 2; ++i) {
            const core::UnitId was = worldOfLane(h) >= 0 ? gr.worlds[worldOfLane(h)].type : core::kNoUnit;
            setStepRate(h, PR_NORMAL);
            pick(1);
            const int s = worldOfLane(h);
            ok(s >= 0, "the lane is in a World");
            if (s < 0) break;
            const WorldSetup& on = gr.worlds[s];
            if (on.type == was) break;
            ++offered;
            transport |= on.type == core::unit::Transport;
            ok(worlds::find(gr.worlds[1 - s].type) == nullptr, "a World only walked past leaves nothing");
            d = worlds::find(on.type);
            ok(d->presets > 0 && worlds::presetOf(*d, on.knobs) >= 0,
               std::string("a world starts on a preset: ") + d->name);
            wm.key(Key::Ok);
            for (int k = 0; k < d->presets; ++k) wm.apply(bindAt(wm, 1), -1);
            for (int k = 0; k < d->presets; ++k, wm.apply(bindAt(wm, 1), 1)) {
                named += worlds::presetOf(*d, on.knobs) == k;
                if (std::string(d->preset[k].name) == "Landslide")
                    ok(!memcmp(on.knobs, d->preset[k].knobs, sizeof(on.knobs)), "Landslide is reached from the panel");
            }
            presets += d->presets;
            wm.key(Key::Ok);
        }
        ok(!transport && offered == worlds::places(),
           "every World is offered but world zero, which plays nothing (B3): " + std::to_string(offered));
        ok(named >= 36 && named == presets, "and every preset of each: " + std::to_string(named));
        int value = 0, lo = 0, hi = 0;
        ok(wm.place(bindAt(wm, 0), value, lo, hi) && value == hi && hi == worlds::places(),
           "its place runs from NO WORLD to the last");
        while (worlds::find(gr.worlds[worldOfLane(h)].type)->id != core::unit::Fireflies) pick(-1);
        WorldSetup& f = gr.worlds[h.world];
        d = worlds::find(f.type);
        const int by = worlds::stopOf(*d, f.knobs, 0).at ? -1 : 1;
        const Bind own = bindAt(wm, 4);
        ok(own.id == WorldMode::WorldKnob && own.arg == 0, "the bottom row is the World's");
        wm.key(Key::Ok);
        ok(wm.choosing() && bindAt(wm, 1).id == WorldMode::Preset && bindAt(wm, 3).id == WorldMode::Hears,
           "the level above: LANE IN, PRESET, SEED, HEARS");
        wm.apply(own, by);
        wm.apply(own, -by);
        ok(cell(1) != "YOUR OWN", "a knob turned away and back is the preset still");
        wm.apply(own, by);
        ok(cell(1) == "YOUR OWN", "a knob moved off the preset says so");
        const uint32_t seed = f.seed;
        wm.apply(bindAt(wm, 2), 3);
        ok(f.seed == seed + 3, "SEED turns the World's seed");
        f.mischief = 2;
        wm.apply(bindAt(wm, 5), -1);
        ok(f.mischief == 1, "MISCHIEF turns the World's");
        wm.key(Key::Ok);
        for (int i = 0; i <= worlds::places() && gr.worlds[h.over ? h.world : 0].type != core::unit::Aftershock; ++i)
            pick(1);
        for (int i = 0; i <= worlds::places() && gr.worlds[h.over ? h.world : 0].type != core::unit::Aftershock; ++i)
            pick(-1);
        const WorldSetup& ear = gr.worlds[h.world];
        ok(ear.type == core::unit::Aftershock && ear.hear < cap::kLanes && ear.hear != lane,
           "a World silent without a lane to hear picks one that plays: " + std::to_string(ear.hear));
        ok(h.world == cap::kWorldSlots - 1, "and it is run last, after what it may hear");
        const int on = h.world;
        {
            const int only = ear.hear;
            uint8_t mutes[cap::kLanes];
            for (int l = 0; l < cap::kLanes; ++l) {
                mutes[l] = pj.sounds[l].mute;
                pj.sounds[l].mute = l != only;
            }
            const bool in = wm.give(only, on), deaf = ear.hear == kHearNone;
            wm.give(only, -1);
            ok(in && deaf && ear.hear == only,
               "a World that has gone deaf hears the lane again once it is out: " + std::to_string(ear.hear));
            for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = mutes[l];
        }
        // several lanes in one World
        const int other = lane == 5 ? 6 : 5;
        ok(wm.give(other, on) && gr.lanes[other].over && gr.lanes[other].channel != h.channel,
           "another lane goes in too, with a part of its own");
        ok(wm.give(ear.hear, on) && ear.hear != kHearNone &&
               !(gr.lanes[ear.hear].over && gr.lanes[ear.hear].world == on),
           "the lane it hears goes in: it hears another");
        gr.lanes[other].combine = COMB_AGREE;
        const uint8_t part = gr.lanes[other].channel;
        wm.give(other, -1);
        ok(!gr.lanes[other].over && wm.give(other, on) && gr.lanes[other].channel == part &&
               gr.lanes[other].combine == COMB_AGREE,
           "out and in again: the part and what its steps do are as they were");
        pick(-1);
        ok(h.over && h.world != on && worlds::find(gr.worlds[on].type),
           "a World others are in stays when one lane goes to another");
        // every slot full, and a lane in each
        gr.lanes[7].over = 1;
        gr.lanes[7].world = h.world;
        std::set<int> full = {-1};
        core::UnitId were[cap::kWorldSlots];
        for (int w = 0; w < cap::kWorldSlots; ++w) {
            for (int p = 1; !worlds::find(gr.worlds[w].type); ++p)   // one that no other slot holds
                if (std::none_of(gr.worlds, gr.worlds + cap::kWorldSlots,
                                 [&](const WorldSetup& o) { return o.type == worlds::atPlace(p)->id; }))
                    gr.worlds[w].type = worlds::atPlace(p)->id;
            were[w] = gr.worlds[w].type;
            full.insert(w);
            bool held = false;
            for (int l = 0; l < cap::kLanes; ++l)
                held = held || (l != lane && gr.lanes[l].over && gr.lanes[l].world == w);
            for (int l = 0; !held && l < cap::kLanes; ++l)
                if (l != lane && l != 8 && !gr.lanes[l].over) {
                    gr.lanes[l].over = 1;
                    gr.lanes[l].world = (uint8_t)w;
                    held = true;
                }
        }
        const int seven = h.world;
        wm.entered();
        std::set<int> stops;
        for (int i = 0; i < 2 * worlds::places(); ++i) {
            pick(i < worlds::places() ? -1 : 1);
            stops.insert(worldOfLane(h));
        }
        bool stay = true;
        for (int w = 0; w < cap::kWorldSlots; ++w) stay = stay && gr.worlds[w].type == were[w];
        ok(stay && stops == full,
           "every World is others' too: the knob goes between NO WORLD and those, and none goes");
        (void)wm.give(lane, seven);
        gr.lanes[7].over = 0;
        setSource(gr.lanes[8], SRC_FOLLOW);
        ok(wm.give(8, on) && gr.lanes[8].under == SRC_FOLLOW,
           "a lane that follows goes into one as well, and follows on when it comes out");
        for (LaneHead& l : gr.lanes) l.over = 0;
        setSource(h, SRC_STEPS);
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
