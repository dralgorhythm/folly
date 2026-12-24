// SWITCHYARD on its page (staged, DBOY_RIDE): the depot over the panel's own sequencer, lanes riding it. Its rules are tests/worlds/test_switchyard.cpp's.
//   ctest --test-dir tests/build -R yard          yard_test DIR writes what it looked at there
#include <stdarg.h>

#include <memory>

#include "ScreenStates.h"
#include "app/LedRules.h"
#include "board/Lcd.h"
#include "gfx/pages/Page.h"
#include "worlds/Switchyard.h"

namespace {
namespace yard = worlds::switchyard;
int checks = 0, fails = 0;
__attribute__((format(printf, 2, 3))) void ok(bool is, const char* what, ...) {
    ++checks;
    if (is) return;
    ++fails;
    va_list a;
    va_start(a, what);
    printf("FAIL ");
    vprintf(what, a);
    printf("\n");
    va_end(a);
}

const gfx::BackdropShelf& withDepot() {   // the card's pictures and the depot's two (content/art, until the option is on)
    static gfx::BackdropShelf shelf = testBackdrops();
    static std::vector<uint8_t> bytes[2];
    static bool loaded = false;
    if (loaded) return shelf;
    loaded = true;
    const std::string here = __FILE__, dir = here.substr(0, here.rfind('/')) + "/../../content/art/";
    for (int cast = 0; cast < 2; ++cast) {
        std::ifstream f(dir + (cast ? "switchyard_cast.nbd" : "switchyard.nbd"), std::ios::binary);
        bytes[cast].assign(std::istreambuf_iterator<char>(f), {});
        ok(shelf.count < cap::kBackdrops && gfx::Backdrop::parse(bytes[cast].data(), bytes[cast].size(), shelf.bd[shelf.count]), "a stored picture");
        shelf.world[shelf.count++] = (core::UnitId)(core::unit::Switchyard + cast * gfx::kCast);
    }
    return shelf;
}

// The demo with the depot in slot A and its drums aboard, on the WORLD page
std::unique_ptr<Rig> opened(int preset) {
    auto r = std::make_unique<Rig>();
    views::setBackdrops(&withDepot());
    makeDemo(*r->pj);
    Ground& g = r->pj->grounds[0];
    WorldSetup& w = g.worlds[0];
    w = WorldSetup{};
    w.type = core::unit::Switchyard;
    w.quantize = 0;
    memcpy(w.knobs, yard::kPreset[preset].knobs, sizeof w.knobs);
    for (LaneHead& h : g.lanes) if (h.source == SRC_STEPS || h.source == SRC_PHRASE) setRide(h, 1);
    r->key(Key::Osc1);
    return r;
}

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, size_t* used = nullptr) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(&px[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
    ok(!cv.overflowed(), "the page fits its list");
    if (used) *used = cv.used();
    return px;
}
std::string keep;   // a folder to write the shots to (the first argument)
void write(const std::string& name, const Shot& px) {
    if (keep.empty()) return;
    std::ofstream f(keep + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
    for (const uint16_t p : px) { f.put((char)((p >> 11) * 255 / 31)); f.put((char)((p >> 5 & 63) * 255 / 63)); f.put((char)((p & 31) * 255 / 31)); }
}
constexpr int kTop = 96, kSceneFoot = 440;   // between the rows of knobs
int differ(const Shot& a, const Shot& b) {   // art pixels of the scene
    int n = 0;
    for (int y = kTop + 1; y < kSceneFoot; y += 3) for (int x = 1; x < gfx::kWidth; x += 3) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n;
}
int tiles(const Shot& a, const Shot& b) {
    constexpr int kW = 32, kH = 20;
    int n = 0;
    for (int ty = 0; ty < gfx::kHeight / kH; ++ty) for (int tx = 0; tx < gfx::kWidth / kW; ++tx) {
        bool is = false;
        for (int y = 0; y < kH && !is; ++y) is = memcmp(&a[(size_t)(ty * kH + y) * gfx::kWidth + tx * kW], &b[(size_t)(ty * kH + y) * gfx::kWidth + tx * kW], kW * 2);
        n += is;
    }
    return n;
}

void stopped() {   // everyone home, whatever STOP left; TURNED and HOME are seen before PLAY
    const auto r = opened(yard::kLastTram);
    size_t used = 0;
    const Shot was = shot(*r, &used);
    write("stopped", was);
    r->play(2200);   // a round and a half
    ok(differ(was, shot(*r)) > 500, "playing, the depot is another picture");
    r->key(Key::Play);
    ok(!r->tp.playing, "stopped");
    r->sv.now += 1000;
    r->ui->tick();
    ok(differ(was, shot(*r)) < 100, "stopped again, everyone is home: %d art pixels are not as they were", differ(was, shot(*r)));
    uint8_t* knobs = r->pj->grounds[0].worlds[0].knobs;
    for (const int knob : {(int)yard::kTurned, (int)yard::kHome}) {
        std::vector<Shot> seen;
        for (int v = 0, stop = -1; v < 128; ++v) {   // count-ok: a knob's travel
            if (yard::stopAt(knob, (uint8_t)v) == stop) continue;
            stop = yard::stopAt(knob, (uint8_t)v);
            knobs[knob] = (uint8_t)v;
            const Shot now = shot(*r);
            for (const Shot& s : seen) ok(differ(s, now) >= 2, "%s, stop %d: %d art pixels", yard::kDesc.knob[knob].name, stop, differ(s, now));
            write(std::string(yard::kDesc.knob[knob].name) + "-" + std::to_string(stop), now);
            seen.push_back(now);
        }
        ok(seen.size() > 2, "%s has its stops", yard::kDesc.knob[knob].name);
    }
    printf("  %zu bytes of display list, stopped\n", used);
}

void playing() {   // two rounds of the busiest preset, a frame every 33 ms: how much of the screen changes, and that it never stands still
    const auto r = opened(yard::kNightLine);
    r->play(400);   // past PLAY's own changes to the page
    Shot was = shot(*r);
    int most = 0, sum = 0, n = 0, still = 0;
    size_t used = 0;
    for (int f = 0; f < 200; ++f) {   // count-ok: frames
        r->play(12);   // 32 ms
        size_t u = 0;
        const Shot now = shot(*r, &u);
        const int t = tiles(was, now);
        if (t > 100) printf("  frame %d: %d tiles\n", f, t);
        most = std::max(most, t);
        sum += t;
        ++n;
        still += !differ(was, now);
        used = std::max(used, u);
        if (f % 25 == 12) write("night-line-" + std::to_string(f / 25), now);
        was = now;
    }
    printf("  NIGHT LINE, %d frames: %d tiles a frame, %d at most, %zu bytes of display list, %d frames with nothing new\n", n, sum / n, most, used, still);
    ok(most <= 130 && sum / n <= 50, "the page stays within what the panel can take");
    ok(still <= n / 4, "it moves");
}

// ---- ABOARD: three bars, the knob, UNDO, PRINT
Cell cellOf(Rig& r, int i) { Cell c[cap::kPageKnobs]; r.ui->cells(c); return c[i]; }
uint32_t aboard(Rig& r, int slot = 0) {
    uint32_t on = 0;
    for (int li = 0; li < kLanes; ++li) on |= (uint32_t)(rideOf(r.pj->grounds[r.tp.pat].lanes[li]) == slot + 1) << li;
    return on;
}
constexpr int kCycleKnob = 4, kQuantizeKnob = 6, kAboardKnob = 7;   // places on the page
enum : uint32_t { kKick = 1u, kSnare = 2u, kHats = 4u, kBass = 8u, kLeft = 16u, kSlow = 32u, kDrums = kKick | kSnare | kHats | kLeft };

std::unique_ptr<Rig> chosen() {   // a Ground with drums, a bass, a lane the last world played and a drum lane at half SPEED, and the depot picked by its knob
    auto r = std::make_unique<Rig>();
    views::setBackdrops(&withDepot());
    Ground& g = r->pj->grounds[0];
    const Role role[] = {Role::Kick, Role::Snare, Role::Hat, Role::Bass, Role::Perc, Role::Perc};
    for (int li = 0; li < kLanes; ++li) {
        g.lanes[li].source = SRC_STEPS;
        g.lanes[li].len = 32;
        r->pj->sounds[li].role = (uint8_t)(li < 6 ? role[li] : Role::Pad);   // count-ok: the lanes above
    }
    g.lanes[4].source = SRC_WORLD;
    g.lanes[4].world = 0;
    setStepRate(g.lanes[5], PR_HALF);
    g.worlds[0].type = core::kNoUnit;
    g.worlds[0].cycle = 3;
    r->key(Key::Osc1);
    for (int i = 0; i < worlds::places(); ++i) r->ui->turn(0, 1);
    r->rests();
    ok(g.worlds[0].type == core::unit::Switchyard, "the depot is the last World there is (%d)", (int)g.worlds[0].type);
    return r;
}

void getsOn() {
    const auto r = chosen();
    Ground& g = r->pj->grounds[0];
    ok(!aboard(*r) && r->ui->worldPage().boards() == __builtin_popcount(kDrums) && r->ui->worldPage().gives() < 0, "nobody rides until three bars: %d would get on", r->ui->worldPage().boards());
    write("choosing", shot(*r));
    r->key(Key::Ok);
    ok(aboard(*r) == kDrums, "three bars: the drums get on, and the lane whose world left (%x)", (unsigned)aboard(*r));
    ok(g.lanes[4].source == SRC_STEPS && stepRate(g.lanes[5]) == PR_HALF, "that lane plays its steps again, and a lane at half SPEED stays as it was");
    {   // kept and loaded again, they are still aboard
        MemSink file;
        static Project scratch, back;
        const bool kept = writeProject(*r->pj, file);
        MemSource from(file.bytes);
        ok(kept && readProject(from, scratch, back), "the song is kept and comes back");
        bool same = back.grounds[0].worlds[0].type == core::unit::Switchyard;
        for (int li = 0; li < kLanes; ++li) same &= back.grounds[0].lanes[li].rates == g.lanes[li].rates;
        ok(same, "... with the depot, and the same lanes aboard");
    }
    ok(std::string(r->ui->toast()) == "LANES ABOARD: 4", "it says so: %s", r->ui->toast());
    r->sv.now += 3000;
    r->key(Key::SongK);
    ok(!aboard(*r) && g.lanes[4].source == SRC_WORLD, "one UNDO takes them all off");
    r->key(Key::SongK);
    ok(g.worlds[0].type == core::kNoUnit, "and the next the World");
}

void theKnob() {
    const auto r = chosen();
    Ground& g = r->pj->grounds[0];
    r->key(Key::Ok);
    const auto pick = [&](int li) { r->ui->layerDown(li); r->ui->layerUp(li); };
    pick(3);
    ok(std::string(cellOf(*r, kAboardKnob).label.c_str()) == "ABOARD" && std::string(cellOf(*r, kAboardKnob).value.c_str()) == "OFF", "the bass is not aboard");
    r->ui->turn(kAboardKnob, 1);
    ok(aboard(*r) == (kDrums | kBass), "the knob puts the selected lane on");
    r->ui->turn(kAboardKnob, 1);
    pick(0);
    ok(std::string(cellOf(*r, kAboardKnob).value.c_str()) == "ON", "the kick is");
    r->ui->turn(kAboardKnob, -1);
    ok(aboard(*r) == ((kDrums | kBass) & ~kKick), "and takes it off");
    pick(5);
    r->ui->turn(kAboardKnob, 1);
    ok(cellOf(*r, kAboardKnob).dis && cellOf(*r, kAboardKnob).why == Toast::NeedsNormalSpeed && !(aboard(*r) & kSlow), "a lane at half SPEED can't, and says why");
    g.lanes[5].source = SRC_FOLLOW;
    ok(cellOf(*r, kAboardKnob).dis && cellOf(*r, kAboardKnob).why == Toast::SourceMakesHits, "nor can one without steps");
    ok(cellOf(*r, kQuantizeKnob).dis && cellOf(*r, kQuantizeKnob).why == Toast::LanesKeepTiming, "QUANTIZE has nothing to move, and says why");
    std::string stops;
    ok(!g.worlds[0].cycle, "a loop another World left, of three bars, is off");
    for (int i = 0; i < 5; ++i, r->ui->turn(kCycleKnob, 1)) stops += std::to_string(g.worlds[0].cycle) + " ";
    ok(stops == "0 4 8 16 16 ", "CYCLE goes by whole rounds: %s", stops.c_str());
    r->key(Key::Ok);
    ok(cellOf(*r, kQuantizeKnob).dis && r->ui->worldPage().boards() == 0, "choosing again, nobody has to get on");
    r->key(Key::Ok);
    ok(aboard(*r) == ((kDrums | kBass) & ~kKick), "and who is off stays off");
}

void bothSlots() {   // a lane rides one World: the other slot's takes it over
    const auto r = chosen();
    Ground& g = r->pj->grounds[0];
    r->key(Key::Ok);
    g.worlds[1] = g.worlds[0];
    r->key(Key::Right);
    ok(r->ui->worldPage().slot() == 1 && std::string(cellOf(*r, kAboardKnob).value.c_str()) == "OFF", "slot B's depot is another");
    r->ui->turn(kAboardKnob, 1);
    ok(aboard(*r, 1) == kKick && aboard(*r) == (kDrums & ~kKick), "the lane changes over");
    const auto pick = [&](int li) { r->ui->layerDown(li); r->ui->layerUp(li); return r->ui->worldPage().slot(); };
    ok(pick(3) == 1, "a lane on neither is picked to go on the one on show");
    ok(pick(1) == 0, "one on the other shows that");
    ok(pick(0) == 1, "and back");
}

// ---- on the other pages: the light is on the step that is heard; and a FILL's roll
std::unique_ptr<Rig> riding(int len) {   // every lane has every step, half the lanes ride the busiest depot
    auto r = std::make_unique<Rig>();
    Ground& g = r->pj->grounds[0];
    for (int li = 0; li < kLanes; ++li) {
        LaneHead& h = g.lanes[li];
        h = LaneHead{};
        h.len = (uint8_t)len;
        h.energy = ER_RATCHET;
        for (int i = 0; i < len; ++i) { StepCore& s = stepAt(g, li, i); freshStep(s, 8); s.flags = kStepOn; }
        if (li % 2 == 0) setRide(h, 1);
    }
    g.worlds[0] = WorldSetup{};
    g.worlds[0].type = core::unit::Switchyard;
    memcpy(g.worlds[0].knobs, yard::kPreset[yard::kNightLine].knobs, sizeof g.worlds[0].knobs);
    return r;
}

const RingHit* heardAt(Rig& r, int li, int32_t line) {   // the hit of step line `line`, if it has been
    for (int k = r.ring.count(li) - 1; k >= 0; --k)
        if ((int32_t)(ringTick(r.ring.at(li, k)) / cap::kTicksPerStep) == line) return &r.ring.at(li, k);
    return nullptr;
}

void shownIsHeard() {
    for (const int len : {32, 16, 12}) {
        const auto r = riding(len);
        int seen = 0, moved = 0;
        for (int b = 0; b < 6000; ++b) {   // count-ok: blocks, eight bars
            r->play(1);
            UiFrameState f;
            r->ui->frame(f);
            for (int li = 0; li < 2; ++li) {   // one that rides and one that doesn't
                const RingHit* h = heardAt(*r, li, f.tp.gstep);
                if (!h) continue;
                const LaneHead& ln = r->ui->pattern().lanes[li];
                const int shown = (int)gfx::page::stepSounding(f.tp, ln), plain = f.tp.shownStep % len;
                ++seen;
                moved += shown != plain;
                ok(shown == h->step, "%d steps, lane %d, line %d: the light is on step %d, step %d is heard", len, li, (int)f.tp.gstep, shown, h->step);
                ok(!li || shown == plain, "a lane that doesn't ride reads on");
                if (fails > 5) return;
            }
        }
        ok(seen > 1000 && moved > 100, "%d steps: %d looked at, %d out of their place", len, seen, moved);
    }
}

void fillRolls() {
    const auto r = riding(32);
    r->play(1);
    r->ui->keyDown(Key::Fill);
    int rolls[2] = {}, others = 0;
    int32_t last = -1;
    for (int b = 0; b < 3000; ++b) {   // count-ok: blocks, four bars
        r->play(1);
        if (r->tp.gstep == last) continue;
        const int32_t line = last;   // the one that is over
        last = r->tp.gstep;
        for (int li = 0; li < 2 && line >= 0; ++li) {
            const RingHit* h = heardAt(*r, li, line);
            if (!h || ringRoll(*h) == 1) continue;
            if ((line + 1) % cap::kStepsPerBar == 0) ++rolls[li];
            else ++others;
        }
    }
    r->ui->keyUp(Key::Fill);
    ok(rolls[0] >= 2 && rolls[0] == rolls[1] && !others, "a FILL rolls the bar's last step, whichever it plays: %d riding, %d not, %d elsewhere", rolls[0], rolls[1], others);
}

// ---- your hands: the lane keys are the depot's while its page is on show and it plays
int tramHeard(Rig& r, int li) {   // which beat of its two bars lane `li` played last
    return r.ring.count(li) ? r.ring.at(li, r.ring.count(li) - 1).step / cap::kStepsPerBeat : -1;
}
worlds::SlotView depot(Rig& r) {
    worlds::SlotView v;
    int slot;
    uint8_t channel;
    ok(r.ui->worldView(v, slot, channel), "a depot runs");
    return v;
}
uint32_t held(Rig& r) {   // the doors held as the World has them, 0 none
    const worlds::Hand h = depot(r).hand;
    return h.let == worlds::Hand::kHeld ? h.keys : 0;
}
const char* asks(Rig& r) { return leds::laneQuestion(leds::ledView(*r.ui, r.sv.now)); }
constexpr const char* kSays = "WHAT THE WORLD SAYS";

std::unique_ptr<Rig> yours(uint8_t cut = 80) {   // every lane has every step, the even ones ride; nobody swaps by himself
    auto r = riding(32);
    views::setBackdrops(&withDepot());
    const uint8_t knobs[] = {0, 0, cut, 127};   // CUT 1/16
    memcpy(r->pj->grounds[0].worlds[0].knobs, knobs, sizeof knobs);
    r->key(Key::Osc1);
    return r;
}

void doorsHeld() {
    const auto r = yours();
    r->ui->layerDown(4); r->ui->layerUp(4);
    ok(r->ui->sel() == 4 && std::string(asks(*r)) != kSays, "stopped, a lane key picks its lane");
    r->play(200);
    ok(std::string(asks(*r)) == kSays, "playing, their lights are the depot's");
    r->ui->layerDown(6);
    ok(r->ui->sel() == 4, "a door held is no lane picked");
    ok(std::string(cellOf(*r, kAboardKnob).label.c_str()) == GLYPH_SHIFT " ABOARD", "and ABOARD says what picks one");
    for (int i = 0; i < 40; ++i) {   // count-ok: looks, 3 blocks apart
        r->play(3);
        ok(i < 20 || (tramHeard(*r, 0) == 6 && held(*r) == 7), "door 7 is held: tram %c is heard", 'A' + tramHeard(*r, 0));
    }
    r->ui->keyDown(Key::Shift);
    ok(std::string(asks(*r)) != kSays, "nine dots held, they are lanes");
    r->ui->layerDown(2);
    r->ui->layerUp(2);
    r->ui->keyUp(Key::Shift);
    r->play(8);
    ok(r->ui->sel() == 2 && held(*r) == 7, "nine dots and a key picks a lane, and the door stays held");
    r->ui->layerUp(6);
    r->play(100);
    ok(!held(*r) && tramHeard(*r, 0) == tramHeard(*r, 1), "let go, the tune is where it would have been");

    r->ui->layerDown(3);   // the page left with a door held: it is let go. Back again, still down: it is held
    r->play(40);
    r->key(Key::Osc2);
    r->play(40);
    ok(!held(*r), "another page, and nothing is held");
    r->key(Key::Osc1);
    r->play(40);
    ok(held(*r) == 4, "back on it, the key that is still down holds its door");
    r->key(Key::Play);
    r->play(40);   // (PLAY again)
    ok(held(*r) == 4 && depot(*r).hand.from == 0, "down at PLAY, it is held from the first line (%x from %d)", (unsigned)held(*r), (int)depot(*r).hand.from);
    r->ui->layerUp(3);
    r->play(60);
    ok(!held(*r), "and let go");
}

void swapAndHome() {
    const auto r = yours();
    r->play(200);
    const auto order = [&] { const worlds::SlotView v = depot(*r); return reinterpret_cast<const yard::State*>(v.state)->order; };
    const auto lit = [&](int key) { return leds::laneKeys(leds::ledView(*r->ui, r->sv.now)) >> key & 1; };
    const auto tap = [&](int key) { r->ui->layerDown(key); r->ui->layerUp(key); r->play(2); };
    ok(order() == yard::kHomeOrder && !lit(yard::kHomeKey) && lit(yard::kSwapKey), "everyone is home, and the lights say so");
    tap(yard::kSwapKey);
    ok(yard::awayFrom(order()) == 2 && lit(yard::kHomeKey) && !lit(yard::kSwapKey), "SWAP: two have swapped, HOME would take them back");
    r->ui->layerDown(0);
    r->ui->layerDown(3);
    r->play(60);
    const uint32_t was = order();
    tap(yard::kSwapKey);
    ok(yard::tramAt(order(), 0) == yard::tramAt(was, 3) && yard::tramAt(order(), 3) == yard::tramAt(was, 0), "two doors held: those two");
    r->ui->layerUp(0);
    r->ui->layerUp(3);
    r->play(8);
    tap(yard::kHomeKey);
    r->play(300);
    ok(order() == yard::kHomeOrder, "HOME: everyone goes home");
    ok(r->ui->sel() == 0, "and no lane was picked");
}

void heldOnShow() {   // the page while doors are held: never still, and within what the panel takes
    for (const uint8_t cut : {(uint8_t)16, (uint8_t)48, (uint8_t)80, (uint8_t)112}) {   // CUT's four
        const auto r = yours(cut);
        r->play(400);
        r->ui->layerDown(5);
        r->play(30);
        r->ui->layerDown(1);
        Shot was = shot(*r);
        int most = 0, sum = 0, still = 0;
        for (int f = 0; f < 60; ++f) {   // count-ok: frames
            r->play(12);
            const Shot now = shot(*r);
            const int t = tiles(was, now);
            most = std::max(most, t);
            sum += t;
            still += !differ(was, now);
            if (f % 20 < 4) write("held-" + std::to_string(cut) + "-" + std::to_string(f / 20 * 4 + f % 20), now);
            was = now;
        }
        printf("  two doors held, CUT %d: %d tiles a frame, %d at most, %d of 60 frames with nothing new\n", yard::stopAt(yard::kCut, cut), sum / 60, most, still);
        ok(most <= 130 && sum / 60 <= 60 && still <= 15, "it moves, within what the panel can take");
    }
}

// A loop on the song's clock, aboard: the ball on its SLICES page is where the loop is, and goes backwards through a step whose tram is turned round
void loopOnItsPage() {
    const auto r = std::make_unique<Rig>();
    setupSlice(*r);
    const int li = r->ui->sel();
    WorldSetup& w = r->pj->grounds[0].worlds[0];
    w.type = core::unit::Switchyard;
    memcpy(w.knobs, yard::kPreset[yard::kNightLine].knobs, sizeof w.knobs);
    LaneHead& h = r->pj->grounds[0].lanes[li];
    h.source = SRC_STEPS;
    h.len = 32;   // count-ok: two bars
    setStepRate(h, PR_NORMAL);
    setRide(h, 1);
    int16_t* pg = r->pj->sounds[li].params + lanePageIndex(PG_SLC) * kParamsPerPage;
    pg[SLC_MODE] = SLICE_SYNC;
    const int steps = kSliceBeats[pg[SLC_BEATS]] * 4;
    r->play(400);
    int away = 0, turned = 0, off = 0;
    constexpr uint16_t kBall = 27 << 11 | 41 << 5 | 9;   // count-ok: kCut there (gfx/pages/Slices.cpp), as the panel has it
    constexpr int kLeft = 30, kWide = gfx::kWidth - 2 * kLeft;
    for (int f = 0; f < 300; ++f) {   // count-ok: frames
        r->play(12);
        r->ui->tick();   // (it says when the step on show began)
        const Shot now = shot(*r);
        UiFrameState u;
        r->ui->frame(u);
        const uint32_t a = u.tp.rideAway & 0xffu;
        int lo = gfx::kWidth, hi = -1;
        const int row = gfx::page::kMainTop + 34 + 290 - 6;   // the ball's middle (gfx/pages/Slices.cpp)
        const auto lit = [&](int x) { return now[(size_t)row * gfx::kWidth + x] == kBall; };
        for (int x = 1; x < gfx::kWidth - 1; ++x) if (lit(x - 1) && lit(x) && lit(x + 1)) { lo = std::min(lo, x); hi = std::max(hi, x); }   // (a cut's line is thinner)
        const int g = u.tp.gstep, step = (g - g % 32 + (g % 32 + (int)(a & 31)) % 32) % steps;   // count-ok: two bars of steps
        const double part = u.tp.stepPart / 256.0, in = a & worlds::kRideTwice ? fmod(part, 0.5) : part, at = (step + (a & worlds::kRideBack ? 1.0 - in : in)) / steps;
        off = std::max(off, abs((lo + hi) / 2 - (int)(kLeft + at * kWide)));
        away += (a & worlds::kRideStep) != 0;
        turned += (a & worlds::kRideBack) != 0;
        if (f >= 60 && f < 72) write("loop-" + std::to_string(f), now);
    }
    printf("  a loop aboard: %d of 300 frames away from home, %d turned round, the ball %d pixels off at most\n", away, turned, off);
    ok(away > 60 && turned > 5 && off <= 2, "the ball is where the loop is");
}
}   // namespace

int main(int argc, char** argv) {
    if (argc > 1) keep = argv[1];
    stopped();
    playing();
    getsOn();
    theKnob();
    bothSlots();
    shownIsHeard();
    fillRolls();
    doorsHeld();
    swapAndHome();
    heldOnShow();
    loopOnItsPage();
    printf("yard: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
