// Every knob a player can reach, written out (control clarity audit, 2026-12-21). Walks every built page x face (and FX's SLOTS rows) on a synth
// lane, a sampler lane and a lane of every engine row, reads the eight cells the screen draws, and:
//   - generates docs/CONTROLS.md: each face's knobs by their on-screen label, top row then bottom row (the reference sheets cite: a knob is
//     named by its label, never by a number);
//   - holds a ratchet (tests/app/golden/controls_blank.txt): a knob with no label, or a greyed knob that says nothing when turned
//     (Cell::why), may only be one already listed there. Fixing one shrinks the list; adding one needs DBOY_CONTROLS_ADD=1 and a
//     reason in the pull request.
//   tests/build/controls_test                           check, diff docs/CONTROLS.md
//   DBOY_UPDATE_GOLDEN=1 tests/build/controls_test      rewrite docs/CONTROLS.md, drop fixed entries from the list (never adds)
//   DBOY_UPDATE_GOLDEN=1 DBOY_CONTROLS_ADD=1 ...         also accept new entries
#include <stdio.h>
#include <stdlib.h>

#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ScreenStates.h"
#include "engines/Registry.h"
#include "app/Toasts.h"

static bool env(const char* n) { const char* v = getenv(n); return v && *v && *v != '0'; }


struct Kind { UnitId id; std::string name; int lane; };
static std::vector<Kind> kinds() {
    std::vector<Kind> k = {{core::unit::Prism, "PRISM", 0}, {core::unit::Sampler, "SAMPLER", 7}};   // (a new lane's synth first: its pages are "any")
    for (int i = 0; i < engines::count(); ++i) if (engines::at(i)->id != core::unit::Prism) k.push_back({engines::at(i)->id, engines::at(i)->name, 2});
    return k;
}

static bool soundPlace(Place p) { return p == Place::Excite || p == Place::Body || p == Place::Colour; }

struct Screen { std::string place, face, engine; Cell c[8]; };

static std::string label(const Cell& c) {
    std::string l = c.label.c_str();
    while (!l.empty() && l.back() == ' ') l.pop_back();
    return l == "-" ? "" : l;
}

int main() {
    shippedPresets();
    std::vector<Screen> screens;
    std::set<std::string> seen;   // a sound page is one screen per engine; another page is one screen unless its knobs differ by lane (HOME's
                                  // B1, STEP's faces on a sampler lane): then each kind of lane whose knobs differ gets its own row
    for (const Kind& k : kinds())
        for (int v = 0; v < kViewCount; ++v) {
            const ViewRow& row = kViews[v];
            if (!row.built || row.place == Place::Rec) continue;   // (REC's knobs depend on a take; its golden screens cover it)
            Rig r;
            if (r.sound(k.lane).engine != k.id) makeSound(r.sound(k.lane), k.id, engines::paramsOf);
            r.ui->keyDown(Key::Shift); r.ui->layerDown(k.lane); r.ui->layerUp(k.lane); r.ui->keyUp(Key::Shift);
            if (row.place != Place::Home) r.key(row.key);
            const bool fx = row.place == Place::Fx;   // FX: an empty place, then each effect a lane can hold in it
            const bool layered = row.place == Place::Mix;   // MIX's first face has a second layer, while the knob key is held: walked last
            const int faces = fx ? 1 + fx::lane::count() : r.ui->faces() + layered;
            for (int f = 0; f < faces; ++f) {
                if (f && !fx) r.key(Key::Right);
                if (fx && f) { r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.key(Key::Spare); }   // EFFECT goes on by one, and the knob key: done
                const bool held = layered && f == faces - 1;   // (one arrow past the last page is the first)
                if (held) r.ui->keyDown(Key::Spare);
                r.ui->settle();
                Screen s;
                s.place = row.name;
                s.face = held ? std::string("KNOBS HELD") : !fx ? std::string(faceOf(row.place, k.id, f).name) : f == 0 ? std::string("EMPTY") : std::string(fx::lane::at(f - 1)->name);
                r.ui->cells(s.c);
                if (fx && f) r.key(Key::Spare);   // (choosing again)
                std::string sig;
                for (const Cell& c : s.c) {   // (a lane's own number, MIX's "LEVEL 8", is not a different knob)
                    std::string l = label(c);
                    const size_t sp = l.find_last_of(' ');
                    if (sp != std::string::npos && l.find_first_not_of("0123456789", sp + 1) == std::string::npos) l.erase(sp);
                    sig += l + (c.dis ? "*" : "") + (c.dis && c.why == app::Toast::None ? "!" : "") + "|";
                }
                if (soundPlace(row.place)) s.engine = k.name;
                else if (!seen.insert(s.place + "/" + s.face + "#" + sig).second) continue;     // the same knobs as a lane already walked
                else if (!seen.insert(s.place + "/" + s.face).second || k.id != core::unit::Prism) s.engine = k.name;   // "any": the synth lane's, unless the knobs differ
                if (soundPlace(row.place) && !seen.insert(s.place + "/" + s.face + "/" + s.engine).second) continue;
                screens.push_back(s);
            }
        }

    // the doc
    std::ostringstream o;
    o << "# Controls\n\n"
         "Generated by `tests/build/controls_test` from what the screen draws (DBOY_UPDATE_GOLDEN=1 rewrites it; CI diffs it). Do not edit by hand.\n"
         "Every knob on every built page, by its on-screen label. Instructions name a knob by this label (\"turn LEVEL\"), never by a number.\n"
         "Knobs sit in two rows of four, above and below the screen. `—` is a knob that does nothing there; *italic* is greyed (it says why when turned,\n"
         "or is listed in `tests/app/golden/controls_blank.txt`).\n\n"
         "| Page | Face | Lane | Top row | Bottom row |\n|---|---|---|---|---|\n";
    std::set<std::string> blanks;
    int nBlank = 0;
    for (const Screen& s : screens) {
        std::string rows[2];
        for (int i = 0; i < 8; ++i) {
            const Cell& c = s.c[i];
            const std::string l = label(c), at = s.place + "/" + s.face + (s.engine.empty() ? "" : "/" + s.engine) + (i < 4 ? " T" : " B") + std::to_string(i % 4 + 1);
            std::string shown = l.empty() ? "—" : c.dis ? "*" + l + "*" : l;
            if (!c.tag.n || c.lock) {} else if (std::string(c.tag.c_str()) == "SHIFT") shown += " (SHIFT: more)";
            rows[i / 4] += (i % 4 ? " · " : "") + shown;
            if (l.empty()) { blanks.insert("blank " + at); ++nBlank; }
            else if (c.dis && c.why == app::Toast::None) blanks.insert("silent " + at);
        }
        o << "| " << s.place << " | " << s.face << " | " << (s.engine.empty() ? "any" : s.engine) << " | " << rows[0] << " | " << rows[1] << " |\n";
    }
    o << "\nPages not built yet:";   // no totals in the file: two PRs that change different rows would clash on them (the run prints them)
    int unbuilt = 0;   // (held keys not built yet are in docs/KEYMAP.md)
    for (int v = 0; v < kViewCount; ++v) if (!kViews[v].built) { o << " " << kViews[v].name; ++unbuilt; }
    o << " (" << unbuilt << ").\n";
    const std::string doc = o.str();

    // the ratchet
    const std::string listPath = DBOY_CONTROLS_LIST;
    std::set<std::string> allowed;
    { std::ifstream in(listPath); std::string line; while (std::getline(in, line)) if (!line.empty() && line[0] != '#') allowed.insert(line); }
    int fails = 0;
    std::vector<std::string> added, fixed;
    for (const auto& b : blanks) if (!allowed.count(b)) added.push_back(b);
    for (const auto& a : allowed) if (!blanks.count(a)) fixed.push_back(a);
    const bool update = env("DBOY_UPDATE_GOLDEN"), add = env("DBOY_CONTROLS_ADD");
    if (update) {
        std::ofstream(DBOY_CONTROLS_DOC) << doc;
        std::ofstream out(listPath);
        out << "# Knobs that do nothing (blank) or are greyed without saying why (silent). Generated by controls_test; may only shrink.\n"
               "# Fix one, then DBOY_UPDATE_GOLDEN=1 tests/build/controls_test. A new entry needs DBOY_CONTROLS_ADD=1 and a reason in the pull request.\n";
        for (const auto& b : blanks) if (allowed.count(b) || add) out << b << "\n";
        printf("wrote %s and %s (%zu fixed entries dropped)\n", DBOY_CONTROLS_DOC, listPath.c_str(), fixed.size());
        if (!add) for (const auto& a : added) { printf("FAIL new %s: label it, give it a why (app/Toasts.h), or DBOY_CONTROLS_ADD=1 with a reason in the pull request\n", a.c_str()); ++fails; }
    } else {
        for (const auto& a : added) { printf("FAIL new %s: label it, give it a why (app/Toasts.h), or DBOY_CONTROLS_ADD=1 with a reason in the pull request\n", a.c_str()); ++fails; }
        for (const auto& f : fixed) { printf("FAIL fixed %s: drop it from the list (DBOY_UPDATE_GOLDEN=1 tests/build/controls_test)\n", f.c_str()); ++fails; }
        std::ifstream in(DBOY_CONTROLS_DOC);
        std::stringstream have;
        have << in.rdbuf();
        if (have.str() != doc) { printf("FAIL docs/CONTROLS.md is not the controls as built (DBOY_UPDATE_GOLDEN=1 tests/build/controls_test rewrites it)\n"); ++fails; }
    }
    printf("controls: %zu screens, %d blank knobs, %zu listed, %d unbuilt keys, %d failed\n", screens.size(), nBlank, blanks.size(), unbuilt, fails);
    return fails ? 1 : 0;
}
