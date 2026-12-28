// The footer tells the truth: NEXT against what lands and when, every page's name kept with REC on, and REC said to
// write exactly where a lane key does
#include <map>

#include "ScreenStates.h"
#include "TextFit.h"

namespace {

int checks = 0, fails = 0;
void ok(bool good, const std::string& what) {
    ++checks;
    if (!good) {
        ++fails;
        printf("FAIL %s\n", what.c_str());
    }
}

bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
using Marks = std::vector<gfx::TextFit::Mark>;
constexpr int kRowTop = 440, kRowFoot = 484, kNextX = 730, kSeatEnd = 412;

const gfx::Canvas& drawn(Rig& r) {
    static uint8_t arena[192 * 1024];
    static std::unique_ptr<gfx::Canvas> cv;
    r.ui->settle();
    cv.reset(new gfx::Canvas(arena, sizeof arena));
    gfx::drawScreen(*cv, *r.ui);
    return *cv;
}

// The time each token stands over (0: the beats, so the bar line). "+n" stands with the bar line's.
std::map<std::string, int> next(Rig& r) {
    Marks tokens;
    std::map<int, int> times;
    for (const auto& m : gfx::TextFit::marks(drawn(r), kRowTop, kRowFoot)) {
        if (m.at.x0 < kNextX || m.at.x0 > kNextX + 220) continue;
        const bool low = m.at.y0 > 457;
        if (m.text.empty()) {
            if (low && m.at.y1 - m.at.y0 == 4 && !times.count(m.at.x0) &&
                (times.empty() || m.at.x0 - times.rbegin()->first > 14))
                times[m.at.x0] = 0;
        } else if (low) times[m.at.x0] = atoi(m.text.c_str());
        else if (m.text != "NEXT") tokens.push_back(m);
    }
    std::map<std::string, int> all;
    for (const auto& t : tokens) {
        int bars = -1;
        for (const auto& [x, b] : times)
            if (x <= (t.at.x0 + t.at.x1) / 2) bars = b;
        all[t.text] = bars;
    }
    return all;
}
std::string said(const std::map<std::string, int>& n) {
    std::string s;
    for (const auto& [t, b] : n) s += t + ":" + std::to_string(b) + " ";
    return s;
}

struct Stage : Rig {
    Project other, song;
    Kit staged{}, yours{};
    Stage(bool row = false) {
        makeDemo(*pj);
        pj->grounds[0].bars = 4;
        pj->grounds[1].bars = 2;
        tp.kit.staged = &staged;
        tp.songKit.home = &yours;
        tp.song.other = &other;
        makeFactoryProject(5, song);
        snprintf(song.name, sizeof song.name, "BARE");
        sv.saveSlot(3, song);
        ui->refreshCard();
        if (!row) return;
        while (pj->rowLen) rowSlotRemove(*pj, 0);
        for (int g = 0; g < 2; ++g) rowSlotInsert(*pj, g, g);
    }
    void to(int step) {
        while (tp.playing && tp.gstep < step) play(1);
        play(8);
        ui->tick();
    }
    void ground() {
        ui->keyDown(Key::Lane);
        ui->layerDown(1);
        ui->layerUp(1);
        ui->keyUp(Key::Lane);
    }
    void chord() {
        ui->keyDown(Key::Info);
        ui->layerDown(3);
        ui->layerUp(3);
        ui->keyUp(Key::Info);
    }
    void card() {
        ui->keyDown(Key::Glob);
        ui->layerDown(0);
        ui->layerUp(0);
        ui->keyUp(Key::Glob);
    }
    void load() {
        tp.wires.set(app::Wire::SongChange, 1);
        midi::Control c;
        c.what = midi::Ctl::LoadSlot;
        c.index = 3;
        c.value = 0;
        ui->midiControl(c);
        sv.now += 1500;
        ui->tick();
    }
    // Bar lines from now until `there` comes true: 0 the next one, -1 not in ten bars
    int lands(const std::function<bool()>& there) {
        const int from = tp.gstep / cap::kStepsPerBar;
        for (int bar = 1; bar <= 10; ++bar) {
            to((from + bar) * cap::kStepsPerBar);
            if (there()) return bar - 1 ? bar : 0;
        }
        return -1;
    }
    bool named(const char* n) const { return !strcmp(pj->name, n); }
};

void nextIsTrue() {
    {
        Stage r;
        r.play(1);
        r.to(5);
        r.ground();
        r.chord();
        r.sv.now += 1500;
        r.ui->tick();
        const auto n = next(r);
        ok(n.count("IV") && !n.at("IV") && n.count("G2") && n.at("G2") == 4,
           "a Ground and a chord, each over its own time: " + said(n));
        ok(r.lands([&] { return r.tp.chordDegree == 3; }) == 0, "the chord lands on the bar line");
        const auto then = next(r);
        ok(then.size() == 1 && then.count("G2") && then.at("G2") == 3,
           "and the Ground is left, three bars off: " + said(then));
        ok(r.lands([&] { return r.tp.pat == 1; }) == 3, "it lands three bar lines on");
    }
    {   // the narrow seat, beside a card on the table
        Stage r;
        r.pj->hand[0] = cardId("D01");
        r.play(1);
        r.to(5);
        r.card();
        r.to(17);
        r.ground();
        r.muteKeys({1});
        r.chord();
        r.sv.now += 1500;
        r.ui->tick();
        const auto n = next(r);
        ok(n.count("IV") && !n.at("IV") && n.count("G2") && n.at("G2") == 3,
           "in the narrow seat the mute goes, which has its ring on the lanes: " + said(n));
    }
    {
        Stage r;
        r.play(1);
        r.to(5);
        r.ground();
        r.chord();
        r.muteKeys({1, 2, 3, 4, 5, 6, 7});
        r.sv.now += 1500;
        r.ui->tick();
        const auto n = next(r);
        ok(n.count("IV") && n.count("G2") && n.at("G2") == 4 && n.begin()->first[0] == '+' && !n.begin()->second,
           "mutes are counted, over the beats, and the Ground stays: " + said(n));
    }
    {
        Stage r;
        r.pj->hand[0] = cardId("D01");
        r.play(1);
        r.to(5);
        r.card();
        r.to(17);
        r.ground();
        r.muteKeys({1, 6});
        r.sv.now += 1500;
        r.ui->tick();
        const auto n = next(r);
        ok(n.count("G2") && n.at("G2") == 3, "the Ground is the last to go: " + said(n));
    }
    for (const bool table : {false, true}) {
        const std::string in = table ? " (a card on the table)" : "";
        Stage r;
        r.pj->hand[0] = cardId("D01");
        r.play(1);
        r.to(5);
        if (table) {
            r.card();
            r.to(17);
        }
        r.ground();
        r.muteKeys({1, 6});
        r.chord();
        r.load();
        const auto n = next(r);
        ok(n.size() == 1 && !n.begin()->second && (n.count("BARE") || n.count("SONG")),
           "a song that waits is shown alone, over the beats" + in + ": " + said(n));
        r.ground();
        ok(r.ui->toast() && has(r.ui->toast(), "NEXT SONG"), "a Ground asked for now is answered in words" + in);
        const auto m1 = r.song.sounds[1].mute;
        ok(r.lands([&] { return r.named("BARE"); }) == 0, "and lands on the bar line" + in);
        r.to(r.tp.gstep + 5 * cap::kStepsPerBar);
        ok(r.pj->sounds[1].mute == m1 && r.tp.pat == 0, "the mute and the Ground never came" + in);
    }
    {
        Stage r(true);
        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
        r.play(1);
        r.to(4 * cap::kStepsPerBar + 3);
        ok(r.tp.songPlaying && r.tp.playRow == 1, "(the last slot plays)");
        r.load();
        r.muteKeys({1});
        r.sv.now += 1500;
        r.ui->tick();
        const auto n = next(r);
        ok(n.count("2") && !n.at("2") &&
               (n.count("BARE")       ? n.at("BARE")
                    : n.count("SONG") ? n.at("SONG")
                                      : 0) == 2,
           "a song that waits for the end, and a mute: " + said(n));
        r.ui->keyDown(Key::Lane);
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.ui->keyUp(Key::Lane);
        ok(r.tp.nextPat < 0 || (r.ui->toast() && has(r.ui->toast(), "NEXT SONG")),
           "a Ground asked for now would come too late, and the press says so");
        ok(r.lands([&] { return r.named("BARE"); }) == 2, "it lands at the end");
    }
    for (const bool in : {true, false}) {
        Stage r;
        constexpr int kLane = 6;
        Ground& g = r.pj->grounds[0];
        g.worlds[0].type = core::unit::Fireflies;
        if (in) g.lanes[kLane].over = 0;
        else intoWorld(g.lanes[kLane], 0, 0);
        r.play(1);
        r.to(5);
        ok(!r.ui->waiting().any(), "(nothing waits)");
        if (in) intoWorld(g.lanes[kLane], 0, 0);
        else g.lanes[kLane].over = 0;
        const auto n = next(r);
        const char* const t = in ? "7 IN" : "7 OUT";
        ok(n.size() == 1 && n.count(t) && !n.at(t), std::string("NEXT has ") + t + ": " + said(n));
        ok(r.lands([&] { return r.tp.seat[kLane] == in; }) == 0 && !r.ui->waiting().any(),
           "and it is there on the bar line");
        // too late for the coming line: the one after it
        r.to((r.tp.gstep / cap::kStepsPerBar + 1) * cap::kStepsPerBar - 1);
        if (in) g.lanes[kLane].over = 0;
        else intoWorld(g.lanes[kLane], 0, 0);
        const char* const back = in ? "7 OUT" : "7 IN";
        const auto late = next(r);
        ok(late.size() == 1 && late.count(back) && late.at(back) == 2,
           std::string("asked in the bar's last step, NEXT has ") + back + " in two bars: " + said(late));
        ok(r.lands([&] { return r.tp.seat[kLane] != in; }) == 2, "and that is when it is there");
    }
    {   // the Ground comes at the end of the Round's first
        Stage r;
        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
        r.play(1);
        r.to(5);
        r.ui->turn(7, 1);
        r.key(Key::Ok);
        ok(r.ui->waiting().song && r.ui->waiting().round, "(a Round is dealt)");
        const int first = r.pj->row[0].ground, asks = first == 1 ? 2 : 1;
        r.ui->keyDown(Key::Lane);
        r.ui->layerDown(asks);
        r.ui->layerUp(asks);
        r.ui->keyUp(Key::Lane);
        const WaitingView w = r.ui->waiting();
        const int bars = w.groundBars;
        ok(w.ground == asks, "(the Ground waits)");
        ok(r.lands([&] { return r.tp.pat == asks; }) == bars && bars == 1 + r.pj->grounds[first].bars,
           "a Ground after a Round lands when NEXT says: " + std::to_string(bars));
    }
}

// with nine dots, the whole mix's too
template <class F>
void everyPage(F&& f) {
    std::vector<std::pair<Key, bool>> ways;
    for (int p = 0; p < (int)Place::Count; ++p) {
        const Key k = viewOf((Place)p).key;
        if (k == Key::Rec) continue;   // with nine dots it is the recorder of sound; alone it is REC
        if (viewOf((Place)p).behind) {
            ways.push_back({k, true});
            continue;
        }
        for (const bool all : {false, true})
            if (!all || k == Key::Grit || k == Key::ModK || k == Key::Mixer) ways.push_back({k, all});
    }
    for (const auto& [k, all] : ways)
        for (int right = 0; right < 4; ++right)
            f(
                [k = k, all = all, right](Rig& r) {
                    if (all) r.shiftKey(k);
                    else if (viewOf(r.ui->place()).key != k || viewOf(r.ui->place()).behind) r.key(k);
                    for (int i = 0; i < right; ++i) r.key(Key::Right);
                    r.sv.now += 1500;
                    r.ui->tick();
                },
                std::string(all ? "all of " : "") + std::to_string((int)k) + "+" + std::to_string(right));
}

std::string seat(Rig& r) {
    std::string s;
    for (const auto& m : gfx::TextFit::marks(drawn(r), 448, 460))
        if (!m.text.empty() && m.at.x0 > 116 && m.at.x0 < kSeatEnd) s += m.text + "|";
    return s;
}

uint32_t written(const Rig& r) {
    return app::markBytes(0x811c9dc5u, (const uint8_t*)&r.pj->grounds[r.tp.pat], sizeof(Ground));
}

void recIsTrue() {
    everyPage([](const auto& open, const std::string& way) {
        uint32_t got[2] = {};
        bool says = false, picked = false;
        std::string page, words;
        for (const bool rec : {false, true}) {   // what differs is what REC wrote
            Rig r;
            makeDemo(*r.pj);
            // a tap never takes a lane off its World: it says so
            for (int l = 0; l < kLanes; ++l)
                if (l == 4 || l == r.ui->sel()) {
                    setSource(r.lane(l), SRC_STEPS);
                    r.lane(l).len = 16;
                }
            r.play(300);
            open(r);
            if (r.ui->place() == Place::Count || r.ui->hushed()) return;
            page = viewOf(r.ui->place()).name;
            if (rec) {
                r.key(Key::Rec);
                r.sv.now += 1500;
                r.ui->tick();
                says = r.ui->recWritesHere();
                words = seat(r);
            }
            // there a key gives the hit its note, REC or not
            picked = r.ui->place() == Place::Notes && r.ui->stepMode().picked();
            const uint32_t before = written(r);
            r.ui->layerDown(4);
            r.play(20);
            r.ui->layerUp(4);
            r.play(400);
            if (rec) r.key(Key::Rec);   // a take is written when it ends
            r.play(400);
            got[rec] = written(r) != before;
        }
        ok(says == (got[1] && !got[0]) || (picked && says && got[0] && got[1]),
           page + " (" + way + "): REC " + (says ? "is said to write and does not" : "writes and is said not to"));
        ok(says ? has(words, "REC|") && !has(words, "NO REC") : has(words, "NO REC|"),
           page + " (" + way + "): the seat says so: " + words);
    });
}

void placeStays() {
    enum { On, Armed, Take };
    // `full`: with KEYS playing the lane, too
    for (const bool full : {false, true})
        for (const int how : {On, Armed, Take})
            everyPage([&](const auto& open, const std::string& way) {
                Rig r;
                makeDemo(*r.pj);
                r.ui->layerDown(9);
                r.ui->layerUp(9);   // the longest lane number
                if (how == Take) {
                    if (!r.ui->onSong()) r.shiftKey(Key::Lane);
                }
                if (full) {
                    r.key(Key::Mixer);
                    r.ui->keyDown(Key::Shift);
                    r.ui->layerDown(9);
                    r.ui->layerUp(9);
                    r.key(Key::Osc2);
                    r.ui->keyUp(Key::Shift);
                    if (how == Take) {
                        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
                    }
                }
                r.key(Key::Rec);
                if (how != Armed) r.play(300);
                open(r);
                if (r.ui->place() == Place::Count || r.ui->hushed()) return;
                const std::string in = std::string(how == On          ? "REC on"
                                                       : how == Armed ? "REC armed"
                                                                      : "a take") +
                    (full ? ", KEYS, " : ", ") + viewOf(r.ui->place()).name + " (" + way + "): ";
                const auto whole = [&](const std::string& s, const char* what) {
                    ok(!has(s, "\xE2\x80\xA6"), in + what + " nothing is cut: " + s);
                    ok(has(s, how == Armed ? "REC \xE2\x96\xB6|" : "REC|"), in + what + " REC is there: " + s);
                };
                const std::string s = seat(r);
                whole(s, "the place,");
                ok(has(s, r.ui->onChords() ? "HARMONY" : viewOf(r.ui->keyPlace()).name),
                   in + "the page is named: " + s);
                if (r.ui->place() == Place::Step && !full)
                    ok(has(s, r.ui->noteKeys() ? "NOTES" : "STEPS"), in + "and what the keys are: " + s);
                for (const Key k :
                     {Key::Mute, Key::Copy, Key::ModK}) {   // FX last: let go on its own page, it leaves it
                    r.ui->keyDown(k);
                    r.sv.now += 300;
                    r.ui->tick();
                    // a page that copies its own thing
                    if (k == Key::Copy && !r.ui->verbName()) {
                        r.ui->keyUp(k);
                        continue;
                    }
                    const std::string h = seat(r);
                    whole(h, "a held key,");
                    ok(has(h,
                           k == Key::Mute       ? "MUTE"
                               : k == Key::ModK ? "THROW"
                                                : "COPY"),
                       in + "the held key's job is named: " + h);
                    r.ui->keyUp(k);
                    r.sv.now += 1500;
                    r.ui->tick();
                }
            });
}

void whatIsHeldIsNamed() {
    Rig r;
    makeDemo(*r.pj);
    r.play(300);
    const auto later = [&](int ms) {
        r.sv.now += (uint32_t)ms;
        r.ui->tick();
    };
    r.key(viewOf(Place::Excite).key);
    later(1500);
    r.ui->keyDown(Key::Copy);
    later(100);
    ok(!r.ui->toast() && has(seat(r), "COPY"), "C held: no message stands over what the lane keys do: " + seat(r));
    r.ui->keyUp(Key::Copy);
    ok(r.ui->toast() && has(r.ui->toast(), "LANE 1 COPIED"), "let go, it says what it copied");
    later(1500);
    for (const auto& [k, word] : {std::pair<Key, const char*>{Key::StepK, "TEMP|"}, {Key::Fill, "FILL|"}}) {
        r.ui->keyDown(k);
        later(1500);
        ok(has(seat(r), word) && has(seat(r), "EXCITE"), std::string("held for long, beside the place: ") + seat(r));
        r.ui->keyUp(k);
        later(100);
        ok(!has(seat(r), word), std::string("and gone when it is let go: ") + seat(r));
    }
    r.key(Key::Right);
    ok(!r.ui->toast(), "an arrow to another face says nothing over the seat, which names it");
    if (!r.ui->onSong()) r.shiftKey(Key::Lane);
    later(1500);
    ok(has(seat(r), "SONG|") && !has(seat(r), "DECK") && !has(seat(r), "HAND"),
       "the song's page says SONG once: " + seat(r));
}

}   // namespace

int main() {
    whatIsHeldIsNamed();
    nextIsTrue();
    recIsTrue();
    placeStays();
    printf("footer: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
