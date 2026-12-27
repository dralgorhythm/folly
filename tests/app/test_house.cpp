// STEP as a house (gfx/pages/House.cpp): every knob is seen in the picked lane's room, on a drum, a synth and a sampler
// lane. `house_test DIR` leaves the pictures there.
#include "ScreenStates.h"

using namespace app;
namespace {
int fails = 0;
#define CHECK(ok, ...) \
    do { \
        if (!(ok)) { \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            ++fails; \
        } \
    } while (0)
const char* gOut = nullptr;

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, const char* name = nullptr) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    CHECK(!cv.overflowed(), "%s fits the frame's list", name ? name : "the page");
    for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(&px[(size_t)y * gfx::kWidth], y, 20);
    if (gOut && name) {
        std::ofstream f(std::string(gOut) + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
        for (const uint16_t p : px) {
            f.put((char)((p >> 11) * 255 / 31));
            f.put((char)((p >> 5 & 63) * 255 / 63));
            f.put((char)((p & 31) * 255 / 31));
        }
    }
    return px;
}
int differ(const Shot& a, const Shot& b) {   // of the house, between the capsules
    int n = 0;
    for (int y = 90; y < 436; ++y)
        for (int x = 190; x < gfx::kWidth; ++x) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n;
}
void open(Rig& r, int lane, Key page = Key::Sub) {
    r.key(Key::Lane);
    r.ui->layerDown(lane);
    r.ui->layerUp(lane);
    r.shiftKey(page);
    r.rests();
    r.sv.now += 2000;
    r.ui->tick();
}
void rests(Rig& r, int ms) {
    for (int i = 0; i < ms; i += 33) {
        r.sv.now += 33;
        r.ui->tick();
    }
}

void knobs() {
    static constexpr const char* kNames[] = {"NUDGE", "RATCHET", "ENERGY", "PLAYS", "NOTE", "VELOCITY", "GATE", "PROB"};
    for (const int lane : {0, 3}) {
        for (int k = 0; k < cap::kPageKnobs; ++k) {
            Rig r;
            setSource(r.lane(lane), SRC_STEPS);
            setStepOn(r.st(lane, 0), true);
            open(r, lane);
            r.ui->layerDown(0);
            rests(r, 500);
            r.ui->layerUp(0);   // held a while, the knobs are the step's
            rests(r, 500);
            const Shot was = shot(r);
            r.ui->turn(k, k == 7 ? -20 : k == 2 ? 20 : k == 5 ? -40 : 4);
            rests(r, 1000);
            const int moved = differ(was, shot(r));
            CHECK(moved >= 9, "lane %d: %s is seen (%d pixels)", lane + 1, kNames[k], moved);
        }
    }
}

void line(Rig& r, int l, UnitId engine) {
    r.pj->sounds[l].engine = engine;
    setSource(r.lane(l), SRC_STEPS);
    r.lane(l).len = 16;
    r.lane(l).pitch = (uint8_t)Follow::Free;
    static constexpr int kLine[] = {0, 7, 3, 12};
    for (int i = 0; i < 16; ++i) {
        StepCore& s = r.st(l, i);
        r.setNotch(l, i, kLine[i / 2 % 4]);
        setStepOn(s, !(i % 2));
        s.gate = gateOf(2 * kGatePerStep);
    }
}
void notes() {
    const auto seen = [](Rig& r, const char* name, const char* what, const std::function<void()>& change) {
        open(r, 9, Key::Osc2);
        const Shot was = shot(r);
        change();
        r.sv.now += 1000;
        r.ui->tick();
        const int moved = differ(was, shot(r, name));
        CHECK(moved >= 60, "%s is seen (%d pixels)", what, moved);
    };
    {
        Rig r;
        line(r, 9, core::unit::Prism);
        seen(r, "n-chord", "a chord", [&] {
            for (int i = 0; i < 16; i += 4) r.lock(9, i, lockKeyOfStep(LS_CHORD), 2);
        });
    }
    {   // each begins later than the one below it, and ends with it
        Rig r;
        line(r, 9, core::unit::Prism);
        for (int i = 0; i < 16; i += 4) {
            r.lock(9, i, lockKeyOfStep(LS_CHORD), 2);
            r.st(9, i).gate = gateOf(3 * kGatePerStep);
            setStepOn(r.st(9, i + 2), false);
        }
        open(r, 9, Key::Osc2);
        shot(r, "n-strum-0");
        seen(r, "n-strum", "STRUM", [&] {
            for (int i = 0; i < 16; i += 4) r.lock(9, i, lockKeyOfStep(LS_STRUM), 72);
        });
    }
    {
        Rig r;
        makeDemo(*r.pj);
        open(r, 6);
        for (const int page : {2, 4}) {
            while (r.ui->stepPage() < page) r.key(Key::Right);
            r.sv.now += 4000;
            r.ui->tick();
            const Shot was = shot(r);
            r.key(Key::Paste);
            const Shot is = shot(r, page == 2 ? "n-says-2" : "n-says-3");
            int left = 0, right = 0;
            for (int y = 60; y < 86; ++y)
                for (int x = 225; x < 925; ++x)
                    (x < 560 ? left : right) += was[(size_t)y * gfx::kWidth + x] != is[(size_t)y * gfx::kWidth + x];
            CHECK(r.ui->toast() && !left && !right, "on bar %d a message leaves the dormers free (%d, %d)",
                  page / 2 + 1, left, right);
        }
    }
    for (int mode = 1; mode < kArpModeCount; ++mode) {
        Rig r;
        line(r, 9, core::unit::Prism);
        for (int i = 0; i < 16; i += 4) r.lock(9, i, lockKeyOfStep(LS_CHORD), 2);
        char n[16];
        snprintf(n, sizeof n, "n-arp%d", mode);
        seen(r, n, "an arpeggio", [&] { r.lane(9).arp = {(uint8_t)mode, 3, 2, 80}; });
        if (mode == 1) {
            r.play(330);
            r.sv.now += 30;
            shot(r, "n-arp-plays");
        }
    }
    {   // one lantern
        Rig r;
        line(r, 9, core::unit::Prism);
        r.lock(9, 0, lockKeyOfStep(LS_CHORD), 2);
        open(r, 9, Key::Osc2);
        const Shot was = shot(r, nullptr);
        r.pj->sounds[9].voices = 1;
        r.sv.now += 1000;
        r.ui->tick();
        CHECK(differ(was, shot(r, "n-root")) > 60, "ROOT ONLY is seen");
    }
    {
        Rig r;
        line(r, 9, core::unit::Prism);
        seen(r, "n-slide", "SLIDE", [&] { r.pj->sounds[9].colour[engines::colour::SLIDE] = 90; });
    }
    for (const int mode : {SLICE_STEP, SLICE_SYNC}) {
        Rig r;
        setSource(r.lane(8), SRC_STEPS);
        r.lane(8).len = 16;
        for (int i = 0; i < 16; ++i) {
            r.setNotch(8, i, 0);
            setStepOn(r.st(8, i), !(i % 2));
        }
        SliceMap& m = r.pj->slices[0];
        m.sample = r.pj->sounds[8].params[Panel::kSampleKey];
        m.count = 16;   // even ones
        m.frames = r.lib->items[m.sample].length;   // another length is cut anew
        for (int k = 0; k < 16; ++k) {
            m.s[k] = Slice{};
            m.s[k].start = (uint32_t)k * (m.frames / 16);
        }
        r.pj->sounds[8].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = (int16_t)mode;
        r.ui->layerDown(8);
        r.ui->layerUp(8);
        r.stepNext();
        r.rests();
        const int key = lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE;
        r.ui->layerDown(4);
        r.key(Key::Up);
        r.ui->layerUp(4);
        CHECK(lockValue(r.pj->grounds[0], stepPos(8, 4), (uint8_t)key, 0) == 9, "held and +, four slices on (%d)",
              lockValue(r.pj->grounds[0], stepPos(8, 4), (uint8_t)key, 0));
        CHECK(r.notch(8, 4) == 0, "and not an octave");
        r.ui->layerDown(0);
        r.key(Key::Down);
        r.ui->layerUp(0);
        CHECK(lockValue(r.pj->grounds[0], stepPos(8, 0), (uint8_t)key, 0) == 0, "no slice below the first");
        r.ui->layerDown(4);
        r.key(Key::Down);
        r.key(Key::Down);
        r.key(Key::Down);
        r.ui->layerUp(4);
        CHECK(lockValue(r.pj->grounds[0], stepPos(8, 4), (uint8_t)key, -1) == -1, "below the first slice, AUTO again");
        r.ui->layerDown(4);
        r.key(Key::Up);
        r.ui->layerUp(4);
        r.setNotch(8, 6, 14);
        r.sv.now += 2000;
        r.ui->tick();
        const Shot stood = shot(r, mode == SLICE_STEP ? "n-slices" : "n-sync");
        const auto change = [&](const char* what, bool seen, const std::function<void()>& f) {
            f();
            r.sv.now += 2000;
            r.ui->tick();
            const int moved = differ(stood, shot(r, nullptr));
            CHECK((moved > 0) == seen, "%s (mode %d): %d pixels", what, mode, moved);
        };
        const bool on = stepOn(r.st(8, 4));
        const uint8_t energy = r.st(8, 4).energy;
        change("a slice of its own on a step that is off", mode == SLICE_STEP, [&] { setStepOn(r.st(8, 4), false); });
        setStepOn(r.st(8, 4), on);
        change("RATCHET on it", mode == SLICE_STEP, [&] { r.st(8, 4).energy = packEnergy(EN_BREAK, EN_PEAK, 4); });
        r.st(8, 4).energy = energy;
        change("the lane's SLICE", true, [&] { r.pj->sounds[8].params[key] = 3; });
        r.pj->sounds[8].params[key] = 0;
        change("a muted slice", true, [&] { m.s[mode == SLICE_STEP ? 2 : 1].flags |= SLICE_MUTED; });
        m.s[1].flags = m.s[2].flags = 0;
        change("a slice cut just before its beat", false, [&] { m.s[10].start -= m.frames / 16 / 40; });
        m.s[10].start = 10 * (m.frames / 16);
        r.play(300);
        r.sv.now += 30;
        const Shot early = shot(r, mode == SLICE_STEP ? "n-slices-play" : "n-sync-play");
        if (mode == SLICE_STEP) continue;
        // The loop is 32 steps, the lane 16: the second time round, the room has the loop's other half.
        const int then = r.tp.gstep;
        while (r.tp.gstep < then + 16) r.play(1);
        r.sv.now += 30;
        const Shot late = shot(r, "n-sync-late");
        int moved = 0;
        for (int y = 225; y < 385; ++y)
            for (int x = 200; x < 925; ++x)
                moved += early[(size_t)y * gfx::kWidth + x] != late[(size_t)y * gfx::kWidth + x];
        CHECK(moved > 1500, "a loop longer than the lane goes on where it is (%d pixels)", moved);
    }
    {
        Rig r;
        line(r, 9, core::unit::Prism);
        r.pj->scale = 1;
        seen(r, "n-follows", "a lane on the chords", [&] { r.lane(9).pitch = (uint8_t)Follow::Chord; });
    }
}

// Its lanterns come in from the left, stopped too.
void opening() {
    Rig r;
    makeDemo(*r.pj);
    open(r, 0);
    r.ui->layerDown(0);
    r.ui->layerUp(0);
    r.key(Key::Down);
    r.ui->settle();
    std::vector<int> grew;
    Shot was = shot(r);
    for (int ms = 0; ms < (int)StepMode::kOpenMs + 60; ms += 30) {
        const uint32_t drawn = r.ui->revision();
        r.sv.now += 30;
        r.ui->tick();
        CHECK(r.ui->revision() != drawn || ms > (int)StepMode::kOpenMs, "a new picture at %d ms", ms + 30);
        const Shot is = shot(r);
        grew.push_back(differ(was, is));
        was = is;
    }
    CHECK(grew.back() == 0, "all there after %d ms", (int)StepMode::kOpenMs + 60);
    r.sv.now += 1000;
    r.ui->tick();
    CHECK(differ(was, shot(r)) == 0, "and it stays");
}

void pictures() {
    {
        Rig r;
        makeDemo(*r.pj);
        open(r, 0);
        shot(r, "stopped");
    }
    for (int l = 0; l < kLanes; ++l) {
        Rig r;
        makeDemo(*r.pj);
        {
            open(r, l);
            char n[16];
            snprintf(n, sizeof n, "lane%d", l + 1);
            shot(r, n);
        }
    }
    {
        Rig r;
        makeDemo(*r.pj);
        open(r, 0);
        r.play(700);
        r.sv.now += 30;
        shot(r, "playing");
    }
    for (const char* key : {"S01", "S04", "S12"})
        for (const int lane : {0, 4, 6}) {
            Rig r;
            dealStarter(*r.pj, cardId(key), 0, true);
            open(r, lane);
            r.play(900);
            char n[24];
            snprintf(n, sizeof n, "%s-%d", key, lane + 1);
            shot(r, n);
        }
    {
        Rig r;
        setSource(r.lane(0), SRC_STEPS);
        r.lane(0).len = 12;
        for (int i = 0; i < 12; i += 3) setStepOn(r.st(0, i), true);
        open(r, 0);
        shot(r, "short");
    }
}
}   // namespace

int main(int argc, char** argv) {
    if (argc > 1) gOut = argv[1];
    knobs();
    notes();
    opening();
    pictures();
    if (!fails) printf("house: ok\n");
    return fails != 0;
}
