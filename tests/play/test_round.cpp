// Rounds (app/Round.h) dealt on every kind of project: a valid row, nothing left down at its end, only the song moves.
// Then played: an arc in hits per bar, no empty bar, about three minutes long.
//   round_test --list 7    what Round 7 is on each project
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../core/Check.h"
#include "app/Cards.h"
#include "app/Energy.h"
#include "app/Round.h"
#include "app/Row.h"
#include "app/Sequencer.h"
#include "app/Starters.h"
#include "app/Transport.h"
#include "app/Deck.h"

namespace {

using app::Project;
using core::LandKind;

constexpr uint32_t kRate = 44100;
constexpr int kNumbers = 99, kPlayed = 12;   // dealt; played through

struct Named {
    std::string name;
    Project pj;
};
std::vector<Named> projects() {
    std::vector<Named> v;
    for (const app::StarterDef& s : app::kStarters) {
        v.push_back({s.name, {}});
        app::makeNewProject(v.back().pj);
        app::dealStarter(v.back().pj, s.card, 0, true);
    }
    for (int k = 0; k < app::kStarterCount; k += 4) {
        v.push_back({std::string("four from ") + app::kStarters[k].name, {}});
        app::makeNewProject(v.back().pj);
        for (int i = 0; i < 4; ++i)
            app::dealStarter(v.back().pj, app::kStarters[(k + i) % app::kStarterCount].card, i, i == 0);
    }
    v.push_back({"demo", {}});
    app::makeDemo(v.back().pj);
    v.push_back({"demo with a card of its own", {}});   // Project::minted: in the hand, so among the first dealt
    Project& pj = v.back().pj;
    app::makeDemo(pj);
    const app::CardFx f = app::deckCard(app::cardId("D07"))->fx(0);
    app::MintedCard& m = pj.minted[0];
    m = {};
    m.id = app::kMintBase;
    m.slot = (uint8_t)app::CardSlot::What;
    m.nFx = 1;
    snprintf(m.name, sizeof m.name, "MINE 01");
    m.fx[0].what = (uint8_t)f.what;
    m.fx[0].target = (uint8_t)f.target;
    m.fx[0].index = (uint8_t)f.index;
    m.fx[0].ramp = f.ramp;
    m.fx[0].by = f.by;
    m.fx[0].arg = f.arg;
    pj.mints = 1;
    pj.hand[0] = m.id;
    return v;
}

void checkRow(const Named& n, const Project& pj, int number) {
    const char* who = n.name.c_str();
    static Project s;
    s = pj;
    app::sanitizeRow(s);
    CHECK(!memcmp((const void*)&s, (const void*)&pj, sizeof s), "%s %d: sanitize moves the row", who, number);
    CHECK(pj.rowLen >= 7 && pj.nRowEvents > 0, "%s %d: %d slots, %d changes", who, number, pj.rowLen, pj.nRowEvents);
    int down[app::kTableSlots] = {}, fill = 0;
    for (int i = 0; i < pj.nRowEvents; ++i) {
        const app::RowEvent& e = pj.rowEvents[i];
        CHECK(e.step < app::rowSlotSteps(pj, e.slot), "%s %d: a change past its slot", who, number);
        if (e.what.kind == LandKind::Fill) {
            CHECK((e.what.a == app::FH_NONE) == (fill != 0), "%s %d: FILL twice", who, number);
            fill = e.what.a;
        }
        if (e.what.kind == LandKind::CardLift) {
            CHECK(down[e.what.a], "%s %d: a lift with no card", who, number);
            down[e.what.a] = 0;
        }
        if (e.what.kind == LandKind::CardLand) {
            app::CardDef own;
            const app::CardDef* c = app::cardOf(pj, e.what.v, own);
            CHECK(c && e.what.a < cap::kLanes, "%s %d: card %d", who, number, e.what.v);
            if (!c) continue;
            CHECK(!down[(int)c->slot], "%s %d: %s covers a card", who, number, c->name);
            const uint32_t left = app::rowSlotSteps(pj, e.slot) - e.step;
            down[(int)c->slot] = !c->life || c->life * cap::kStepsPerBar > left;
        }
    }
    CHECK(!fill && !down[0] && !down[1] && !down[2], "%s %d: something is still down at the end", who, number);
}

struct Sink : app::NoteSink {   // a chord's notes are one hit
    const Project& pj;
    int hits = 0;
    int64_t last[cap::kLanes];
    explicit Sink(const Project& p) : pj(p) {
        for (int64_t& t : last) t = -1;
    }
    int32_t n = 0;
    int32_t noteOn(const app::NoteStart& s, int) override {
        hits += pj.sounds[s.lane].engine != core::kNoUnit && last[s.lane] != (int64_t)s.tick;
        last[s.lane] = s.tick;
        return n++;
    }
    void noteOff(int, int32_t, int) override {}
};
struct Played {
    std::vector<int> bars, slot;
    int landed = 0;
    double seconds = 0;
};
Played play(Project& pj) {
    app::Transport tp;
    Sink sink(pj);
    app::Sequencer seq(pj, tp, sink);
    seq.setSampleRate(kRate);
    tp.songPlaying = 1;
    tp.startRow = 0;
    tp.playing = 1;
    tp.playGen = 1;
    Played r;
    int32_t bar = -1;
    uint16_t down[app::kTableSlots] = {};
    uint64_t f = 0;
    for (; tp.playing && f < (uint64_t)kRate * 600; f += 32) {
        const int was = sink.hits;
        const int slot = tp.playRow;
        seq.process(32, (uint32_t)(f * 1000 / kRate));
        if (tp.gstep >= 0 && tp.gstep / cap::kStepsPerBar != bar) {
            bar = tp.gstep / cap::kStepsPerBar;
            r.bars.push_back(0);
            r.slot.push_back(f ? slot : 0);
        }
        if (!r.bars.empty()) r.bars.back() += sink.hits - was;
        for (int c = 0; c < app::kTableSlots; ++c) {
            const uint16_t id = tp.cards.idAt((app::CardSlot)c);
            r.landed += id && id != down[c];
            down[c] = id;
        }
    }
    seq.process(32, (uint32_t)(f * 1000 / kRate));   // it leaves the project as it was in its first block stopped
    r.seconds = (double)f / kRate;
    CHECK(tp.songEnds == 1, "the Round ends");
    return r;
}

// three times the fullest part's (a chop)
double most3(const std::vector<double>& mean) { return 3 * *std::max_element(mean.begin(), mean.end()); }

void list(const Project& pj, const Played& p) {
    int e = 0;
    for (int s = 0; s < pj.rowLen; ++s) {
        printf("  G%-2d x%-2d %3d bars  hits", pj.row[s].ground + 1, pj.row[s].times,
               (int)app::rowSlotSteps(pj, s) / cap::kStepsPerBar);
        for (size_t b = 0; b < p.bars.size(); ++b)
            if (p.slot[b] == s) printf(" %d", p.bars[b]);
        std::string cards, mutes;
        for (; e < pj.nRowEvents && pj.rowEvents[e].slot == s; ++e) {
            const app::RowEvent& ev = pj.rowEvents[e];
            app::CardDef own;
            if (ev.what.kind == LandKind::CardLand)
                cards += std::string("  ") + app::cardOf(pj, ev.what.v, own)->name + " at bar " +
                    std::to_string(ev.step / cap::kStepsPerBar + 1);
            if (ev.what.kind == LandKind::Fill && ev.what.a) cards += "  FILL";
            if (ev.what.kind == LandKind::MuteSet)
                mutes += (ev.what.v ? " -" : " +") + std::to_string(ev.what.a + 1) + (ev.step ? "'" : "");
        }
        printf("  |%s |%s\n", mutes.c_str(), cards.c_str());
    }
}

// Three times round the demo's song is the same each time.
void demoSong() {
    static Project pj, was;
    app::makeDemo(pj);
    was = pj;
    app::makeDemoSong(pj);
    CHECK(pj.rowLen == 4 && pj.rowLoop && pj.nRowEvents == 39, "%d slots, %d changes", pj.rowLen, pj.nRowEvents);
    int bars = 0;
    for (int s = 0; s < pj.rowLen; ++s) bars += (int)app::rowSlotSteps(pj, s) / cap::kStepsPerBar;
    CHECK(bars == 88, "%d bars", bars);
    app::rowCopy(was, pj);
    CHECK(!memcmp((const void*)&was, (const void*)&pj, sizeof pj), "it moves more than the song");
    app::sanitizeRow(was);
    CHECK(!memcmp((const void*)&was, (const void*)&pj, sizeof pj), "sanitize moves the row");
    app::Transport tp;
    Sink sink(pj);
    app::Sequencer seq(pj, tp, sink);
    seq.setSampleRate(kRate);
    tp.songPlaying = 1;
    tp.playing = 1;
    tp.playGen = 1;
    constexpr int kLaps = 3, kBars = 88;
    std::vector<int> hits, lanes, card, slot;
    std::vector<std::string> state;
    int32_t step = -1;
    uint64_t f = 0;
    for (; tp.playing && f < (uint64_t)kRate * 900; f += 32) {
        const int before = sink.hits;
        seq.process(32, (uint32_t)(f * 1000 / kRate));
        if (tp.gstep >= 0 && tp.gstep != step) {
            step = tp.gstep;
            if (step % cap::kStepsPerBar == 0) {
                if ((int)hits.size() == kLaps * kBars) break;
                hits.push_back(0);
                int on = 0;
                for (int l = 0; l < cap::kLanes; ++l) on += !app::laneMuted(pj, tp, l);
                lanes.push_back(on);
                slot.push_back(tp.playRow);
                std::string s = std::to_string(on) + " fill " + std::to_string(tp.fillLanded);
                for (int c = 0; c < app::kTableSlots; ++c) s += " " + std::to_string(tp.cards.idAt((app::CardSlot)c));
                state.push_back(s);
            }
        }
        if (!hits.empty()) hits.back() += sink.hits - before;
    }
    CHECK((int)hits.size() == kLaps * kBars, "%d bars played", (int)hits.size());
    for (int b = 0; b < (int)hits.size(); ++b) {
        CHECK(hits[b] > 0, "bar %d of lap %d is empty", b % kBars + 1, b / kBars + 1);
        CHECK(state[b] == state[b % kBars], "bar %d of lap %d: %s, and %s the first time", b % kBars + 1, b / kBars + 1,
              state[b].c_str(), state[b % kBars].c_str());
    }
    CHECK(*std::max_element(lanes.begin(), lanes.end()) == cap::kLanes, "never every lane at once");
    CHECK(*std::max_element(slot.begin(), slot.end()) == 3, "not every Ground");
    tp.playing = 0;
    seq.process(32, (uint32_t)(f * 1000 / kRate));
    CHECK(!memcmp((const void*)&was, (const void*)&pj, sizeof pj), "stopped, it left something changed");
    printf("the demo as a song: %d bars, %d changes; hits a bar:", kBars, pj.nRowEvents);
    for (int b = 0; b < kBars && b < (int)hits.size(); ++b) printf("%s%d", b % 8 ? " " : "  ", hits[b]);
    printf("\n");
}

// How many of 99 Rounds deal the card `key`, first in the hand, on a one-bar Ground resting at LIFT where every lane
// plays beat one from Energy `lo` up, and beat two as well if `two`.
int dealt(const char* key, int lo, bool two) {
    static Project from, pj;
    app::makeNewProject(from);
    app::dealStarter(from, app::kStarters[0].card, 0, true);
    for (app::Ground& g : from.grounds) app::makeGround(g);
    app::Ground& g = from.grounds[0];
    g.rest = app::EN_LIFT;
    for (int l = 0; l < cap::kLanes; ++l) {
        g.lanes[l].len = cap::kStepsPerBar;
        for (int i = 0; i <= (two ? 4 : 0); i += 4) {
            app::StepCore& s = app::stepAt(g, l, i);
            app::setStepOn(s, true);
            s.energy = app::packEnergy(lo, app::EN_PEAK, 1);
        }
    }
    const uint16_t id = app::cardId(key);
    from.hand[0] = id;
    int n = 0;
    for (int number = 1; number <= kNumbers; ++number) {
        pj = from;
        CHECK(app::dealRound(pj, number), "%s, Round %d", key, number);
        for (int i = 0; i < pj.nRowEvents; ++i)
            n += pj.rowEvents[i].what.kind == LandKind::CardLand && pj.rowEvents[i].what.v == id;
    }
    return n;
}
void cardsThatSilence() {
    // Nothing on the One masks beat one, Music Box lowers ENERGY
    CHECK(!dealt("D01", app::EN_GROUND, false), "beat one masked, where nothing else plays");
    CHECK(dealt("D01", app::EN_GROUND, true) > 0, "beat one masked, with a beat two to hear: never dealt");
    CHECK(!dealt("M17", app::EN_LIFT, false), "ENERGY lowered under every hit");
    CHECK(dealt("M17", app::EN_GROUND, false) > 0, "ENERGY lowered, and the hits still play: never dealt");
}

}   // namespace

int main(int argc, char** argv) {
    const int show = argc > 2 && !strcmp(argv[1], "--list") ? atoi(argv[2]) : 0;
    std::vector<Named> all = projects();
    static Project pj, again, before;
    demoSong();
    cardsThatSilence();
    int most = 0, dead = 0, bars = 0, arcs = 0, songs = 0, minted = 0;
    for (Named& n : all) {
        int differs = 0;
        for (int number = 1; number <= kNumbers; ++number) {
            pj = n.pj;
            CHECK(app::dealRound(pj, number), "%s %d", n.name.c_str(), number);
            checkRow(n, pj, number);
            if (pj.nRowEvents > most) most = pj.nRowEvents;
            before = pj;
            memcpy(before.row, n.pj.row, sizeof before.row);
            memcpy(before.rowEvents, n.pj.rowEvents, sizeof before.rowEvents);
            before.nRowEvents = n.pj.nRowEvents;
            before.rowLen = n.pj.rowLen;
            before.rowLoop = n.pj.rowLoop;
            CHECK(!memcmp((const void*)&before, (const void*)&n.pj, sizeof before),
                  "%s %d: the deal moved more than the song", n.name.c_str(), number);
            for (int i = 0; i < pj.nRowEvents; ++i)
                minted += pj.rowEvents[i].what.kind == LandKind::CardLand && app::isMinted(pj.rowEvents[i].what.v);
            if (number > 1) differs += memcmp(again.rowEvents, pj.rowEvents, sizeof pj.rowEvents) != 0;
            again = pj;
            CHECK(app::dealRound(again, number) && !memcmp((const void*)&again, (const void*)&pj, sizeof pj),
                  "%s %d: the same number, another song", n.name.c_str(), number);
            if (number > kPlayed && number != show) continue;
            const Played p = play(pj);
            CHECK(!memcmp((const void*)&again, (const void*)&pj, sizeof pj), "%s %d: played, it left something changed",
                  n.name.c_str(), number);
            ++songs;
            const int cards =
                (int)std::count_if(pj.rowEvents, pj.rowEvents + pj.nRowEvents,
                                   [](const app::RowEvent& e) { return e.what.kind == LandKind::CardLand; });
            CHECK(p.landed == cards, "%s %d: %d of %d cards landed", n.name.c_str(), number, p.landed, cards);
            CHECK(p.seconds > 120 && p.seconds < 270, "%s %d: %.0f s", n.name.c_str(), number, p.seconds);
            // by slot: the last five are break, build, peak, peak, end
            std::vector<double> mean(pj.rowLen, 0);
            std::vector<int> count(pj.rowLen, 0);
            for (size_t b = 0; b < p.bars.size(); ++b) {
                ++bars;
                mean[p.slot[b]] += p.bars[b];
                ++count[p.slot[b]];
                if (!p.bars[b]) {
                    ++dead;
                    printf("%s %d: bar %d is empty\n", n.name.c_str(), number, (int)b + 1);
                }
            }
            for (int s = 0; s < pj.rowLen; ++s) mean[s] /= count[s] ? count[s] : 1;
            const int L = pj.rowLen;
            const double peak = (mean[L - 3] + mean[L - 2]) / 2;
            const bool arc =
                mean[L - 5] < mean[L - 4] && mean[L - 4] < peak * 1.1 && mean[0] < peak && mean[L - 1] < peak;
            CHECK(peak > mean[L - 5] && peak > mean[L - 1],
                  "%s %d: the peak (%.0f hits a bar) is not over the break (%.0f) and the end (%.0f)", n.name.c_str(),
                  number, peak, mean[L - 5], mean[L - 1]);
            for (const int h : p.bars)
                CHECK(h > 0 && h <= most3(mean), "%s %d: a bar of %d hits", n.name.c_str(), number, h);
            arcs += arc;
            if (!arc)
                printf("%s %d: open %.0f, break %.0f, build %.0f, peak %.0f, end %.0f\n", n.name.c_str(), number,
                       mean[0], mean[L - 5], mean[L - 4], peak, mean[L - 1]);
            if (show == number) {
                printf("%s, Round %d: %.0f s, %d changes%s\n", n.name.c_str(), number, p.seconds, pj.nRowEvents,
                       arc ? "" : ", NO ARC");
                list(pj, p);
            }
        }
        CHECK(differs == kNumbers - 1, "%s: %d numbers give the song before them", n.name.c_str(),
              kNumbers - 1 - differs);
    }
    printf("%d Rounds played: %d of %d bars empty, %d with an arc, at most %d changes in a row\n", songs, dead, bars,
           arcs, most);
    CHECK(minted > 0, "a Round never deals the project's own card");
    // a card may bite the build or the break: not all
    CHECK(arcs * 20 >= songs * 19, "%d of %d Rounds climb break, build, peak", arcs, songs);
    app::makeProject(pj, nullptr);
    app::rowSlotInsert(pj, 0, 3);
    CHECK(!app::dealRound(pj, 1) && pj.rowLen == 1 && pj.row[0].ground == 3, "an empty project keeps its song");
    return done();
}
