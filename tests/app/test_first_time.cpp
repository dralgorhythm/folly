// A song is never lost to a slip: no single press on any page may replace unsaved work or a saved song. Also plays
// every chapter of the manual (ManualPlay.h) and what the site says of the keys (SitePlay.h).
#include <memory>

#define HEAP_SEAL_COUNTS   // the board has no memory to give after start-up
#include "ScreenStates.h"
#include "ToRow.h"
#include "app/SongNames.h"
#include "app/Slicer.h"
#include "app/Toasts.h"
#include "app/Deck.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

namespace {

std::string toast(Rig& r) {
    const char* t = r.ui->toast();
    return t ? t : "";
}
std::string name(Rig& r) { return std::string(r.pj->name); }
bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
void wait(Rig& r, uint32_t ms) {
    const HeapSealed s;
    r.sv.now += ms;
    r.ui->tick();
}
void press(Rig& r, Key k) {
    const HeapSealed s;
    r.key(k);
    wait(r, 500);
}   // as a person presses
void shifted(Rig& r, Key k) {
    const HeapSealed s;
    r.ui->keyDown(Key::Shift);
    r.key(k);
    r.ui->keyUp(Key::Shift);
    wait(r, 500);
}
void tapNotes(Rig& r) {
    if (r.ui->mode() != Mode::Step) press(r, Key::Sub);
    if (r.ui->keysAre() != KeysAre::Steps) shifted(r, Key::Sub);
    for (int i = 0; i < 5; ++i) {
        r.ui->layerDown(i);
        r.ui->layerUp(i);
        wait(r, 100);
    }
}

void knob(Rig& r) {   // the first knob here that changes the song
    const uint32_t was = projectMark(*r.pj);
    for (int e = 0; e < 8 && projectMark(*r.pj) == was; ++e)
        for (int d : {3, -3})
            if (projectMark(*r.pj) == was) {
                const HeapSealed s;
                r.ui->turn(e, d);
            }
    ok(projectMark(*r.pj) != was, "a knob changes the song");
}

}   // namespace

#include "ManualPlay.h"
#include "SitePlay.h"

namespace {

void undoAndSave() {
    Rig r;
    wait(r, 10);
    press(r, Key::File);
    ok(r.ui->mode() == Mode::ProjectM && r.ui->slot() == kNewRow,
       "the project page opens on the first new song when nothing is loaded");
    {
        Rig q;
        std::unique_ptr<Project> p(new Project);
        makeNewProject(*p);
        ok(q.sv.saveSlot(2, *p) && q.sv.saveSlot(5, *p), "(two songs are on the card)");
        wait(q, 10);
        press(q, Key::File);
        ok(q.ui->mode() == Mode::ProjectM && q.ui->slot() == 2,
           "with songs of your own on the card it opens on the first of them: " + std::to_string(q.ui->slot()));
        press(q, Key::File);
        q.ui->turn(0, 3);
        press(q, Key::File);
        ok(q.ui->mode() == Mode::ProjectM && q.ui->slot() == kNewRow,
           "with a new song to save, it opens where a save takes an empty slot: " + std::to_string(q.ui->slot()));
        q.ui->keyDown(Key::Shift);
        press(q, Key::Ok);
        q.ui->keyUp(Key::Shift);
        ok(q.ui->slot() == 0 && !q.ui->edited(), "and one press saves it beside them: " + std::to_string(q.ui->slot()));
    }
    while (r.ui->slot() < 0) r.ui->turn(4, 1);
    press(r, Key::Ok);
    wait(r, 20000);
    ok(has(toast(r), "SLOT 1 IS EMPTY: TURN ROW LEFT FOR NEW"),
       "an empty slot says how to get a song, and goes on saying it: " + toast(r));
    while (r.ui->slot() > kNewRow) r.ui->turn(4, -1);
    ok(toast(r).empty(), "until the knob it names turns");
    press(r, Key::Ok);
    ok(name(r) == "PORCH LIGHT" && r.ui->mode() == Mode::Play, "one press deals a song and shows it: " + name(r));
    press(r, Key::File);
    ok(r.ui->rowLoaded(r.ui->slot()) && r.ui->slot() == kNewRow,
       "the page then names the song that is loaded, not the next one");
    press(r, Key::Ok);
    ok(name(r) == "PORCH LIGHT", "and pressing again to be sure leaves it");

    const uint32_t dealt = projectMark(*r.pj);
    tapNotes(r);
    const uint32_t made = projectMark(*r.pj);
    press(r, Key::SongK);
    ok(has(toast(r), "UNDONE: STEP 5 ON LANE 1") && name(r) == "PORCH LIGHT",
       "UNDO after new notes takes the last one back: " + toast(r));
    for (int i = 0; i < 4; ++i) press(r, Key::SongK);
    ok(projectMark(*r.pj) == dealt, "five notes, five UNDOs: the song as it was dealt");
    press(r, Key::SongK);
    ok(name(r) != "PORCH LIGHT", "one more, and the song before it is back: " + toast(r));
    for (int i = 0; i < 6; ++i) shifted(r, Key::SongK);
    ok(projectMark(*r.pj) == made && name(r) == "PORCH LIGHT", "REDO brings the song back, notes and all: " + toast(r));
    shifted(r, Key::SongK);
    ok(projectMark(*r.pj) == made && has(toast(r), "NOTHING TO REDO"), "and says when that is all: " + toast(r));
    shifted(r, Key::Clear);
    ok(projectMark(*r.pj) == made && has(toast(r), "AGAIN EMPTIES GROUND"),
       "the small ring with SHIFT asks before it empties the Ground: " + toast(r));

    press(r, Key::File);
    shifted(r, Key::Ok);
    ok(r.ui->loadedSlot() == 0 && !r.sv.card[0].empty() && !r.ui->edited(),
       "a new song saves to the first empty slot: " + toast(r));
    const std::string given = name(r);
    ok(!nameOfFirmware(given.c_str()), "under a name of its own: " + given);
    const std::vector<uint8_t> first = r.sv.card[0];
    for (int i = 0; i < 5; ++i) r.ui->turn(4, -1);
    r.ui->turn(5, 1);
    press(r, Key::Ok);
    ok(name(r) != given && !r.ui->asking(), "with everything saved, a load does not ask: " + name(r));
    const std::string second = name(r);
    tapNotes(r);
    press(r, Key::File);
    for (int i = 0; i < 40 && r.ui->slot() != 0; ++i) r.ui->turn(4, 1);
    const uint32_t unsaved = projectMark(*r.pj);
    press(r, Key::Ok);
    ok(name(r) == given && !r.ui->asking(), "a load over unsaved notes just loads: " + toast(r));
    press(r, Key::SongK);
    const auto markAs = [&](const std::string& other) {
        Project& pj = *r.pj;
        char was[sizeof(pj.name)];
        memcpy(was, pj.name, sizeof(was));
        memset(pj.name, 0, sizeof(was));
        memcpy(pj.name, other.c_str(), other.size());
        const uint32_t mark = projectMark(pj);
        memcpy(pj.name, was, sizeof(was));
        return mark;
    };
    const std::string kept = name(r);
    ok(name(r) != second && !nameOfFirmware(r.pj->name) && markAs(second) == unsaved && r.ui->loadedSlot() == 1 &&
           !r.ui->edited(),
       "because one UNDO brings them back, and they got a slot: " + toast(r));
    press(r, Key::File);
    toRow(*r.ui, 0);
    shifted(r, Key::Ok);
    ok(r.sv.card[0] == first && has(toast(r), ("REPLACES " + given).c_str()),
       "a save over another song asks, and names it: " + toast(r));
    shifted(r, Key::Ok);
    ok(r.sv.card[0] != first && name(r) == kept, "the second press saves, and the song keeps its name: " + name(r));
    tapNotes(r);
    for (int i = 0; i < 5; ++i) press(r, Key::SongK);
    ok(r.sv.card[0] != first && !r.ui->edited(), "UNDO after more notes takes the notes back");
    press(r, Key::SongK);
    ok(r.sv.card[0] != first, "and never the save: " + toast(r));
}

// No number of UNDOs, each asked and answered, touches a file
void undoLeavesTheCard() {
    Rig r;
    wait(r, 10);
    std::vector<uint8_t> want[kCardSlots];
    const auto check = [&](const char* when) {
        for (int i = 0; i < 12; ++i) {
            press(r, Key::SongK);
            for (int s = 0; s < kCardSlots; ++s)
                ok(r.sv.card[s] == want[s],
                   std::string(when) + ", UNDO " + std::to_string(i + 1) + ": slot " + std::to_string(s + 1) +
                       " is as saved");
        }
    };
    const auto save = [&](int to) {
        press(r, Key::File);
        toRow(*r.ui, to);
        shifted(r, Key::Ok);
        if (r.ui->asking()) shifted(r, Key::Ok);
        want[to] = r.sv.card[to];
        ok(!want[to].empty() && !r.ui->edited(), "saved to slot " + std::to_string(to + 1) + ": " + toast(r));
        press(r, Key::Lane);
    };
    press(r, Key::File);
    press(r, Key::Ok);
    save(0);
    check("a save to an empty slot, HOME");
    tapNotes(r);
    save(0);
    check("a save over the same song");
    tapNotes(r);
    save(1);
    tapNotes(r);
    save(0);
    check("two songs, one saved over the other");
}

void playingIsNotEditing() {
    for (int i = kDemoRow; i < 0; ++i) {
        Rig r;
        wait(r, 10);
        press(r, Key::File);
        toRow(*r.ui, i);
        press(r, Key::Ok);
        r.play(4 * 375);
        press(r, Key::Stop);
        ok(!r.ui->edited(), name(r) + " played for four seconds is not edited");
    }
}

// The plug is pulled: a second panel starts on what the first one's card kept
void powerOff() {
    Rig r;
    wait(r, 10);
    const auto back = [&](const char* after) {
        wait(r, 2000);
        const uint32_t was = projectMark(*r.pj);
        const bool edited = r.ui->edited();
        Rig b;
        for (int i = 0; i < kCardSlots; ++i) b.sv.card[i] = r.sv.card[i];
        MemSource src(r.sv.work);
        int missing = 0;
        const bool read = !r.sv.work.empty() && readProject(src, b.sv.scratch, *b.pj, b.sv.lib, &missing);
        ok(read, std::string(after) + ": the work is on the card");
        if (!read) return;
        b.ui->startedOn(r.sv.workAt);
        wait(b, 10);
        ok(projectMark(*b.pj) == was && name(b) == name(r), std::string(after) + ": the song comes back whole");
        ok(b.ui->unsaved() == edited, std::string(after) + ": and the mark with it");
        ok(b.ui->loadedSlot() == r.ui->loadedSlot() && b.ui->edited() == edited,
           std::string(after) + ": on its row, edited or not as it was");
        const int keeps = b.sv.keeps;
        press(b, Key::Lane);
        wait(b, 2000);
        ok(b.sv.keeps == keeps, std::string(after) + ": looking around writes nothing");
    };
    press(r, Key::Lane);
    wait(r, 2000);
    ok(r.sv.keeps == 0, "a start that changed nothing writes nothing");
    press(r, Key::File);
    press(r, Key::Ok);
    back("a new song");
    ok(!r.ui->unsaved(), "a new song has nothing to lose");
    tapNotes(r);
    wait(r, 1000);
    ok(r.ui->unsaved(), "five steps: the mark is on");
    back("five steps");
    press(r, Key::Flt2);
    knob(r);
    back("a knob");
    press(r, Key::Lane);
    press(r, Key::Play);
    const int keeps = r.sv.keeps;
    knob(r);
    for (int i = 0; i < 20; ++i) wait(r, 500);
    ok(r.sv.keeps == keeps, "nothing is written while it plays");
    // once the hands rest, then again only for a change, and not more often than every 20 s
    r.sv.canKeepPlaying = true;
    const auto playFor = [&](int s) {
        for (int i = 0; i < 2 * s; ++i) wait(r, 500);
    };
    playFor(25);
    ok(r.sv.playKeeps == 1, "a change made while playing is kept: " + std::to_string(r.sv.playKeeps));
    back("playing, a knob, and no stop");
    playFor(60);
    ok(r.sv.playKeeps == 1, "nothing new, nothing written: " + std::to_string(r.sv.playKeeps));
    for (int i = 0; i < 40; ++i) {
        knob(r);
        playFor(1);
    }
    ok(r.sv.playKeeps >= 2 && r.sv.playKeeps <= 4,
       "forty seconds at a knob: a keep every twenty: " + std::to_string(r.sv.playKeeps));
    ok(r.sv.keeps == keeps, "the stop's own keep waits for the stop");
    {   // the board writes in pieces, and learns of a failure later (keepAgain)
        Rig p;
        tapNotes(p);
        wait(p, 2000);
        const int first = p.sv.keeps;
        p.ui->keepAgain();
        wait(p, 2000);
        wait(p, 2000);
        ok(first == 1 && p.sv.keeps == 2,
           "a keep that failed on its way is tried again: " + std::to_string(p.sv.keeps - first));
    }
    {   // an edit kept while playing, then taken back before the stop
        Rig p;
        wait(p, 10);
        p.sv.canKeepPlaying = true;
        press(p, Key::Play);
        const int bpm = p.pj->bpm;
        p.ui->turn(7, 1);
        p.pj->bpm = (int16_t)(bpm + 9);
        for (int i = 0; i < 50; ++i) wait(p, 500);
        ok(p.sv.playKeeps == 1, "kept while playing");
        p.pj->bpm = (int16_t)bpm;
        press(p, Key::Stop);
        wait(p, 2000);
        MemSource src(p.sv.work);
        std::unique_ptr<Project> was(new Project);
        int missing = 0;
        ok(readProject(src, p.sv.scratch, *was, p.sv.lib, &missing) && was->bpm == p.pj->bpm,
           "and what was taken back is not what the next start finds");
    }
    press(r, Key::Stop);
    back("playing, a knob, then stop");
    press(r, Key::File);
    shifted(r, Key::Ok);
    ok(!r.ui->edited() && r.ui->loadedSlot() == 0, "saved: " + toast(r));
    ok(!r.ui->unsaved(), "a save takes the mark off");
    back("a save");
    press(r, Key::Lane);
    press(r, Key::Play);
    knob(r);
    wait(r, 1000);
    ok(r.ui->unsaved() && r.ui->unsaved() == r.ui->edited(), "an edit while playing puts it on, without a STOP");
    press(r, Key::Stop);
    press(r, Key::File);
    shifted(r, Key::Ok);
    press(r, Key::Ok);   // (its own tape asks, once something changed)
    wait(r, 1000);
    ok(!r.ui->unsaved() && !r.ui->edited(), "and the next save takes it off: " + toast(r));
    const std::vector<uint8_t> slot = r.sv.card[0];
    tapNotes(r);
    back("an edit of a saved song");
    ok(r.sv.card[0] == slot, "the saved song is as it was saved");
    r.ui->keyDown(Key::StepK);
    knob(r);
    const int held = r.sv.keeps;
    wait(r, 5000);
    ok(r.sv.keeps == held, "a held TEMP is never kept");
    r.ui->keyUp(Key::StepK);
    back("TEMP let go");

    r.sv.saveFails = true;
    r.sv.cardFault = Toast::CardError;
    press(r, Key::Flt2);
    knob(r);
    wait(r, 2000);
    ok(has(toast(r), "WORK NOT KEPT"), "a card that refuses the work says so: " + toast(r));
    press(r, Key::Lane);
    wait(r, 2000);
    ok(toast(r).empty(), "once");

    // what the start or a pull already said is not said again at every stop
    Rig n;
    wait(n, 10);
    n.sv.saveFails = true;
    n.sv.cardFault = Toast::NoCard;
    n.ui->cardNews(Toast::NoCard);
    ok(has(toast(n), "NO CARD IN THE SLOT"), "no card, at the start: " + toast(n));
    press(n, Key::Flt2);
    knob(n);
    wait(n, 2000);
    ok(toast(n).empty(), "and not again when the work cannot be kept: " + toast(n));
    n.ui->cardNews(Toast::None);   // one is put in
    n.sv.cardFault = Toast::CardFull;
    knob(n);
    wait(n, 2000);
    ok(has(toast(n), "CARD FULL"), "a full card says it is full: " + toast(n));

    // the card is out at the stop and comes back with no key pressed
    Rig c;
    wait(c, 10);
    press(c, Key::Flt2);
    knob(c);
    wait(c, 2000);
    const auto kept = [&c] {
        MemSource src(c.sv.work);
        const std::unique_ptr<Project> on(new Project);
        int missing = 0;
        return readProject(src, c.sv.scratch, *on, c.sv.lib, &missing) && projectMark(*on) == projectMark(*c.pj);
    };
    ok(c.sv.keeps == 1 && kept(), "kept");
    c.sv.pulled = true;
    knob(c);
    wait(c, 2000);
    ok(!kept(), "pulled: the card has the song before the knob");
    c.sv.pulled = false;
    c.ui->cardNews(Toast::None);   // main.cpp, cardStartedAgain
    wait(c, 2000);
    ok(c.sv.keeps == 2 && kept(), "back in, hands off: the card has the song");
    c.ui->cardNews(Toast::None);
    wait(c, 2000);
    ok(c.sv.keeps == 2, "a card that has it is not written again");

    c.sv.recOn = true;
    shifted(c, Key::Rec);
    c.ui->turn(3, -100);   // BY HAND: at once, not at the first sound
    press(c, Key::Rec);
    ok(c.sv.recNow.state == REC_TAKING, "a take runs");
    press(c, Key::Flt2);
    ok(c.sv.recKeeps == 1, "off the screen: it is kept");
    knob(c);
    wait(c, 2000);
    ok(c.sv.keeps == 3 && kept(), "and so is the song");

    // a change that comes with the key's release, however long it was down
    press(c, Key::Lane);
    wait(c, 1000);
    c.ui->keyDown(Key::Mute);
    wait(c, 500);
    wait(c, 450);
    const int before = c.sv.keeps;
    const bool on = c.pj->sounds[c.ui->sel()].mute;
    c.ui->keyUp(Key::Mute);
    wait(c, 2000);
    ok(c.pj->sounds[c.ui->sel()].mute != on && c.sv.keeps == before + 1 && kept(),
       "MUTE let go after nearly a second: the lane is muted, and that is kept");

    c.ui->midiIn({midi::Type::ControlChange, 0, midi::ControlMap::kPunchCC, 99});
    wait(c, 2000);
    ok(c.sv.keeps == before + 2 && kept(), "a change over MIDI is kept once it rests");
    const int still = c.sv.keeps;
    knob(c);
    const uint32_t turned = c.sv.now;
    uint32_t first = 0;
    for (int i = 0; i < 60; ++i) {
        c.ui->midiIn({midi::Type::ControlChange, 0, midi::ControlMap::kPunchCC, (uint8_t)(60 + i % 2)});
        wait(c, 250);
        wait(c, 250);
        if (!first && c.sv.keeps != still) first = c.sv.now - turned;
    }
    ok(first && first < 6000 && c.sv.keeps - still >= 4 && c.sv.keeps - still <= 8,
       "a controller that never rests: the first keep after " + std::to_string(first) + " ms, " +
           std::to_string(c.sv.keeps - still) + " in 30 s");
    wait(c, 5000);
    const int after = c.sv.keeps;
    for (int i = 0; i < 10; ++i) {
        c.ui->midiIn({midi::Type::ControlChange, 0, midi::ControlMap::kPunchCC, 61});
        wait(c, 500);
    }
    ok(c.sv.keeps == after && !c.ui->unsaved() == !c.ui->edited(), "one that says the same again changes nothing");

    // a new song passes over a slot with somebody else's file in it; the player's own choice of slot does not move
    Rig o;
    wait(o, 10);
    o.sv.notOurs = 0;
    press(o, Key::File);
    while (o.ui->slot() >= 0) o.ui->turn(4, -1);
    shifted(o, Key::Ok);
    ok(o.sv.card[0].empty() && !o.sv.card[1].empty() && o.ui->slot() == 1, "saved to the next one: " + toast(o));
    while (o.ui->slot() > 0) o.ui->turn(4, -1);
    shifted(o, Key::Ok);
    ok(o.sv.card[0].empty() && has(toast(o), "SOMETHING ELSE"), "the slot the player is on: " + toast(o));
}

void demoIsOnTheShelf() {
    Rig r;
    wait(r, 10);
    press(r, Key::File);
    while (r.ui->slot() > kDemoRow) r.ui->turn(4, -1);
    press(r, Key::Ok);
    std::unique_ptr<Project> demo(new Project);
    makeDemo(*demo);
    ok(projectMark(*r.pj) == projectMark(*demo), "DEMO loads the demo set: " + name(r));
}

// A load starts on the first Ground, whatever Ground was playing; UNDO goes back to the Ground the song was left on
void loadsStartAtTheTop() {
    for (int row = kDemoRow; row <= 0; ++row)
        for (int ground = 1; ground < 4; ++ground) {
            if (row == kEmptyRow) continue;   // nothing in it to play
            Rig r;
            dealStarter(*r.pj, cardId("S01"), 0, true);
            r.sv.saveSlot(0, *r.pj);
            makeDemo(*r.pj);
            wait(r, 10);
            for (int i = 0; i < ground; ++i) press(r, Key::Right);
            ok(r.tp.pat == ground, "on Ground " + std::to_string(ground + 1));
            press(r, Key::File);
            toRow(*r.ui, row);
            press(r, Key::Ok);
            if (r.ui->asking()) press(r, Key::Ok);
            const std::string what = name(r) + " loaded from Ground " + std::to_string(ground + 1);
            ok(r.tp.pat == 0, what + " starts on its first");
            press(r, Key::Play);
            ok(r.tp.playing && !has(toast(r), "NOTHING TO PLAY"), what + " plays: " + toast(r));
            press(r, Key::Stop);
            press(r, Key::SongK);
            if (r.ui->asking()) press(r, Key::SongK);
            ok(r.tp.pat == ground, what + ", and UNDO goes back to where the other was left");
        }
}

// After one UNDO, if the press loaded another song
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
                        while (r.ui->slot() > kNewRow) r.ui->turn(4, -1);
                        press(r, Key::Ok);
                        tapNotes(r);
                        press(r, Key::Lane);
                        if (playing) press(r, Key::Play);   // from HOME: on another song's row PLAY loads that one
                        const ViewRow& row = viewOf((Place)v);
                        if ((Place)v != Place::Home) press(r, row.key);
                        if (f >= r.ui->faces()) break;
                        for (int i = 0; i < f; ++i) press(r, Key::Right);
                        if ((Place)v == Place::Memory)
                            for (int i = 0; i < 40 && r.ui->slot() < 0; ++i) r.ui->turn(4, 1);
                        const std::vector<uint8_t> card = r.sv.card[0];
                        if (sh) shifted(r, (Key)k);
                        else press(r, (Key)k);
                        ++presses;
                        // a tape gives it a name of its own
                        const bool saved = !r.ui->edited() && r.ui->loadedSlot() >= 0 && !nameOfFirmware(r.pj->name);
                        // PLAY on a tape: UNDO of a whole song asks first while it plays
                        if (!saved && name(r) != "PORCH LIGHT" && r.tp.playing) press(r, Key::Stop);
                        if (!saved && name(r) != "PORCH LIGHT") press(r, Key::SongK);
                        const bool kept =
                            (name(r) == "PORCH LIGHT" || !nameOfFirmware(r.pj->name)) && r.sv.card[0] == card;
                        ok(kept,
                           std::string(row.name) + " face " + std::to_string(f + 1) + ": key " + std::to_string(k) +
                               (sh ? " with SHIFT" : "") + " loses a song");
                    }
    printf("%d single presses\n", presses);
}

}   // namespace

void emptyGroundSaysSo() {
    Rig r;
    makeNewProject(*r.pj);
    const auto lands = [&] {   // the sequencer's part: the Ground queued is the one that plays
        if (r.tp.nextPat >= 0) {   // (none is queued in an empty song)
            r.tp.pat = (uint8_t)r.tp.nextPat;
            r.tp.nextPat = -1;
            r.tp.patChanges = r.tp.patChanges + 1;
        }
        wait(r, 10);
    };
    press(r, Key::Play);
    ok(has(toast(r), "NOTHING TO PLAY"), "a song with no step in any Ground: " + toast(r));
    press(r, Key::Right);
    lands();
    ok(!has(toast(r), "YOUR MUSIC"), "and there is none elsewhere to name: " + toast(r));
    press(r, Key::Stop);
    press(r, Key::Left);
    dealStarter(*r.pj, cardId("S01"), 0, true);
    for (int g = 1; g < kGrounds; ++g) makeGround(r.pj->grounds[g]);   // its first part alone
    press(r, Key::Play);
    press(r, Key::Right);
    ok(r.ui->waiting().ground < 0 && r.tp.nextPat < 0 && has(toast(r), "NO MUSIC PAST HERE"),
       "the right arrow while it plays never brings silence: " + toast(r));
    r.ui->keyDown(Key::Lane);
    r.ui->layerDown(1);
    wait(r, 60);
    r.ui->layerUp(1);
    r.ui->keyUp(Key::Lane);
    wait(r, 60);
    ok(r.tp.nextPat == 1, "its own key goes there");
    lands();
    ok(has(toast(r), "GROUND 2 IS EMPTY, YOUR MUSIC IS IN 1"), "as the music stops: " + toast(r));
    wait(r, 20000);
    ok(has(toast(r), "GROUND 2 IS EMPTY"), "it stays until the next press: " + toast(r));
    press(r, Key::Stop);
    press(r, Key::Play);
    ok(has(toast(r), "GROUND 2 IS EMPTY, YOUR MUSIC IS IN 1"), "PLAY there says the same: " + toast(r));
    press(r, Key::Left);
    lands();
    ok(!has(toast(r), "EMPTY"), "the left arrow brings the beat back: " + toast(r));
    for (Sound& s : r.pj->sounds) s.mute = 1;
    press(r, Key::Stop);
    press(r, Key::Play);
    ok(!has(toast(r), "EMPTY"), "a Ground with every lane muted is not called empty: " + toast(r));
}

// A changed song is loaded over, the new one changed as well, and the plug is pulled
void aLoadAndThePlug() {
    Rig r;
    wait(r, 10);
    press(r, Key::File);
    press(r, Key::Ok);
    press(r, Key::File);
    shifted(r, Key::Ok);
    ok(r.ui->loadedSlot() == 0 && !r.ui->edited(), "(a song of one's own)");
    tapNotes(r);
    const uint32_t beat = projectMark(r.ui->clean());
    const std::string first = name(r);
    press(r, Key::File);
    toRow(*r.ui, kNewRow + 5);
    press(r, Key::Ok);
    ok(name(r) != first, "(another one)");
    tapNotes(r);
    wait(r, 2000);
    Rig b;
    for (int i = 0; i < kCardSlots; ++i) {
        b.sv.card[i] = r.sv.card[i];
        b.sv.left[i] = r.sv.left[i];
    }
    MemSource src(r.sv.work);
    int missing = 0;
    ok(!r.sv.work.empty() && readProject(src, b.sv.scratch, *b.pj, b.sv.lib, &missing) && name(b) == name(r),
       "the next day starts on the second");
    b.ui->startedOn(r.sv.workAt);
    wait(b, 10);
    press(b, Key::File);
    toRow(*b.ui, 0);
    press(b, Key::Ok);
    ok(name(b) == first && projectMark(*b.pj) == beat && b.ui->edited(),
       "and the first one's tape has its beat: " + toast(b));
    // the second one, a Starter with the player's notes, has a tape of its own by now; the DEMO with a knob turned has
    // not
    press(b, Key::File);
    toRow(*b.ui, kDemoRow);
    press(b, Key::Ok);
    b.ui->turn(1, 3);
    wait(b, 2000);
    press(b, Key::File);
    toRow(*b.ui, 1);
    press(b, Key::Ok);
    wait(b, 2000);
    ok(!nameOfFirmware(b.pj->name) && b.pj->name != first &&
           !memcmp(b.pj->grounds, r.ui->clean().grounds, sizeof(b.pj->grounds)) && !b.ui->edited() &&
           b.sv.card[2].empty(),
       "a song nobody saved, the next day: " + name(b));
}

int main() {
    projectFileInit();   // as main() does at start-up
    slicerInit();
    playTheManual();
    playTheSite();
    undoAndSave();
    undoLeavesTheCard();
    powerOff();
    aLoadAndThePlug();
    demoIsOnTheShelf();
    playingIsNotEditing();
    loadsStartAtTheTop();
    noSinglePressLosesASong();
    emptyGroundSaysSo();
    ok(gLateAllocs == 0,
       "a press took memory after start-up: " + std::to_string(gLateAllocs) + " times, " + std::to_string(gLateBytes) +
           " bytes");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
