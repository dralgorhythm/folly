// The engines' scenes (gfx/scenes): a knob on a page that has one always shows in it. Each knob of the page is walked from one end of its travel to
// the other a click at a time with the machine stopped, and the pixels of the scene (between the knob capsules and the lane pill) are compared
// before and after each click. A click that moves the value and leaves the picture as it was is counted; none may come at either end, and at
// most kStillPercent of a knob's clicks anywhere. And playing, each moves with a note and only with one. A knob that has nothing to do in the patch as it stands (TIME with no BEND) is given its cause first.
//
//   ctest --test-dir tests/build -R scenes
#include <stdio.h>

#include "ScreenStates.h"
#include "engines/Drum.h"

namespace {

namespace dr = engines::drum;
constexpr int kStillPercent = 10, kFrom = 60, kTo = 440, kMostClicks = 400;   // screen rows of the scene

struct Case {
    const char* name;
    core::UnitId engine;
    Key key;                                                // of the page
    std::initializer_list<std::pair<int, int>> set;         // values over the engine's defaults
};
const Case kCases[] = {
    {"DRUM excite", core::unit::Drum, Key::Flt1, {{dr::B_BEND, 200}, {dr::B_LEVEL, 600}, {dr::B_DECAY, 200}}},
    {"DRUM body", core::unit::Drum, Key::Flt2, {{dr::B_LEVEL, 600}, {dr::B_DECAY, 200}}},
    {"STRING excite", core::unit::String, Key::Flt1, {}},
    {"STRING body", core::unit::String, Key::Flt2, {}},
    {"METAL excite", core::unit::Metal, Key::Flt1, {}},
    {"METAL body", core::unit::Metal, Key::Flt2, {}},
    {"MODAL excite", core::unit::Modal, Key::Flt1, {}},
    {"MODAL body", core::unit::Modal, Key::Flt2, {}},
    {"FM excite", core::unit::Fm, Key::Flt1, {}},
    {"FM body", core::unit::Fm, Key::Flt2, {}},
    {"GRAIN cloud", core::unit::Grain, Key::Flt1, {}},
    {"GRAIN body", core::unit::Grain, Key::Flt2, {}},
    {"PRISM osc", core::unit::Prism, Key::Flt1, {{px::MORPH, 200}}},
    {"PRISM filter", core::unit::Prism, Key::Flt2, {}},
};

void scene(Rig& r, std::vector<uint16_t>& px) {   // into the caller's pixels: a walk makes thousands of these
    static uint8_t arena[192 * 1024];
    gfx::Canvas cv(arena, sizeof arena);
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    px.resize((size_t)(kTo - kFrom) * gfx::kWidth);
    for (int y = kFrom; y < kTo; y += 20) cv.raster(px.data() + (size_t)(y - kFrom) * gfx::kWidth, y, 20);
}

// Turns `knob` from its low end to its high end, a click at a time. `v` is where its value lives.
int climb(Rig& r, const char* name, const char* param, int knob, int16_t& v, int lo, int hi, bool list) {
    v = (int16_t)lo;
    r.sv.readsWork = false;
    std::vector<uint16_t> was, now;
    scene(r, was);
    int clicks = 0, still = 0, firstStill = 0, lastStill = 0;
    while (v < hi && clicks < kMostClicks) {
        const int before = v;
        r.sv.now += 1000;   // a slow hand: one click, one step
        r.ui->turn(knob, 1);
        r.sv.now += 1500;   // past any toast
        r.ui->tick();
        if (v == before) break;
        ++clicks;
        scene(r, now);
        lastStill = now == was;
        if (lastStill) { ++still; if (clicks == 1) firstStill = 1; }
        was.swap(now);
    }
    const bool whole = v == hi || list, ok = whole && clicks > 0 && !firstStill && !lastStill && still * 100 <= clicks * kStillPercent;
    printf("%s %-14s %-10s %3d clicks, %3d leave the scene as it was%s%s%s\n", ok ? "    " : "FAIL", name, param, clicks, still,
           firstStill ? ", the first one" : "", lastStill ? ", the last one" : "", whole ? "" : ", never reached the end");
    return ok ? 0 : 1;
}

// While the machine plays: a scene moves while its lane sounds, and stands still when the lane has nothing sounding.
int alive(const Case& c) {
    constexpr uint32_t kLater = 250, kLongAgo = 20000;
    Rig r;
    r.engine(c.engine, c.key, 0);
    for (const auto& [i, v] : c.set) r.sound(3).params[i] = (int16_t)v;
    std::vector<uint16_t> was, now;
    auto moves = [&] { scene(r, was); r.sv.now += kLater; scene(r, now); return now != was; };
    r.struckLane(3, 0);
    r.sv.active[3] = 1;
    const bool sounding = moves() && moves();
    r.sv.active[3] = 0;
    r.sv.now += kLongAgo;
    const bool silent = moves() || moves();
    printf("%s %-14s %s, %s\n", sounding && !silent ? "    " : "FAIL", c.name, sounding ? "moves with a note" : "a note moves nothing", silent ? "moves with none" : "still with none");
    return sounding && !silent ? 0 : 1;
}

int walk(const Case& c, int knob) {
    Rig r;
    r.engine(c.engine, c.key, 0);
    int n = 0, at = 0;
    const core::ParamDef* defs = engines::paramsOf(c.engine, &n);
    const engines::PageDef* pages = enginePages(c.engine, &n);
    while (at < n && pages[at].group != (c.key == Key::Flt1 ? engines::Group::Excite : engines::Group::Body)) ++at;
    const uint8_t p = pages[at].knob[knob];
    if (p == engines::kNoParam || (c.engine == core::unit::Prism && p == px::BANK)) return 0;   // a bank's wave is on the card, which this rig hasn't got
    Sound& s = r.sound(3);
    for (const auto& [i, v] : c.set) s.params[i] = (int16_t)v;
    return climb(r, c.name, defs[p].name, knob, s.params[p], defs[p].lo, defs[p].hi, defs[p].show == core::Display::Sample);
}

// The sampler's two, whose pages are app/Params.h's
int walkSampler(int page, int knob) {
    const ParamDef& d = pageDef(page).p[knob];
    if (page == PG_SFLT && knob > 5) return 0;   // no knob there
    Rig r;
    r.ui->layerDown(7); r.ui->layerUp(7);
    r.soundPage(page);
    r.sv.now += 1500;
    if (page == PG_SFLT) r.page(7, lanePageIndex(PG_SFLT))[1] = 70;   // CUTOFF where ENV AMT can throw it up
    return climb(r, page == PG_SMP ? "SAMPLER sample" : "SAMPLER filter", d.name, knob, r.page(7, lanePageIndex(page))[knob], d.min,
                 d.unit == Unit::Sample ? r.ui->samples().count - 1 : d.max, d.unit == Unit::Sample);   // SAMPLE stays in its folder
}

// ---- the pages behind the first: low, a third of the way and high in a knob's travel are three different pictures (two, for a knob of two values).
// Words under the picture don't count: they start at kWords.
constexpr int kWords = 420;
struct Set { int param, value; };
struct Page {
    const char* name;
    core::UnitId engine;
    Key key;
    int face;
    std::initializer_list<Set> set;   // what gives every knob of the page something to do
};
const Page kBehind[] = {
    {"DRUM more", core::unit::Drum, Key::Flt1, 1, {{dr::A_BEND, 200}, {dr::B_SRC, dr::kSine}, {dr::B_TUNE, 500}, {dr::B_BEND, 200}, {dr::B_LEVEL, 600}, {dr::B_DECAY, 200}}},
    {"PRISM osc 2", core::unit::Prism, Key::Flt1, 1, {{px::O2_LEVEL, 700}, {px::SUB, 500}}},
    {"PRISM voice", core::unit::Prism, Key::Flt1, 2, {{px::MODEL, px::kWavetable}, {px::STACK, 3}, {px::STACK_DET, 300}, {px::STACK_MIX, 500}, {px::SUB, 500}}},
    {"PRISM amp", core::unit::Prism, Key::Flt2, 1, {{px::ATTACK, 300}}},
    {"PRISM filter 2", core::unit::Prism, Key::Flt2, 2, {{px::F2_TYPE, 1}, {px::F2_ROUTE, 1}, {px::CUTOFF, 500}}},
    {"PRISM mod", core::unit::Prism, Key::Grit, 1, {{px::LFO_DEPTH, 500}, {px::TIMBRE, 500}}},
    {"PRISM grit", core::unit::Prism, Key::Grit, 2, {{px::BITS, 5}}},
};
struct Alone { core::UnitId engine; int param; std::initializer_list<Set> set; int from = -1; };   // a knob whose cause would hide another's, or whose 0 is only "off"
const Alone kAlone[] = {
    {core::unit::Prism, px::GATE, {{px::SUSTAIN, 0}}},
    {core::unit::Prism, px::STACK, {}, 1},
    {core::unit::Prism, px::BITS, {}, 1},
    {core::unit::Prism, px::RATE, {}, 1},
    {core::unit::Drum, dr::A_RES, {{dr::A_SRC, dr::kNoiseBp}}},
    {core::unit::Drum, dr::B_RES, {{dr::B_SRC, dr::kNoiseBp}}},
    {core::unit::Drum, dr::A_SPACE, {{dr::A_SHAPE, dr::kMulti}}},
    {core::unit::Drum, dr::B_SPACE, {{dr::B_SHAPE, dr::kMulti}}},
};

int behind(const Page& p, int knob) {
    int n = 0, np = 0;
    const core::ParamDef* defs = engines::paramsOf(p.engine, &n);
    const engines::PageDef* pages = enginePages(p.engine, &np);
    std::vector<uint16_t> seen[3];
    int kinds = 0, want = 3;
    const char* param = "";
    for (int i = 0; i < 3; ++i) {
        Rig r;
        r.engine(p.engine, p.key, p.face);
        const uint8_t at = pages[enginePageOf(r.ui->page())].knob[knob];
        if (at == engines::kNoParam || (p.engine == core::unit::Prism && at == px::O2_BANK)) return 0;   // (a bank's wave is on the card)
        int lo = defs[at].lo;
        const int hi = defs[at].hi;
        param = defs[at].name;
        if (hi - lo < 2) want = 2;
        Sound& s = r.sound(3);
        for (const Set& c : p.set) s.params[c.param] = (int16_t)c.value;
        for (const Alone& a : kAlone) if (a.engine == p.engine && a.param == at) {
            for (const Set& c : a.set) s.params[c.param] = (int16_t)c.value;
            if (a.from >= 0) lo = a.from;
        }
        s.params[at] = (int16_t)(i == 0 ? lo : i == 1 ? lo + (hi - lo + 2) / 3 : hi);
        scene(r, seen[i]);
        seen[i].resize((size_t)(kWords - kFrom) * gfx::kWidth);
        bool fresh = true;
        for (int j = 0; j < i; ++j) fresh = fresh && seen[i] != seen[j];
        kinds += fresh;
    }
    printf("%s %-14s %-10s %d pictures of %d\n", kinds >= want ? "    " : "FAIL", p.name, param, kinds, want);
    return kinds >= want ? 0 : 1;
}

}  // namespace

int main() {
    int fails = 0;
    for (const Page& p : kBehind)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += behind(p, k);
    for (const Case& c : kCases) fails += alive(c);
    for (const Case& c : kCases)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walk(c, k);
    for (const int page : {(int)PG_SMP, (int)PG_SFLT})
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkSampler(page, k);
    printf(fails ? "scenes: %d knob(s) the picture doesn't show\n" : "scenes: every knob shows\n", fails);
    return fails ? 1 : 0;
}
