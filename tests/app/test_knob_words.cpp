// A knob has one name: what app/KnobWords.h calls it (TAUGHT, the song's changes, UNDO) is what the page it names shows
// in its cell. Every knob is taught to a controller to ask. Another page may call it otherwise.
#include <map>
#include <set>

#include "ScreenStates.h"
#include "app/FxParams.h"
#include "app/KnobWords.h"

static int fails = 0;
static void ok(bool c, const std::string& m) {
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

namespace {

using Words = std::pair<std::string, std::string>;   // knob, page
struct Seen {
    std::set<Words> pages;
    std::set<Words> called;
};
std::map<std::string, Seen> seen;
int taught = 0;

std::string pageName(const Rig& r, const ViewRow& row, int face) {
    const core::UnitId engine = r.pj->sounds[r.ui->sel()].engine;
    switch (row.place) {
        case Place::Excite:
        case Place::Body:
        case Place::Colour:
            if (r.ui->mode() == Mode::Sound) {
                const std::string f = faceOf(row.place, engine, face).name;
                return f == row.name ? f : std::string(row.name) + GLYPH_DOT + f;
            }
            return r.ui->mixPages().name();
        case Place::Mix: return r.ui->mixPages().name();
        case Place::Fx:
            if (r.ui->mode() == Mode::Mixer) return r.ui->mixPages().name();
            if (const auto* d = fx::lane::find(
                    r.pj->sounds[r.ui->sel()].slots.rec[r.pj->sounds[r.ui->sel()].slots.places()[face]].effect))
                return d->name;
            return "FX";
        case Place::World:
            if (const auto* d = worlds::find(r.pj->grounds[0].worlds[0].type)) return d->name;
            return "WORLD";
        default: return row.name;
    }
}

std::string label(const Rig& r, int i) {
    app::Cell c[8];
    r.ui->cells(c);
    return c[i].label.c_str();
}
std::string caps(std::string s) {
    for (char& c : s) c = (char)toupper(c);
    return s;
}

// `held`: the knob key is down
template <class Fn>
void page(const std::string& setting, Fn&& prepare, const ViewRow& row, int face, bool held) {
    Rig r;
    prepare(r);
    if (!r.openFace(row, face)) return;
    r.sv.now += 2000;
    if (held) r.ui->keyDown(Key::Spare);
    for (int i = 0; i < 8; ++i) {
        // a gold knob comes with its turn
        if (held && r.ui->mode() == Mode::Mixer && !r.ui->mixPages().beside()) {
            r.ui->turn(i, 1);
            r.ui->turn(i, -1);
        }
        const std::string lane = " " + std::to_string(r.ui->sel() + 1);
        std::string name = caps(label(r, i));
        if (name.size() > lane.size() && !name.compare(name.size() - lane.size(), lane.size(), lane))
            name.resize(name.size() - lane.size());
        while (!name.empty() && name.back() == ' ') name.pop_back();
        r.ui->keyDown(Key::Info);
        r.ui->turn(i, 1);
        const bool asks = std::string(r.ui->toast() ? r.ui->toast() : "").find("NOW MOVE") != std::string::npos;
        r.ui->keyUp(Key::Info);
        if (!asks) continue;
        r.ui->midiIn({midi::Type::ControlChange, 0, 70, 0});
        if (r.ui->controllers().count() != 1) {
            ok(false, setting + ": " + name + " learned nothing");
            continue;
        }
        ++taught;
        const KnobRef k = r.ui->controllers().at(0).knob;
        const KnobWords w = knobWords(*r.pj, 0, k);
        Seen& s = seen[setting + ": " + k.kind + " " + std::to_string(k.at) + " " + std::to_string(k.unit) + " " +
                       std::to_string(k.index)];
        s.called.insert({w.knob.c_str(), w.page.c_str()});
        s.pages.insert(
            {name,
             caps(
                 pageName(r, row, face - (face >= r.ui->faces() && r.ui->mode() != Mode::Mixer ? r.ui->faces() : 0)))});
    }
    if (held) r.ui->keyUp(Key::Spare);
}

template <class Fn>
void places(const std::string& setting, Fn&& prepare) {
    for (const Place p :
         {Place::Home, Place::World, Place::Excite, Place::Body, Place::Colour, Place::Movers, Place::Fx, Place::Mix})
        for (int face = 0; face < 10; ++face)
            for (const bool held : {false, true}) page(setting, prepare, viewOf(p), face, held);
}

}   // namespace

int main() {
    for (int e = 0; e < engines::count(); ++e) {
        const core::UnitId id = engines::at(e)->id;
        places(engines::at(e)->name, [&](Rig& r) { makeSound(r.pj->sounds[0], id, engines::paramsOf); });
    }
    places("SAMPLER", [](Rig& r) {
        makeNewProject(*r.pj);
        r.ui->layerDown(7);
        r.ui->layerUp(7);
    });
    // three at a time
    for (int e = 0; e < fx::lane::count(); e += 3)
        places("EFFECTS " + std::to_string(e), [&](Rig& r) {
            for (int i = 0; i < 3 && e + i < fx::lane::count(); ++i) r.holds(0, i, fx::lane::at(e + i)->id);
        });
    for (int w = 1; w <= worlds::places(); ++w)
        places("WORLD " + std::to_string(w), [&](Rig& r) { r.pj->grounds[0].worlds[0].type = worlds::atPlace(w)->id; });
    for (int m = 0; m < kPunchModels; ++m)
        places("MIX " + std::to_string(m), [&](Rig& r) {
            setPunchModel(r.pj->fx, m);
            r.pj->fx.comp[kCompActive] = 1;
        });
    for (int s = 0; s < SLOT_EFFECTS; ++s)
        for (int m = 0; m < 10; ++m)
            places("SENDS " + std::to_string(s) + "." + std::to_string(m), [&](Rig& r) {
                r.pj->fx.slots[0] = (int16_t)s;
                r.pj->fx.slots[1] = (int16_t)((s + 1) % SLOT_EFFECTS);
                if (s != SLOT_CHORUS) setFxModel(r.pj->fx, s, m % (fxMax(fxDef(s, kFxModel)) + 1));
            });
    for (const auto& [what, s] : seen)
        for (const Words& w : s.called) {
            if (s.pages.count(w)) continue;
            std::string has;
            for (const Words& p : s.pages) has += " \"" + p.first + "\" at \"" + p.second + "\"";
            ok(false, what + " is called \"" + w.first + "\" at \"" + w.second + "\"; the pages have it" + has);
        }
    {   // a line of MIDI.TXT nobody's knob wrote: nothing is read past a table's end (the sanitizers look)
        Rig r;
        for (const char kind : {'V', 'E', 'L', 'W', 'N'})
            for (int unit = 0; unit < 64; ++unit)
                for (const int at : {0, 9, 10, 255})
                    for (int index = 0; index < 256; index += 5)
                        knobWords(*r.pj, 0, KnobRef{kind, (uint8_t)at, (uint8_t)index, (core::UnitId)unit});
    }
    ok(seen.size() > 500, "knobs seen: " + std::to_string(seen.size()));
    printf("knob words: %d knobs taught, %d different, %d failed\n", taught, (int)seen.size(), fails);
    return fails ? 1 : 0;
}
