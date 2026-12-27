// One change of the song at a time (app/RowEdit.h): a moved change lands where it was sent, takes no other out, and the
// row stays in the order its player and its file need. Random sessions against a plain list sorted by place.
#include <stdio.h>

#include <algorithm>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/Model.h"
#include "app/RowEdit.h"
#include "app/Deck.h"

using namespace app;
using core::LandKind;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {

core::Landing change(LandKind k, int a, int v = 0) {
    return core::Landing{k, core::LandGrid::Step, (uint8_t)a, 0, (uint16_t)v};
}
core::Landing mute(int lane, bool on) { return change(LandKind::MuteSet, lane, on); }

std::unique_ptr<Project> song() {   // three slots of the first Ground, two times each
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    for (int s = 0; s < 3; ++s) {
        rowSlotInsert(*pj, s, 0);
        pj->row[s].times = 2;
    }
    return pj;
}
std::string name(const Project& pj, int i) {
    Str<20> s;
    rowEventName(s, pj, pj.rowEvents[i]);
    return s.c_str();
}
std::string when(int step) {
    Str<12> s;
    rowStepName(s, step);
    return s.c_str();
}

bool inOrder(const Project& pj) {
    std::unique_ptr<Project> was(new Project(pj));
    sanitizeRow(*was);
    return !memcmp(was->rowEvents, pj.rowEvents, sizeof(pj.rowEvents)) && was->nRowEvents == pj.nRowEvents;
}

void moves() {
    auto pj = song();
    const int last = (int)rowSlotSteps(*pj, 1) - 1;
    rowEventAdd(*pj, 0, 3, mute(1, true));
    rowEventAdd(*pj, 1, 4, mute(1, true));
    rowEventAdd(*pj, 1, 8, mute(1, false));
    rowEventAdd(*pj, 1, 8, mute(2, true));
    rowEventAdd(*pj, 2, 0, mute(1, true));
    ok(rowSlotEvents(*pj, 0) == 1 && rowSlotEvents(*pj, 1) == 3 && rowSlotEvents(*pj, 2) == 1,
       "each slot counts its own");
    int i = rowEventMove(*pj, 1, 6);
    ok(i == 1 && pj->rowEvents[1].step == 6, "a change moves to the step it is sent to");
    i = rowEventMove(*pj, i, 8);
    ok(i == 3 && pj->rowEvents[3].step == 9 && pj->nRowEvents == 5,
       "the same lane's other mute is there: it goes beyond, and both stay");
    i = rowEventMove(*pj, i, 8);
    ok(i == 1 && pj->rowEvents[1].step == 7, "and back over it");
    i = rowEventMove(*pj, i, 100000);
    ok(pj->rowEvents[i].step == last && pj->rowEvents[i].slot == 1, "it stays in its slot at the end");
    ok(rowEventMove(*pj, i, last + 1) == i, "and there one more turn does nothing");
    int j = rowEventMove(*pj, 1, 100000);
    ok(pj->rowEvents[j].step == last - 1 && pj->nRowEvents == 5, "the end is taken: the next one stops short of it");
    ok(rowEventMove(*pj, j, last) == j && pj->rowEvents[j].step == last - 1, "and stays there");
    i = rowEventMove(*pj, j, -5);
    ok(i == 1 && pj->rowEvents[i].step == 0, "the slot's first step is as far back as it goes");
    ok(rowEventMove(*pj, -1, 3) == -1 && rowEventMove(*pj, 99, 3) == 99, "no such change: nothing");
    ok(inOrder(*pj), "the row is in order");

    pj->grounds[0].bars = 1;   // what lies past a shorter Ground's end is kept (sanitizeRow), and a turn brings it in
    const int s = (int)rowSlotSteps(*pj, 1);
    int past = -1;
    for (int k = 0; k < pj->nRowEvents; ++k)
        if (pj->rowEvents[k].slot == 1 && pj->rowEvents[k].step >= s) past = k;
    if (past >= 0) {
        past = rowEventMove(*pj, past, pj->rowEvents[past].step + 1);
        ok(pj->rowEvents[past].step < s, "a change past its slot's end comes back in at the first turn");
    }
}

void names() {
    auto pj = song();
    const struct {
        core::Landing what;
        const char* name;
    } kNames[] = {{mute(3, true), "MUTE 4"},
                  {mute(9, false), "SOUND 10"},
                  {change(LandKind::Fill, FH_FILL), "FILL"},
                  {change(LandKind::Fill, FH_NONE), "FILL OFF"},
                  {change(LandKind::Fill, FH_DRAIN), "DRAIN"},
                  {change(LandKind::CardLand, 0, cardId("D07")), deckCard(cardId("D07"))->name},
                  {change(LandKind::CardLand, 0, 65000), "CARD ?"},
                  {change(LandKind::CardLift, 2), "LIFT WHERE"},
                  {change(LandKind::PhraseNow, 0), "PHRASE 1"}};
    for (const auto& n : kNames) {
        pj->nRowEvents = 0;
        rowEventAdd(*pj, 0, 0, n.what);
        ok(name(*pj, 0) == n.name, std::string(n.name) + ", not " + name(*pj, 0));
    }
    pj->nRowEvents = 0;
    pj->scale = 0;
    while (parallelScale(pj->scale) == pj->scale) ++pj->scale;   // (the first with a parallel to borrow from)
    rowEventAdd(*pj, 0, 0, change(LandKind::Chord, 0));
    const std::string home = name(*pj, 0);
    pj->rowEvents[0].what.a |= core::kChordTapBorrow;
    ok(home[0] == 'I' && name(*pj, 0) != home,
       "a chord by its numeral, a borrowed one by its own: " + home + ", " + name(*pj, 0));
    ok(when(0) == "1.1.1" && when(cap::kStepsPerBar) == "2.1.1" &&
           when(cap::kStepsPerBar + cap::kStepsPerBeat + 2) == "2.2.3",
       "counted from 1: " + when(cap::kStepsPerBar + cap::kStepsPerBeat + 2));
}

void sessions() {
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        std::mt19937 rng(seed);
        const auto r1 = [&](int n) { return (int)(rng() % (uint32_t)n); };
        auto pj = song();
        for (int k = 0; k < 40; ++k)
            rowEventAdd(*pj, r1(3), (uint32_t)r1((int)rowSlotSteps(*pj, 0)),
                        r1(3) ? mute(r1(3), r1(2)) : change(r1(2) ? LandKind::Fill : LandKind::CardLift, r1(3)));
        const auto kinds = [&] {
            std::vector<std::string> v;
            for (int k = 0; k < pj->nRowEvents; ++k) v.push_back(std::to_string(pj->rowEvents[k].slot) + name(*pj, k));
            std::sort(v.begin(), v.end());
            return v;
        };
        const auto was = kinds();
        for (int m = 0; m < 200; ++m) {
            const int i = r1(pj->nRowEvents), from = pj->rowEvents[i].step, slot = pj->rowEvents[i].slot,
                      to = from + r1(41) - 20;
            const std::string what = name(*pj, i);
            const int at = rowEventMove(*pj, i, to);
            const RowEvent& e = pj->rowEvents[at];
            const std::string s = "seed " + std::to_string(seed) + ", move " + std::to_string(m);
            ok(e.slot == slot && name(*pj, at) == what, s + ": the index follows the change");
            ok(to == from || (to > from ? e.step >= from : e.step <= from), s + ": never the other way");
            for (int k = rowFirst(*pj, slot, e.step);
                 k < pj->nRowEvents && pj->rowEvents[k].slot == slot && pj->rowEvents[k].step == e.step; ++k)
                ok(k == at || !rowReplaces(pj->rowEvents[k].what, e.what), s + ": two that cannot share a step");
        }
        ok(kinds() == was, "seed " + std::to_string(seed) + ": nothing came or went");
        ok(inOrder(*pj), "seed " + std::to_string(seed) + ": in order");
    }
}

// Knob moves as changes: the slot's list against one sorted by step; a run moves whole
void runs() {
    for (uint32_t seed = 1; seed <= 60; ++seed) {
        std::mt19937 rng(seed);
        const auto r1 = [&](int n) { return (int)(rng() % (uint32_t)n); };
        auto pj = song();
        const std::string at = "seed " + std::to_string(seed);
        // (crowded steps; and a full song)
        const int most = seed == 60 ? cap::kSongMoves : 120, span = seed % 3 ? (int)rowSlotSteps(*pj, 0) : 6;
        for (int k = 0; k < 30; ++k) rowEventAdd(*pj, r1(3), (uint32_t)r1(span), mute(r1(8), r1(2)));
        for (int k = 0; k < most * 4 && pj->moves.n < most; ++k)
            moveSet(
                pj->moves,
                moveOf(seed == 60 ? 1 : r1(3), (uint32_t)r1(span),
                       SongKnob{(core::UnitId)(1 + r1(8)), MoveKind::Slot, (uint8_t)r1(30), (uint8_t)r1(10)}, r1(100)));
        for (int slot = 0; slot < 3; ++slot) {
            struct At {
                int step, kind, i;
            };
            std::vector<At> want;
            for (int i = 0; i < pj->nRowEvents; ++i)
                if (pj->rowEvents[i].slot == slot) want.push_back({pj->rowEvents[i].step, 0, i});
            for (int i = 0; i < pj->moves.n; ++i)
                if (pj->moves.v[i].slot == slot &&
                    (!i || pj->moves.v[i - 1].slot != slot || !(knobOf(pj->moves.v[i - 1]) == knobOf(pj->moves.v[i]))))
                    want.push_back({pj->moves.v[i].step, 1, i});
            std::sort(want.begin(), want.end(), [](const At& a, const At& b) {
                return a.step != b.step ? a.step < b.step : a.kind != b.kind ? a.kind < b.kind : a.i < b.i;
            });
            ok(rowItems(*pj, slot) == (int)want.size(), at + ": the count is every change and every run");
            bool all = true;
            for (int k = 0; k < (int)want.size(); ++k) {
                const RowItem it = rowItem(*pj, slot, k);
                all = all && it.at == want[(size_t)k].i && it.run == (want[(size_t)k].kind == 1) &&
                    rowItemPlace(*pj, slot, it) == k;
            }
            ok(all, at + ": in the order they play");
            ok(rowItem(*pj, slot, -1).at < 0 && rowItem(*pj, slot, (int)want.size()).at < 0,
               at + ": and none past the ends");
        }
    }
    auto pj = song();
    const SongKnob k{core::unit::Colour, MoveKind::Colour, 1, 4}, other{core::unit::Colour, MoveKind::Colour, 2, 4};
    const int last = (int)rowSlotSteps(*pj, 1) - 1;
    for (const int s : {10, 14, 20}) moveSet(pj->moves, moveOf(1, (uint32_t)s, k, s));
    moveSet(pj->moves, moveOf(1, 12, other, 5));
    const auto steps = [&] {
        std::string t;
        for (int i = 0; i < pj->moves.n; ++i) t += std::to_string(pj->moves.v[i].step) + " ";
        return t;
    };
    rowRunMove(*pj, 0, 13);
    ok(steps() == "13 17 23 12 ", "a run moves whole, and no other with it: " + steps());
    rowRunMove(*pj, 0, -40);
    ok(steps() == "0 4 10 12 ", "back to the slot's first step, in its shape: " + steps());
    rowRunMove(*pj, 0, 100000);
    ok(pj->moves.v[2].step == last && pj->moves.v[0].step == last - 10,
       "and on until its last move is on the slot's last step: " + steps());
}

}   // namespace

int main() {
    moves();
    runs();
    names();
    sessions();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
