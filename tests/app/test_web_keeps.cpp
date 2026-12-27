// What a player makes in the browser is there the next time: songs, the song as it was left, takes, kits, presets and texts go out of the module as files
// (wb_kept_next) and come back into a new one (wb_keep_give, wb_keep_open). The module is web/src/web_api.cpp built for this computer; the storage here is a map.
#include "web_api.cpp"

#include <string>

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

namespace {
using Bytes = std::vector<uint8_t>;
std::map<std::string, Bytes> store;   // the browser's

void render(double seconds) {
    static float l[128], r[128];
    for (int i = 0; i < (int)(seconds * kSr / 128); ++i) wb_render(l, r, 128);
}
void press(Key k) { wb_key((int)k, 1); render(0.05); wb_key((int)k, 0); render(0.05); }
// what changed goes to the store; returns the names
std::set<std::string> take() {
    std::set<std::string> names;
    while (const char* n = wb_kept_next()) {
        names.insert(n);
        store[n].assign(wb_kept_data(), wb_kept_data() + wb_kept_size());
    }
    return names;
}
// a page opened again: a new module, given what the store has in the page's order. Returns whether it opened on the player's song
bool reopen() {
    W = nullptr;   // (the module of the page that was closed)
    wb_init();
    for (const char* kind : {"REC/", "PRS/"})
        for (const auto& f : store) if (f.first.substr(0, 4) == kind) wb_keep_give(f.first.c_str(), f.second.data(), (int)f.second.size());
    wb_presets_ready();
    for (const char* kind : {"KIT/", "MIDI", "FIND", "KNOC", "CABL", "SONG", "LEFT", "WORK"})
        for (const auto& f : store) if (f.first.substr(0, 4) == kind) wb_keep_give(f.first.c_str(), f.second.data(), (int)f.second.size());
    return wb_keep_open() != 0;
}
Bytes fileOf(const Project& pj) {
    MemSink out;
    writeProject(pj, out, W->lib);
    return out.bytes;
}
int recorded(double seconds) {
    RecSettings s;
    s.autoCapture = 0;
    s.stop = 0;
    W->sv.recListen(s, true);
    W->sv.recStart(s);
    render(seconds);
    W->sv.recStop();
    render(0.05);
    return W->sv.recKeep();
}
}  // namespace

int main() {
    ok(!reopen(), "a first visit opens on Folly's own song");
    static Project demo;
    ok(makeDemo(demo) && fileOf(*W->pj) == fileOf(demo) && W->ui->loadedSlot() == kDemoRow, std::string("the one the board starts with: ") + W->pj->name);
    render(2);
    wb_keep_now();
    ok(take().empty(), "and a visit that changes nothing keeps nothing");

    // the song as it was left: after a stop, while it plays, and when the page is closed with no time to wait
    const int tempo = W->pj->bpm;
    wb_turn(0, 5);
    render(2);
    ok(take().count("WORK") == 1, "a knob turned while stopped: the song is kept");
    ok(reopen() && W->pj->bpm != tempo, "and the next visit opens on it");
    press(Key::Play);
    render(25);
    take();
    wb_turn(0, 5);
    render(25);
    ok(take().count("WORK") == 1, "a change made while it plays is kept while it plays");
    wb_turn(0, 5);
    wb_keep_now();   // (nothing is rendered in between: the sound may have stopped already)
    ok(take().count("WORK") == 1, "a page that is closed keeps the last change");
    wb_keep_now();
    ok(take().empty(), "and writes nothing when nothing has changed");
    const Bytes left = fileOf(W->ui->clean());
    ok(reopen() && fileOf(*W->pj) == left, "the song that comes back is the song that was left, byte for byte");
    press(Key::Play);
    wb_clear_peaks();
    render(4);
    ok(wb_peak(0) > 0.01f, "and it plays");
    press(Key::Stop);

    // takes, and a song that plays the second of them
    const int first = recorded(0.5), second = recorded(1.0);
    ok(first >= 0 && second == first + 1, "two takes are recorded");
    Sound& so = W->pj->sounds[4];
    ok(core::playsSample(so.engine), "lane 5 plays samples");
    so.params[0] = (int16_t)second;
    ok(W->sv.saveSlot(4, *W->pj), "the song is saved");
    Kit kit;
    kitOf(*W->pj, "MINE", kit);
    int at = 0;
    ok(W->sv.keepKit(kit, at) == KitKept::Kept, "a kit is kept");
    W->sv.writeText(app::CardText::Controllers, "CC 20 = TEMPO\n", 14);
    W->sv.writeText(app::CardText::Knock, "HEARD\n", 6);
    W->sv.writeText(app::CardText::Cables, "SENDS 3\nSONG CHANGE 1\n", 22);
    const uint8_t preset[] = {1, 2, 3};
    W->presets.writeFile("0450.PRS", preset, sizeof(preset));
    const Bytes song = W->sv.card[4];
    const std::set<std::string> names = take();
    for (const char* n : {"REC/0001", "REC/0002", "SONG04", "KIT/MINE", "MIDI.TXT", "KNOCK.TXT", "CABLES.TXT", "PRS/0450.PRS"}) ok(names.count(n) == 1, std::string("kept: ") + n);

    store.erase("REC/0001");   // (its number must stay empty: what comes after it keeps its own)
    reopen();
    int missing = 0;
    static Project back;
    ok(W->sv.card[4] == song && W->sv.loadSlot(4, back, missing), "the saved song is back");
    const SampleItem& it = W->lib->items[back.sounds[4].params[0]];
    ok(!strcmp(it.name, "REC0002") && it.data && it.length > 40000, "and plays the take it was made with");
    ok(W->sv.nextTake == 3, "a new take gets a new number");
    at = W->sv.kitBank.find("MINE");
    ok(at >= 0 && W->sv.kitBank.own(at), "the kit is back, and is still the player's to replace");
    ok(W->sv.controllers == "CC 20 = TEMPO\n" && W->presets.files["0450.PRS"].size() == 3, "and so are the controllers and the preset");
    ok(W->sv.knock == "HEARD\n" && W->sv.cables == "SENDS 3\nSONG CHANGE 1\n" && W->tp.wires.get(app::Wire::Sends) == 3, "and the knock, and how the sockets are used");
    W->tp.wires.set(app::Wire::SongChange, 1);
    ok(take().empty(), "what was given back is not written again");

    // another song is loaded over one with changes, and the page is closed at once: its tape has them the next time
    const auto loads = [](int slot) { midi::Control c; c.what = midi::Ctl::LoadSlot; c.index = (uint8_t)slot; c.value = 0; W->ui->midiControl(c); };
    ok(W->sv.saveSlot(5, demo), "(a second song)");
    loads(4);
    wb_turn(0, 5);
    const Bytes changed = fileOf(W->ui->clean());
    loads(5);
    wb_keep_now();
    ok(take().count("LEFT04") == 1, "a song a load left with changes is kept");
    reopen();
    ok(fileOf(*W->pj) == fileOf(demo), "the next visit opens on the other");
    loads(4);
    ok(fileOf(*W->pj) == changed && W->ui->edited() && W->sv.card[4] == song, "and the first one's tape brings it as it was left");
    press(Key::File);   // (PROJECTS opens on its row)
    press(Key::Ok);
    ok(!W->ui->edited(), "once more, as it was saved");
    ok(W->sv.deleteSlot(5), "");
    render(2);
    take();

    // deleted is deleted
    ok(W->sv.dropKit(at) && W->sv.deleteSlot(4) && W->presets.removeFile("0450.PRS"), "a kit, a song and a preset are deleted");
    take();
    ok(store["KIT/MINE"].empty() && store["SONG04"].empty() && store["PRS/0450.PRS"].empty(), "each leaves an empty file, which the page takes out of the storage");

    // a song from a newer Folly
    store.clear();
    Bytes newer = song;
    newer[4] = 0xFF;   // the format's number
    store["SONG02"] = newer;
    reopen();
    ok(!W->sv.saveSlot(2, *W->pj) && !W->sv.deleteSlot(2), "a slot this build can't read is not written over and not deleted");
    ok(W->sv.card[2] == newer && take().empty(), "and stays as it was");
    ok(W->sv.saveSlot(3, *W->pj), "the next slot is free");
    store["WORK"] = {0xFF, 0xFF, 1, 0, 1, 2, 3};
    ok(!reopen(), "a last song that can't be read: Folly opens on its own");
    ok(!strcmp(W->pj->name, "DEMO"), "which is DEMO");

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
