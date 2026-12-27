// How far each knob goes: every knob of every page and face, turned from one end to the other by slow clicks, by quick ones, and with the shift key
// held. The rule (app/KeyFeel.h) holds on all of them. `knob_feel_test report` writes the table, one row a knob, tab between: page, face, lane, knob, name, clicks from end to end slow, quick
// (30 clicks a second) and shift-held slow; 0: it does not turn, 999: no end found. Then which held keys take it: T, TEMP brings it
// home; M, a mover can move it (MOD held); I, a controller can (I held).
#include <stdio.h>

#include <set>

#include "ScreenStates.h"
#include "engines/Registry.h"

namespace {
struct Kind { UnitId id; std::string name; int lane; };
std::vector<Kind> kinds() {
    std::vector<Kind> k = {{core::unit::Prism, "PRISM", 0}, {core::unit::Sampler, "SAMPLER", 7}};
    for (int i = 0; i < engines::count(); ++i) if (engines::at(i)->id != core::unit::Prism) k.push_back({engines::at(i)->id, engines::at(i)->name, 2});
    return k;
}

constexpr int kMost = 999, kShort = 20, kATurn = 26, kHeld = 28;   // clicks: no end; a list this short goes one a click; a quick turn, and one with the first slow clicks of it

struct Page { const ViewRow* row; Kind kind; int face; bool gold, whole = false; };   // gold: the knob key held on MIX. whole: everything's half, its faces counted on from the key's own

// The page as a player reaches it, on a fresh song
void open(Rig& r, const Page& p) {
    makeDemo(*r.pj);
    if (r.sound(p.kind.lane).engine != p.kind.id) makeSound(r.sound(p.kind.lane), p.kind.id, engines::paramsOf);
    r.ui->keyDown(Key::Shift); r.ui->layerDown(p.kind.lane); r.ui->layerUp(p.kind.lane); r.ui->keyUp(Key::Shift);
    if (p.whole) r.openFace(*p.row, p.face);
    else if (p.row->place != Place::Home) r.openRow(*p.row);
    if (p.whole) {}
    else if (p.row->place == Place::Fx && p.face) {
        for (int i = 0; i < p.face; ++i) { r.sv.now += 300; r.ui->turn(0, 1); }
        r.sv.now += 1000; r.ui->tick(); r.key(Key::Ok);
    } else for (int f = 0; f < p.face; ++f) r.nextFace();
    if (p.gold) r.ui->keyDown(Key::Spare);
    r.sv.now += 1000; r.ui->tick();
}
std::string look(Rig& r, int k) {
    Cell c[8]; r.ui->settle(); r.ui->cells(c);
    char b[64]; snprintf(b, sizeof b, "|%.5f|%.5f", (double)c[k].bar, (double)r.ui->knobPlace(k));
    return std::string(c[k].value.c_str()) + b;
}
// clicks until it stands still
int travel(const Page& p, int k, int apart, bool shift, std::string* name) {
    Rig r; open(r, p);
    Cell c[8]; r.ui->cells(c);
    *name = c[k].label.c_str();
    if (c[k].dis || c[k].ro || name->empty() || *name == "-") return 0;
    const auto to = [&](int way, int ms) {
        int moved = 0, still = 0;
        std::string was = look(r, k);
        for (int i = 1; i <= kMost && still < 12; ++i) {
            r.sv.now += ms; r.ui->tick();
            r.ui->handTurn(k, way);
            const std::string now = look(r, k);
            if (now != was) { moved = i; still = 0; was = now; } else ++still;
        }
        return moved;
    };
    to(-1, 300);
    if (shift) r.ui->keyDown(Key::Spare);
    r.sv.now += 1000; r.ui->tick();
    return to(1, apart);
}
std::string holds(const Page& p, int k) {
    std::string out;
    for (const int way : {1, -1}) {   // (it may stand at an end)
        Rig r; open(r, p);
        const std::string was = look(r, k);
        r.ui->keyDown(Key::StepK); r.sv.now += 100; r.ui->turn(k, 3 * way);
        const bool moved = look(r, k) != was;
        r.ui->keyUp(Key::StepK); r.sv.now += 3000; r.ui->tick();
        if (moved) { if (look(r, k) == was) out += 'T'; break; }
    }
    { Rig r; open(r, p);
      r.ui->keyDown(Key::Amp); r.sv.now += 100;
      std::vector<app::Mover> b; for (int i = 0; i < kSounds; ++i) for (const auto& m : r.sound(i).movers) b.push_back(m);
      r.ui->turn(k, 1);
      size_t n = 0; bool same = true; for (int i = 0; i < kSounds; ++i) for (const auto& m : r.sound(i).movers) same = same && m.depth == b[n++].depth;
      if (!same) out += 'M'; }
    { Rig r; open(r, p);
      r.ui->keyDown(Key::Info); r.sv.now += 100; r.ui->turn(k, 1);
      if (const char* t = r.ui->toast(); !t || !strstr(t, "NO CONTROLLER")) out += 'I'; }
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    shippedPresets();
    const bool report = argc > 1;
    int fails = 0, knobs = 0;
    std::set<std::string> seen;
    for (const Kind& kind : kinds())
        for (int v = 0; v < kViewCount; ++v) {
            const ViewRow& row = kViews[v];
            if (!row.built || row.place == Place::Rec) continue;
            const bool sound = row.place == Place::Excite || row.place == Place::Body || row.place == Place::Colour;
            if (!sound && kind.id != core::unit::Prism && kind.id != core::unit::Sampler) continue;
            int faces, own; { Rig r; open(r, {&row, kind, 0, false}); own = r.ui->faces(); faces = row.place == Place::Fx ? 1 + fx::lane::count() : own + (row.place == Place::Mix); }
            for (int f = 0; f < faces + wholeFacesOf(row.place); ++f) {
                const bool gold = row.place == Place::Mix && f == faces - 1, whole = f >= faces;
                const Page p{&row, kind, gold ? 0 : whole ? f - faces + own : f, gold, whole};
                const std::string face = whole ? std::string("WHOLE ") + wholeFaceOf(row.place, f - faces).name : gold ? "GOLD" : row.place == Place::Fx ? (f ? fx::lane::at(f - 1)->name : "EMPTY") : faceOf(row.place, kind.id, f).name;
                // the knob key held goes to other knobs here (which effect, which World, the gold ones, another folder or shelf): not to bigger steps
                const bool above = row.place == Place::World || row.place == Place::Fx || row.place == Place::Mix || row.place == Place::Home || row.place == Place::Deck || row.place == Place::Finds || row.place == Place::Song || row.place == Place::Wires || (row.place == Place::Movers && f == 0) || (row.place == Place::Info && f == 0) || whole
                    || (sound && behindOf(row.place, kind.id, faceOf(row.place, kind.id, f).page) >= 0);   // (the knob behind each of them; HARMONY: the key and the whole Ground; CABLES: more of the sockets' settings)
                for (int k = 0; k < 8; ++k) {
                    std::string name;
                    const int slow = travel(p, k, 300, false, &name);
                    if ((!sound || whole) && !seen.insert(face + name + row.name).second) continue;
                    if (!slow) continue;
                    const int quick = travel(p, k, 33, false, &name), held = above ? 0 : travel(p, k, 300, true, &name);
                    ++knobs;
                    if (report) { printf("%s\t%s\t%s\t%d\t%s\t%d\t%d\t%d\t%s\n", row.name, face.c_str(), kind.name.c_str(), k + 1, name.c_str(), slow, quick, held, holds(p, k).c_str()); continue; }
                    const auto bad = [&](const char* what) { ++fails; printf("FAIL %s, %s, %s lane, %s: %s (%d clicks slow, %d quick, %d with the knob key held)\n", row.name, face.c_str(), kind.name.c_str(), name.c_str(), what, slow, quick, held); };
                    const bool round = slow >= kMost;   // it goes round: no end, so a quick turn is told by how far it got
                    const bool other = name == "KICK" || name == "STEP SAMPLE" || name == "ROW" || (row.place == Place::Excite && k < (kind.id == core::unit::Sampler ? 2 : 1));   // (the knob key goes to the next folder, the next shelf; on EXCITE to TYPE, and the folder beside it)
                    if (slow <= kShort && quick != slow) bad("a short list goes one a click");
                    if (slow > kShort && !round && quick > kATurn) bad("a quick turn does not cross it");
                    if (above || round || other) continue;
                    if (slow <= kShort && held != slow) bad("a short list goes one a click with the knob key held too");
                    if (slow > kShort && held > kHeld) bad("the knob key held does not cross it in a turn");
                }
            }
        }
    if (!report) printf("knob feel: %d knobs, %d failed\n", knobs, fails);
    return fails != 0;
}
