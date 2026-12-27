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
#include <algorithm>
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

// A place that differs from where the page's relatives have the same knob: a thing to look at, never a fault (it fails nothing, and nobody has to excuse it).
// Effects are compared with effects and sound pages with sound pages, by the knob's name; Worlds and all other pages with nothing.
static std::vector<std::string> unusualPlaces(const std::vector<Screen>& screens) {
    constexpr size_t kLeast = 5;      // count-ok: so many other pages have the knob,
    constexpr int kAgree = 80;        // count-ok: so many in a hundred of them in one place
    static const char* const kNth[] = {"first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth"};
    std::vector<std::string> out;
    for (const bool effects : {true, false}) {
        struct Page { std::string name, row; std::vector<std::string> knob; };
        std::vector<Page> pages;
        for (const Screen& s : screens) {
            const bool fx = (s.place == "FX" && s.face != "EMPTY") || s.face.rfind("EFFECT", 0) == 0, sound = s.place == "EXCITE" || s.place == "BODY" || s.place == "COLOUR";
            if (effects ? !fx : !sound) continue;
            Page p{s.place + " " + s.face + (s.engine.empty() || s.engine == "any" ? "" : " (" + s.engine + ")"), "", {}};
            for (const Cell& c : s.c) { p.knob.push_back(label(c)); p.row += p.knob.back() + "|"; }
            if (std::none_of(pages.begin(), pages.end(), [&](const Page& q) { return q.row == p.row; })) pages.push_back(p);   // (a page many lanes share counts once)
        }
        for (const Page& p : pages)
            for (size_t i = 0; i < p.knob.size(); ++i) {
                size_t others = 0, at[8] = {};   // count-ok: the eight knobs
                for (const Page& q : pages)
                    for (size_t k = 0; &q != &p && !p.knob[i].empty() && k < q.knob.size(); ++k) if (q.knob[k] == p.knob[i]) { ++others; ++at[k]; }
                const size_t usual = (size_t)(std::max_element(at, at + 8) - at);   // count-ok: the eight knobs
                if (others < kLeast || usual == i || at[usual] * 100 < others * kAgree) continue;
                out.push_back(p.name + ": " + p.knob[i] + " is " + kNth[i] + "; " + std::to_string(at[usual]) + " of " + std::to_string(others) + " other " + (effects ? "effects" : "sound pages") + " have it " + kNth[usual]);
            }
    }
    return out;
}

int main() {
    shippedPresets();
    std::vector<Screen> screens;
    std::set<std::string> seen;   // a sound page is one screen per engine; another page is one screen unless its knobs differ by lane (HOME's
                                  // B1, NOTES on a sampler lane): then each kind of lane whose knobs differ gets its own row
    for (const Kind& k : kinds())
        for (int v = 0; v < kViewCount; ++v) {
            const ViewRow& row = kViews[v];
            if (!row.built || row.place == Place::Rec) continue;   // (REC's knobs depend on a take; its golden screens cover it)
            Rig r;
            if (r.sound(k.lane).engine != k.id) makeSound(r.sound(k.lane), k.id, engines::paramsOf);
            r.ui->keyDown(Key::Shift); r.ui->layerDown(k.lane); r.ui->layerUp(k.lane); r.ui->keyUp(Key::Shift);
            if (row.place != Place::Home) r.key(row.key);
            const bool fx = row.place == Place::Fx;   // FX: an empty place, then each effect a lane can hold in it
            const int own = fx ? 1 + fx::lane::count() : r.ui->faces(), faces = own + wholeFacesOf(row.place);   // then everything's half: nine dots and the key
            for (int f = 0; f < faces; ++f) {
                const bool whole = f >= own;
                if (f == own) r.shiftKey(wholeKey(row));
                else if (f && (!fx || whole)) r.nextFace();
                if (fx && f && !whole) { r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.key(Key::Spare); }   // EFFECT goes on by one, and the knob key: done
                r.ui->settle();
                Screen s;
                s.place = whole && row.place != Place::Info ? "WHOLE MIX" : row.name;
                s.face = whole ? std::string(wholeFaceOf(row.place, f - own).name) : !fx ? std::string(faceOf(row.place, k.id, f).name) : f == 0 ? std::string("EMPTY") : std::string(fx::lane::at(f - 1)->name);
                r.ui->cells(s.c);
                if (fx && f && !whole) r.key(Key::Spare);   // (choosing again)
                std::string sig;
                for (const Cell& c : s.c) {   // (a lane's own number, MIX's "LEVEL 8", is not a different knob)
                    std::string l = label(c);
                    const size_t sp = l.find_last_of(' ');
                    if (sp != std::string::npos && l.find_first_not_of("0123456789", sp + 1) == std::string::npos) l.erase(sp);
                    sig += l + (c.dis ? "*" : "") + (c.dis && c.why == app::Toast::None ? "!" : "") + "|";
                }
                if (soundPlace(row.place) && !whole) s.engine = k.name;
                else if (!seen.insert(s.place + "/" + s.face + "#" + sig).second) continue;     // the same knobs as a lane already walked
                else if (!seen.insert(s.place + "/" + s.face).second || k.id != core::unit::Prism) s.engine = k.name;   // "any": the synth lane's, unless the knobs differ
                if (soundPlace(row.place) && !whole && !seen.insert(s.place + "/" + s.face + "/" + s.engine).second) continue;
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
         "## Where a new page starts\n\n"
         "Design the page first: its picture, its hands, its sound. Where nothing better decides, start here.\n\n"
         "1. **First:** what it is, or what you reach for first.\n"
         "2. **Last:** how much comes out, if anything does. A knob that is both goes last.\n"
         "3. **Families stay together,** in the order you'd say them (ATTACK, DECAY, SUSTAIN, RELEASE).\n"
         "4. **Effects end** tone, low guard, wet.\n"
         "5. **KNOBS brings a relative** to the same place. On EXCITE the first is TYPE.\n\n"
         "Leave any of these for a better page. A place may stay empty (DBOY_CONTROLS_ADD=1 lists it). Never move or rename a knob to quiet a note under \"Unusual places\".\n\n"
         "## Every page\n\n"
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
    const std::vector<std::string> unusual = unusualPlaces(screens);
    o << "\n## Unusual places\n\nFor information: a knob that most of the page's relatives have somewhere else. Meant? Keep it, there is nothing to add. Not meant? Move it.\n\n";
    for (const std::string& u : unusual) o << "- " << u << "\n";
    if (unusual.empty()) o << "None.\n";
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
