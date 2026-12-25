// A board session that runs by itself (board/Session.h): which run a start goes on with, and the view tour, walked on the host panel.
#include "board/Session.h"
#include "board/SessionParts.h"
#include "board/SessionViews.h"

#include <map>
#include <set>
#include <string>
#include <vector>

#include "app/ScreenStates.h"
#include "app/ProjectFile.h"
#include "engines/Grain.h"
#include "engines/Modal.h"
#include "worlds/Registry.h"
#include "worlds/Switchyard.h"

static int bad = 0, checks = 0;
static void check(bool good, const std::string& what) {
    ++checks;
    if (!good) { ++bad; printf("FAILED: %s\n", what.c_str()); }
}

static void plans() {
    using namespace board;
    const SessionRun runs[] = {{"hand", 520, SessionScene::Kept, 1, LoadByHand, 9}, {"drill", 520, SessionScene::Kept, 1, LoadCrashDrill, 9}, {"last", 520, SessionScene::Demo, 1, LoadNone, 9}};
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
        parts.push_back({t.name(), t.turning(), r.ui->place(), (r.ui->wholeMix() ? wholeFaceOf(r.ui->keyPlace(), r.ui->face()) : faceOf(r.ui->place(), r.pj->sounds[r.ui->part()].engine, r.ui->face())).name, std::string(c[0].label.c_str()) + "," + c[2].label.c_str() + "," + c[5].label.c_str() + "," + c[7].label.c_str(), r.sv.now - from});
        from = r.sv.now;
    }
    check(t.done() && (int)parts.size() == 2 * board::ViewTour::count(kind), "the tour ends, two parts a view");
    return parts;
}

// K9's parts, played: `seen` looks at the panel as each part ends
struct PartSeen { std::string name, song, toast; Place place; int lanesOn; bool playing, kitOn, asSong; int effects, reverb; std::string face; int doors, bows; core::UnitId fx; int categories = 0, rows = 0; std::set<core::UnitId> engines = {}; };
static std::vector<PartSeen> playParts(Rig& r, board::PartTour::Kind kind) {
    r.ui->startedOn({kDemoRow, 0});
    r.sv.now += 5000;
    r.ui->tick();
    r.play(400);
    board::PartTour t(kind);
    std::vector<PartSeen> out;
    std::string said;
    int doors = 0;   // of SWITCHYARD, held at once
    std::set<int> categories, rows;   // of SOUNDS: those the list was on
    std::set<core::UnitId> engines;   // that the lane under the hands was on
    for (int i = 0; i < 1000000 && !t.done(); ++i) {
        if (r.tp.playing) r.play(8); else { r.sv.now += 21; r.ui->tick(); }
        const bool over = t.step(*r.ui, *r.pj, r.tp, r.sv.now);
        r.ui->midiKnobs();   // (the main loop's: the pedal)
        if (const char* w = r.ui->toast()) if (said.find(w) == std::string::npos) said += std::string(w) + "; ";
        worlds::SlotView v;
        int slot;
        uint8_t channel;
        if (r.ui->place() == Place::World && r.ui->worldView(v, slot, channel) && v.hand.let == worlds::Hand::kHeld) doors = std::max(doors, v.hand.count());
        if (r.ui->place() == Place::File) { categories.insert(r.ui->browseCat()); rows.insert(r.ui->browseIdx()); }
        engines.insert(r.pj->sounds[r.ui->part()].engine);
        if (!over) continue;
        int on = 0;
        int effects = 0, bows = 0;
        for (const Sound& s : r.pj->sounds) {
            on += !s.mute;
            for (const fx::lane::Record& k : s.slots.rec) effects += k.effect != core::kNoUnit;
            bows += s.engine == core::unit::Bow;
        }
        out.push_back({t.name(), r.pj->name, said, r.ui->place(), on, r.tp.playing != 0, r.ui->browseKitOn() >= 0, r.tp.songPlaying != 0, effects, r.pj->fx.reverb[kFxParams], r.ui->onKnock() ? "KNOCK" : r.ui->onFinds() ? "FINDS" : "", doors, bows, r.pj->sounds[0].slots.rec[0].effect, (int)categories.size(), (int)rows.size(), engines});
        printf("part %-26s song %-14s place %d, %d lanes on, playing %d, as a song %d | %s\n", t.name(), r.pj->name, (int)r.ui->place(), on, r.tp.playing, r.tp.songPlaying, said.substr(0, 300).c_str());
        said.clear();
        engines.clear();
        categories.clear();
        rows.clear();
        doors = 0;
    }
    check(t.done() && (int)out.size() == board::PartTour::count(kind), "every part ends");
    for (const PartSeen& p : out) check(p.playing || p.name == "ROUND", p.name + " still plays at its end");
    return out;
}

// The hands at random (board/RandomHands.h), a card's whole hour: they get to the pages, the songs and the knock, the song stays whole, nothing
// stays held, and the same seed does the same again.
static void hands() {
    std::map<int, int> places;
    std::map<std::string, int> songs;
    int knocks = 0, finds = 0, takes = 0, playing = 0, looks = 0;
    std::vector<uint32_t> did[3];   // count-ok: played twice, and the others
    std::string last[3];            // count-ok: played twice, and the others
    constexpr int kRuns = 6, kFirst[] = {80, 80, 60, 70, 90, 100, 110};   // count-ok: K17's runs, one of them twice
    for (int run = 0; run < kRuns + 1; ++run) {
        Rig r;
        r.ui->startedOn({kDemoRow, 0});
        r.key(Key::Play);
        board::PartTour t(board::PartTour::Random, kFirst[run]);
        for (int i = 0; i < 1000000 && !t.done(); ++i) {
            if (r.tp.playing) r.play(8); else { r.sv.now += 21; r.ui->tick(); }
            const bool over = t.step(*r.ui, *r.pj, r.tp, r.sv.now);
            ++looks;
            playing += r.tp.playing != 0;
            ++places[(int)r.ui->place()];
            ++songs[r.pj->name];
            knocks += r.ui->onKnock();
            finds += r.ui->onFinds();
            takes += r.ui->recOn();
            if (over) {
                check(std::string(t.name()) == "HANDS " + std::to_string(kFirst[run] + t.at()), std::string(t.name()) + " says its seed");
                check(!r.ui->shift() && !r.tp.fill, std::string(t.name()) + " leaves no key down");
                static Project was;
                was = *r.pj;
                sanitize(*r.pj);
                check(memcmp((const void*)&was, (const void*)r.pj, sizeof(Project)) == 0, std::string(t.name()) + " leaves the song whole");
                did[std::min(run, 2)].push_back(t.presses());
            }
        }
        last[std::min(run, 2)] = r.pj->name;
        check(t.done(), "every part ends");
    }
    check(did[0] == did[1] && last[0] == last[1], "the same seeds, the same hands");
    printf("hands: %zu places, %zu songs, knock %d, FINDS %d, takes %d, playing %d of %d, %u presses and turns in the first minute\n", places.size(), songs.size(), knocks, finds, takes, playing, looks, did[0].empty() ? 0 : did[0][0]);
    check(places.size() >= 12 && songs.size() >= 5, "they get to the pages and to other songs");   // count-ok: of 15 places
    check(knocks && finds && takes, "to the knock, to FINDS and to a take");
    check(playing > looks / 2, "and the song mostly plays");
}

int main() {
    plans();
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Songs)) check(p.song == p.name && p.lanesOn == kLanes, p.name + " is the song that plays, every lane on");
    }
    for (const auto kind : {board::PartTour::Vending, board::PartTour::Mirror}) {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, kind)) check(p.song == p.name && p.lanesOn == kLanes, p.name + " is the song that plays, every lane on");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        const std::vector<PartSeen> parts = playParts(r, board::PartTour::Slots);
        int dearest = 0;
        for (int i = 0; i < (int)parts.size(); ++i) {
            int held = 0;
            for (int l = 0; l < kLanes; ++l) for (const fx::lane::Record& k : board::slotLoad(i, l).rec) held += k.effect != core::kNoUnit && fx::lane::find(k.effect);
            check(parts[i].playing && held <= cap::kLaneFxRunning && (held == 0) == (parts[i].name.rfind("NO SLOTS", 0) == 0), parts[i].name + ": plays, and holds what a song may");
            dearest = std::max(dearest, held);
        }
        check(dearest == kLanes, "ten lanes with an effect each");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Twelve)) check(p.song == p.name && p.lanesOn == kLanes && p.effects >= cap::kLaneFxRunning, p.name + " plays, every lane on, with " + std::to_string(p.effects) + " effects");
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        const std::map<std::string, int> model = {{"PLATE", 1}, {"PLATE, STOP AND PLAY", 1}, {"ROOM", 2}, {"CLOUD", 4}, {"PLATE SIZE", 1}, {"PLATE, ROOM, CLOUD", 4}};
        for (const PartSeen& p : playParts(r, board::PartTour::Reverbs)) check(p.reverb == model.at(p.name), p.name + " ends on model " + std::to_string(p.reverb));
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Hands)) {
            const bool temp = p.name.find(" TEMP") != std::string::npos;
            check(p.name.rfind(p.song, 0) == 0 && p.lanesOn == kLanes && p.place == Place::Body, p.name + ": its own song, on a sound page");
            check(temp == (p.toast.find("TEMP") != std::string::npos), p.name + " says " + p.toast);
        }
    }
    {   // each effect's place, open over the song that plays; then the new pages
        Rig r;
        makeDemo(*r.pj);
        std::set<core::UnitId> places;
        for (const PartSeen& p : playParts(r, board::PartTour::NewFx)) {
            if (fx::lane::find(p.fx)) places.insert(p.fx);
            check(p.song == "VENDING MACHINE" && p.lanesOn == kLanes && p.place == Place::Fx && p.playing, p.name + ": the lane's FX page, over the song");
        }
        check((int)places.size() == fx::lane::count(), std::to_string(places.size()) + " effects have been looked at, of " + std::to_string(fx::lane::count()));
        for (const PartSeen& p : playParts(r, board::PartTour::NewPages)) {
            if (p.name.rfind("STEP", 0) == 0) check(p.place == Place::Step && p.song == "RUSH HOUR" && p.playing, p.name + ": STEP, over a song that plays");
            else check(p.face == (p.name == "KNOCK" ? "KNOCK" : "FINDS"), p.name + " opens " + p.face);
        }
        for (const PartSeen& p : playParts(r, board::PartTour::NewWorld)) {
            int riders = 0, depots = 0;
            for (const LaneHead& h : r.pj->grounds[0].lanes) riders += rideOf(h) != 0;
            for (const WorldSetup& w : r.pj->grounds[0].worlds) depots += w.type == core::unit::Switchyard;
            check(p.name.rfind(p.song, 0) == 0 && p.lanesOn == kLanes && p.place == Place::World, p.name + ": its own song, on the WORLD page");
            const uint8_t cut = r.pj->grounds[0].worlds[r.ui->face()].knobs[2];   // count-ok: CUT
            if (p.name.find("DOORS") != std::string::npos) check(cut >= 96, p.name + ": CUT at " + std::to_string(cut));   // count-ok: its last stop, 1/32
            check(depots == 1 && riders >= 3, p.name + ": " + std::to_string(riders) + " lanes ride");
            if (p.name.find("DOORS") != std::string::npos) check(p.doors == 3, p.name + ": " + std::to_string(p.doors) + " held at once");
        }
        const WorldSetup& w = r.pj->grounds[0].worlds[r.ui->face()];
        check(w.type == core::unit::Switchyard && memcmp(w.knobs, worlds::switchyard::kPreset[worlds::switchyard::kShiftChange].knobs, sizeof w.knobs) != 0, "the depot's page is the one that is open, and its knobs were turned");
    }
    {   // SOUNDS with a full card: the list moves in each part, through every folder in the second
        Rig r;
        fillCard(*r.lib, r.paths, app::kMaxSamples - r.lib->count, false);
        const int folders = r.lib->catCount;
        for (const PartSeen& p : playParts(r, board::PartTour::Lists)) {
            const bool all = p.name == "SOUNDS, CATEGORIES";
            check(p.place == Place::File && p.song == "RUSH HOUR" && r.pj->sounds[r.ui->part()].engine == core::unit::Sampler, p.name + ": SOUNDS, on a lane that plays a sample");
            check(all ? p.categories == folders : p.rows > 50, p.name + ": " + std::to_string(p.categories) + " of " + std::to_string(folders) + " categories, " + std::to_string(p.rows) + " rows");   // count-ok: a sweep of sixty
        }
    }
    {   // songs saved and loaded while one plays: each press does its work, and the song goes on
        Rig r;
        r.sv.canKeepPlaying = true;
        makeDemo(*r.pj);
        playParts(r, board::PartTour::Opens);   // (K18's order: its song is in slot 1 when the next run saves there)
        SlotInfo si;
        check(r.ui->slotInfo(0, si) && !strcmp(si.name, "DEMO"), "PROJECTS first, then a song saved");
        makeDemo(*r.pj);
        const std::vector<PartSeen> parts = playParts(r, board::PartTour::Saves);
        for (const PartSeen& p : parts) {
            const bool keep = p.name == "KEPT WHILE IT PLAYS";
            check(p.playing && (keep || p.place == Place::Memory), p.name + ": plays, on PROJECTS");
            if (p.name.rfind("SAVE ", 0) == 0) check(p.name == "SAVE " + p.song, p.name + ": saved " + p.song);
            if (p.name.rfind("LOAD ", 0) == 0) check(p.song == "KITE SEASON" || p.song == "VENDING MACHINE", p.name + ": " + p.song);
        }
        const auto named = [&](int slot, const char* name) { return r.ui->slotInfo(slot, si) && !strcmp(si.name, name); };
        check(r.sv.playKeeps > 0 && named(0, "KITE SEASON") && named(1, "VENDING MACHINE"), "a keep, and two songs on the card, one over what was there");
        check(!r.sv.left[0].empty() && !r.sv.left[1].empty(), "both were left with changes");
        check(named(2, "KITE SEASON 2") && named(5, "KITE SEASON 5"), "and Starters with new notes are in the four slots after them");
    }
    {   // every synth lane on the engine the part names
        Rig r;
        makeStressProject(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::NewEngine)) {
            const int want = p.name == "SYNTHS ON PIPE" || p.name == "FERRY REEL" || p.name == "TYPE, EVERY ENGINE" ? 0 : 6;   // (the host has no card kits, so FERRY REEL's own sounds are not there)
            check(p.bows >= want && (p.name != "FERRY REEL" || p.song == p.name), p.name + ": " + std::to_string(p.bows) + " lanes on BOW, on " + p.song);
            if (p.name != "TYPE, EVERY ENGINE") continue;
            for (int k = 0; k < presetEngineCount(); ++k) check(p.engines.count(presetEngineAt(k)) == 1, p.name + ": the lane plays " + engineName(presetEngineAt(k)));
            check(p.engines.count(core::unit::Sampler) == 1 && p.place == Place::File && p.playing, p.name + ": and a sample, on SOUNDS, over the song");
        }
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        playParts(r, board::PartTour::Retune);
        int modal = 0;
        bool within = true;
        for (const Sound& s : r.pj->sounds) {
            if (s.engine != core::unit::Modal) continue;
            ++modal;
            for (int k = 0; k < engines::modal::kDesc.nParams; ++k) within = within && s.params[k] >= engines::modal::kDesc.params[k].lo && s.params[k] <= engines::modal::kDesc.params[k].hi;
        }
        check(modal >= 6 && within, std::to_string(modal) + " lanes on MODAL, every knob inside its range");
    }
    {
        Rig r;
        board::makeChordsScene(*r.pj);
        int want = 0;
        for (const PartSeen& p : playParts(r, board::PartTour::Chords)) { want = p.name[0] - '0'; check(p.lanesOn == want + kLanes - 6, p.name + " are on"); }
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        const auto said = [](const PartSeen& p, const char* what) { check(p.toast.find(what) != std::string::npos, p.name + " says " + what + ": " + p.toast); };
        for (const PartSeen& p : playParts(r, board::PartTour::Moves)) {
            if (p.name.find("SIZE") != std::string::npos) check(p.place == Place::Mix, p.name + " is on MIX");
            if (p.name == "PUNCH TAPE") said(p, "TEMP");
            if (p.name == "CARDS") for (int k = 0; k < board::kDearCards; ++k) said(p, (std::string(deckCard(board::kDearCard[k])->name) + " AT THE BAR").c_str());
            if (p.name == "PRESETS SCROLLED") check(p.place == Place::File, "the presets' page");
            if (p.name == "KITS") { said(p, "BELL TOWER ON"); check(p.kitOn, "a kit is on"); }
            if (p.name == "SONGS LOADED AND UNDONE") { said(p, "WARP AND WEFT LOADED"); said(p, "UNDONE: LOAD OF WARP AND WEFT"); }
            if (p.name == "ROUND") { said(p, "SONG FROM SLOT 1"); said(p, "END OF SONG"); }
            if (p.name == "SIX KNOBS PLAYED BACK") { said(p, "CHANGES KEPT"); check(p.asSong && r.pj->moves.n > 0, "knobs are in the song"); }
        }
    }
    {
        Rig r;
        board::makeAtOnceScene(*r.pj);
        check(r.pj->moves.n == 2 * cap::kSongKnobs, "a glide for every knob a song can hold");
        for (const PartSeen& p : playParts(r, board::PartTour::AtOnce)) {
            check(p.asSong && p.lanesOn == kLanes, p.name + " plays as a song, every lane on");
            check(r.tp.knobs.n == cap::kSongKnobs, p.name + ": the song moves " + std::to_string(r.tp.knobs.n) + " knobs");
        }
        check(r.tp.temp.pedal && r.tp.temp.n == cap::kTempEdits, "the pedal holds " + std::to_string(r.tp.temp.n) + " knobs");
    }
    {
        Rig r;
        board::makeEnginesScene(*r.pj);
        const char* const faces[] = {"EXCITE", "BODY", "EXCITE", "BODY", "EXCITE", "BODY", "EXCITE", "BODY", "CLOUD", "BODY", "EXCITE", "OSC", "FILTER 2", "SAMPLE", "FILTER", "COLOUR", "MOVERS", "EFFECT A", "EFFECT B", "EFFECT A", "SOURCE", "NOTES", "STEPS", "MIX", "HAND", "OSC 2", "GRIT", "MORE", "SLICE", "SOURCE", "SOUNDS"};
        const std::vector<Part> parts = walk(r, board::ViewTour::Engines);
        for (size_t i = 0; i < parts.size(); ++i) check(parts[i].face == faces[i / 2], parts[i].name + " opens " + parts[i].face);
        const auto knobsOf = [&](const char* name) { for (const Part& p : parts) if (p.name == name) return p.knobs; return std::string(); };
        check(knobsOf("SEND A").rfind("TIME,", 0) == 0 && knobsOf("SEND B").rfind("SIZE,", 0) == 0, "each send on its own row");
        check(knobsOf("SOURCE OF A WORLD") != knobsOf("SOURCE"), "a world plays that lane: " + knobsOf("SOURCE OF A WORLD"));
        check(knobsOf("CHORUS").rfind("RATE,", 0) == 0, "the chorus is slot A's: " + knobsOf("CHORUS"));
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        for (const Part& p : walk(r, board::ViewTour::Views)) check(p.place != Place::Home || p.name == "HOME", p.name + " opens a page on the full mix too");
        check(r.tp.playing, "and it still plays");
    }
    for (const bool up : {false, true}) {   // K10: one GRAIN lane, struck on every step
        Rig r;
        board::makeGrainScene(*r.pj, up);
        r.ui->startedOn({kDemoRow, 0});
        r.key(Key::Play);
        int most = 0;
        for (int i = 0; i < 200; ++i) { r.play(8); int v = 0; for (int p = 0; p < kSounds; ++p) v += r.pj->sounds[p].mute ? 0 : 1; most = v > most ? v : most; }
        const Sound& s = r.pj->sounds[0];
        check(most == 1 && s.engine == core::unit::Grain && r.tp.playing, "one GRAIN lane plays alone");
        check(s.params[engines::grain::DENSITY] == 1000 && s.params[engines::grain::TUNE] == (up ? 120 : 0), "as dense as it goes, at the pitch its name says");
    }
    {
        Rig r;
        board::makeViewsScene(*r.pj);
        const Place want[] = {Place::Home, Place::Body, Place::Excite, Place::Body, Place::Mix, Place::Mix, Place::World};
        const std::vector<Part> parts = walk(r, board::ViewTour::Views);
        const char* const knobs[] = {"TEMPO,ENERGY,LEVEL,FILTER", "CUTOFF,", "SRC A,", "TUNE,", "PUSHED BY,FOLLOW", "LEVEL 7,LOW 7", "WORLD,"};   // the page each view is there for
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
            const worlds::WorldDesc* d = worlds::atPlace(++seen);   // (one that gives an order has no hits: no lane plays it)
            check(r.pj->grounds[0].worlds[0].type == d->id && (d->ride || (l.source == SRC_WORLD && l.world == 0)), std::string(t.name()) + " is the one playing");
        }
        check(seen == worlds::places(), "every world");
    }
    hands();
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
