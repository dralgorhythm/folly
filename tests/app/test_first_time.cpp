// A song is never lost to a slip. The panel driven as someone who has just met it drives it: load a song, play into it, slip, undo, save, and
// save over another one. Then every key on every page once, with unsaved work in memory: no single press may replace the song or a saved one.
// (Control ergonomics review, 2026-12-21: UNDO after a few notes brought the previous song back, and the new one was gone.)
// Run: ctest --test-dir tests/build -R first_time
#include "ScreenStates.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

namespace {

std::string toast(Rig& r) { const char* t = r.ui->toast(); return t ? t : ""; }
std::string name(Rig& r) { return std::string(r.pj->name); }
bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
void wait(Rig& r, uint32_t ms) { r.sv.now += ms; r.ui->tick(); }
void press(Rig& r, Key k) { r.key(k); wait(r, 500); }   // (as a person presses: the loop runs, and half a second goes by)
void shifted(Rig& r, Key k) { r.ui->keyDown(Key::Shift); r.key(k); r.ui->keyUp(Key::Shift); wait(r, 500); }
void tapNotes(Rig& r) {   // five steps put in on STEP
    press(r, Key::Sub);
    for (int i = 0; i < 5; ++i) { r.ui->layerDown(i); r.ui->layerUp(i); wait(r, 100); }
}

void firstSong() {
    Rig r;
    wait(r, 10);
    press(r, Key::File);
    ok(r.ui->mode() == Mode::ProjectM && r.ui->slot() == kNewSlot, "the project page opens on NEW when nothing is loaded");
    r.ui->turn(4, 1); r.ui->turn(4, 1); r.ui->turn(4, 1); r.ui->turn(4, 1);
    press(r, Key::Ok);
    wait(r, 20000);
    ok(has(toast(r), "SLOT 1 IS EMPTY: TURN ROW LEFT FOR NEW"), "an empty slot says how to get a song, and goes on saying it: " + toast(r));
    for (int i = 0; i < 4; ++i) r.ui->turn(4, -1);
    ok(toast(r).empty(), "until the knob it names turns");
    press(r, Key::Ok);
    ok(name(r) == "PORCH LIGHT" && r.ui->mode() == Mode::Play, "one press deals a song and shows it: " + name(r));
    press(r, Key::File);
    ok(r.ui->rowLoaded(r.ui->slot()) && r.ui->starter() == 0, "the page then names the song that is loaded, not the next one");
    press(r, Key::Ok);
    ok(name(r) == "PORCH LIGHT", "and pressing again to be sure leaves it");

    // a slip: notes, then UNDO
    tapNotes(r);
    const uint32_t made = projectMark(*r.pj);
    press(r, Key::SongK);
    ok(projectMark(*r.pj) == made && r.ui->asking() && has(toast(r), "WOULD LEAVE THIS SONG"), "UNDO after new notes asks, and takes nothing: " + toast(r));
    wait(r, 3000);
    ok(has(toast(r), "WOULD LEAVE"), "the question stays while it can be answered");
    press(r, Key::Left);
    ok(!r.ui->asking() && !has(toast(r), "AGAIN"), "any other key lets it go");
    r.key(Key::SongK); r.sv.now += 50; r.key(Key::SongK);
    ok(projectMark(*r.pj) == made, "a bounce is not a second press");
    wait(r, 500);
    press(r, Key::SongK);
    ok(projectMark(*r.pj) != made, "the second press does it");
    press(r, Key::SongK);
    ok(projectMark(*r.pj) == made && name(r) == "PORCH LIGHT", "and UNDO again brings the song back, notes and all");

    // saving: from where the page opens, to the first empty slot; then over another song only when asked twice
    press(r, Key::File);
    shifted(r, Key::Ok);
    ok(r.ui->loadedSlot() == 0 && !r.sv.card[0].empty() && !r.ui->edited(), "a new song saves to the first empty slot: " + toast(r));
    ok(name(r) == "PORCH LIGHT", "under its own name");
    const std::vector<uint8_t> first = r.sv.card[0];
    r.ui->turn(4, -40); for (int i = 0; i < 4; ++i) r.ui->turn(4, -1);
    r.ui->turn(5, 1);
    press(r, Key::Ok);
    ok(name(r) != "PORCH LIGHT" && !r.ui->asking(), "with everything saved, a load does not ask: " + name(r));
    const std::string second = name(r);
    tapNotes(r);
    press(r, Key::File);
    for (int i = 0; i < 40 && r.ui->slot() != 0; ++i) r.ui->turn(4, 1);
    press(r, Key::Ok);
    ok(name(r) == second && r.ui->asking(), "a load over unsaved notes asks: " + toast(r));
    shifted(r, Key::Ok);
    ok(r.sv.card[0] == first && has(toast(r), "AGAIN REPLACES PORCH"), "a save over another song asks, and names it: " + toast(r));
    shifted(r, Key::Ok);
    ok(r.sv.card[0] != first && name(r) == second, "the second press saves, and the song keeps its name: " + name(r));
    tapNotes(r);
    press(r, Key::SongK);
    ok(r.sv.card[0] != first && has(toast(r), "WOULD UNDO THE SAVE"), "UNDO after more notes does not quietly take the save back: " + toast(r));
}

// Playing a song is not an edit of it: the question must not come up for nothing
void playingIsNotEditing() {
    for (int i = kNewSlot; i < 0; ++i)
        for (int s = 0; s < (i == kNewSlot ? Panel::starterCount() : 1); ++s) {
            Rig r;
            wait(r, 10);
            press(r, Key::File);
            while (r.ui->slot() < i) r.ui->turn(4, 1);
            while (r.ui->slot() > i) r.ui->turn(4, -1);
            for (int k = 0; k < s; ++k) r.ui->turn(5, 1);
            press(r, Key::Ok);
            r.play(4 * 375);
            press(r, Key::Stop);
            ok(!r.ui->edited(), name(r) + " played for four seconds is not edited");
        }
}

// Every key on every page, once, with and without SHIFT, stopped and playing: the song in memory and the one on the card are still there
void noSinglePressLosesASong() {
    int presses = 0;
    for (int playing = 0; playing < 2; ++playing)
        for (int v = 0; v < (int)Place::Count; ++v)
            for (int f = 0; f < kFacesPerKey; ++f)
                for (int sh = 0; sh < 2; ++sh)
                    for (int k = 0; k < (int)Key::Count; ++k) {
                        if ((Key)k == Key::Shift) continue;
                        Rig r;
                        r.sv.saveSlot(0, *r.pj);
                        wait(r, 10);
                        press(r, Key::File);
                        press(r, Key::Ok);
                        tapNotes(r);
                        press(r, Key::Lane);
                        const ViewRow& row = viewOf((Place)v);
                        if ((Place)v != Place::Home) press(r, row.key);
                        if (f >= r.ui->faces()) break;
                        for (int i = 0; i < f; ++i) press(r, Key::Right);
                        if ((Place)v == Place::Memory) for (int i = 0; i < 40 && r.ui->slot() < 0; ++i) r.ui->turn(4, 1);   // (on the slot that holds the other song)
                        if (playing) press(r, Key::Play);
                        const std::vector<uint8_t> card = r.sv.card[0];
                        if (sh) shifted(r, (Key)k); else press(r, (Key)k);
                        ++presses;
                        const bool kept = name(r) == "PORCH LIGHT" && r.sv.card[0] == card;
                        ok(kept, std::string(row.name) + " face " + std::to_string(f + 1) + ": key " + std::to_string(k) + (sh ? " with SHIFT" : "") + " loses a song");
                    }
    printf("%d single presses\n", presses);
}

}  // namespace

int main() {
    firstSong();
    playingIsNotEditing();
    noSinglePressLosesASong();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
