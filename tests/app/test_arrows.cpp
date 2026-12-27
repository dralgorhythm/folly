// The four arrows are safe everywhere. On every page of every key, stopped and playing: ◁ ▷ + − pressed alone never change the song and never leave the page's
// key, + and − are the lane above and below (DECK walks its own list with them), and a key opens again on the page it was left on.
//   ctest --test-dir tests/build -R '^arrows$'
#include <stdio.h>

#include <string>

#include "app/ProjectMark.h"
#include "ScreenStates.h"

using namespace app;

namespace {
int fails = 0, pages = 0;
void ok(bool b, const std::string& what) { if (!b) { printf("FAIL %s\n", what.c_str()); ++fails; } }

struct Hands : Rig {
    void rest() { for (int i = 0; i < 30; ++i) { sv.now += 20; ui->tick(); } }
    void press(Key k) { key(k); rest(); }
};

void page(const ViewRow& row, int face, bool playing) {
    static constexpr struct { Key key; const char* name; int lane; } kArrows[] = {{Key::Right, "right", 0}, {Key::Left, "left", 0}, {Key::Down, "-", 1}, {Key::Up, "+", -1}};
    for (const auto& a : kArrows) {
        Hands r;
        makeDemo(*r.pj);
        r.press(Key::Lane);
        r.ui->layerDown(3); r.ui->layerUp(3);
        r.rest();
        if (playing) r.play(40);
        if (!r.openFace(row, face)) return;
        r.rest();
        const std::string who = std::string(row.name) + " page " + std::to_string(face + 1) + (playing ? ", playing: " : ": ") + a.name;
        const Place at = r.ui->place();
        const uint32_t song = projectMark(r.ui->clean());
        const int sel = r.ui->sel();
        for (int i = 1; i <= 4; ++i) {   // and leaned on
            r.press(a.key);
            ok(r.ui->place() == at, who + " leaves the page's key, press " + std::to_string(i));
            if (row.place != Place::Deck) ok(r.ui->sel() == ((sel + a.lane * i) % cap::kLanes + cap::kLanes) % cap::kLanes, who + ": lane " + std::to_string(r.ui->sel() + 1) + ", press " + std::to_string(i));
        }
        ok(projectMark(r.ui->clean()) == song, who + " changes the song");
        ++pages;
    }
    if (row.place == Place::Home) return;
    Hands r;   // left, and opened again by the same keys
    makeDemo(*r.pj);
    r.key(row.key);
    const int faces = r.ui->faces();
    r.press(Key::Lane);
    r.openFace(row, face);
    const bool whole = face >= faces;
    const bool visit = row.place == Place::Info && !whole;   // (the evening and FINDS are visits: I opens on HARMONY)
    const int was = visit ? 0 : r.ui->face();
    const Place at = r.ui->place();
    r.press(Key::Lane);
    if (whole) r.shiftKey(wholeKey(row)); else r.key(row.key);
    ok(r.ui->face() == was && r.ui->place() == at, std::string(row.name) + " page " + std::to_string(face + 1) + " opens again where it was left, not on " + std::to_string(r.ui->face() + 1));
}

// From a lane with three pages past one with fewer and back, by + and - and by the key: the page is still there
void acrossEngines() {
    for (const Place place : {Place::Excite, Place::Body}) for (const bool byKey : {false, true}) {
        Hands r;
        makeDemo(*r.pj);
        const auto pages = [&](int lane) { return facesOf(place, r.pj->sounds[lane].engine); };
        int many = -1;
        for (int l = 0; l + 1 < cap::kLanes; ++l) if (many < 0 && pages(l) > pages(l + 1)) many = l;
        ok(many >= 0, "(a lane with more pages than the next)");
        r.ui->layerDown(many); r.ui->layerUp(many);
        const Key k = viewOf(place).key;
        r.press(k);
        const int last = pages(many) - 1;
        for (int i = 0; i < last; ++i) r.press(Key::Right);
        r.press(Key::Down);
        if (byKey) { r.press(Key::Lane); r.press(k); }
        ok(r.ui->place() == place && r.ui->face() < pages(many + 1), "the next lane shows a page it has");
        if (byKey) r.press(Key::Lane);
        r.press(Key::Up);
        if (byKey) r.press(k);
        ok(r.ui->face() == last, std::string(viewOf(place).name) + (byKey ? ", by its key" : "") + ": back on the lane, page " + std::to_string(r.ui->face() + 1) + " of " + std::to_string(last + 1));
    }
}
}  // namespace

int main() {
    acrossEngines();
    for (int v = 0; v < kViewCount; ++v)
        for (int face = 0; face < 8; ++face)
            for (const bool playing : {false, true}) if (kViews[v].place != Place::Rec) page(kViews[v], face, playing);
    ok(pages > 150, "every page was walked: " + std::to_string(pages));
    printf(fails ? "arrows: %d failure(s) in %d walks\n" : "arrows: %d ok, %d walks\n", fails, pages);
    return fails ? 1 : 0;
}
