// A board session that runs by itself (board/Session.h), walked on the host panel.
#include "board/CardTimes.h"
#include "board/Cards.h"
#include "board/Session.h"
#include "board/SessionParts.h"
#include "board/SessionViews.h"

#include <math.h>

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/ScreenStates.h"
#include "app/ProjectFile.h"
#include "app/SongNames.h"
#include "audio/Instrument.h"
#include "engines/Amp.h"
#include "engines/Fm.h"
#include "engines/Modal.h"
#include "engines/String.h"
#include "worlds/Registry.h"
#include "worlds/Switchyard.h"

static int bad = 0, checks = 0;
static void check(bool good, const std::string& what) {
    ++checks;
    if (!good) {
        ++bad;
        printf("FAILED: %s\n", what.c_str());
    }
}

static void plans() {
    using namespace board;
    const SessionRun runs[] = {{"hand", 520, SessionScene::Kept, 1, LoadByHand, 9},
                               {"drill", 520, SessionScene::Kept, 1, LoadCrashDrill, 9},
                               {"last", 520, SessionScene::Demo, 1, LoadNone, 9}};
    const auto is = [&](const char* text, bool drilling, int index, int skipped, bool again) {
        const RunPlan p = planRun(text, runs, 3, drilling);
        check(p.index == index && p.skipped == skipped && p.again == again,
              std::string(text) + (drilling ? " (drilling)" : ""));
    };
    is("K8", false, 0, -1, false);
    is("K8 next=0\r\n", false, 0, -1, false);   // a person's run after a power cut: the same one
    is("K8 next=1\r\n", false, 1, -1, false);
    is("K8 next=2 running=1\r\n", true, 1, -1, true);   // the drill's own restart
    is("K8 next=2 running=1\r\n", false, 2, 1, false);   // a power cycle, or a crash after the last drilled one
    is("K8 next=3 running=2\r\n", true, 3, 2, false);   // a run that hung is skipped whatever the drill left
    is("K8 next=3 running=2\r\n", false, 3, 2, false);
    is("K8 done\r\n", false, 3, -1, false);
}

struct Part {
    std::string name;
    bool turning;
    Place place;
    std::string face, knobs;
    uint32_t ms;
};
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
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        parts.push_back({t.name(), t.turning(), r.ui->place(),
                         (r.ui->wholeMix() ? wholeFaceOf(r.ui->keyPlace(), r.ui->face())
                                           : faceOf(r.ui->place(), r.pj->sounds[r.ui->part()].engine, r.ui->face()))
                             .name,
                         std::string(c[0].label.c_str()) + "," + c[2].label.c_str() + "," + c[5].label.c_str() + "," +
                             c[7].label.c_str(),
                         r.sv.now - from});
        from = r.sv.now;
    }
    check(t.done() && (int)parts.size() == 2 * board::ViewTour::count(kind), "the tour ends, two parts a view");
    return parts;
}

// `seen` looks at the panel as each part ends.
struct PartSeen {
    std::string name, song, toast;
    Place place;
    int lanesOn;
    bool playing, kitOn, asSong;
    int effects, reverb;
    int doors, bows;
    core::UnitId fx;
    int categories = 0, rows = 0;
    std::set<core::UnitId> engines = {};
    int keys = 0, lit = 0, worlds = 0, running = 0, homes = 0, live = 0;
    bool varied = false;
    int heard = 0;
    core::UnitId lastFx = {};
};
static std::vector<PartSeen> playParts(Rig& r, board::PartTour::Kind kind) {
    static Project other;   // as on the board: a song loaded while one plays waits for the bar
    r.tp.song.other = &other;
    static Kit home, staged;   // and a song's slot brings its kit
    if (kind == board::PartTour::Newest) {
        r.tp.songKit.home = &home;
        r.tp.kit.staged = &staged;
    }
    r.ui->startedOn({kDemoRow, 0});
    r.sv.now += 5000;
    r.ui->tick();
    r.play(400);
    board::PartTour t(kind);
    std::vector<PartSeen> out;
    std::string said;
    int doors = 0;
    std::set<core::UnitId> worldsSeen;
    int keys = 0, lit = 0;
    int running = 0, homes = 0;
    std::set<int> categories, rows;
    bool varied = false;
    std::set<core::UnitId> engines;
    for (int i = 0; i < 1000000 && !t.done(); ++i) {
        if (r.tp.playing) r.play(8);
        else {
            r.sv.now += 21;
            r.ui->tick();
        }
        const bool over = t.step(*r.ui, *r.pj, r.tp, r.sv.now);
        varied |= (r.ui->browse().varied() != 0);
        r.ui->midiKnobs();
        r.ui->settle();
        if (const char* w = r.ui->toast())
            if (said.find(w) == std::string::npos) said += std::string(w) + "; ";
        worlds::SlotView v;
        int slot;
        uint8_t channel;
        if (r.ui->place() == Place::World && r.ui->worldView(v, slot, channel) && v.hand.let == worlds::Hand::kHeld)
            doors = std::max(doors, v.hand.count());
        if (r.ui->place() == Place::World && worlds::find(r.pj->grounds[0].worlds[r.ui->face()].type))
            worldsSeen.insert(r.pj->grounds[0].worlds[r.ui->face()].type);
        int now = 0;
        for (const uint32_t w : r.tp.worldRuns) now += (w & 0xffffu) != core::kNoUnit;
        running = std::max(running, now);
        homes = std::max(homes, __builtin_popcount(r.tp.temp.worlds));
        if (r.ui->keysOn()) {
            keys = std::max(keys, __builtin_popcount(r.ui->keysDown()));
            lit = std::max(lit, __builtin_popcount(r.ui->keysLit()));
        }
        if (r.ui->place() == Place::File) {
            categories.insert(r.ui->browseCat());
            rows.insert(r.ui->browseIdx());
        }
        engines.insert(r.pj->sounds[r.ui->part()].engine);
        if (!over) continue;
        int on = 0;
        int effects = 0, bows = 0;
        for (const Sound& s : r.pj->sounds) {
            on += !s.mute;
            for (const fx::lane::Record& k : s.slots.rec) effects += k.effect != core::kNoUnit;
            bows += s.engine == core::unit::Bow;
        }
        out.push_back({t.name(),
                       r.pj->name,
                       said,
                       r.ui->place(),
                       on,
                       r.tp.playing != 0,
                       r.ui->browseKitOn() >= 0,
                       r.tp.songPlaying != 0,
                       effects,
                       r.pj->fx.reverb[kFxParams],
                       doors,
                       bows,
                       r.pj->sounds[0].slots.rec[0].effect,
                       (int)categories.size(),
                       (int)rows.size(),
                       engines,
                       keys,
                       lit,
                       (int)worldsSeen.size(),
                       running,
                       homes,
                       (int)std::count_if(std::begin(r.pj->sounds), std::end(r.pj->sounds),
                                          [](const Sound& s) { return s.engine == core::unit::Live; })});
        out.back().heard = r.pj->hears;
        out.back().varied = varied;
        out.back().lastFx = r.pj->sounds[kSounds - 1].slots.rec[0].effect;
        varied = false;
        worldsSeen.clear();
        printf("part %-26s song %-14s place %d, %d lanes on, playing %d, as a song %d | %s\n", t.name(), r.pj->name,
               (int)r.ui->place(), on, r.tp.playing, r.tp.songPlaying, said.substr(0, 300).c_str());
        said.clear();
        engines.clear();
        categories.clear();
        rows.clear();
        doors = keys = lit = running = homes = 0;
    }
    check(t.done() && (int)out.size() == board::PartTour::count(kind), "every part ends");
    for (const PartSeen& p : out) check(p.playing || p.name == "ROUND", p.name + " still plays at its end");
    return out;
}

// What stays on the card from run to run, and from one play of the card's table to the next.
struct Slots {
    std::vector<uint8_t> card[kCardSlots], before[kCardSlots], left[kCardSlots];
    Kit kitRoom[cap::kKitBank];
    KitBank kits;
    Slots() { kits.init(kitRoom, cap::kKitBank); }
    void into(HostServices& sv) const {
        std::copy(std::begin(card), std::end(card), sv.card);
        std::copy(std::begin(before), std::end(before), sv.before);
        std::copy(std::begin(left), std::end(left), sv.left);
        sv.kitBank = kits;
        sv.hasKits = true;
    }
    void from(const HostServices& sv) {
        std::copy(std::begin(sv.card), std::end(sv.card), card);
        std::copy(std::begin(sv.before), std::end(sv.before), before);
        std::copy(std::begin(sv.left), std::end(sv.left), left);
        kits = sv.kitBank;
    }
    int full() const {
        return (int)std::count_if(std::begin(card), std::end(card), [](const auto& c) { return !c.empty(); });
    }
};

// A part of a card's run, as it ended.
struct Ended {
    std::string name, said, song;
    bool waited = false, done = true;   // a save waited for the card's check; what the part times took place
    uint32_t ms = 0;
    int trials = 0, told = 0;
};
// A run of the card on the panel, with the part of board/CardTimes.h that the hands meet: its files, the check that a
// save waits for, and the end of what it waits for. The files themselves: tests/storage/test_card.cpp.
static std::vector<Ended> playRun(board::PartTour::Kind kind, int first, bool kept, Slots& slots) {
    using board::CardTimes;
    Rig r;
    if (!kept) makeDemo(*r.pj);
    slots.into(r.sv);
    r.sv.canKeepPlaying = kept;
    static std::deque<std::string> room;
    static std::deque<std::string> paths;
    fillCard(*r.lib, paths, 400, false);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    static HostServices* card;
    card = &r.sv;
    r.lib->onCard = [](const char* path) {
        for (const std::string& f : card->moreFiles)
            if (!strcasecmp(f.c_str(), path + (*path == '/'))) return true;
        return false;
    };
    static Project other;
    r.tp.song.other = &other;
    static Kit home, staged;
    r.tp.songKit.home = &home;
    r.tp.kit.staged = &staged;
    r.ui->startedOn({kDemoRow, 0});
    r.sv.now += 5000;
    r.ui->tick();
    r.play(400);

    const auto inFolder = [](const char* rest) { return std::string(CardTimes::kFolder) + "/" + rest; };
    const auto there = [&](const std::string& path) {
        return std::count(r.sv.moreFiles.begin(), r.sv.moreFiles.end(), path) != 0;
    };
    const auto own = [&] {
        int n = 0;
        for (const Sound& s : r.pj->sounds) {
            const char* const path = s.engine == core::unit::Sampler ? r.lib->items[s.params[0]].path : nullptr;
            n += path && !strncmp(path, "_TIMES/", 7);
        }
        return n;
    };
    board::PartTour t(kind, first);
    std::vector<Ended> out;
    Ended e;
    uint32_t from = 0, over = 0;
    for (int i = 0; i < 3000000 && !t.done(); ++i) {
        if (r.tp.playing) r.play(8);
        else {
            r.sv.now += 21;
            r.ui->tick();
        }
        const uint32_t ms = r.sv.now - from;
        const auto has = [&](const char* w) { return kind == board::PartTour::Files && e.name.find(w) != e.name.npos; };
        // CardTimes ends these; the two that only read take a while here too
        bool ends = has("ROWS'") || has("WHO PLAYS") || has("NAMES READ") ? ms > 6000 : has("MADE") || has("AWAY");
        bool waits = false;   // for the panel's hands
        if (has("SAVE UNDER")) {
            r.sv.cardChecks = ms < 5300;
            e.waited |= r.ui->saveWaits();
            waits = !e.waited || r.ui->saveWaits();
        } else r.sv.cardChecks = false;
        if (has("LARGE FILES MADE"))
            for (const char* f : {"TO/", CardTimes::kLarge, CardTimes::kOwnWav[0], CardTimes::kOwnWav[1]})
                if (!there(inFolder(f))) r.sv.moreFiles.push_back(inFolder(f));
        if (has("FILE MOVED"))
            waits = !there(std::string(CardTimes::kTo) + "/" + CardTimes::kLarge) || there(inFolder(CardTimes::kLarge));
        if (has("SONG PACKED")) waits = !there(CardTimes::kPacked) || r.ui->exporting();
        if (has("PACK OPENED")) waits = strcmp(r.pj->name, CardTimes::kFolder) || own() != CardTimes::kOwn;
        if (has("PACK TAKEN AWAY")) {
            r.sv.moreFiles.clear();
            r.sv.songFiles.clear();
        }
        const bool hands = has("SAVE UNDER") || has("FILE MOVED") || has("SONG PACKED") || has("PACK OPENED");
        if (hands && waits && ms > 40000) e.done = false;
        if (hands && !waits && !over) over = r.sv.now;
        if (hands) ends = !e.done || (over && r.sv.now - over > 3000);   // CardTimes' kAfterMs
        if (t.at() >= 0 && ends) t.cut();
        const bool ended = t.step(*r.ui, *r.pj, r.tp, r.sv.now);
        r.ui->midiKnobs();
        r.ui->settle();
        if (t.started()) {
            e = Ended{t.name()};
            from = r.sv.now;
            over = 0;
            r.sv.trials.clear();
            r.sv.tells.clear();
        }
        if (const char* w = r.ui->toast())
            if (e.said.find(w) == std::string::npos) e.said += std::string(w) + "; ";
        if (!ended) continue;
        e.song = r.pj->name;
        e.ms = r.sv.now - from;
        std::set<int> tried;
        for (const auto& x : r.sv.trials) tried.insert(x.sample);
        e.trials = (int)tried.size();
        e.told = (int)r.sv.tells.size();
        out.push_back(e);
    }
    check(t.done() && (int)out.size() == board::PartTour::count(kind), "every part of the run ends");
    slots.from(r.sv);
    setSampleLib(nullptr);
    return out;
}
static bool said(const Ended& e, const char* what) { return e.said.find(what) != std::string::npos; }
static void showEnded(const std::vector<Ended>& run) {
    for (const Ended& e : run)
        printf("part %-32s %6.1f s, song %-14s %s\n", e.name.c_str(), e.ms / 1000.0, e.song.c_str(),
               e.said.substr(0, 260).c_str());
}
// What `files gov` has to do on any card: `slotsFull` songs on it afterwards.
static void filesDone(const std::vector<Ended>& run, const std::string& how, int slotsFull, const Slots& slots) {
    const auto part = [&](const char* name) {
        for (const Ended& e : run)
            if (e.name == name) return e;
        check(false, std::string(name) + ": is there");
        return Ended{};
    };
    check((int)run.size() == board::CardTimes::kTimings,
          how + std::to_string(run.size()) + " parts for the card's files");
    for (const Ended& e : run) check(e.done, how + e.name + ": what it times took place. " + e.said);
    for (const char* name : {"SAVE UNDER THE CHECK", "SAVE UNDER IT, 300 FOLDERS MORE"})
        check(part(name).waited && said(part(name), "SAVED: "), how + name + ": waits for the check, and saves");
    check(said(part("SAVED TWICE, THEN LAST SAVE"), "SAVED") &&
              said(part("SAVED TWICE, THEN LAST SAVE"), "THE LAST SAVE"),
          how + "the save before comes back");
    for (const char* name : {"TAKE 1 OF A NEW SONG", "TAKE 2"})
        check(said(part(name), "REC: DEVICE ONLY"), how + name + ": asks for the recorder");
    check(said(part("A SOUND AND A KIT KEPT"), " KEPT") && said(part("A SOUND AND A KIT KEPT"), "SAVED: "),
          how + "a kit kept, and its song saved");
    check(said(part("A SOUND AND A KIT KEPT"), " Snare") && said(part("A SOUND AND A KIT KEPT"), " SAVED;"),
          how + "a sound kept, under a name that no other has. " + part("A SOUND AND A KIT KEPT").said);
    const std::string& ten = part("TEN SONGS SAVED").said;
    int saves = 0;
    for (size_t at = 0; (at = ten.find("SAVED: ", at)) != ten.npos; ++at) ++saves;
    check(saves == 10, how + std::to_string(saves) + " of ten songs saved");
    check(part("SONGS' DETAILS, PLAYING").told == slotsFull,
          how + std::to_string(part("SONGS' DETAILS, PLAYING").told) + " songs told of " + std::to_string(slotsFull));
    check(said(part("A LARGE FILE MOVED, PLAYING"), "LARGE.WAV MOVED"), how + "a file moved");
    check(said(part("A SONG PACKED, PLAYING"), "PACKED IN "), how + "a song packed");
    check(slots.full() == slotsFull, how + std::to_string(slots.full()) + " songs on the card");
}
constexpr int kFilesSlots = 13;   // what `files gov` saves into, from the first
static void filesOnAnEmptyCard() {
    Slots slots;
    const std::vector<Ended> run = playRun(board::PartTour::Files, 0, false, slots);
    showEnded(run);
    filesDone(run, "an empty card: ", kFilesSlots, slots);
    check(!slots.before[0].empty() && slots.kits.count() == 1, "the save before stands, and a kit");
}
static void fillSlots(Slots& slots) {
    for (int i = 0; i < kCardSlots; ++i) {
        Rig r;
        dealStarter(*r.pj, cardId("M2"), (uint32_t)i, true);
        snprintf(r.pj->name, sizeof(r.pj->name), "OLD SONG %d", i);
        slots.into(r.sv);
        check(r.sv.saveSlot(i, *r.pj), "a song in every slot");
        slots.from(r.sv);
    }
}
// Over songs that stand: each first save asks, and its second press has to be late enough to count.
static void filesOnAFullCard() {
    Slots slots;
    fillSlots(slots);
    const Slots old = slots;
    const std::vector<Ended> run = playRun(board::PartTour::Files, 0, false, slots);
    showEnded(run);
    filesDone(run, "a full card: ", kCardSlots, slots);
    for (const char* name : {"SAVE UNDER THE CHECK", "SAVE UNDER IT, 300 FOLDERS MORE", "A SOUND AND A KIT KEPT"})
        for (const Ended& e : run)
            if (e.name == name) check(said(e, "REPLACES OLD SONG"), e.name + ": is asked first. " + e.said);
    for (int i = 0; i < kCardSlots; ++i)
        check((slots.card[i] != old.card[i]) == (i < kFilesSlots),
              "slot " + std::to_string(i + 1) + (i < kFilesSlots ? " has the part's song" : " is left alone"));
}
// The newest card's whole table, and once more over all that the first time left.
static void cardTwice() {
    const board::SessionCard& c = board::kCards[board::kCardCount - 1];
    Slots slots;
    std::map<std::string, std::string> first;
    for (int time = 0; time < 2; ++time) {
        uint32_t ms = 0;
        for (int i = 0; i < c.count; ++i) {
            const board::SessionRun& run = c.runs[i];
            if (run.parts == board::SessionParts::None) continue;
            const auto kind = (board::PartTour::Kind)((int)run.parts - (int)board::SessionParts::Songs);
            const std::vector<Ended> parts = playRun(kind, run.first, run.scene == board::SessionScene::Kept, slots);
            const std::string how = std::string(c.id) + (time ? " again, " : ", ") + run.name + ": ";
            uint32_t took = 0;
            for (const Ended& e : parts) {
                took += e.ms;
                // Hands at random go on in the song they find, so they save what they did the first time or not
                const std::string at = std::string(run.name) + e.name;
                if (!time) first[at] = e.said;
                else if (kind != board::PartTour::Random && first[at].find("SAVED: ") != std::string::npos)
                    check(said(e, "SAVED: "), how + e.name + " saves again. " + e.said);
                if (e.name == "SAMPLES TRIED IN THE BEAT")
                    check(e.trials >= 20 && e.song == "KITE SEASON",
                          how + std::to_string(e.trials) + " samples tried, over " + e.song);
            }
            if (kind == board::PartTour::Files) filesDone(parts, how, slots.full(), slots);
            printf("%s%.0f s\n", how.c_str(), took / 1000.0);
            ms += took;
        }
        printf("%s: its parts take %.0f minutes here, its views and starts apart\n", c.id, ms / 60000.0);
    }
}

// A card's whole hour of board/RandomHands.h: the song stays whole and nothing stays held.
static void hands() {
    std::map<int, int> places;
    std::map<std::string, int> songs;
    int breaks = 0, finds = 0, takes = 0, keys = 0, lit = 0, kept = 0, playing = 0, looks = 0;
    std::vector<uint32_t> did[3];   // 0 and 1: the same seed; 2: the others
    std::string last[3];
    // runs of ten minutes, the first of them twice
    constexpr int kRuns = 11, kFirst[] = {240, 240, 250, 260, 270, 280, 290, 300, 310, 320, 360, 370};
    for (int run = 0; run < kRuns + 1; ++run) {
        Rig r;
        static Project other;
        r.tp.song.other = &other;
        r.ui->startedOn({kDemoRow, 0});
        r.key(Key::Play);
        board::PartTour t(board::PartTour::Random, kFirst[run]);
        for (int i = 0; i < 1000000 && !t.done(); ++i) {
            if (r.tp.playing) r.play(8);
            else {
                r.sv.now += 21;
                r.ui->tick();
            }
            const bool over = t.step(*r.ui, *r.pj, r.tp, r.sv.now);
            ++looks;
            playing += r.tp.playing != 0;
            ++places[(int)r.ui->place()];
            ++songs[r.pj->name];
            breaks += r.ui->breaking();
            finds += r.ui->onFinds();
            takes += r.ui->recOn();
            keys += r.ui->keysOn();
            lit += r.ui->litLane() >= 0;
            kept += r.ui->keysOn() && r.ui->recOn();
            if (over) {
                check(std::string(t.name()) == "HANDS " + std::to_string(kFirst[run] + t.at()),
                      std::string(t.name()) + " says its seed");
                check(!r.ui->shift() && !r.tp.fill, std::string(t.name()) + " leaves no key down");
                static Project was;
                was = *r.pj;
                sanitize(*r.pj);
                check(memcmp((const void*)&was, (const void*)r.pj, sizeof(Project)) == 0,
                      std::string(t.name()) + " leaves the song whole");
                did[std::min(run, 2)].push_back(t.presses());
            }
        }
        last[std::min(run, 2)] = r.pj->name;
        check(t.done(), "every part ends");
    }
    check(did[0] == did[1] && last[0] == last[1], "the same seeds, the same hands");
    printf(
        "hands: %zu places, %zu songs, the break %d, FINDS %d, takes %d, KEYS %d (lit %d, REC on %d), playing %d of %d, %u presses and turns in the first minute\n",
        places.size(), songs.size(), breaks, finds, takes, keys, lit, kept, playing, looks,
        did[0].empty() ? 0 : did[0][0]);
    check(places.size() >= 12 && songs.size() >= 5, "they get to the pages and to other songs");
    check(breaks && finds && takes, "to the break, to FINDS and to a take");
    check(keys > looks / 50 && lit && kept, "and they play a lane from its keys, lit and with REC on");
    check(playing > looks / 2, "and the song mostly plays");
}

// ENVELOPE's parts through the whole instrument: every lane sounds and no envelope rests. In the second the voices run
// out, and those the held lanes leave are taken long before their attack is over.
static void envelopeParts() {
    int seen = 0;
    Rig r;
    makeDemo(*r.pj);
    r.ui->startedOn({kDemoRow, 0});
    r.sv.now += 5000;
    r.ui->tick();
    r.play(8);
    board::PartTour t(board::PartTour::Newest);
    while (!t.done()) {
        r.sv.now += 21;
        r.ui->tick();
        t.step(*r.ui, *r.pj, r.tp, r.sv.now);
        t.cut();
        const std::string name = t.name();
        if (!t.started() || name.find("ENVELOPES") != 0) continue;
        ++seen;
        int moving = 0, attack = 0;
        for (const Sound& s : r.pj->sounds) {
            int n = 0;
            const core::ParamDef* const defs = engines::paramsOf(s.engine, &n);
            if (!n || defs[n - 1].show != core::Display::MsRings) continue;
            const int16_t* const v = s.params + n - engines::amp::kKnobs;
            attack = v[engines::amp::kAttack];
            moving +=
                attack > 0 && v[engines::amp::kSustain] < 1000 && v[engines::amp::kRelease] < engines::amp::kRings;
        }
        const auto inst = std::make_unique<audio::Instrument>();
        const auto tp = std::make_unique<Transport>();
        constexpr int kRate = 44100, kBlock = 32, kSecs = 6;
        inst->init(kRate, *r.pj, *tp, *r.lib);
        tp->pat = r.tp.pat;
        tp->playing = 1;
        int lanes = 0, most = 0, held = 0;
        uint32_t before = 0;
        double peak = 0;
        for (int b = 0; b < kSecs * kRate / kBlock; ++b) {
            float left[kBlock], right[kBlock];
            inst->beginBlock();
            inst->render(left, right, kBlock);
            for (const float x : left) peak = std::max(peak, (double)fabsf(x));
            int on = 0, voices = 0;
            for (int l = 0; l < kLanes; ++l) {
                on += inst->activeVoices(l) > 0;
                voices += inst->activeVoices(l);
            }
            held = voices;
            for (int l = 0; l < kLanes; ++l)
                if (r.pj->sounds[l].engine != core::unit::Fm) held -= inst->activeVoices(l);
            lanes = std::max(lanes, on);
            most = std::max(most, voices);
            if (b == kRate / kBlock) before = inst->voicePool().steals();
        }
        // how long a struck lane's voice lasts, of those that the held ones leave
        const double taken = (inst->voicePool().steals() - before) / (kSecs - 1.0),
                     life = taken > 0 ? (cap::kVoices - held) / taken : 0;
        printf("part %s: %d lanes, %d voices, %d of them held, %.0f taken a second, each %.0f ms old, peak %.2f\n",
               name.c_str(), lanes, most, held, taken, 1000 * life, peak);
        check(lanes == kLanes, name + ": every lane sounds");
        if (seen == 1) check(moving == kLanes && most == kLanes && taken == 0, name + ": on ten lanes, a voice each");
        else check(moving >= 6 && most == cap::kVoices && 1000 * life < attack / 2, name + ": taken as they rise");
        check(peak > 0.05 && std::isfinite(peak), name + ": is heard");
    }
    check(seen == 2, "two parts for ENVELOPE");
}

int main() {
    plans();
    envelopeParts();
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Songs))
            check(p.song == p.name && p.lanesOn == kLanes, p.name + " is the song that plays, every lane on");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        const bool has = engines::find(core::unit::Live);
        for (const PartSeen& p : playParts(r, board::PartTour::Live)) {
            const bool live = has && p.name.find("LIVE") != std::string::npos;
            check(p.playing && p.lanesOn == kLanes && p.live == (live ? 2 : 0),
                  p.name + ": plays, every lane on, " + std::to_string(p.live) + " of them LIVE");
        }
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Newest)) {
            const auto has = [&](const char* w) { return p.name.find(w) != std::string::npos; };
            check(p.lanesOn == kLanes, p.name + ": every lane on");
            check((p.live >= 2) == (has("LIVE") || has("REC") || p.live > 0), p.name + ": LIVE where it says so");
            if (has("LIVE'S PAGE")) check(p.place == Place::Excite, p.name + ": LIVE's own page");
            if (has("REC"))
                check(p.heard == (has("3 LANES") ? 7 : 1),
                      p.name + ": the lane it says is heard");   // no recorder in this rig
            if (has("REC, 2")) check(p.toast.find("REC") != std::string::npos, "REC was asked for");
            if (has("MOVE")) check(p.asSong, "the song plays from its parts");
            if (has("UNDONE UNDER"))
                check(p.toast.find("UNDONE: ") != std::string::npos && p.asSong && r.tp.songKit.moved,
                      "UNDO while a slot's kit plays");
            if (has("VARY")) check(p.varied, "VARY turned the sound");
            if (has("VOICE TUNE"))
                check(p.live == 2 && p.lastFx == core::unit::LaneVoiceTune, "VOICE TUNE on the LIVE lanes");
            if (has("SHORTWAVE")) check(p.fx == core::unit::LaneShortwave, "SHORTWAVE in the first lane");
        }
    }
    shippedPresets();   // the folders sounds are kept in
    filesOnAnEmptyCard();
    filesOnAFullCard();
    cardTwice();
    for (const auto kind : {board::PartTour::Vending, board::PartTour::Mirror}) {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, kind))
            check(p.song == p.name && p.lanesOn == kLanes, p.name + " is the song that plays, every lane on");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        const std::vector<PartSeen> parts = playParts(r, board::PartTour::Slots);
        int dearest = 0;
        for (int i = 0; i < (int)parts.size(); ++i) {
            int held = 0;
            for (int l = 0; l < kLanes; ++l)
                for (const fx::lane::Record& k : board::slotLoad(i, l).rec)
                    held += k.effect != core::kNoUnit && fx::lane::find(k.effect);
            check(parts[i].playing && held <= cap::kLaneFxRunning &&
                      (held == 0) == (parts[i].name.rfind("NO SLOTS", 0) == 0),
                  parts[i].name + ": plays, and holds what a song may");
            dearest = std::max(dearest, held);
        }
        check(dearest == kLanes, "ten lanes with an effect each");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Twelve))
            check(p.song == p.name && p.lanesOn == kLanes && p.effects == cap::kLaneFxRunning,
                  p.name + " plays, every lane on, with " + std::to_string(p.effects) + " effects");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        std::set<core::UnitId> places;
        for (const PartSeen& p : playParts(r, board::PartTour::NewFx)) {
            if (fx::lane::find(p.fx)) places.insert(p.fx);
            check(p.song == "VENDING MACHINE" && p.lanesOn == kLanes && p.place == Place::Fx && p.playing,
                  p.name + ": the lane's FX page, over the song");
        }
        check((int)places.size() == fx::lane::count(),
              std::to_string(places.size()) + " effects have been looked at, of " + std::to_string(fx::lane::count()));
        for (const PartSeen& p : playParts(r, board::PartTour::NewWorld)) {
            int riders = 0, depots = 0;
            for (const LaneHead& h : r.pj->grounds[0].lanes) riders += rideOf(h) != 0;
            for (const WorldSetup& w : r.pj->grounds[0].worlds) depots += w.type == core::unit::Switchyard;
            check(p.name.rfind(p.song, 0) == 0 && p.lanesOn == kLanes && p.place == Place::World,
                  p.name + ": its own song, on the WORLD page");
            const uint8_t cut = r.pj->grounds[0].worlds[r.ui->worldPage().slot()].knobs[2];
            // its last stop, 1/32
            if (p.name.find("DOORS") != std::string::npos) check(cut >= 96, p.name + ": CUT at " + std::to_string(cut));
            check(depots == 1 && riders >= 3, p.name + ": " + std::to_string(riders) + " lanes ride");
            if (p.name.find("DOORS") != std::string::npos)
                check(p.doors == 3, p.name + ": " + std::to_string(p.doors) + " held at once");
        }
        const WorldSetup& w = r.pj->grounds[0].worlds[r.ui->worldPage().slot()];
        check(w.type == core::unit::Switchyard &&
                  memcmp(w.knobs, worlds::switchyard::kPreset[worlds::switchyard::kShiftChange].knobs,
                         sizeof w.knobs) != 0,
              "the depot's page is the one that is open, and its knobs were turned");
    }
    {
        Rig r;
        fillCard(*r.lib, r.paths, app::kMaxSamples - r.lib->count, false);
        const int folders = r.lib->catCount;
        for (const PartSeen& p : playParts(r, board::PartTour::Lists)) {
            const bool all = p.name == "SOUNDS, CATEGORIES";
            check(p.place == Place::File && p.song == "RUSH HOUR" &&
                      r.pj->sounds[r.ui->part()].engine == core::unit::Sampler,
                  p.name + ": SOUNDS, on a lane that plays a sample");
            check(all ? p.categories == folders : p.rows > 50,
                  p.name + ": " + std::to_string(p.categories) + " of " + std::to_string(folders) + " categories, " +
                      std::to_string(p.rows) + " rows");
        }
    }
    {
        Rig r;
        r.sv.canKeepPlaying = true;
        makeDemo(*r.pj);
        playParts(r, board::PartTour::Opens);   // its song is in slot 1 when the next run saves there
        SlotInfo si;
        check(r.ui->slotInfo(0, si) && !nameOfFirmware(si.name), "PROJECTS first, then a song saved");
        makeDemo(*r.pj);
        const std::vector<PartSeen> parts = playParts(r, board::PartTour::Saves);
        for (const PartSeen& p : parts) {
            const bool keep = p.name == "KEPT WHILE IT PLAYS";
            check(p.playing && (keep || p.place == Place::Memory), p.name + ": plays, on PROJECTS");
            if (p.name.rfind("SAVE ", 0) == 0) check(!nameOfFirmware(p.song.c_str()), p.name + ": saved " + p.song);
            if (p.name == "LOAD SAVED SONGS") check(!nameOfFirmware(p.song.c_str()), p.name + ": " + p.song);
        }
        std::set<std::string> names;
        for (int slot = 0; slot < 6; ++slot)
            if (r.ui->slotInfo(slot, si) && !nameOfFirmware(si.name)) names.insert(si.name);
        check(r.sv.playKeeps > 0 && names.size() == 3,
              "a keep, two songs on the card, one over what was there, and a Starter with new notes in a slot once: " +
                  std::to_string(names.size()));
        check(!r.sv.left[0].empty() && !r.sv.left[1].empty(), "both were left with changes");
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::NewEngine)) {
            // the host has no card kits, so FERRY REEL's own sounds are not there
            const int want =
                p.name == "SYNTHS ON PIPE" || p.name == "FERRY REEL" || p.name == "TYPE, EVERY ENGINE" ? 0 : 6;
            check(p.bows >= want && (p.name != "FERRY REEL" || p.song == p.name),
                  p.name + ": " + std::to_string(p.bows) + " lanes on BOW, on " + p.song);
            if (p.name != "TYPE, EVERY ENGINE") continue;
            for (int k = 0; k < presetEngineCount(); ++k)
                check(p.engines.count(presetEngineAt(k)) == 1,
                      p.name + ": the lane plays " + engineName(presetEngineAt(k)));
            check(p.engines.count(core::unit::Sampler) == 1 && p.place == Place::File && p.playing,
                  p.name + ": and a sample, on SOUNDS, over the song");
        }
    }
    {   // FILL held, the bar's last step locked on every lane, a SCALE from the second on
        Rig r;
        makeStressProject(*r.pj);
        const int locks = r.pj->grounds[0].nLocks;
        for (const PartSeen& p : playParts(r, board::PartTour::Fills))
            check(p.lanesOn == kLanes && !r.tp.fill, p.name + ": every lane on, FILL let go at the end");
        check(r.pj->grounds[0].nLocks > locks && r.pj->scale == kScaleMinor,
              std::to_string(r.pj->grounds[0].nLocks - locks) + " more locks");
        int away = 0;
        for (int l = 0; l < kLanes; ++l)
            away += r.pj->grounds[0].lanes[l].pitch == (uint8_t)Follow::Chord && laneHasNotes(r.pj->grounds[0], l);
        check(away == kLanes, "and in the last part " + std::to_string(away) + " lanes follow the chord");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (const PartSeen& p : playParts(r, board::PartTour::Worlds)) {
            if (p.name.rfind("FOUR", 0))
                check(p.worlds == worlds::places() && p.lanesOn == kLanes,
                      p.name + ": " + std::to_string(p.worlds) + " of " + std::to_string(worlds::places()));
            else
                check(p.running == cap::kWorldSlots && p.lanesOn == kLanes &&
                          p.homes == (p.name == "FOUR WORLDS" ? 0 : cap::kWorldSlots),
                      p.name + ": " + std::to_string(p.running) + " run, " + std::to_string(p.homes) +
                          " have a home copy");
        }
    }
    {
        Rig r;
        makeDemo(*r.pj);
        const std::vector<PartSeen> parts = playParts(r, board::PartTour::Keys);
        for (const PartSeen& p : parts)
            check(p.song == "KITE SEASON" && p.lanesOn == kLanes && p.place == Place::Excite,
                  p.name + ": KITE SEASON, every lane on, on EXCITE");
        check(parts[0].keys == 5 && parts[1].lit == PlayKeys::kNotes && !parts[2].lit,
              std::to_string(parts[0].keys) + " notes held, then " + std::to_string(parts[1].lit) + " lit, then none");
        check(r.ui->recOn(), "and the last part is a take");
    }
    {   // on where a part says so, and none past what the instrument takes
        Rig r;
        makeDemo(*r.pj);
        static Project other, was;
        r.tp.song.other = &other;
        board::PartTour t(board::PartTour::NewKnobs);
        std::map<std::string, int> on;
        for (int i = 0; i < 1000000 && !t.done(); ++i) {
            if (r.tp.playing) r.play(8);
            else {
                r.sv.now += 21;
                r.ui->tick();
            }
            if (!t.step(*r.ui, *r.pj, r.tp, r.sv.now)) continue;
            const std::string name = t.name();
            was = *r.pj;
            sanitize(*r.pj);
            check(memcmp((const void*)&was, (const void*)r.pj, sizeof(Project)) == 0,
                  name + ": every knob inside its range");
            int lanes = 0, movers = 0;
            for (const Sound& s : r.pj->sounds) {
                lanes += !s.mute;
                on[name + " cut"] += s.colour[engines::colour::LOW_CUT] > 20;   // Hz, where it is off
                on[name + " width"] += s.colour[engines::colour::WIDTH] != 100;
                on[name + " drive"] += s.colour[engines::colour::DRIVE] == 500;
                on[name + " filter"] += s.colour[engines::colour::FILTER] == -300;
                on[name + " cutoff"] +=
                    s.engine == core::unit::Sampler && s.params[lanePageIndex(PG_SFLT) * kParamsPerPage + 1] == 60;
                // PLAY at LOOP
                on[name + " loop"] += s.engine == core::unit::Sampler &&
                    s.params[lanePageIndex(PG_LOOP) * kParamsPerPage + LP_IN] > 0 &&
                    s.params[lanePageIndex(PG_SMP) * kParamsPerPage + 3] == 2;
                on[name + " struck"] += (s.engine == core::unit::Modal && s.params[engines::modal::BOUNCE] > 0) ||
                    (s.engine == core::unit::String && s.params[engines::string::WOOD] > 0) ||
                    (s.engine == core::unit::Fm && s.params[engines::fm::BEND] > 0);
            }
            for (const Mover& m : r.pj->mixMovers)
                movers += m.source != MSRC_OFF && isMixTarget(m.target) && m.depth != 0;
            on[name + " movers"] = movers;
            on[name + " mix"] =
                r.pj->fx.punch[kPunchLowCut] > 0 && r.pj->fx.punch[kPunchKeepLow] > 0 && r.pj->fx.comp[0] == 1;
            check(r.tp.playing && lanes == kLanes && std::string(r.pj->name) == "KITE SEASON",
                  name + ": KITE SEASON plays, every lane on");
        }
        check(on["AS IT IS movers"] == 0 && !on["AS IT IS mix"] && on["AS IT IS cut"] < kLanes, "as it is");
        check(on["LANES' LOW CUT cut"] == kLanes && on["LANES' LOW CUT width"] < kLanes &&
                  on["LANES' LOW CUT, TILT, WIDTH width"] == kLanes,
              "the strips, one stage and then three");
        check(on["THE MIX'S OWN mix"] && on["THE MIX'S OWN cut"] < kLanes &&
                  on["FOUR GOLD MOVERS movers"] == cap::kMovers && !on["FOUR GOLD MOVERS mix"],
              "the mix's own, then its movers, each by itself");
        check(on["ALL OF THESE cut"] == kLanes && on["ALL OF THESE mix"] && on["ALL OF THESE movers"] == cap::kMovers,
              "then all of them");
        check(on["LOOP IN, EVERY LANE loop"] == kLanes,
              std::to_string(on["LOOP IN, EVERY LANE loop"]) + " lanes loop from the middle");
        check(on["DRIVE, EVERY LANE drive"] == kLanes && !on["AS IT IS drive"] &&
                  on["FILTER, EVERY LANE filter"] == kLanes && !on["FILTER, EVERY LANE drive"] &&
                  on["LOOP IN, CUTOFF AT 60 cutoff"] == kLanes && !on["LOOP IN, EVERY LANE cutoff"],
              "COLOUR's DRIVE, its FILTER and the sampler's, each by itself");
        // KITE SEASON's synth lanes
        for (const char* n :
             {"MODAL, STRUCK AGAIN struck", "STRING, STRUCK AGAIN, BOXED struck", "FM, HELD AND BENT struck"})
            check(on[n] >= 6, std::string(n) + ": " + std::to_string(on[n]));
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        const auto said = [](const PartSeen& p, const char* what) {
            check(p.toast.find(what) != std::string::npos, p.name + " says " + what + ": " + p.toast);
        };
        for (const PartSeen& p : playParts(r, board::PartTour::Moves)) {
            if (p.name.find("SIZE") != std::string::npos) check(p.place == Place::Mix, p.name + " is on MIX");
            if (p.name == "PUNCH TAPE") said(p, "TEMP");
            if (p.name == "CARDS")
                for (int k = 0; k < board::kDearCards; ++k)
                    said(p, (std::string(deckCard(board::kDearCard[k])->name) + " AT THE BAR").c_str());
            if (p.name == "PRESETS SCROLLED") check(p.place == Place::File, "the presets' page");
            if (p.name == "KITS") {
                said(p, "BELL TOWER ON");
                check(p.kitOn, "a kit is on");
            }
            if (p.name == "SONGS LOADED AND UNDONE") {
                said(p, "WARP AND WEFT LOADED");
                said(p, "UNDONE: LOAD OF WARP AND WEFT");
            }
            if (p.name == "ROUND") {
                said(p, "SONG FROM SLOT 1");
                said(p, "END OF SONG");
            }
            if (p.name == "SIX KNOBS PLAYED BACK") {
                said(p, "CHANGES KEPT");
                check(p.asSong && r.pj->moves.n > 0, "knobs are in the song");
            }
        }
    }
    {
        Rig r;
        board::makeAtOnceScene(*r.pj);
        check(r.pj->moves.n == 2 * cap::kSongKnobs, "a glide for every knob a song can hold");
        for (const PartSeen& p : playParts(r, board::PartTour::AtOnce)) {
            check(p.asSong && p.lanesOn == kLanes, p.name + " plays as a song, every lane on");
            check(r.tp.knobs.n == cap::kSongKnobs,
                  p.name + ": the song moves " + std::to_string(r.tp.knobs.n) + " knobs");
        }
        check(r.tp.temp.pedal && r.tp.temp.n == cap::kTempEdits,
              "the pedal holds " + std::to_string(r.tp.temp.n) + " knobs");
    }
    {
        Rig r;
        board::makeEnginesScene(*r.pj);
        const char* const faces[] = {"EXCITE", "BODY",   "EXCITE",    "BODY",     "EXCITE",    "BODY",     "EXCITE",
                                     "BODY",   "CLOUD",  "BODY",      "EXCITE",   "OSC",       "FILTER 2", "SAMPLE",
                                     "FILTER", "COLOUR", "MOVERS",    "EFFECT A", "EFFECT B",  "EFFECT A", "NOTES",
                                     "STEPS",  "MIX",    "HAND",      "OSC 2",    "GRIT",      "MORE",     "SLICE",
                                     "SOUNDS", "BODY",   "LOOP",      "EQ",       "ONE MOVER", "FILTER",   "EQ",
                                     "COMP",   "MOVERS", "ONE MOVER", "CABLES",   "LANES",     "TAUGHT"};
        const std::vector<Part> parts = walk(r, board::ViewTour::Engines);
        for (size_t i = 0; i < parts.size(); ++i)
            check(parts[i].face == faces[i / 2], parts[i].name + " opens " + parts[i].face);
        const auto knobsOf = [&](const char* name) {
            for (const Part& p : parts)
                if (p.name == name) return p.knobs;
            return std::string();
        };
        check(knobsOf("SEND A").rfind("TIME,", 0) == 0 && knobsOf("SEND B").rfind("SIZE,", 0) == 0,
              "each send on its own row");
        check(knobsOf("CHORUS").rfind("RATE,", 0) == 0, "the chorus is slot A's: " + knobsOf("CHORUS"));
    }
    {
        Rig r;
        makeStressProject(*r.pj);
        for (const Part& p : walk(r, board::ViewTour::Views))
            check(p.place != Place::Home || p.name == "HOME", p.name + " opens a page on the full mix too");
        check(r.tp.playing, "and it still plays");
    }
    {
        Rig r;
        board::makeViewsScene(*r.pj);
        const Place want[] = {Place::Home, Place::Body, Place::Excite, Place::Body,
                              Place::Mix,  Place::Mix,  Place::World};
        const std::vector<Part> parts = walk(r, board::ViewTour::Views);
        const char* const knobs[] = {"TEMPO,ENERGY,FILTER 1,LEVEL 1",
                                     "CUTOFF,",
                                     "SRC A,",
                                     "TUNE,",
                                     "PUSHED BY,FOLLOW",
                                     "REVERB 7,LOW 7",
                                     "LANE 3 IN,SEED,"};
        for (size_t i = 0; i < parts.size(); ++i) {
            printf("%-14s %-7s %s %u ms, knobs 1, 3, 6, 8: %s\n", parts[i].name.c_str(),
                   parts[i].turning ? "turning" : "still", parts[i].face.c_str(), (unsigned)parts[i].ms,
                   parts[i].knobs.c_str());
            check(parts[i].place == want[i / 2], parts[i].name + " opens its page");
            check(parts[i].knobs.rfind(knobs[i / 2], 0) == 0, parts[i].name + " shows its knobs: " + parts[i].knobs);
        }
        check(r.pj->sounds[5].engine == core::unit::String && r.pj->sounds[6].engine == core::unit::Prism &&
                  r.pj->sounds[0].engine == core::unit::Drum,
              "the engines its names promise");
    }
    {
        Rig r;
        r.ui->startedOn({kDemoRow, 0});
        r.play(400);
        board::playLiveSong(*r.ui, *r.pj, r.tp);
        r.play(400);
        check(std::string(r.pj->name) == "LEMON SODA", "a dear song");
        for (const Sound& s : r.pj->sounds) check(!s.mute, "every lane plays");
        const char* const faces[] = {"HOME", "SCOPE", "MIX", "FILTER", "FIRST", "COLOUR", "FILTER", "BODY"};
        const std::vector<Part> parts = walk(r, board::ViewTour::Live);
        for (size_t i = 0; i < parts.size(); ++i)
            check(parts[i].face == faces[i / 2], parts[i].name + " opens " + parts[i].face);
        for (const Sound& s : r.pj->sounds)
            for (const fx::lane::Record& k : s.slots.rec) check(k.effect == core::kNoUnit, "FX stays empty");
        check(r.pj->sounds[4].engine == core::unit::Prism && r.pj->sounds[5].engine == core::unit::String,
              "the engines its names promise");
        check(r.tp.playing, "and it still plays");
    }
    hands();
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
