// A board session that runs by itself (board/Session.h): which run a start goes on with, and the view tour, walked on the host panel.
#include "board/Session.h"
#include "board/SessionViews.h"

#include <string>
#include <vector>

#include "app/ScreenStates.h"
#include "worlds/Registry.h"

static int bad = 0, checks = 0;
static void check(bool good, const std::string& what) {
    ++checks;
    if (!good) { ++bad; printf("FAILED: %s\n", what.c_str()); }
}

static void plans() {
    using namespace board;
    const SessionRun runs[] = {{"hand", 520, 0, SessionScene::Kept, 1, LoadByHand, 9}, {"drill", 520, 0, SessionScene::Kept, 1, LoadCrashDrill, 9}, {"last", 520, 0, SessionScene::Demo, 1, LoadNone, 9}};
    const auto is = [&](const char* text, bool drilling, int index, int skipped, bool again) {
        const RunPlan p = planRun(text, runs, 3, drilling);
        check(p.index == index && p.skipped == skipped && p.again == again, std::string(text) + (drilling ? " (drilling)" : ""));
    };
    is("K8", false, 0, -1, false);
    is("K8 next=0\r\n", false, 0, -1, false);                  // a person's run after a power cut: the same one
    is("K8 next=1\r\n", false, 1, -1, false);
    is("K8 next=2 running=1\r\n", true, 1, -1, true);          // the drill's own restart
    is("K8 next=2 running=1\r\n", false, 2, 1, false);         // a power cycle, or a crash after the last drilled one
    is("K8 next=3 running=2\r\n", true, 3, 2, false);          // another run that hung is skipped whatever the drill left
    is("K8 next=3 running=2\r\n", false, 3, 2, false);
    is("K8 done\r\n", false, 3, -1, false);
}

struct Part { std::string name; bool turning; Place place; std::string face, knobs; uint32_t ms; };
static std::vector<Part> walk(Rig& r, board::ViewTour::Kind kind) {
    r.ui->startedOn({kDemoRow, 0});
    r.sv.now += 5000;
    r.ui->tick();
    r.play(8);
    board::ViewTour t(kind);
    std::vector<Part> parts;
    uint32_t from = r.sv.now;
    for (int i = 0; i < 100000 && !t.done(); ++i) {
        r.play(8);
        if (!t.step(*r.ui, r.sv.now)) continue;
        Cell c[8];   // count-ok: the panel's knobs
        r.ui->settle();
        r.ui->cells(c);
        parts.push_back({t.name(), t.turning(), r.ui->place(), faceOf(r.ui->place(), r.pj->sounds[r.ui->part()].engine, r.ui->face()).name, std::string(c[0].label.c_str()) + "," + c[2].label.c_str() + "," + c[5].label.c_str() + "," + c[7].label.c_str(), r.sv.now - from});
        from = r.sv.now;
    }
    check(t.done() && (int)parts.size() == 2 * board::ViewTour::count(kind), "the tour ends, two parts a view");
    return parts;
}

int main() {
    plans();
    {
        Rig r;
        board::makeViewsScene(*r.pj);
        const Place want[] = {Place::Home, Place::Body, Place::Excite, Place::Body, Place::Fx, Place::World};
        const std::vector<Part> parts = walk(r, board::ViewTour::Views);
        const char* const knobs[] = {"TEMPO,ENERGY,LEVEL,FILTER", "CUTOFF,", "SRC A,", "TUNE,", "SOURCE,DUCK DEPTH", "WORLD,"};   // the page each view is there for
        for (size_t i = 0; i < parts.size(); ++i) {
            printf("%-14s %-7s %s %u ms, knobs 1, 3, 6, 8: %s\n", parts[i].name.c_str(), parts[i].turning ? "turning" : "still", parts[i].face.c_str(), (unsigned)parts[i].ms, parts[i].knobs.c_str());
            check(parts[i].place == want[i / 2], parts[i].name + " opens its page");
            check(parts[i].knobs.rfind(knobs[i / 2], 0) == 0, parts[i].name + " shows its knobs: " + parts[i].knobs);
        }
        check(r.pj->sounds[5].engine == core::unit::String && r.pj->sounds[6].engine == core::unit::Prism && r.pj->sounds[0].engine == core::unit::Drum, "the engines its names promise");
    }
    {
        Rig r;
        board::makeWorldsScene(*r.pj);
        r.ui->startedOn({kDemoRow, 0});
        r.play(8);
        board::ViewTour t(board::ViewTour::Worlds);
        int seen = 0;
        for (int i = 0; i < 100000 && !t.done(); ++i) {
            r.play(8);
            if (!t.step(*r.ui, r.sv.now) || !t.turning()) continue;
            const LaneHead& l = r.pj->grounds[0].lanes[9];
            check(r.ui->place() == Place::World, std::string(t.name()) + " is on WORLD");
            check(r.pj->grounds[0].worlds[0].type == worlds::atPlace(++seen)->id && l.source == SRC_WORLD && l.world == 0, std::string(t.name()) + " is the one playing");
        }
        check(seen == worlds::places(), "every world");
    }
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
