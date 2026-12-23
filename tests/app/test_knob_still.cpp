// CLEAR, INFO (a controller's knob) and MOD (a mover's) held, and every knob on every page turned, at both its ends and between (issue 1547): a knob the
// key can do nothing for is where it was, INFO moves none at all, UNDO has nothing new, what could be redone still can, and a take keeps nothing of it.
// Run: ctest --test-dir tests/build -R knob_still
#include <memory>
#include <string>

#include "ScreenStates.h"

static int checks = 0, fails = 0;
static void ok(bool is, const std::string& what) { ++checks; if (!is && ++fails <= 40) printf("FAIL %s\n", what.c_str()); }

namespace {
void rest(Rig& r) { for (int i = 0; i < 40; ++i) { r.sv.now += 20; r.ui->tick(); } }
void tap(Rig& r, Key k) { r.ui->keyDown(k); r.ui->keyUp(k); r.sv.now += 700; r.ui->tick(); }

struct Page { int lane, place, face; bool up, lock; };
bool open(Rig& r, const Page& p) {
    dealDemo(*r.pj);
    r.sv.readsWork = false;
    r.ui->startedOn({(int16_t)0, false});
    r.ui->keyDown(Key::Shift); r.ui->layerDown(p.lane); r.ui->layerUp(p.lane); r.ui->keyUp(Key::Shift);
    if (p.lock) {   // a step held on STEP: its lock is open on the pages after it
        r.pj->grounds[0].lanes[p.lane].source = SRC_STEPS;
        r.key(Key::Sub);
        r.ui->layerDown(0); r.sv.now += 700; r.ui->tick(); r.ui->layerUp(0);
        if (!r.ui->lockOpen()) return false;   // (a lane whose keys are notes)
    }
    const ViewRow& row = viewOf((Place)p.place);
    if (!row.built) return false;
    if ((Place)p.place != Place::Home) r.key(row.key);
    if (p.face >= r.ui->faces()) return false;
    for (int i = 0; i < p.face; ++i) r.key(Key::Right);
    if (p.up) tap(r, Key::Spare);   // the choice over the knobs
    return true;
}
std::unique_ptr<Project> song(const Rig& r) {   // but for what the device works out by itself
    std::unique_ptr<Project> p(new Project(*r.pj));
    p->idle = p->ampHeld = 0;
    memset(p->loops, 0, sizeof(p->loops));
    return p;
}

int refused = 0, taken = 0;
void everyKnob(const Page& p) {
    static constexpr struct { Key key; const char *name, *no; } kHeld[] = {{Key::Clear, "CLEAR", "HAS NO START"}, {Key::Info, "INFO", "NO CONTROLLER FOR"}, {Key::Amp, "MOD", "NO MOD ON"}};
    for (int e = 0; e < 8; ++e)   // count-ok: the eight knobs
        for (int end : {0, -300, 300}) {
            auto r = std::make_unique<Rig>();
            if (!open(*r, p)) return;
            if (end) { r->ui->turn(e, end); rest(*r); if (r->ui->place() != (Place)p.place) continue; }
            Cell c[8];   // count-ok: the eight knobs
            r->ui->settle();
            r->ui->cells(c);
            if (c[e].dis || c[e].ro) continue;
            // something to redo
            r->pj->grounds[0].lanes[0].root ^= 1; r->ui->undoing().begin(r->sv.now); r->ui->undoing().name("X"); rest(*r);
            for (const auto& h : kHeld)
                for (int way : {1, -1}) {
                    r->sv.now += 2000;
                    rest(*r);
                    const auto was = song(*r);
                    const int undos = r->ui->undoing().undos(), redos = r->ui->undoing().redos();
                    r->ui->keyDown(h.key);
                    r->sv.now += 400;
                    r->ui->tick();
                    r->ui->turn(e, way);
                    const std::string said = r->ui->toast() ? r->ui->toast() : "";
                    const bool no = said.find(h.no) != std::string::npos;
                    rest(*r);
                    const auto now = song(*r);
                    const bool still = !memcmp(was.get(), now.get(), sizeof(Project)) && r->ui->undoing().undos() == undos && r->ui->undoing().redos() == redos;
                    r->ui->keyUp(h.key);
                    const std::string at = std::string(viewOf((Place)p.place).name) + " " + std::to_string(p.face + 1) + (p.up ? ", choosing" : "") + (p.lock ? ", a step's lock" : "") + ", lane " + std::to_string(p.lane + 1);
                    ++(no ? refused : taken);
                    ok(still || (!no && h.key != Key::Info), at + ": " + h.name + " held, " + c[e].label.c_str() + " at " + c[e].value.c_str() + " moves: " + said);
                    if (!still || r->ui->place() != (Place)p.place) {   // back to the page as it was
                        r = std::make_unique<Rig>();
                        open(*r, p);
                        if (end) { r->ui->turn(e, end); rest(*r); }
                    }
                }
        }
}

// A take over the song: a turn is kept in it, the same knob asked for a controller is not.
int kept(bool info) {
    Rig r;
    dealDemo(*r.pj);
    r.key(Key::Glob);
    if (r.ui->mode() != Mode::Song || r.ui->face() == 0) r.key(Key::Right);
    r.ui->keyDown(Key::Rec); r.key(Key::Play); r.ui->keyUp(Key::Rec);
    r.play(20);
    ok(r.tp.draft.on, "a song is being made");
    r.key(Key::Lane);
    if (info) r.ui->keyDown(Key::Info);
    for (int e = 0; e < 8; ++e) { r.ui->turn(e, 1); r.play(8); }   // count-ok: the eight knobs
    if (info) r.ui->keyUp(Key::Info);
    r.play(20);
    r.key(Key::Stop);
    rest(r);
    return r.pj->moves.n;
}
}  // namespace

int main() {
    int sampler = -1;
    { Rig r; dealDemo(*r.pj); for (int i = 0; i < kLanes && sampler < 0; ++i) if (r.ui->isSamplerPart(i)) sampler = i; }
    for (int lane : {0, sampler})
        for (int v = 0; v < (int)Place::Count; ++v)
            for (int f = 0; f < kFacesPerKey; ++f)
                for (int k = 0; k < 3; ++k) everyKnob({lane, v, f, k == 1, k == 2});   // count-ok: plain, choosing, a step's lock
    ok(refused > 500 && taken > 500, "both kinds of knob were met");
    ok(kept(false) > 0, "a turn is kept in a take");
    ok(kept(true) == 0, "a knob asked for a controller is not");
    printf("%d checks, %d turns refused, %d taken; %d failed\n", checks, refused, taken, fails);
    return fails != 0;
}
