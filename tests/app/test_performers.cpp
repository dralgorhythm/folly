#include <functional>
// Cards on the table and a held TEMP write into the song in memory; none of that may reach a saved song, the work file,
// the next song loaded or the one UNDO brings back. Every table card once through each, then random sets from fixed
// seeds.
#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/capacity/Hand.h"
#include "ScreenStates.h"
#include "ToRow.h"
#include "app/PhraseBank.h"
#include "app/Starters.h"
#include "app/FactoryKits.h"
#include "app/Mint.h"
#include "app/Row.h"
#include "app/Performers.h"
#include "app/Deck.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        if (fails < 40) printf("FAIL %s\n", m.c_str());
    }
}

namespace {

void key(Rig& r, Key k) {
    r.key(k);
    r.sv.now += 500;
    r.ui->tick();
}
void dots(Rig& r, Key k) {
    r.shiftKey(k);
    r.sv.now += 500;
    r.ui->tick();
}
uint8_t& knobOf(WorldSetup& w, int i) { return i == cap::kWorldKnobs ? w.mischief : w.knobs[i]; }
void run(Rig& r, int blocks) {   // the sequencer, whether or not it plays
    if (!r.seq) {
        r.seq = new Sequencer(*r.pj, r.tp, r.sink);
        r.seq->setSampleRate(48000);
        r.sv.seq = r.seq;
    }
    for (int b = 0; b < blocks; ++b) {
        r.seq->process(128, r.sv.now);
        r.seq->rings(false);
        if (b % 8 == 7) {
            r.sv.now += 21;
            r.ui->tick();
        }
    }
}
void hand(Rig& r, int slot) {
    r.ui->keyDown(Key::Glob);
    r.ui->layerDown(slot);
    r.ui->layerUp(slot);
    r.ui->keyUp(Key::Glob);
}
void projects(Rig& r, int row) {
    if (r.ui->mode() != Mode::ProjectM) key(r, Key::File);
    toRow(*r.ui, row);
}
void save(Rig& r) {   // the second press answers "replaces"
    r.ui->keyDown(Key::Shift);
    r.key(Key::Ok);
    if (r.ui->asking()) {
        r.sv.now += 500;
        r.key(Key::Ok);
    }
    r.ui->keyUp(Key::Shift);
    key(r, Key::Lane);
}
void load(Rig& r) {
    r.key(Key::Ok);
    if (r.ui->asking()) {
        r.sv.now += 500;
        r.key(Key::Ok);
    }
}
void undo(Rig& r) {
    r.key(Key::SongK);
    if (r.ui->asking()) {
        r.sv.now += 500;
        r.key(Key::SongK);
    }
}
std::string differs(const Project& a, const Project& b) {
    std::string w;
    if (memcmp(a.sounds, b.sounds, sizeof(a.sounds))) w += " sounds";
    if (memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof(a.grounds))) w += " grounds";
    if (memcmp(&a.fx, &b.fx, sizeof(a.fx))) w += " effects";
    if (a.master != b.master || a.key != b.key) w += " master";
    return w;
}
std::unique_ptr<Project> copyOf(const Project& p) { return std::unique_ptr<Project>(new Project(p)); }
std::unique_ptr<Project> inSlot(Rig& r, int slot) {
    std::unique_ptr<Project> p(new Project);
    int missing = 0;
    ok(r.sv.loadSlot(slot, *p, missing), "the slot reads back");
    return p;
}
std::vector<const CardDef*> tableCards() {
    std::vector<const CardDef*> v;
    for (int k = 0; k < kDeckCards; ++k)
        if (kDeck[k].slot != CardSlot::None) v.push_back(&kDeck[k]);
    return v;
}
void deal(Rig& r, int factory) {
    makeFactoryProject(factory ? kNewRow - kDemoRow + factory - 1 : 0, *r.pj);
    projects(r, 0);
    save(r);
}

// CardTable's lift and Temp::cardsCame stand on this. A Replay adds to nothing.
void slotsAreApart() {
    // two sections share no lane
    const auto apart = [](CardTarget a, CardTarget b) {
        return a != b && a >= CardTarget::Floor && b >= CardTarget::Floor;
    };
    for (const CardDef* a : tableCards())
        for (int i = 0; i < a->nFx; ++i)
            for (int j = 0; j < i; ++j)
                ok(!(a->fx(i).what == a->fx(j).what && a->fx(i).what != CardDo::Replay &&
                     a->fx(i).index == a->fx(j).index) ||
                       apart(a->fx(i).target, a->fx(j).target),
                   std::string(a->name) + " adds to one value twice");
    for (const CardDef* a : tableCards())
        for (const CardDef* b : tableCards()) {
            if (a->slot >= b->slot) continue;
            for (int i = 0; i < a->nFx; ++i)
                for (int j = 0; j < b->nFx; ++j) {
                    const CardFx &x = a->fx(i), &y = b->fx(j);
                    const bool world = (x.what == CardDo::Swap) != (y.what == CardDo::Swap) &&
                        (x.what == CardDo::WorldKnob || x.what == CardDo::Cycle || x.what == CardDo::Reseed ||
                         y.what == CardDo::WorldKnob || y.what == CardDo::Cycle || y.what == CardDo::Reseed);
                    ok(!world && (x.what == CardDo::Rest || !(x.what == y.what && x.index == y.index)),
                       std::string(a->name) + " and " + b->name + " move the same value from two slots");
                }
        }
}

// Lift takes four bars to raise the resting Energy, then Music Box lowers it: what a clamp held back is not lost
void twoOnTheRest() {
    for (int rest = EN_BREAK; rest <= EN_PEAK; ++rest)
        for (int how = 0; how < 3; ++how) {
            Project pj;
            makeFactoryProject(0, pj);
            pj.grounds[0].rest = (uint8_t)rest;
            const auto song = copyOf(pj);
            const CardCtx c{0, 0, nullptr};
            CardTable t;
            t.land(pj, cardId("M07"), c);
            for (uint32_t s = 1; s <= 4 * cap::kStepsPerBar; ++s) t.step(pj, s, c);
            ok(pj.grounds[0].rest == (rest < EN_PEAK ? rest + 1 : rest), "Lift has lifted");
            t.land(pj, cardId("M17"), c);
            if (how == 2) t.home(pj);
            else {
                t.lift(pj, how ? CardSlot::Where : CardSlot::When, c);
                t.lift(pj, how ? CardSlot::When : CardSlot::Where, c);
            }
            static const char* const kHow[] = {"Lift first", "Music Box first", "both at once"};
            ok(!t.any() && differs(pj, *song).empty(),
               std::string("off a resting Energy of ") + std::to_string(rest) + ", " + kHow[how] + differs(pj, *song));
        }
}

void sectionCards() {
    const auto pj = std::unique_ptr<Project>(new Project);
    for (const StarterDef& s : kStarters) {
        makeFactoryProject(0, *pj);
        dealStarter(*pj, s.card, 0, true);
        const auto song = copyOf(*pj);
        const CardCtx c{0, 0, nullptr};
        for (const char* key : {"M18", "M20"}) {
            CardTable t;
            const bool floor = !strcmp(key, "M18");
            const bool took = t.land(*pj, floor ? cardId("M18") : cardId("M20"), c);
            bool any = false;
            for (int l = 0; l < cap::kLanes; ++l) {
                const RoleGroup g = roleDesc(pj->sounds[l].role).group;
                const bool in = floor ? g == RoleGroup::Floor : g == RoleGroup::Harmony || g == RoleGroup::Air;
                any = any || (in && !song->sounds[l].mute);
                ok(t.mutes(l) == (took && in) && pj->sounds[l].mute == song->sounds[l].mute,
                   std::string(s.name) + ": " + key + " mutes its section and no other lane, and writes no mute");
            }
            ok(took == any, std::string(s.name) + ": " + key + " lands when its section plays");
            if (took) t.lift(*pj, CardSlot::Where, c);
            ok(differs(*pj, *song).empty(), std::string(s.name) + ": " + key + " lifts home" + differs(*pj, *song));
        }
    }
}

// Switch Chairs trades PHRASE, LENGTH and ROTATE; the lift also holds when a card refused on top took it off for a
// moment
void phrasesTrade() {
    const auto pj = std::unique_ptr<Project>(new Project);
    makeFactoryProject(0, *pj);
    dealStarter(*pj, cardId("S08"), 0, true);
    constexpr int kBass = 4, kLead = 5;
    Ground& g = pj->grounds[0];
    g.lanes[kLead].rotate = 3;
    g.lanes[kLead].len = 12;
    const auto song = copyOf(*pj);
    const LaneHead bass = g.lanes[kBass], lead = g.lanes[kLead];
    const auto has = [](const LaneHead& h, const LaneHead& from) {
        return h.phrase == from.phrase && h.len == from.len && h.rotate == from.rotate;
    };
    const CardCtx c{0, 0, nullptr};
    CardTable t;
    ok(t.land(*pj, cardId("M21"), c) && has(g.lanes[kBass], lead) && has(g.lanes[kLead], bass),
       "the bass and the lead trade phrases");
    ok(!t.land(*pj, cardId("M01"), c) && has(g.lanes[kBass], lead) && has(g.lanes[kLead], bass),
       "a card refused on top leaves the trade as it was");
    t.lift(*pj, CardSlot::When, c);
    ok(differs(*pj, *song).empty(), "the lift puts both back" + differs(*pj, *song));

    t.land(*pj, cardId("M21"), c);
    setSource(g.lanes[kBass], SRC_STEPS);   // as PRINT does: the steps and the length are the lane's own now
    t.lift(*pj, CardSlot::When, c);
    ok(has(g.lanes[kLead], lead) && g.lanes[kBass].len == lead.len,
       "a lane that left its phrase keeps what it has, the other gets its own back");

    CardTable alone;
    ok(!alone.land(*pj, cardId("M21"), c) && !alone.any(), "one phrase lane has none to trade with: refused");
}

// Turn the Page
void pageTurns() {
    Rig r;
    dealStarter(*r.pj, cardId("S08"), 0, true);
    r.pj->hand[0] = cardId("M22");
    constexpr int kKick = 0, kBass = 4;
    r.ui->layerDown(kBass);
    r.ui->layerUp(kBass);
    const LaneHead was = r.pj->grounds[0].lanes[kBass];
    const LaneHead& h = r.pj->grounds[0].lanes[kBass];
    hand(r, 0);
    const Phrase* p = phraseAt(*r.pj, h.phrase);
    ok(h.phrase != was.phrase && p && p->kind == phraseAt(*r.pj, was.phrase)->kind && h.len == p->len,
       "the bass plays another bass phrase");
    hand(r, 0);
    ok(h.phrase == was.phrase && h.len == was.len && !r.tp.cards.any(), "the lift brings its own back");
    r.ui->layerDown(kKick);
    r.ui->layerUp(kKick);
    hand(r, 0);
    ok(!r.tp.cards.any(), "a lane of steps has no page to turn: refused");
}

// Another Drummer takes over whatever a drum lane played: steps, a world, a phrase
void anotherDrummer() {
    const uint16_t id = cardId("M30");
    int sources = 0, dealt = 0;   // bits: the kinds of pattern it took over
    for (const char* starter : {"S15", "S03", "S08", "S10", "the demo"}) {
        const std::string n = std::string("Another Drummer on ") + starter;
        Rig r;
        if (starter[0] == 'S') dealStarter(*r.pj, cardId(starter), 0, true);
        else dealDemo(*r.pj);
        Ground& g = r.pj->grounds[0];
        for (int kept = 0; kept < 2; ++kept) {
            r.pj->hand[0] = id;
            r.ui->layerDown(kept);
            r.ui->layerUp(kept);
            LaneHead was[cap::kLanes], first[cap::kLanes];
            memcpy(was, g.lanes, sizeof was);
            bool other = false;
            for (int time = 0; time < 3; ++time) {
                hand(r, 0);
                ok(r.tp.cards.any(), n + ": lands");
                for (int l = 0; l < cap::kLanes; ++l) {
                    const LaneHead& h = g.lanes[l];
                    if (!CardTable::drumLane(*r.pj, g, kept, l)) {
                        ok(!memcmp(&h, &was[l], sizeof h),
                           n + ": the selected lane and every lane that is no drum keep theirs");
                        continue;
                    }
                    const Phrase* p = phraseAt(*r.pj, h.phrase);
                    ok(heardFrom(h) == SRC_PHRASE && p && CardTable::drumsMayPlay(*r.pj, l, *p) && h.len == p->len &&
                           !h.rotate && phraseRate(h) == PR_NORMAL,
                       n + ": a drum lane plays a phrase of its KIND, whole");
                    ok(heardFrom(was[l]) != SRC_PHRASE || was[l].phrase != h.phrase, n + ": another one than it had");
                    sources |= 1 << heardFrom(was[l]);
                    ++dealt;
                    if (time) other = other || h.phrase != first[l].phrase;
                }
                if (!time) memcpy(first, g.lanes, sizeof first);
                hand(r, 0);
                ok(!r.tp.cards.any() && !memcmp(was, g.lanes, sizeof was), n + ": the lift brings the old beat back");
            }
            ok(other, n + ": landed again, another beat");
        }
    }
    ok(dealt && (sources & 1 << SRC_STEPS) && (sources & 1 << SRC_WORLD) && (sources & 1 << SRC_PHRASE),
       "it took over steps, worlds and phrases");
}

// A card lends a lane a phrase or a length, and PATTERN is turned under it: the lane's own length comes through
void cardsKeepTheLaneLength() {
    for (int turned = 0; turned < 2; ++turned) {
        const std::string n = turned ? "Another Drummer, PATTERN turned back under it: " : "Another Drummer: ";
        Rig r;
        dealStarter(*r.pj, cardId("S01"), 0, true);
        Ground& g = r.pj->grounds[0];
        int l = 1;
        while (l < cap::kLanes && !CardTable::drumLane(*r.pj, g, 0, l)) ++l;
        ok(l < cap::kLanes, n + "a drum lane");
        LaneHead& h = g.lanes[l];
        setSource(h, SRC_STEPS);
        h.len = 64;
        h.lenAway = 0;
        const LaneHead own = h;
        r.pj->hand[0] = cardId("M30");
        r.ui->layerDown(0);
        r.ui->layerUp(0);
        hand(r, 0);
        ok(heardFrom(h) == SRC_PHRASE && h.len == phraseAt(*r.pj, h.phrase)->len && h.lenAway == 64,
           n + "the phrase's length plays, the lane's is kept");
        if (turned) {
            lanePlays(h, SRC_STEPS);
            ok(h.len == 64, n + "64 again: " + std::to_string(h.len));
        }
        hand(r, 0);
        ok(turned ? heardFrom(h) == SRC_STEPS && h.len == 64 : !memcmp(&h, &own, sizeof h),
           n + "lifted, 64 long: " + std::to_string(h.len));
    }
    const CardDef* seven = nullptr;
    for (const CardDef& d : kDeck)
        for (int i = 0; i < d.nFx; ++i)
            if (d.fx(i).what == CardDo::Length) seven = &d;
    for (int from = 0; from < 2; ++from) {
        const std::string n = from ? "a LENGTH card on a phrase: " : "a LENGTH card on steps: ";
        Rig r;
        dealStarter(*r.pj, cardId("S01"), 0, true);
        LaneHead& h = r.pj->grounds[0].lanes[0];
        setSource(h, from ? SRC_PHRASE : SRC_STEPS);
        h.len = 48;
        h.lenAway = 32;
        h.euK = h.euR = 0;
        r.ui->layerDown(0);
        r.ui->layerUp(0);
        r.pj->hand[0] = seven->id;
        hand(r, 0);
        ok(h.len == 7 && h.lenAway == 32, n + "7 long");
        lanePlays(h, from ? SRC_STEPS : SRC_PHRASE);
        ok(h.len == 32, n + "the other length is untouched");
        hand(r, 0);
        ok(!r.tp.cards.any() && h.len == 32 && h.lenAway == 48,
           n + "lifted, each has its own: " + std::to_string(h.len) + " and " + std::to_string(h.lenAway));
    }
}

void lengthCardOnAStarter() {
    uint16_t seven = 0;
    for (const CardDef& d : kDeck)
        for (int i = 0; i < d.nFx; ++i)
            if (d.fx(i).what == CardDo::Length) seven = d.id;
    for (int turned = 0; turned < 2; ++turned) {
        Rig r;
        dealStarter(*r.pj, cardId("S15"), 0, true);
        Ground& g = r.pj->grounds[0];
        int l = 0;
        while (l < cap::kLanes && (heardFrom(g.lanes[l]) != SRC_PHRASE || g.lanes[l].lenAway)) ++l;
        ok(l < cap::kLanes, "a Starter's phrase lane");
        LaneHead& h = g.lanes[l];
        const LaneHead was = h;
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        r.pj->hand[0] = seven;
        for (int time = 0; time < 2; ++time) {
            hand(r, 0);
            ok(h.len == 7, "the card lies: 7 long");
            if (turned) lanePlays(h, SRC_STEPS);
            hand(r, 0);
            ok(turned ? heardFrom(h) == SRC_STEPS && h.len == was.len : !memcmp(&h, &was, sizeof h),
               "lifted, the length from before it: " + std::to_string(h.len));
            h = was;
        }
    }
}

void demoBreaks() {
    Rig r;
    dealDemo(*r.pj);
    int cut = 0;
    for (const Ground& g : r.pj->grounds) {
        int more[EN_PEAK + 1] = {};
        for (int l = 0; l < cap::kLanes; ++l)
            for (int i = 0; i < g.lanes[l].len; ++i) {
                const StepCore& s = stepAt(g, l, i);
                if (!stepOn(s)) continue;
                ok(!aboveWindow(s, EN_PEAK), "ENERGY up never takes a hit of the demo away");
                cut += energyLo(s) == EN_GROUND;
                ++more[energyLo(s)];
            }
        const int d = (int)(&g - r.pj->grounds);
        if (d < 4)
            ok(more[EN_LIFT] >= 4 && more[EN_LIFT] + more[EN_PEAK] <= 40,
               "a few hits of each of the demo's Grounds wait for LIFT");
    }
    ok(cut > 50, "ENERGY at BREAK takes the floor out of the demo");
}

void laneAlone() {
    for (int playing = 0; playing < 2; ++playing) {
        const std::string n = playing ? "playing: " : "stopped: ";
        Rig r;
        dealDemo(*r.pj);
        run(r, 1);
        if (playing) {
            key(r, Key::Play);
            run(r, 40);
        }
        const auto muted = [&] {
            int m = 0;
            for (int i = 0; i < cap::kLanes; ++i) m |= (r.pj->sounds[i].mute != 0) << i;
            return m;
        };
        const auto alone = [&](int lane) {
            r.ui->keyDown(Key::Mute);
            r.ui->layerDown(lane);
            for (int i = 0; i < 40; ++i) {
                r.sv.now += 20;
                r.ui->tick();
            }
            r.ui->layerUp(lane);
            r.ui->keyUp(Key::Mute);
        };
        const int was = muted(), all = (1 << cap::kLanes) - 1;
        r.ui->undoing().start();
        alone(0);
        if (playing) {
            ok(muted() == was, n + "nothing before the bar line");
            run(r, 1500);
        }
        ok(muted() == (all & ~1), n + "lane 1 alone");
        alone(0);
        if (playing) run(r, 1500);
        ok(muted() == was, n + "the same again: the lanes that played are back, and no other");
        alone(6);
        if (playing) run(r, 1500);
        ok(muted() == (all & ~(1 << 6)), n + "another lane alone");
        r.sv.now += 2000;
        r.ui->tick();
        undo(r);
        ok(muted() == was, n + "one UNDO brings all of them back");
    }
}

void undoOfOldThings() {
    for (int playing = 0; playing < 2; ++playing) {
        Rig r;
        dealDemo(*r.pj);
        run(r, 1);
        if (playing) key(r, Key::Play);
        r.ui->undoing().start();
        const auto rest = [&](uint32_t ms) {
            for (uint32_t t = 0; t < ms; t += 20) {
                r.sv.now += 20;
                r.ui->tick();
            }
        };
        const auto filter = [&] { return r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER]; };
        const int home = filter();
        r.ui->turn(7, -8);
        rest(2000);
        const int first = filter();
        r.ui->turn(7, -8);
        rest(40000);
        const int second = filter();
        r.ui->turn(7, -8);
        rest(2000);
        r.key(Key::SongK);
        ok(filter() == second && !r.ui->asking(), "UNDO of a fresh turn is not asked about");
        rest(500);
        r.key(Key::SongK);
        if (playing) {
            ok(filter() == second && r.ui->asking(), "playing: a turn 40 s old is asked about, and still heard");
            rest(500);
            r.key(Key::SongK);
        }
        ok(filter() == first, "then it goes back");
        rest(500);
        r.key(Key::SongK);
        ok(filter() == home, "and the ones behind it follow without a question");
    }
}

// Ground 4's kicks hold DUCK DEPTH
void stepsKeepTheirOwn() {
    Rig r;
    dealDemo(*r.pj);
    r.tp.pat = cap::kGrounds > 3 ? 3 : 0;
    r.shiftKey(Key::Mixer);
    r.key(Key::Left);   // round to PUMP
    r.ui->turn(3, 5);
    ok(r.ui->toast() && !strcmp(r.ui->toast(), "16 STEPS HOLD PUMP DEPTH"),
       std::string("PUMP's DEPTH says who holds it: ") + (r.ui->toast() ? r.ui->toast() : ""));
    r.ui->turn(1, 5);
    ok(!r.ui->toast() || !strstr(r.ui->toast(), "LENGTH"), "and a knob nobody holds does not");
    dealStarter(*r.pj, cardId("S09"), 0, true);
    r.tp.pat = 0;
    const auto said = [&](int knob) {
        for (int t = 0; t < 5000; t += 20) {
            r.sv.now += 20;
            r.ui->tick();
        }
        r.ui->turn(knob, -5);
        return std::string(r.ui->toast() ? r.ui->toast() : "");
    };
    ok(said(3) == "NO LANE HAS PUMP" && said(1) == "NO LANE HAS PUMP",
       "DEPTH and LENGTH with no lane to dip: " + said(3));
    r.pj->sounds[1].colour[engines::colour::DUCK] = 300;
    ok(said(3).empty(), "and with one, nothing: " + said(3));
}

void drummerAgain() {
    Rig r;
    dealStarter(*r.pj, cardId("S08"), 0, true);
    Ground& g = r.pj->grounds[0];
    r.pj->hand[0] = cardId("M30");
    hand(r, 0);
    const uint8_t sel = r.tp.cards.slot(CardSlot::When).sel;
    // the table fills up behind it: what the lift needs keeps its place
    for (int i = 0; i < r.ui->phrases().count(); ++i) {
        uint16_t under[kTableSlots * cap::kCardMoves];
        keepPhrase(*r.pj, r.ui->phrases().at(i), under, r.tp.cards.phrasesUnder(under, kTableSlots * cap::kCardMoves));
    }
    CardTable t;
    hand(r, 0);
    for (int l = 0; l < cap::kLanes; ++l)
        ok(heardFrom(g.lanes[l]) != SRC_PHRASE || phraseAt(*r.pj, g.lanes[l].phrase),
           "a lane's old phrase is still in the project");
    LaneHead home[cap::kLanes];
    memcpy(home, g.lanes, sizeof home);
    const CardCtx c{0, sel, nullptr};
    ok(t.land(*r.pj, cardId("M30"), c), "the song lands it");
    LaneHead one[cap::kLanes];
    memcpy(one, g.lanes, sizeof one);
    ok(t.land(*r.pj, cardId("D01"), CardCtx{0, 0, nullptr}), "another card of WHEN covers it");
    t.lift(*r.pj, CardSlot::When, CardCtx{0, t.slot(CardSlot::When).coveredSel, nullptr});
    ok(!memcmp(one, g.lanes, sizeof one), "and lifts: the same beat");
    t.lift(*r.pj, CardSlot::When, c);
    ok(!memcmp(home, g.lanes, sizeof home) && !t.any(), "and that one lifts to the old beat");
}

// On Night Map: C MINOR, i VI iv v
void harmonyCards() {
    const auto pj = std::unique_ptr<Project>(new Project);
    makeFactoryProject(0, *pj);
    dealStarter(*pj, cardId("S06"), 0, true);
    const auto song = copyOf(*pj);
    Progression& pr = pj->grounds[0].prog;
    const Progression was = pr;
    const CardCtx c{0, 0, nullptr};
    CardTable t;
    const auto home = [&](const char* what) {
        t.lift(*pj, CardSlot::What, c);
        ok(differs(*pj, *song).empty(), std::string(what) + " lifts home" + differs(*pj, *song));
    };
    ok(t.land(*pj, cardId("M23"), c) && pj->key == 2, "Up the Stairs: C becomes D");
    home("the key");
    pj->key = 11;
    ok(t.land(*pj, cardId("M23"), c) && pj->key == 1, "B goes round to C#");
    t.lift(*pj, CardSlot::What, c);
    pj->key = song->key;
    ok(t.land(*pj, cardId("M24"), c) && !strcmp(kScales[pj->scale].name, "LYDIAN"), "Strange Daylight: LYDIAN");
    home("the scale");
    ok(t.land(*pj, cardId("M26"), c) && pr.length == 1 && pr.slots[0].degree == was.slots[0].degree,
       "Stay Here: the first chord alone");
    home("the pedal");
    ok(t.land(*pj, cardId("M25"), c) && pr.slots[0].degree == was.slots[1].degree &&
           pr.slots[was.length - 1].degree == was.slots[0].degree,
       "Late to the Story: the second chord first, the first one last");
    ok(t.land(*pj, cardId("M27"), c) && pr.turnaround == 1, "The Way Home: TURNAROUND on, beside the turned chords");
    t.lift(*pj, CardSlot::When, c);
    ok(pr.turnaround == 0, "and off again");
    pr.length = 2;
    t.lift(*pj, CardSlot::What, c);
    ok(!memcmp(pr.slots, was.slots, sizeof pr.slots) && pr.length == 2,
       "a LENGTH turned under it stays, and every chord is back in its slot");
    pr = was;
    pr.length = 1;
    ok(!t.land(*pj, cardId("M25"), c) && !t.land(*pj, cardId("M26"), c) && !t.any(),
       "one chord: nothing to turn or to hold, both refused");
}

void everyCard() {
    int refused = 0;
    for (const CardDef* d : tableCards()) {
        const std::string n = d->name;
        Rig r;
        makeFactoryProject(kNewRow - kDemoRow, *r.pj);
        projects(r, 1);
        save(r);
        const auto other = copyOf(*r.pj);
        r.pj->hand[0] = d->id;
        deal(r, 0);
        r.pj->hand[0] = d->id;
        projects(r, 0);
        save(r);
        const auto song = inSlot(r, 0);
        r.ui->undoing().start();
        const auto before = copyOf(*r.pj);
        hand(r, 0);
        if (!r.tp.cards.any()) {   // nothing for it to change in this song
            ok(!memcmp(before.get(), r.pj, sizeof(Project)) && !r.ui->edited() && r.pj->hand[0] == d->id,
               n + ": refused here, nothing moved and it is still in the hand");
            ++refused;
            continue;
        }
        // ramps under way
        for (uint32_t s = 1; s < (d->life ? d->life * 16u : 60u); ++s)
            r.tp.cards.step(*r.pj, s, CardCtx{0, 0, nullptr});
        const bool down = r.tp.cards.any();
        ok(down && !r.ui->edited(), n + ": a card on the table is not an edit");
        const auto playing = copyOf(*r.pj);

        r.sv.now += 2000;
        r.ui->tick();
        r.sv.now += 2000;
        r.ui->tick();
        projects(r, 0);
        save(r);
        ok(differs(*inSlot(r, 0), *song).empty(),
           n + ": saved with it down," + differs(*inSlot(r, 0), *song) + " changed in the slot");
        ok(differs(*playing, *r.pj).empty() && r.tp.cards.any(),
           n + ": the save moves nothing that plays, and the card stays");
        ++r.pj->bpm;
        const int kept = r.sv.keeps;
        r.ui->keyDown(Key::Shift);
        r.ui->keyUp(Key::Shift);
        for (int i = 0; i < 4; ++i) {
            r.sv.now += 600;
            r.ui->tick();
        }
        {
            std::unique_ptr<Project> w(new Project), scratch(new Project);
            MemSource src(r.sv.work);
            int missing = 0;
            ok(r.sv.keeps > kept && readProject(src, *scratch, *w, r.sv.lib, &missing), n + ": the work is kept");
            ok(differs(*w, *song).empty(),
               n + ": kept with it down," + differs(*w, *song) + " changed in the work file");
        }
        projects(r, 1);
        load(r);
        const auto next = copyOf(*r.pj);
        ok(!r.tp.cards.any() && differs(*next, *other).empty(),
           n + ": the next song starts with an empty table," + differs(*next, *other));
        undo(r);
        ok(r.tp.cards.any() && differs(*playing, *r.pj).empty(),
           n + ": UNDO of the load brings the song back with the card on it," + differs(*playing, *r.pj));
        ok(differs(r.ui->clean(), *song).empty(),
           n + ": and under the card it is the song's own," + differs(r.ui->clean(), *song));
    }
    printf("  %d card(s) had nothing to change in the demo\n", refused);
}

void nothingWaitsForTheNextSong() {
    Rig r;
    deal(r, 0);
    r.pj->hand[0] = cardId("D07");
    run(r, 1);
    key(r, Key::Lane);
    key(r, Key::Play);
    run(r, 20);
    hand(r, 0);
    run(r, 1);   // the sequencer has it now, and waits for the bar
    ok(!r.tp.cards.any() && r.seq->landingsWaiting() == 1, "a card waits for its bar");
    projects(r, -1);
    load(r);
    const auto next = copyOf(*r.pj);
    run(r, 4);
    ok(!r.tp.cards.any() && r.seq->landingsWaiting() == 0 && differs(*next, *r.pj).empty(),
       "and is not in the next song," + differs(*next, *r.pj));
}

// A landed GLIDE takes a beat to arrive: a copy taken then has its values home
void savedMidGlide() {
    Rig r;
    deal(r, 0);
    Mover& column = r.pj->sounds[0].movers[0];
    const int16_t home = column.depth;
    const auto song = copyOf(*r.pj);
    run(r, 1);
    key(r, Key::Lane);
    key(r, Key::Play);
    run(r, 20);
    TempLog& t = r.tp.temp;
    t.e[0] = TempEdit{(uint32_t)((const uint8_t*)&column.depth - (const uint8_t*)r.pj), home, 2, 1};
    t.e[1] = TempEdit{kTempVoid, 0, 2, 1};   // one a new sound made void meanwhile: nothing to glide
    t.n = 2;
    column.depth = (int16_t)(home + 500);
    tempLetGo(*r.pj, t);
    r.tp.landings.push(core::Landing{core::LandKind::TempRelease, core::LandGrid::Step, 1, 0, t.posted});
    for (int b = 0; b < 400 && (tempPending(t) || column.depth > home + 400); ++b) run(r, 1);
    ok(!tempPending(t) && t.gliding && column.depth > home, "a GLIDE is on its way");
    Project out;
    copyClean(*r.pj, r.tp, r.sv, out);
    ok(differs(out, *song).empty(), "a copy mid-glide has it home," + differs(out, *song));
    ok(column.depth > home, "and what plays glides on");
    projects(r, 0);
    load(r);
    run(r, 4);
    ok(!t.gliding && differs(*r.pj, *song).empty(), "a load mid-glide lets it go," + differs(*r.pj, *song));
}

// The interrupt lands, lifts or trades between the turn's read and its write, or after it
void cardDuringATurn() {
    static const char* const keys[] = {"D07", "D06", "M04"};
    for (int held = 0; held < 2; ++held)
        for (const char* k : keys)
            for (int lift = 0; lift < 2; ++lift)
                for (int late = 0; late < 2; ++late) {
                    Rig r;
                    makeFactoryProject(0, *r.pj);
                    Ground& g = r.pj->grounds[0];
                    if (g.worlds[1].type == core::kNoUnit) {
                        g.worlds[1] = g.worlds[0];
                        g.worlds[1].seed ^= 77;
                    }
                    // MISCHIEF too, Gremlins'
                    for (int i = 0; i <= cap::kWorldKnobs; ++i) {
                        knobOf(g.worlds[0], i) = 30;
                        knobOf(g.worlds[1], i) = 60;
                    }
                    r.pj->sounds[0].colour[engines::colour::FILTER] = 0;
                    const auto song = copyOf(*r.pj);
                    TempOverlay over(*r.pj, r.tp.temp, r.tp.pat);
                    const CardCtx c{0, 0, nullptr, &over};
                    const uint16_t id = cardId(k);
                    const CardSlot slot = deckCard(id)->slot;
                    if (lift) r.tp.cards.land(*r.pj, id, c);
                    const auto interrupt = [&] {
                        if (lift) r.tp.cards.lift(*r.pj, slot, c);
                        else r.tp.cards.land(*r.pj, id, c);
                    };
                    Temp& t = r.ui->temp();
                    if (held) t.press();
                    const auto turn = [&] {   // FILTER and a world knob
                        int16_t& f = r.pj->sounds[0].colour[engines::colour::FILTER];
                        uint8_t& w = knobOf(g.worlds[0], deckCard(cardId("D06"))->fx(0).index);
                        const int a = f, b = w;
                        if (!late) interrupt();
                        f = (int16_t)(a + 20);
                        w = (uint8_t)(b + 3);
                        if (late) interrupt();
                    };
                    t.edit(*r.pj, 0, turn);
                    Project out;
                    copyClean(*r.pj, r.tp, r.sv, out);
                    const std::string n = std::string(k) + (lift ? " lifts" : " lands") +
                        (late ? " after" : " inside") + (held ? " a TEMP turn" : " a turn");
                    const std::string d = differs(out, *song);
                    if (held) ok(d.empty(), n + ": the song is as it was," + d);
                    else {
                        ok(out.sounds[0].colour[engines::colour::FILTER] == 20,
                           n + ": the turn is 20, and is " +
                               std::to_string(out.sounds[0].colour[engines::colour::FILTER]));
                        const int knob = deckCard(cardId("D06"))->fx(0).index;
                        if (std::string(k) != "M04")
                            ok(knobOf(out.grounds[0].worlds[0], knob) == 33,
                               n + ": the world knob is 33, and is " +
                                   std::to_string(knobOf(out.grounds[0].worlds[0], knob)));
                    }
                    if (held) {
                        t.home(*r.pj);
                        r.tp.temp.held = 0;
                    }
                }
}

// TempOverlay::ManyLooks (a step line's sixteen song knobs) agrees with one look at a time, also after the worlds trade
// places in the middle
void manyLooksSayTheSame() {
    Rig r;
    makeFactoryProject(0, *r.pj);
    Ground& g = r.pj->grounds[0];
    g.worlds[1] = g.worlds[0];
    TempLog& log = r.tp.temp;
    log.held = 1;
    constexpr int kStep = 7;
    for (int i = 0; i < cap::kTempEdits - 1; ++i) {
        void* at = i % 2 ? (void*)&r.pj->sounds[i % app::kSounds].params[i * kStep % cap::kSoundParams]
                         : (void*)&knobOf(g.worlds[0], i / 2 % cap::kWorldKnobs);
        log.e[i] =
            TempEdit{(uint32_t)((uint8_t*)at - (uint8_t*)r.pj), (int16_t)(1000 + i), (uint8_t)(i % 2 ? 2 : 1), 0};
    }
    log.e[cap::kTempEdits - 1] = TempEdit{kTempVoid, 0, 2, 0};
    log.n = cap::kTempEdits;
    TempOverlay over(*r.pj, log, r.tp.pat);
    const auto all = [&] {
        std::vector<int> v;
        for (Sound& so : r.pj->sounds)
            for (int16_t& p : so.params) v.push_back(over.home(&p, 2));
        for (Sound& so : r.pj->sounds)
            for (int16_t& p : so.colour) v.push_back(over.home(&p, 2));
        for (WorldSetup& w : g.worlds)
            for (int k = 0; k <= cap::kWorldKnobs; ++k) v.push_back(over.home(&knobOf(w, k), 1));
        return v;
    };
    const std::vector<int> plain = all();
    ok(std::count_if(plain.begin(), plain.end(), [](int v) { return v >= 1000; }) > cap::kTempEdits / 2,
       "the held values are found");
    std::vector<int> many, traded;
    {
        const TempOverlay::ManyLooks looks(over);
        many = all();
        over.swapWorlds(g);
        traded = all();
    }
    ok(many == plain, "many looks at once say what one at a time says");
    ok(traded == all() && traded != plain, "and after the worlds trade places");
}

// The card lands after the big copy, before the audio is held. This keeps copyPerformed's list whole: a card that
// writes a Ground field the list lacks fails here.
void aCardLandsMidCopy() {
    struct Lands : EngineControl {
        std::function<void()> first;
        void holdAudio(bool h) override {
            if (h && first) {
                auto f = first;
                first = nullptr;
                f();
            }
        }
    };
    int landed = 0;
    for (const CardDef* d : tableCards()) {
        Rig r;
        makeFactoryProject(0, *r.pj);
        Project& pj = *r.pj;
        Ground& g = pj.grounds[0];
        if (d->nFx && d->fx(0).target == CardTarget::World) g.worlds[0].type = (uint8_t)d->fx(0).arg;
        g.prog.length = 4;
        for (int i = 0; i < 4; ++i) g.prog.slots[i].degree = (uint8_t)i;
        const auto song = copyOf(pj);
        bool did = false;
        Lands e;
        e.first = [&] { did = r.tp.cards.land(pj, d->id, CardCtx{0, 0, nullptr}); };
        auto out = copyOf(pj);
        copyClean(pj, r.tp, e, *out);
        landed += did;
        ok(differs(*out, *song).empty(),
           std::string(d->name) + ": a copy as it lands is the song," + differs(*out, *song));
    }
    ok(landed > 20, "most cards land on this song: " + std::to_string(landed));
}

// On the very values a card moves, from low and from high, so clamps are met on both sides
void everyCardUnderTemp() {
    int met = 0;
    for (const CardDef* d : tableCards())
        for (int order = 0; order < 4; ++order)
            for (int high = 0; high < 2; ++high) {
                static const char* const kOrders[] = {"hold, land, let go, lift", "hold, land, lift, let go",
                                                      "land, hold, lift, let go", "land, hold, let go, lift"};
                Rig r;
                makeFactoryProject(0, *r.pj);
                Project& pj = *r.pj;
                Ground& g = pj.grounds[0];
                g.worlds[0].type =
                    d->nFx && d->fx(0).target == CardTarget::World ? (uint8_t)d->fx(0).arg : g.worlds[0].type;
                g.worlds[1] = g.worlds[0];
                for (int s = 0; s < 2; ++s)
                    for (int i = 0; i <= cap::kWorldKnobs; ++i)
                        knobOf(g.worlds[s], i) = (uint8_t)(high ? 120 - s : 5 + s + i);
                for (Sound& so : pj.sounds)
                    for (int i = 0; i < 13; ++i)
                        if (high) so.colour[i] = (int16_t)(engines::colour::kParamDefs[i].hi - 40);
                g.rest = high ? EN_PEAK : EN_BREAK;
                const auto song = copyOf(pj);
                TempOverlay over(pj, r.tp.temp, r.tp.pat);
                const CardCtx c{0, 0, nullptr, &over};
                std::vector<std::pair<size_t, int>> at;
                {
                    const auto p = copyOf(pj);
                    CardTable t;
                    t.land(*p, d->id, CardCtx{0, 0, nullptr});
                    t.eachAdded(*p, [&](void* v, int wide) {
                        const size_t o = (size_t)((uint8_t*)v - (uint8_t*)p.get());
                        bool takes = false;   // QUANTIZE, a root and the resting Energy are not TEMP's to hold
                        tempRanges(
                            0, [&](size_t off, size_t len, int, bool) { takes = takes || (o >= off && o < off + len); },
                            [](size_t, size_t) {});
                        if (takes) at.push_back({o, wide});
                    });
                }
                Temp& t = r.ui->temp();
                const std::string n = std::string(d->name) + (high ? ", from high: " : ", from low: ") + kOrders[order];
                const auto same = [&](const char* when) {
                    Project out;
                    copyClean(pj, r.tp, r.sv, out);
                    ok(differs(out, *song).empty(), n + ": a copy " + when + differs(out, *song));
                };
                const auto hold = [&] {
                    t.press();
                    for (const auto& a : at) {
                        if (r.tp.temp.n >= cap::kTempEdits - 2 * (cap::kWorldKnobs + 1)) break;
                        t.edit(pj, 0, [&] {
                            uint8_t* v = (uint8_t*)&pj + a.first;
                            if (a.second == 2) *(int16_t*)v = (int16_t)(*(int16_t*)v + 37);
                            else *v = (uint8_t)(*v ^ 21);
                        });
                    }
                    for (int i = 0; i <= cap::kWorldKnobs; ++i) t.edit(pj, 0, [&] { knobOf(g.worlds[0], i) ^= 9; });
                    met += r.tp.temp.n;
                    same("held");
                };
                const auto letGo = [&] {
                    r.tp.temp.held = 0;
                    t.home(pj);
                    same("after TEMP");
                };
                const auto land = [&] {
                    r.tp.cards.land(pj, d->id, c);
                    for (uint32_t s = 1; s < 12; ++s) r.tp.cards.step(pj, s, c);
                    same("with the card");
                };
                const auto lift = [&] {
                    r.tp.cards.lift(pj, d->slot, c);
                    same("without the card");
                };
                if (order < 2) {
                    hold();
                    land();
                } else {
                    land();
                    hold();
                }
                if (order == 0 || order == 3) {
                    letGo();
                    lift();
                } else {
                    lift();
                    letGo();
                }
                ok(differs(pj, *song).empty(), n + ": the song is as it was," + differs(pj, *song));
            }
    printf("%d values held\n", met);
}

// TEMP may hold the knob at the end the card pushes to, or away from it: only the song's own value counts
void roomIsMeasuredAtHome() {
    // full: the song's own value is at the end, and TEMP holds it in the middle
    for (int full = 0; full < 2; ++full) {
        Rig r;
        makeFactoryProject(0, *r.pj);
        const CardDef* d = deckCard(cardId("D07"));
        const CardFx& f = d->fx(0);
        const core::ParamDef& p = engines::colour::kParamDefs[f.index];
        const int end = f.by > 0 ? p.hi : p.lo;
        for (Sound& so : r.pj->sounds) so.colour[f.index] = (int16_t)(full ? end : 0);
        const auto song = copyOf(*r.pj);
        TempOverlay over(*r.pj, r.tp.temp, r.tp.pat);
        Temp& t = r.ui->temp();
        t.press();
        for (Sound& so : r.pj->sounds) t.edit(*r.pj, 0, [&] { so.colour[f.index] = (int16_t)(full ? 0 : end); });
        const bool took = r.tp.cards.land(*r.pj, d->id, CardCtx{0, 0, nullptr, &over});
        ok(took == !full,
           std::string(d->name) +
               (full ? ": refused, the song has no room for it" : ": lands, the song has room for it"));
        Project out;
        copyClean(*r.pj, r.tp, r.sv, out);
        ok(differs(out, *song).empty(), "the song is as it was," + differs(out, *song));
        r.tp.temp.held = 0;
        t.home(*r.pj);
    }
}

Kit kitOfRow(int row) {
    Kit k{};
    ok(factoryKitInto(kFactoryKits[row].id, k), "a factory kit");
    return k;
}

template <class Rnd>
void songOf(Project& pj, const std::vector<const CardDef*>& cards, Rnd&& rnd) {
    while (pj.rowLen) rowSlotRemove(pj, 0);
    pj.moves = MoveList{};
    for (int g = 0; g < 2; ++g) {
        pj.grounds[g].bars = 1;
        pj.grounds[g].fitted = 0;
        rowSlotInsert(pj, g, g);
    }
    for (int i = 0; i < 12; ++i) {
        const int l = rnd(kLanes), w = rnd(cap::kWorldSlots);
        const core::UnitId world = pj.grounds[0].worlds[w].type;
        SongKnob k{core::unit::Colour, MoveKind::Colour, (uint8_t)rnd(cap::kColourParams), (uint8_t)l};
        if (i % 4 == 1) k = SongKnob{pj.sounds[l].engine, MoveKind::Sound, (uint8_t)(1 + rnd(12)), (uint8_t)l};
        else if (i % 4 == 2 && world != core::kNoUnit)
            k = SongKnob{world, MoveKind::World, (uint8_t)rnd(cap::kWorldKnobs), (uint8_t)w};
        else if (i == 3) k = SongKnob{core::kNoUnit, MoveKind::Energy, 0, 0};
        else if (i % 4 == 3) k = SongKnob{core::kNoUnit, MoveKind::Thin, 0, (uint8_t)l};
        const KnobRange to = knobRange(k, engines::paramsOf);
        if (!to.known || !knobSpot(pj, k, 0).at) continue;
        for (int m = 0; m < 2; ++m)
            moveSet(pj.moves, moveOf(rnd(2), (uint32_t)rnd(cap::kStepsPerBar), k, to.lo + rnd(to.hi - to.lo + 1)));
    }
    for (int i = 0; i < 6; ++i) {
        const int slot = rnd(2);
        core::Landing l{core::LandKind::MuteSet, core::LandGrid::Step, 0, (uint8_t)rnd(kLanes), (uint16_t)rnd(2)};
        if (i % 2)
            l = core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0,
                              cards[(size_t)rnd((int)cards.size())]->id};
        rowEventAdd(pj, slot, (uint32_t)rnd(cap::kStepsPerBar), l);
    }
}
void randomSets() {
    const auto cards = tableCards();
    int turnedSongs = 0, turnedOwn = 0, parked = 0;
    for (int kind = 0; kind < 8; ++kind)
        for (uint32_t n = 0; n < 40; ++n) {
            uint32_t x = n * 7919u + (uint32_t)kind * 104729u + 1;
            auto rnd = [&](int m) {
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                return (int)(x % (uint32_t)m);
            };
            const bool temps = kind != 0, hands = kind != 1, kits = kind == 3 || kind == 5 || kind == 7,
                       rows = kind >= 4, slotKits = kind >= 6;
            static const char* const kKinds[] = {"cards",
                                                 "TEMP",
                                                 "cards and TEMP",
                                                 "cards, TEMP and kits",
                                                 "a song, cards and TEMP",
                                                 "a song, cards, TEMP and kits",
                                                 "a song with a kit in it, cards and TEMP",
                                                 "a song with a kit in it, cards, TEMP and kits"};
            const std::string who = std::string(kKinds[kind]) + ", seed " + std::to_string(n);
            Rig r;
            makeFactoryProject(kNewRow - kDemoRow, *r.pj);
            projects(r, 1);
            save(r);
            deal(r, 0);
            for (int i = 0; i < 10; ++i) r.pj->hand[i] = cards[(size_t)rnd((int)cards.size())]->id;
            r.pj->tempRelease = (uint8_t)rnd(2);
            if (rows) songOf(*r.pj, cards, rnd);
            if (slotKits) r.pj->row[rnd(2)].kit = (uint8_t)(1 + rnd(kFactoryKitCount));
            projects(r, 0);
            save(r);
            const auto song = inSlot(r, 0);
            const auto play = [&] {
                if (rows) {
                    r.ui->debugFirstPages();
                    if (!r.ui->onSong()) dots(r, Key::Lane);
                    while (r.ui->rowCursor()) key(r, Key::Left);
                }
                key(r, Key::Play);
            };
            r.ui->undoing().start();
            Kit staged{}, home{};
            r.tp.kit.staged = &staged;
            r.tp.songKit.home = &home;
            run(r, 1);
            play();
            bool held = false;
            const auto pedal = [&](int cc) {
                r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
                r.ui->midiKnobs();
            };
            for (int s = 0; s < 50; ++s) {
                const int what = rnd(8);
                if (temps && !rnd(3)) {   // MORPH: what the last TEMP hold turned, parked; it waits while TEMP is held
                    pedal(rnd(4) ? rnd(128) : 0);
                    parked += r.ui->tempHeld() && !held;
                }
                if (rows && !r.tp.playing) play();
                // a knob the song holds is the song's till STOP; any other the player's own
                if (rows && !held && !r.ui->undoing().away() && r.tp.songPlaying && !rnd(3)) {
                    int lane = rnd(kLanes), knob = rnd(kParamsPerPage);
                    for (int k = 0; k < r.tp.knobs.n && rnd(4); ++k)   // mostly one the song has
                        if (const SongKnob& at = r.tp.knobs.k[k].knob;
                            at.kind == MoveKind::Colour && at.index < kParamsPerPage) {
                            lane = at.at;
                            knob = at.index;
                        }
                    r.ui->layerDown(lane);
                    key(r, Key::Lane);
                    r.ui->debugFirstPages();
                    key(r, viewOf(Place::Colour).key);
                    const auto was = copyOf(*r.pj);
                    r.ui->turn(knob, rnd(2) ? 3 : -3);
                    for (int l = 0; l < kLanes; ++l)
                        for (int i = 0; i < cap::kColourParams; ++i) {
                            int16_t& now = r.pj->sounds[l].colour[i];
                            if (now == was->sounds[l].colour[i]) continue;
                            bool songs = false;
                            for (int k = 0; k < r.tp.knobs.n; ++k)
                                songs = songs || r.tp.knobs.k[k].off == (uint32_t)((uint8_t*)&now - (uint8_t*)r.pj);
                            if (songs || r.tp.songKit.on) ++turnedSongs;
                            else {   // under a card, no further than its range
                                const core::ParamDef& d = engines::colour::kParamDefs[i];
                                int16_t& own = song->sounds[l].colour[i];
                                own = (int16_t)clampi(now - r.tp.cards.added(*r.pj, &now), d.lo, d.hi);
                                ++turnedOwn;
                            }
                        }
                }
                if (what == 0) {
                    projects(r, 0);
                    save(r);
                    const std::string d = differs(*inSlot(r, 0), *song);
                    ok(d.empty(), who + ": saved after " + std::to_string(s) + " moves:" + d);
                } else if (what == 1) {
                    projects(r, 1);
                    load(r);
                    held = false;
                    r.ui->keyUp(Key::StepK);
                    run(r, rnd(8));
                    undo(r);
                    ok(differs(r.ui->clean(), *song).empty(),
                       who + ": back after " + std::to_string(s) + " moves:" + differs(r.ui->clean(), *song));
                    key(r, Key::Lane);
                    run(r, 1);   // the sequencer must see the stop before PLAY
                    play();
                } else if (hands && (!temps || what < 4)) {
                    if (rnd(2)) r.ui->keyDown(Key::Shift);
                    hand(r, rnd(10));
                    r.ui->keyUp(Key::Shift);
                } else if (kits && what == 7) {
                    Kit k = kitOfRow(rnd(kFactoryKitCount));
                    // Landed: the song had come to its end
                    const KitPost at = postKitSwap(*r.pj, r.tp, r.sv, k, core::LandGrid::Step);
                    if (at == KitPost::Landed) applyKit(*song, k);
                    if (at == KitPost::Posted) {
                        for (int b = 0; b < 200 && kitPending(r.tp.kit); ++b) run(r, 1);
                        run(r, 8);
                        ok(!kitPending(r.tp.kit), who + ": the kit lands");
                        applyKit(*song, k);
                    }
                } else if (temps && what < 6) {
                    if (held) r.ui->keyUp(Key::StepK);
                    else r.ui->keyDown(Key::StepK);
                    held = !held;
                } else if (held) {   // only what TEMP keeps: a setup move stays by design
                    r.ui->layerDown(rnd(10));
                    key(r, Key::Lane);
                    r.ui->debugFirstPages();
                    key(r, viewOf(rnd(3) ? Place::Colour : Place::World).key);
                    if (rnd(2)) key(r, Key::Right);
                    for (int k = 0; k < 6; ++k) {
                        const auto was = copyOf(*r.pj);
                        const int edits = r.tp.temp.n;
                        r.ui->turn(rnd(8), rnd(2) ? 5 : -5);
                        r.sv.now += 200;
                        r.ui->tick();   // LANE IN lands when the hand rests
                        if (r.tp.temp.n != edits || differs(*was, *r.pj).empty()) continue;
                        TempLog log = r.tp.temp;
                        log.held = 1;
                        const auto a = copyOf(*was), b = copyOf(*r.pj);
                        tempHome(*a, log);
                        tempHome(*b, log);
                        if (!differs(*a, *b).empty()) *r.pj = *was;
                    }
                }
                run(r, rnd(120));
            }
            if (held) r.ui->keyUp(Key::StepK);
            projects(r, 0);
            save(r);
            pedal(0);
            ok(differs(*inSlot(r, 0), *song).empty(),
               who + ": the song ends as it began:" + differs(*inSlot(r, 0), *song));
            // In memory: what still waits lands, a glide ends, and the hand lifts the cards in any order
            run(r, 1600);
            key(r, Key::Stop);
            run(r, 4);
            const int first = rnd(kTableSlots);
            for (int i = 0; i < 8 && r.tp.cards.any(); ++i) {
                const CardSlot s = (CardSlot)((first + i) % kTableSlots);
                if (!r.tp.cards.idAt(s)) continue;
                r.pj->hand[0] = r.tp.cards.idAt(s);
                hand(r, 0);
            }
            ok(!r.tp.cards.any() && differs(*r.pj, *song).empty(),
               who + ": and in memory once every card is lifted by hand:" + differs(*r.pj, *song));
        }
    ok(parked > 100, "a parked pedal under them: " + std::to_string(parked));
    ok(turnedSongs > 20 && turnedOwn > 20,
       "turns of the song's knobs and of others: " + std::to_string(turnedSongs) + ", " + std::to_string(turnedOwn));
}

void loadOverASongInTheMaking() {
    Rig r;
    deal(r, 0);
    projects(r, 1);
    save(r);
    while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
    r.ui->undoing().start();
    run(r, 1);
    if (!r.ui->onSong()) dots(r, Key::Lane);
    r.ui->keyDown(Key::Rec);
    key(r, Key::Play);
    r.ui->keyUp(Key::Rec);
    run(r, 200);
    ok(r.tp.draft.on && !r.pj->rowLen, "a song is being made");
    projects(r, 1);
    load(r);
    run(r, 2);
    undo(r);
    ok(r.pj->rowLen == 1, "UNDO of the load: the song it was is there");
    run(r, 200);
    undo(r);
    ok(!r.pj->rowLen, "and one more takes the take out");
}

// A minted card plays what TEMP was playing when it was minted
void mintedPlaysWhatTempPlayed() {
    Rig r;
    deal(r, 0);
    Project& pj = *r.pj;
    Ground& g = pj.grounds[0];
    const auto song = copyOf(pj);
    TempLog log{};
    auto hold = [&](void* at, int wide, int by) {
        TempEdit& e = log.e[log.n];
        e = TempEdit{(uint32_t)((uint8_t*)at - (uint8_t*)&pj), 0, (uint8_t)wide, 0};
        e.home = (int16_t)tempGet(pj, e);
        tempPut(pj, e, e.home + by);
        log.n = (uint8_t)(log.n + 1);
    };
    uint16_t hits[cap::kLanes] = {};
    int playing = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        if (pj.sounds[l].engine != core::kNoUnit && !pj.sounds[l].mute) {
            hits[l] = (uint16_t)(1 + l % 3);
            ++playing;
        }
    ok(playing >= 3, "the factory song has lanes that play");
    log.held = 1;
    using namespace engines::colour;
    for (int l = 0, n = 0; l < cap::kLanes && n < 3; ++l)
        if (hits[l]) {
            hold(&pj.sounds[l].colour[n == 0 ? FILTER : n == 1 ? REVERB : DRIVE], 2, n == 0 ? -250 : 180);
            ++n;
        }
    for (int l = cap::kLanes - 1; l >= 0; --l)
        if (hits[l]) {
            hold(&g.lanes[l].root, 1, 5);
            break;
        }
    hold(&g.rest, 1, g.rest < EN_PEAK ? 1 : -1);
    const bool world = g.worlds[0].type != core::kNoUnit;
    if (world) hold(&g.worlds[0].knobs[0], 1, g.worlds[0].knobs[0] < 100 ? 17 : -17);
    const auto during = copyOf(pj);
    const CardCtx ctx{0, 0, hits};
    uint16_t id = 0;
    ok(mintCard(pj, log, ctx, id) == Minted::Made && isMinted(id) && pj.minted[0].nFx == (world ? 6 : 5),
       "TEMP's hold is minted");
    tempHome(pj, log);
    const auto home = copyOf(pj);
    ok(differs(pj, *song).empty(), "TEMP is home: the song is as it was," + differs(pj, *song));
    CardTable table;
    ok(table.land(pj, id, ctx) && table.idAt((CardSlot)pj.minted[0].slot) == id, "the minted card lands on its slot");
    ok(differs(pj, *during).empty(), "and plays what TEMP was playing," + differs(pj, *during));
    for (int i = 0; i < 40; ++i) table.step(pj, (uint32_t)i, ctx);
    ok(differs(pj, *during).empty(), "it stays (no LIFE, no ramp)");
    ok(table.lift(pj, (CardSlot)pj.minted[0].slot, ctx) && !memcmp(&pj, home.get(), sizeof(Project)),
       "lifted: the song is as it was, byte for byte");

    run(r, 1);
    key(r, Key::Lane);
    key(r, Key::Play);
    run(r, 8);
    const uint32_t landed = r.tp.landed;
    r.tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id});
    for (int b = 0; b < 400 && r.tp.landed == landed; ++b) run(r, 1);
    ok(r.tp.landed != landed && r.tp.cards.idAt((CardSlot)pj.minted[0].slot) == id,
       "a CardLand of its id lands it in the interrupt");
    r.tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, (uint16_t)(id + 1)});
    run(r, 200);
    ok(r.tp.cards.idAt((CardSlot)pj.minted[0].slot) == id, "an id the project does not have lands nothing");

    key(r, Key::Play);
    run(r, 4);
    ok(rowSlotInsert(pj, 0, 0) &&
           rowEventAdd(pj, 0, 2, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id}),
       "the song row plays the minted card");
    projects(r, 0);
    save(r);
    pj.minted[0] = MintedCard{};
    pj.nRowEvents = 0;
    projects(r, 0);
    load(r);
    run(r, 4);
    const CardSlot slot = (CardSlot)pj.minted[0].slot;
    ok(pj.minted[0].id == id && pj.nRowEvents == 1 && !r.tp.cards.idAt(slot),
       "saved and loaded: the card and the row's change are back, the table is clear");
    r.tp.pat = 0;
    r.tp.pstep = 0;
    r.tp.gstep = -1;
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    r.tp.playGen = r.tp.playGen + 1;
    r.tp.playing = 1;
    for (int b = 0; b < 400 && r.tp.cards.idAt(slot) != id; ++b) run(r, 1);
    ok(r.tp.songPlaying && r.tp.cards.idAt(slot) == id, "and the song lands it");
    r.tp.playing = 0;
    r.tp.songPlaying = 0;
    run(r, 8);
    ok(!r.tp.cards.idAt(slot), "STOP: the song's card goes home, a minted one too");
    ok(rowSlotInsert(pj, 1, 0), "a second slot");
    r.tp.pat = 0;
    r.tp.pstep = 0;
    r.tp.gstep = -1;
    r.tp.startRow = 1;
    r.tp.songPlaying = 1;
    r.tp.playGen = r.tp.playGen + 1;
    r.tp.playing = 1;
    for (int b = 0; b < 40 && r.tp.cards.idAt(slot) != id; ++b) run(r, 1);
    ok(r.tp.cards.idAt(slot) == id, "started at the second slot, the minted card the first left down is down");
    r.tp.playing = 0;
    r.tp.songPlaying = 0;
    run(r, 8);
}

}   // namespace

void fourWorlds() {
    constexpr int kC = cap::kWorldSlots - 2, kD = cap::kWorldSlots - 1;
    Rig r;
    Ground& g = r.pj->grounds[0];
    static const core::UnitId types[] = {core::unit::Fireflies, core::unit::Aftershock, core::unit::Owls,
                                         core::unit::Sandpile};
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        g.worlds[s] = WorldSetup{};
        g.worlds[s].type = types[s];
        g.worlds[s].seed = 100u + (uint32_t)s;
        g.worlds[s].hear = s && s < kD ? (uint8_t)(s - 1) : kHearNone;   // C hears B, who hears A; D hears nobody
        setSource(g.lanes[s], SRC_WORLD);
        g.lanes[s].world = (uint8_t)s;
    }
    setRide(g.lanes[kLanes - 1], cap::kWorldSlots);
    const auto song = copyOf(*r.pj);
    static std::vector<uint8_t> file(kMaxFileBytes);
    file.resize(encodeProject(*r.pj, file.data(), (uint32_t)file.size()));
    static Project scratch, back;
    MemSource in(file);
    ok(readProject(in, scratch, back) && !memcmp(back.grounds[0].worlds, g.worlds, sizeof g.worlds) &&
           back.grounds[0].lanes[kD].world == kD && rideOf(back.grounds[0].lanes[kLanes - 1]) == cap::kWorldSlots,
       "a song keeps four Worlds, who plays what, and who rides the fourth");
    TempOverlay over(*r.pj, r.tp.temp, r.tp.pat);
    r.ui->temp().press();
    r.ui->temp().edit(*r.pj, 0, [&] { g.worlds[0].knobs[0] ^= 9; });
    ok(r.tp.temp.worlds == (1u << kD) - 1,
       "TEMP on A gives a home copy to A, to B who hears it, and to C who hears B, not to D (" +
           std::to_string(r.tp.temp.worlds) + ")");
    over.swapWorlds(g);
    ok(g.worlds[0].type == types[1] && g.worlds[1].type == types[0] &&
           !memcmp(&g.worlds[kC], &song->grounds[0].worlds[kC], 2 * sizeof(WorldSetup)),
       "TRADE SKIES trades the first two and leaves the others");
    ok(worldSlotOf(CardTarget::WorldB) == 1 && worldSlotOf(CardTarget::WorldC) == kC &&
           worldSlotOf(CardTarget::WorldD) == kD && worldSlotOf(CardTarget::All) < 0,
       "a card names each World");
}

void fourWorldsByHand() {
    Rig r;
    Ground& g = r.pj->grounds[0];
    for (WorldSetup& w : g.worlds) w = WorldSetup{};
    for (LaneHead& h : g.lanes) h.over = 0;
    r.ui->undoing().start();
    std::vector<std::unique_ptr<Project>> was;
    const auto rest = [&] {
        for (int i = 0; i < 8; ++i) {
            r.sv.now += 200;
            r.ui->tick();
        }
    };
    std::set<int> seats;   // a World that must hear a lane takes the last place, so not in the lanes' order
    const auto held = [&] {
        int n = 0;
        for (const WorldSetup& w : g.worlds) n += worlds::find(w.type) != nullptr;
        return n;
    };
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        r.ui->layerDown(s);
        r.ui->layerUp(s);
        key(r, Key::Osc1);
        rest();
        was.push_back(copyOf(*r.pj));
        // it lands when the hand rests
        for (int i = 0; i < 2 * worlds::places() && held() <= s; ++i) {
            r.ui->turn(0, 1);
            rest();
        }
        key(r, Key::Lane);
        ok(held() == s + 1 && g.lanes[s].over && seats.insert(g.lanes[s].world).second,
           "LANE IN brings World " + std::to_string(s + 1) + " to the Ground, and the lane goes in");
    }
    std::set<core::UnitId> kinds;
    for (const WorldSetup& w : g.worlds) kinds.insert(w.type);
    ok((int)kinds.size() == cap::kWorldSlots, "four different Worlds");
    const auto four = copyOf(*r.pj);
    projects(r, 0);
    save(r);
    ok(differs(*inSlot(r, 0), *four).empty(), "saved, the four are in the slot:" + differs(*inSlot(r, 0), *four));
    for (int s = cap::kWorldSlots - 1; s >= 0; --s) {
        for (int i = 0; i < 2 && held() > s; ++i) {
            undo(r);
            rest();
        }
        ok(differs(*r.pj, *was[(size_t)s]).empty(),
           "UNDO takes World " + std::to_string(s + 1) +
               " off, and leaves the others:" + differs(*r.pj, *was[(size_t)s]));
    }
    projects(r, 0);
    load(r);
    run(r, 8);
    ok(differs(*r.pj, *four).empty(), "loaded, the four are back:" + differs(*r.pj, *four));
    undo(r);
    run(r, 8);
    ok(differs(*r.pj, *was[0]).empty(),
       "the load taken back, the song before it is as it was:" + differs(*r.pj, *was[0]));
}

// A pedal held still: a Ground that comes, by the bar line or picked while stopped, stands where the pedal says at
// once.
void aGroundUnderAStillPedal() {
    for (const bool playing : {false, true}) {
        const std::string who = playing ? "playing: " : "stopped: ";
        Rig r;
        makeStressProject(*r.pj);
        Project& pj = *r.pj;
        pj.grounds[1] = pj.grounds[2] = pj.grounds[0];
        for (int g = 0; g < 3; ++g)
            for (LaneHead& h : pj.grounds[g].lanes) h.rests = (uint8_t)(10 * g);
        const auto was = copyOf(pj);
        run(r, 8);
        r.ui->keyDown(Key::StepK);
        r.ui->temp().edit(pj, 0, [&] { pj.grounds[0].lanes[2].rests = 80; });
        r.ui->keyUp(Key::StepK);
        run(r, 8);
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, 127});
        r.ui->midiKnobs();
        ok(pj.grounds[0].lanes[2].rests == 80, who + "(the pedal holds THIN)");
        if (playing) key(r, Key::Play);
        for (int g : {1, 2, 0}) {
            if (playing) r.tp.nextPat = (int8_t)g;
            else r.tp.pat = (uint8_t)g;
            for (int i = 0; i < 4000 && r.tp.pat != g; ++i) run(r, 1);
            run(r, 8);
            ok(r.tp.pat == g && pj.grounds[g].lanes[2].rests == 80,
               who + "Ground " + std::to_string(g + 1) + " comes to THIN " +
                   std::to_string(pj.grounds[g].lanes[2].rests) + " of 80 under the pedal");
            ok(pj.grounds[g].lanes[3].rests == 10 * g, who + "and only where the pedal has a knob");
        }
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, 0});
        r.ui->midiKnobs();
        run(r, 4000);
        ok(differs(pj, *was).empty(), who + "the pedal at rest: all as it was" + differs(pj, *was));
    }
}

// All ten lanes' THIN and a World's knob on the pedal, held still over every Ground: the log has only what is away on
// the one that plays.
void thePedalOverEveryGround() {
    Rig r;
    makeStressProject(*r.pj);
    Project& pj = *r.pj;
    for (int g = 0; g < kGrounds; ++g) {
        if (g) pj.grounds[g] = pj.grounds[0];
        pj.grounds[g].worlds[0].type = core::unit::Loom;
        pj.grounds[g].worlds[0].knobs[1] = (uint8_t)(10 + g);
        for (LaneHead& h : pj.grounds[g].lanes) h.rests = 0;
    }
    const auto was = copyOf(pj);
    const auto pedal = [&](int cc) {
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
        r.ui->midiKnobs();
    };
    run(r, 8);
    r.ui->keyDown(Key::StepK);
    r.ui->temp().edit(pj, 0, [&] {
        for (LaneHead& h : pj.grounds[0].lanes) h.rests = 80;
        pj.grounds[0].worlds[0].knobs[1] = 90;
    });
    r.ui->keyUp(Key::StepK);
    run(r, 8);
    pedal(127);
    for (int k = 1; k <= kGrounds; ++k) {
        const int g = k % kGrounds;
        r.tp.pat = (uint8_t)g;
        run(r, 8);
        int there = 0, left = 0;
        for (int o = 0; o < kGrounds; ++o)
            for (const LaneHead& h : pj.grounds[o].lanes) (o == g ? there : left) += h.rests == 80;
        const WorldSetup& w = pj.grounds[g].worlds[0];
        ok(there == kLanes && !left && w.knobs[1] == 90 && r.tp.temp.n == kLanes + 1,
           "Ground " + std::to_string(g + 1) + " under the pedal: " + std::to_string(there) + " lanes' THIN, " +
               std::to_string(left) + " still away on others, " + std::to_string(r.tp.temp.n) + " in the log");
        ok((r.tp.temp.worlds & 1) && r.tp.temp.worldHome[0][1] == 10 + g, "and its World's home copy is this Ground's");
    }
    pedal(0);
    run(r, 4000);
    ok(differs(pj, *was).empty(), "at rest: all as it was" + differs(pj, *was));
}

// MORPH's pedal holds all it can while the song glides all it can, and a block of the sequencer falls wherever the
// audio is let go: each knob on the pedal stays the pedal's, and the song's glides stay the song's.
Rig* gPedal = nullptr;
int gBlocks = 0;
void pedalUnderGlides() {
    Rig r;
    gPedal = &r;
    static Kit staged, home;
    r.tp.kit.staged = &staged;
    r.tp.songKit.home = &home;
    Project& pj = *r.pj;
    makeStressProject(pj);
    pj.rowLen = pj.nRowEvents = 0;
    pj.rowLoop = true;
    pj.moves.n = 0;
    rowSlotInsert(pj, 0, 0);
    const uint32_t end = (uint32_t)rowSlotSteps(pj, 0) - 1;
    int n = 0;
    const auto glides = [&](const SongKnob& k) {
        const KnobRange a = knobRange(k, engines::paramsOf);
        if (!a.known || a.jumps || n == cap::kSongKnobs || !knobSpot(pj, k, 0).at) return;
        moveSet(pj.moves, moveOf(0, 0, k, a.lo));
        moveSet(pj.moves, moveOf(0, end, k, a.hi));
        ++n;
    };
    for (int l = 0; l < kLanes; ++l)
        glides({core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)l});
    for (int i = 0; i < cap::kSoundParams; i += 2)   // the odd ones are the pedal's
        for (int l = 0; l < kLanes; ++l) glides({pj.sounds[l].engine, MoveKind::Sound, (uint8_t)i, (uint8_t)l});
    ok(n == cap::kSongKnobs, "(the song glides " + std::to_string(n) + " knobs)");
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    r.tp.playing = 1;
    r.tp.playGen = 1;
    run(r, 40);
    r.ui->keyDown(Key::StepK);
    int away = 0;
    r.ui->temp().edit(pj, 0, [&] {
        for (int i = 1; i < cap::kSoundParams; i += 2)
            for (int l = 0; l < kLanes && away < cap::kTempEdits; ++l) {
                LearnedSpot at;
                if (!knobSpot(pj, 0, KnobRef{KnobRef::Value, (uint8_t)l, (uint8_t)i, pj.sounds[l].engine}, at) ||
                    at.hi - at.lo < kCcTop)
                    continue;
                int16_t& v = *(int16_t*)at.at;
                v = (int16_t)(v > (at.lo + at.hi) / 2 ? at.lo : at.hi);
                ++away;
            }
    });
    r.ui->keyUp(Key::StepK);
    run(r, 4000);
    const auto pedal = [&](int cc) {
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
        r.ui->midiKnobs();
    };
    const auto mine = [&] {
        int k = 0;
        for (int i = 0; i < r.tp.temp.n; ++i) k += tempMine(pj, r.tp.temp, r.tp.temp.e[i]);
        return k;
    };
    pedal(4);
    ok(away == cap::kTempEdits && r.tp.temp.pedal && mine() == cap::kTempEdits,
       "(the pedal has " + std::to_string(mine()) + " knobs)");
    r.sv.onHold = [](bool h) {
        static bool in = false;
        if (h || in) return;
        in = true;
        ++gBlocks;
        gPedal->seq->process(128, gPedal->sv.now);
        in = false;
    };
    int least = cap::kTempEdits, at = -1, most = 0;
    for (int i = 0; i < 60 * 40; ++i) {
        const int step = i % 80;
        pedal(4 + 3 * (step < 40 ? step : 80 - step));
        r.sv.now += 8;
        if (i % 3 == 0) r.ui->tick();
        const int now = mine();
        if (now < least && at < 0) at = i;
        least = std::min(least, now);
        most = std::max(most, (int)r.tp.temp.n);
    }
    r.sv.onHold = nullptr;
    ok(least == cap::kTempEdits && most == cap::kTempEdits,
       "the pedal keeps every knob under a song's glides: " + std::to_string(least) + " at the least, first after " +
           std::to_string(at) + " moves");
    ok(r.tp.knobs.n == cap::kSongKnobs, "and the song all of its own: " + std::to_string(r.tp.knobs.n));
    int wrong = 0;
    for (const uint32_t kinds : {0u, ~0u, kTempEffects})
        tempRanges(
            0,
            [&](size_t off, size_t len, int wide, bool glide) {
                for (size_t b = 0; b < len; b += (size_t)wide) wrong += tempGlides((uint32_t)(off + b)) != glide;
            },
            [](size_t, size_t) {}, kinds);
    ok(!wrong, "what a pedal logs glides home as a hand's turn does: " + std::to_string(wrong) + " do not");
}

// A pedal pushed while a TEMP release still glides: a DEPTH goes home from wherever the glide had got to.
void aPedalOverAGlide() {
    std::string stays;
    int between = 0;
    for (int gap = 0; gap <= 1400; gap += 100) {
        Rig r;
        makeStressProject(*r.pj);
        Project& pj = *r.pj;
        pj.tempRelease = TEMP_GLIDE;
        int16_t& depth = pj.sounds[6].movers[0].depth;
        depth = 0;
        const auto runs = [&](int blocks) {
            for (int b = 0; b < blocks; ++b) {
                r.seq->process(32, r.sv.now);
                if (b % 8 == 0) {
                    r.sv.now += 6;
                    r.ui->midiKnobs();
                    r.ui->tick();
                }
            }
        };
        const auto pedal = [&](int cc) {
            r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
        };
        run(r, 8);
        key(r, Key::Play);
        runs(200);
        r.ui->keyDown(Key::StepK);
        runs(8);
        r.ui->temp().edit(pj, r.tp.pat, [&] { depth = 90; });
        runs(200);
        r.ui->keyUp(Key::StepK);
        for (int b = 0; b < 9000 && tempPending(r.tp.temp); ++b) runs(1);
        runs(gap);
        between += depth > 0 && depth < 90;
        pedal(127);
        runs(200);
        ok(depth == 90, "the pedal moves DEPTH all the way, pushed " + std::to_string(gap) + " blocks into the glide");
        pedal(0);
        runs(9000);
        if (depth) stays += " " + std::to_string(depth);
    }
    ok(between > 3, "(some pushes came in the middle of the glide: " + std::to_string(between) + ")");
    ok(stays.empty(), "the pedal at rest: DEPTH is home, and does not stay at" + stays);
}

int main() {
    thePedalOverEveryGround();
    aPedalOverAGlide();
    pedalUnderGlides();
    fourWorlds();
    fourWorldsByHand();
    slotsAreApart();
    sectionCards();
    phrasesTrade();
    pageTurns();
    anotherDrummer();
    cardsKeepTheLaneLength();
    lengthCardOnAStarter();
    demoBreaks();
    laneAlone();
    undoOfOldThings();
    stepsKeepTheirOwn();
    drummerAgain();
    harmonyCards();
    twoOnTheRest();
    everyCard();
    nothingWaitsForTheNextSong();
    savedMidGlide();
    cardDuringATurn();
    manyLooksSayTheSame();
    roomIsMeasuredAtHome();
    aCardLandsMidCopy();
    everyCardUnderTemp();
    loadOverASongInTheMaking();
    randomSets();
    mintedPlaysWhatTempPlayed();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
