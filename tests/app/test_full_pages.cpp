// Every page fits the board's display list (gfx::kFrameArenaBytes) on very full songs: when it does not, whatever is drawn last is
// missing, with no word (issue 1875). Every song the firmware ships, and Grounds of ten lanes of 64 steps that all play, with every lock the pool holds.
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "ScreenStates.h"

namespace {

using app::Place;

struct Song {
    const char* name;
    std::function<void(Rig&)> make;
};

// Ten lanes of 64 steps, each played by `how`, and the pool's 512 locks over them
void fill(Rig& r, const std::function<void(Ground&, int, int)>& step, const std::function<uint8_t(int)>& key) {
    Ground& g = r.pj->grounds[r.tp.pat];
    g.bars = cap::kGroundBars;
    for (int l = 0; l < kLanes; ++l) {
        g.lanes[l].len = cap::kMaxSteps;
        setSource(g.lanes[l], SRC_STEPS);
        r.sound(l).colour[engines::colour::FILTER] = -300;   // (its shadow is one more shape a hit)
        for (int i = 0; i < cap::kMaxSteps; ++i) step(g, l, i);
    }
    for (int k = 0; k < cap::kGroundLocks; ++k) setLock(g, stepPos(k % kLanes, k / kLanes), key(k), 1);
}
void hit(Ground& g, int l, int i) { StepCore& s = stepAt(g, l, i); setStepOn(s, true); s.vel = (uint8_t)(40 + i); }

const Song kFull[] = {
    {"a knob held on each step", [](Rig& r) { fill(r, hit, [](int) { return (uint8_t)2; }); }},
    {"a chord on each step", [](Rig& r) { fill(r, hit, [](int) { return lockKeyOfStep(LS_CHORD); }); }},
    {"a sample on each step", [](Rig& r) {
        for (int l = 0; l < kLanes; ++l) app::makeSound(r.sound(l), core::unit::Sampler, engines::paramsOf);
        fill(r, hit, [](int) { return Panel::kSampleKey; });
    }},
    {"every other hit of a rhythm taken out", [](Rig& r) {
        fill(r, [](Ground& g, int l, int i) { if (i & 1) hit(g, l, i); }, [](int) { return (uint8_t)2; });
        for (int l = 0; l < kLanes; ++l) { setSource(r.lane(l), SRC_EUCLID); r.lane(l).euK = cap::kMaxSteps; }
    }},
    {"lanes that follow one, with steps of their own", [](Rig& r) {
        fill(r, hit, [](int) { return (uint8_t)2; });
        for (int l = 1; l < kLanes; ++l) { setSource(r.lane(l), SRC_FOLLOW); r.lane(l).follow = 0; }
    }},
};

size_t largest = 0;
std::string at;
int over = 0, pictures = 0;

void draw(Rig& r, const std::string& name) {
    alignas(8) static uint8_t arena[256 * 1024];
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    const size_t used = cv.overflowed() ? sizeof(arena) : cv.used();
    ++pictures;
    if (used > largest) { largest = used; at = name; }
    if (used > gfx::kFrameArenaBytes) { if (++over <= 20) printf("FAIL %s: a list of %zu B, the board has %zu\n", name.c_str(), used, gfx::kFrameArenaBytes); }
}

// Every page of the song, each face, stopped and playing
void pages(const std::string& name, const std::function<void(Rig&)>& make) {
    for (int p = 0; p < (int)Place::Count; ++p)
        for (int face = 0; face < 12; ++face) {   // count-ok: more than any page has
            Rig r;
            make(r);
            if (!r.openFace(app::viewOf((Place)p), face)) break;
            r.sv.now += 1500;
            r.ui->tick();
            const std::string where = name + ", page " + std::to_string(p) + " face " + std::to_string(face);
            draw(r, where);
            r.play(6 * 375);   // (a bar and more: the lanes that play by themselves have their hits on HOME)
            if (r.ui->place() == (Place)p) draw(r, where + ", playing");
        }
}

}  // namespace

int main() {
    shippedPresets();
    for (int i = 0; i < kFactoryProjects; ++i) pages(factoryProjectName(i), [i](Rig& r) { makeFactoryProject(i, *r.pj); });
    printf("the shipped songs' largest display list: %zu B of the board's %zu (%s), %d pictures\n", largest, gfx::kFrameArenaBytes, at.c_str(), pictures);
    for (const Song& s : kFull) {
        largest = 0;
        pages(s.name, s.make);
        printf("  %zu B: %s\n", largest, at.c_str());
    }
    if (over) printf("full pages: %d pictures do not fit\n", over);
    return over ? 1 : 0;
}
