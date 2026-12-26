// Every text on every screen has room round it (TextFit.h has the rules). Each state of ScreenStates.h as it stands, then a walk from each: knobs
// turned to their ends, keys held, cards, toasts, long names. The goldens show how a page looks; this looks for the values nobody drew it with.
// Run: ctest --test-dir tests/build -R text_fit
// To see what it finds: tests/build/text_fit_test <folder for pictures> [walks from each state] [steps a walk]
#include <ctype.h>

#include <map>
#include <random>

#include "gfx/fonts/Fonts.h"
#include "ScreenStates.h"
#include "TextFit.h"
#include "gfx/scenes/Theatre.h"

namespace {

int checks = 0, fails = 0;
std::string pictures;
std::map<std::string, int> seen;

// What may stay as it is. A new line here needs its reason.
bool allowed(const std::string& page, const gfx::TextFit::Found& f) {
    if (f.what == "cut") return true;                                                               // a name longer than its place; the pages' own words: text_cuts.txt
    if (f.what == "outside" && page == "DECK") return f.at.x0 < 0 || f.at.x1 > gfx::kWidth;           // the song's roll runs off both sides of the glass
    if (f.what == "tight" && page == "WORLD") return f.text.size() == 1 && isdigit((unsigned char)f.text[0]);   // RINGING's mark on its way down to the next row of bells
    if ((page == "STEPS" || page == "NOTES") && (f.what == "tight" || f.what == "beside")) return f.at.x0 >= 195 && f.at.y0 >= 90;   // the house: the word over the picked note begins at its frame's edge and runs on past it, over the wall
    if (page == "STEPS" || page == "NOTES") {   // the room comes in from the left when its lane or bar changes: a line across that edge is drawn on both sides of it, and is whole
        if (f.what == "outside") return f.other.find(",87 ") != std::string::npos && f.other.find("x360") != std::string::npos;
        if (f.what == "close") return f.other == "\"" + f.text + "\"";
    }
    return false;
}

void picture(const std::string& path, const gfx::Canvas& cv) {
    std::vector<uint16_t> fb((size_t)gfx::kWidth * gfx::kHeight);
    cv.raster(fb.data(), 0, gfx::kHeight);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", gfx::kWidth, gfx::kHeight);
    for (const uint16_t p : fb) {
        const uint8_t rgb[] = {(uint8_t)((p >> 11 & 31) * 255 / 31), (uint8_t)((p >> 5 & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
        fwrite(rgb, 1, sizeof rgb, f);
    }
    fclose(f);
}

void look(Rig& r, const std::string& state) {
    static uint8_t arena[192 * 1024];
    r.ui->settle();
    UiFrameState fs;
    r.ui->frame(fs);
    if (fs.shiftMap && fs.shiftMap < kShiftMapParts) return;   // the map comes up a third at a time, over the page
    gfx::Canvas cv(arena, sizeof arena);
    gfx::drawScreen(cv, *r.ui);
    const Place at = r.ui->place();
    const std::string page = at == Place::Count ? "SAVE" : viewOf(at).name;
    ++checks;
    for (const gfx::TextFit::Found& f : gfx::TextFit::look(cv)) {
        if (allowed(page, f)) continue;
        ++fails;
        const std::string where = page + " " + std::to_string(r.ui->face() + 1) + " " + f.what + " " + std::to_string(f.at.x0 / 40) + "," + std::to_string(f.at.y0 / 12);
        if (seen[where]++) continue;   // (once for each place on a page)
        const std::string shot = std::to_string(seen.size());
        printf("FAIL %s, face %d, from %s: \"%s\" %s %s (%d) at %d,%d to %d,%d%s\n", page.c_str(), r.ui->face() + 1, state.c_str(), f.text.c_str(), f.what.c_str(),
               f.other.c_str(), f.by, f.at.x0, f.at.y0, f.at.x1, f.at.y1, pictures.empty() ? "" : (" (" + shot + ".ppm)").c_str());
        if (!pictures.empty()) picture(pictures + "/" + shot + ".ppm", cv);
    }
}

void longNames(Rig& r) {
    for (int i = 1; i < r.lib->count; i += 2) snprintf(r.lib->items[i].name, sizeof r.lib->items[i].name, "Mandolin Whammy %02d WAM", i % 100);
    snprintf(r.pj->name, sizeof r.pj->name, "MOONWALK MWMWMW");
}

void walk(Rig& r, const std::string& state, int steps, std::mt19937& g) {
    const auto any = [&](int n) { return (int)(g() % (unsigned)n); };
    for (int s = 0; s < steps; ++s) {
        const int what = any(10);
        if (what < 5) {   // one to three knobs, by a click or to an end; now and then with the knob key held
            const bool far = !any(5);
            const int d = any(3) ? (any(2) ? 60 : -60) : any(9) - 4;
            if (far) r.ui->keyDown(Key::Spare);
            for (int k = any(3); k >= 0; --k) r.ui->turn(any(cap::kPageKnobs), d);
            if (far) r.ui->keyUp(Key::Spare);
        } else if (what < 7) {   // a key, tapped or held, sometimes with a lane
            const Key k = (Key)any((int)Key::Count);
            r.ui->keyDown(k);
            r.sv.now += any(3) ? 20 : 400;
            r.ui->tick();
            if (!any(4)) { const int l = any(kLanes); r.ui->layerDown(l); r.ui->layerUp(l); }
            look(r, state);
            r.ui->keyUp(k);
        } else if (what == 7) {   // another page, and a face of it
            const Key page = viewOf((Place)any((int)Place::Count)).key;
            if (any(3)) r.key(page); else r.shiftKey(page);   // count-ok: one in three is the whole mix's
            for (int k = any(4); k > 0; --k) r.key(Key::Right);
        } else if (what == 8) {
            const bool shift = any(2);
            const int l = any(kLanes);
            if (shift) r.ui->keyDown(Key::Shift);
            r.ui->layerDown(l);
            r.ui->layerUp(l);
            if (shift) r.ui->keyUp(Key::Shift);
        } else {
            r.play(any(200));
        }
        r.sv.now += any(3) ? 1500 : 100;
        r.ui->tick();
        look(r, state);
    }
}

// MIX's sign with the letters that reach furthest up and down: a walk meets such a name only by luck (#1545)
void tallNames() {
    static uint8_t arena[8 * 1024];
    gfx::Canvas cv(arena, sizeof arena);
    gfx::theatre::sign(cv, "LANE 7", "Royal Procession", 0x40a0c0);
    ++checks;
    for (const gfx::TextFit::Found& f : gfx::TextFit::look(cv)) {
        ++fails;
        printf("FAIL MIX's sign: \"%s\" %s %s (%d)\n", f.text.c_str(), f.what.c_str(), f.other.c_str(), f.by);
    }
}

}  // namespace

int main(int argc, char** argv) {
    shippedPresets();
    if (argc > 1) pictures = argv[1];
    const int walks = argc > 2 ? atoi(argv[2]) : 1, steps = argc > 3 ? atoi(argv[3]) : 30;
    tallNames();
    unsigned seed = 0;
    for (const auto& [name, set] : screenStates()) {
        ++seed;
        if (name.rfind("mark", 0) == 0) continue;   // the start-up picture: no page yet
        {
            Rig r;
            set(r);
            r.sv.now += 1500;
            look(r, name);
        }
        for (int w = 0; w < walks; ++w) {
            std::mt19937 g(seed * 7919u + (unsigned)w);
            Rig r;
            set(r);
            if ((seed + (unsigned)w) & 1) longNames(r);
            walk(r, name, steps, g);
        }
    }
    for (const auto& [name, set] : screenStates()) {   // a card whose pictures are older than its firmware: a page that has a place still shows all its words
        if (name.rfind("harmony", 0) != 0) continue;
        static uint8_t arena[192 * 1024];
        Rig r;
        set(r);
        views::setBackdrops(nullptr);
        r.sv.now += 1500;
        r.ui->settle();
        gfx::Canvas cv(arena, sizeof arena);
        gfx::drawScreen(cv, *r.ui);
        if (const int n = gfx::TextFit::above(cv)) { ++fails; printf("FAIL %s with no picture on the card: %d texts start above what the page may draw in\n", name.c_str(), n); }
        look(r, name + ", no picture");
    }
    {   // HARMONY says what is so (the fresh look before K19): lanes that follow the chords and have no note play nothing, and the line says so,
        // as PLAY does; with SCALE off the key is not "OFF"; a chord changed under the one that sounds shows at once
        static uint8_t arena[192 * 1024];
        const auto words = [&](Rig& r) { r.ui->settle(); gfx::Canvas cv(arena, sizeof arena); gfx::drawScreen(cv, *r.ui); return gfx::TextFit::words(cv); };
        const auto must = [&](bool so, const char* what, const std::string& w) { if (!so) { ++fails; printf("FAIL HARMONY: %s\n%s", what, w.c_str()); } };
        Rig r;
        r.pj->key = 9; r.pj->scale = 2;
        app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
        pg.length = 4; pg.stack = 0;
        const uint8_t deg[] = {0, 5, 2, 4};
        for (int i = 0; i < 4; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; pg.own[i] = app::ChordOwn{}; }
        int bare = -1, full = -1;
        app::setSource(r.lane(5), app::SRC_EUCLID); r.lane(5).euK = 4; app::setSource(r.lane(3), app::SRC_EUCLID); r.lane(3).euK = 0; r.lane(3).len = 0;   // (one lane with something to play, one with nothing)
        for (int l = 0; l < app::kLanes; ++l) { r.lane(l).pitch = (uint8_t)app::Follow::Free; (app::lanePlaysOn(*r.pj, r.pj->grounds[r.tp.pat], l) ? full : bare) = l; }
        r.key(Key::Info);
        r.sv.now += 1500;
        must(bare >= 0 && full >= 0, "the rig's song has a lane with notes and one without", "");
        if (bare >= 0) {
            r.lane(bare).pitch = (uint8_t)app::Follow::Chord;
            const std::string w = words(r);
            must(w.find("FOLLOWS, NO NOTES YET") != std::string::npos && w.find("PLAYS THEM") == std::string::npos, "a lane that follows and has no note: the line says so", w);
            r.lane(bare).pitch = (uint8_t)app::Follow::Free;
        }
        if (full >= 0) {
            r.lane(full).pitch = (uint8_t)app::Follow::Chord;
            const std::string w = words(r);
            must(w.find("PLAYS THEM") != std::string::npos, "a lane that follows and has notes plays them", w);
        }
        r.pj->scale = 0;
        { const std::string w = words(r); must(w.find("NO SCALE") != std::string::npos && w.find(" OFF\n") == std::string::npos, "SCALE off: the key's line says NO SCALE", w); }
        r.pj->scale = 2;
        r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 5; r.tp.queuedSlot = 2; r.tp.queuedDegree = 2;   // the second boat sounds: F
        r.key(Key::Right);
        r.ui->tick();
        { const std::string w = words(r); must(r.ui->harmonySlot() == 1 && r.ui->harmonyWaits() < 0 && w.find("\nF\n") != std::string::npos, "the boat that sounds is where you stand, and holds F", w); }
        r.ui->turn(0, 1);   // CHORD: the next one up. The sequencer still sounds F till the bar ends
        r.ui->tick();
        { const std::string w = words(r); must(pg.slots[1].degree == 6 && r.ui->harmonyWaits() == 1 && w.find("\nGdim\n") == std::string::npos && w.find("\nG\n") != std::string::npos, "CHORD turned on the boat that sounds: its new name shows at once", w); }
        r.tp.chordDegree = 6;   // the bar ends: the sequencer takes it up
        r.ui->tick();
        must(r.ui->harmonyWaits() < 0, "and it waits no longer once that sounds", "");
        r.ui->turn(0, 1);
        r.ui->tick();
        r.tp.chordSlot = 2; r.tp.chordDegree = 2;   // or the next boat's turn comes first
        r.ui->tick();
        must(r.ui->harmonyWaits() < 0, "nor once the next boat sounds", "");
    }
    {   // every message has room in the footer's row, over the lanes at its longest: two-digit numbers, a song's or a card's name
        constexpr int kRow = 596 - 28;   // count-ok: the pill between its round ends (gfx/Screen.cpp drawToast)
        for (int i = 1; i < app::kToasts; ++i) {
            Str<96> t;
            app::toastText(t, app::ToastMsg{(app::Toast)i, 88, 88, "WWWWWWWW WWWWWW"});
            const int w = gfx::Canvas::measure(gfx::fonts::kDisplay600_16, t.c_str(), 5);
            if (w > kRow) { ++fails; printf("FAIL message wider than the footer's row, by %d: %s\n", w - kRow, t.c_str()); }
        }
    }
    printf("%d screens looked at, %d texts without room, in %d places\n", checks, fails, (int)seen.size());
    return fails ? 1 : 0;
}
