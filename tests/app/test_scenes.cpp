// The engines' scenes (gfx/scenes): a knob on a page that has one always shows in it. Each knob of the page is walked from one end of its travel to
// the other a click at a time with the machine stopped, and the pixels of the scene (between the knob capsules and the lane pill) are compared
// before and after each click. A click that moves the value and leaves the picture as it was is counted; none may come at either end, and at
// most kStillPercent of a knob's clicks anywhere. A knob that has nothing to do in the patch as it stands (TIME with no BEND) is given its cause first.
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

std::vector<uint16_t> scene(Rig& r) {
    static uint8_t arena[192 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    gfx::Canvas cv(arena, sizeof arena);
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    std::vector<uint16_t> px;
    for (int y = kFrom; y < kTo; y += 20) {
        cv.raster(strip, y, 20);
        px.insert(px.end(), strip, strip + gfx::kWidth * 20);
    }
    return px;
}

// Turns `knob` from its low end to its high end, a click at a time. `v` is where its value lives.
int climb(Rig& r, const char* name, const char* param, int knob, int16_t& v, int lo, int hi, bool list) {
    v = (int16_t)lo;
    std::vector<uint16_t> was = scene(r);
    int clicks = 0, still = 0, firstStill = 0, lastStill = 0;
    while (v < hi && clicks < kMostClicks) {
        const int before = v;
        r.sv.now += 1000;   // a slow hand: one click, one step
        r.ui->turn(knob, 1);
        r.sv.now += 1500;   // past any toast
        r.ui->tick();
        if (v == before) break;
        ++clicks;
        std::vector<uint16_t> now = scene(r);
        lastStill = now == was;
        if (lastStill) { ++still; if (clicks == 1) firstStill = 1; }
        was.swap(now);
    }
    const bool whole = v == hi || list, ok = whole && clicks > 0 && !firstStill && !lastStill && still * 100 <= clicks * kStillPercent;
    printf("%s %-14s %-10s %3d clicks, %3d leave the scene as it was%s%s%s\n", ok ? "    " : "FAIL", name, param, clicks, still,
           firstStill ? ", the first one" : "", lastStill ? ", the last one" : "", whole ? "" : ", never reached the end");
    return ok ? 0 : 1;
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

}  // namespace

int main() {
    int fails = 0;
    for (const Case& c : kCases)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walk(c, k);
    for (const int page : {(int)PG_SMP, (int)PG_SFLT})
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkSampler(page, k);
    printf(fails ? "scenes: %d knob(s) the picture doesn't show\n" : "scenes: every knob shows\n", fails);
    return fails ? 1 : 0;
}
