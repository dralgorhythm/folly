// RIDE (C2, worlds/World.h `ride`; staged as DBOY_RIDE): a lane reads its own steps in the order a world gives. No world rides yet, so this
// brings one: it reads the two bars last to first, or as the clock does.
//   ctest --test-dir tests/build -R ride
#include <memory>
#include <vector>

#include "ScreenStates.h"
#include "app/Cards.h"
#include "app/Deck.h"
#include "app/FactoryPhrases.h"
#include "app/PhraseBank.h"
#include "app/Print.h"
#include "app/Starters.h"
#include "worlds/Registry.h"

static int checks = 0, fails = 0;
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++fails; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

namespace {
int gAsked = 0;
bool gPlain = false;
uint8_t gFlags = 0;
void reset(void*, uint32_t, const uint8_t*) {}
void tick(void*, const worlds::WorldIn&, worlds::WorldOut&) {}
uint8_t ride(const void*, const worlds::WorldIn& in) {
    ++gAsked;
    const int w = (int)(in.tick / cap::kTicksPerStep % worlds::kRideSteps);   // (the tests that turn the order play two bars from PLAY, so this is the window's own place)
    return (uint8_t)(gPlain ? 0 : (((worlds::kRideSteps - 1 - 2 * w) & worlds::kRideStep) | gFlags));   // how far round from the clock's step: 0 as written, or to its mirror
}
worlds::WorldDesc yard() {
    worlds::WorldDesc d = {997, "Yard", {{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}}, 0, {}, {}, 1, reset, tick, nullptr};
    d.ride = ride;
    return d;
}
const worlds::WorldDesc kYard = yard();

struct Heard { core::Tick tick; int lane, pitch; };
struct Notes : NoteSink {
    std::vector<Heard> all;
    int32_t noteOn(const NoteStart& s, int) override { all.push_back({s.tick, s.lane, s.pitch}); return 0; }
    void noteOff(int, int32_t, int) override {}
};

// Two bars of lane 0 and lane 1: every step on, each with a note of its own (lane 0) or only the even ones (lane 1)
std::vector<Heard> play(int ride0, bool world, int len = 32, int micro = 0, int bars = 2, int phraseRateOf = -1) {
    static Project pj;
    makeNewProject(pj);
    Ground& g = pj.grounds[0];
    g.bars = (uint8_t)bars;
    for (int li = 0; li < 2; ++li) {
        g.lanes[li].source = SRC_STEPS;
        g.lanes[li].len = (uint8_t)len;
        for (int i = 0; i < len; ++i) {
            StepCore& sc = stepAt(g, li, i);
            freshStep(sc, 8);
            sc.flags = li == 0 || i % 2 == 0 ? kStepOn : 0;
            sc.note = (int8_t)(i - 16);
            sc.micro = (int8_t)(i % 3 ? micro : 0);   // (some early, some on the line)
        }
    }
    for (int li = 2; li < kLanes; ++li) g.lanes[li].len = 0;
    if (phraseRateOf >= 0) {   // lane 0 plays a phrase that holds what its steps held
        Phrase& ph = pj.phrases[0];
        ph = Phrase{};
        ph.id = 7;
        ph.len = (uint8_t)len;
        for (int i = 0; i < len; ++i) ph.steps[i] = stepAt(g, 0, i);
        g.lanes[0].source = SRC_PHRASE;
        g.lanes[0].phrase = 7;
        setPhraseRate(g.lanes[0], phraseRateOf);
    }
    setRide(g.lanes[0], ride0);
    if (world) { g.worlds[0].type = kYard.id; g.worlds[0].quantize = 0; }
    Notes out;
    const std::unique_ptr<Transport> tp(new Transport);
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    tp->pat = 0;
    tp->playing = 1;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < (bars == 2 ? 2 : 2 * bars) * cap::kStepsPerBar; ++b) seq->process(64, (uint32_t)b);
    return out.all;
}
std::vector<int> pitches(const std::vector<Heard>& h, int lane, int bars = 2) {
    std::vector<int> p;
    for (const Heard& x : h) if (x.lane == lane && x.tick < (core::Tick)(bars * cap::kStepsPerBar * cap::kTicksPerStep)) p.push_back(x.pitch);
    return p;
}
std::vector<core::Tick> ticks(const std::vector<Heard>& h, int lane) {
    std::vector<core::Tick> p;
    for (const Heard& x : h) if (x.lane == lane && x.tick < (core::Tick)(2 * cap::kStepsPerBar * cap::kTicksPerStep)) p.push_back(x.tick);
    return p;
}
}   // namespace

int main() {
    worlds::lend(&kYard);
    const std::vector<Heard> plain = play(0, false);
    const std::vector<int> was = pitches(plain, 0);
    CHECK(was.size() == 32, "the lane as written plays its 32 steps: %d", (int)was.size());

    // the world's order, last to first: the same hits at the same times, each with the note of the step named
    gPlain = false;
    gAsked = 0;
    const std::vector<Heard> ridden = play(1, true);
    const std::vector<int> now = pitches(ridden, 0);
    CHECK(gAsked > 0, "the world is asked");
    CHECK(now.size() == was.size(), "a ridden lane plays as many hits: %d, %d", (int)now.size(), (int)was.size());
    bool turned = now.size() == was.size();
    for (size_t i = 0; turned && i < now.size(); ++i) turned = now[i] == was[was.size() - 1 - i];
    CHECK(turned, "it reads its steps in the world's order, last to first (first note %d, want %d)", now.empty() ? 0 : now[0], was.empty() ? 0 : was.back());
    CHECK(ticks(ridden, 0) == ticks(plain, 0), "... and every hit keeps the clock's time");
    CHECK(pitches(ridden, 1) == pitches(plain, 1) && ticks(ridden, 1) == ticks(plain, 1), "a lane that does not ride plays as written beside it");

    // the plain order is the lane as written, hit for hit
    gPlain = true;
    const std::vector<Heard> same = play(1, true);
    CHECK(pitches(same, 0) == was && ticks(same, 0) == ticks(plain, 0), "a world that answers the plain order changes nothing");

    // riding a slot with no world, or one that gives no order: as written
    const std::vector<Heard> none = play(1, false);
    CHECK(pitches(none, 0) == was, "a lane riding an empty slot plays as written");
    const std::vector<Heard> other = play(2, true);
    CHECK(pitches(other, 0) == was, "... and so does one riding the other slot");

    // a lane shorter than the window: the place named, wrapped at its length
    gPlain = false;
    const std::vector<int> written = pitches(play(0, false, 12), 0), shortLane = pitches(play(1, true, 12), 0);
    bool wraps = shortLane.size() == 32 && written.size() == 32;
    for (size_t i = 0; wraps && i < shortLane.size(); ++i) wraps = shortLane[i] == written[(31 - i) % 12];
    CHECK(wraps, "a 12-step lane reads the step named, wrapped at its length (%d hits)", (int)shortLane.size());

    // steps that start before their line are read a step ahead, in the world's order too: none comes twice, none is lost, and its lead goes with it
    const std::vector<Heard> earlyPlain = play(0, false, 32, -6), early = play(1, true, 32, -6);
    const std::vector<int> ew = pitches(earlyPlain, 0), en = pitches(early, 0);
    // (ridden, the next round's first step is the last one written, which is early: it starts inside these two bars, the 33rd hit)
    bool earlyOk = en.size() == 33 && ew.size() == 32 && en[32] == ew[31];
    for (size_t i = 0; earlyOk && i < 32; ++i) earlyOk = en[i] == ew[31 - i];
    CHECK(earlyOk, "early steps ride too: %d hits ridden, %d as written", (int)en.size(), (int)ew.size());
    int led = 0;
    for (const Heard& x : early) if (x.lane == 0 && x.tick % cap::kTicksPerStep) ++led;
    CHECK(led > 0, "... and they still start before their lines (%d do)", led);

    // a world that sends everything home is the lane as written in a Ground of any length, over two rounds, whatever the lane's length
    gPlain = true;
    for (int bars : {1, 3}) for (int len : {12, 32, 48, 64}) {
        const std::vector<int> a = pitches(play(0, false, len, 0, bars), 0, 2 * bars), b = pitches(play(1, true, len, 0, bars), 0, 2 * bars);
        CHECK(!a.empty() && a == b, "all home in a Ground of %d bars, a lane of %d steps: as written (%d hits, %d)", bars, len, (int)a.size(), (int)b.size());
    }
    // a flag beside the order does not turn the order off
    gPlain = false;
    gFlags = worlds::kRideHeld | worlds::kRideBack;
    const std::vector<int> flagged = pitches(play(1, true), 0);
    CHECK(flagged == now, "an answer with its flags set still rides");
    // kRideTwice: every hit again half a step on, a phrase's too; a lane that doesn't ride hears nothing of it
    gFlags = worlds::kRideTwice;
    for (int rate : {-1, (int)PR_NORMAL}) for (int micro : {0, -6}) {
        const std::vector<Heard> twice = play(1, true, 32, micro, 2, rate);
        gFlags = 0;
        const std::vector<Heard> once = play(1, true, 32, micro, 2, rate);
        gFlags = worlds::kRideTwice;
        const std::vector<int> a = pitches(once, 0), b = pitches(twice, 0);
        bool ok = !a.empty() && b.size() + (micro != 0) == 2 * a.size();   // (the last early hit is the next two bars': its second falls after these)
        for (size_t i = 0; ok && 2 * i + 1 < b.size(); ++i) ok = b[2 * i] == a[i] && b[2 * i + 1] == a[i] && ticks(twice, 0)[2 * i + 1] - ticks(twice, 0)[2 * i] == cap::kTicksPerStep / 2;
        CHECK(ok, "an answer that says twice plays each hit again, half a step on (%d hits, %d; phrase rate %d, %d ticks off)", (int)a.size(), (int)b.size(), rate, micro);
        CHECK(pitches(twice, 1) == pitches(once, 1), "... and only on the lane that rides");
    }
    gFlags = 0;

    // a turn of SPEED leaves RIDE alone; PRINT writes the order down and ends the ride
    {
        LaneHead h{};
        setRide(h, 2);
        setStepRate(h, PR_HALF);
        CHECK(rideOf(h) == 2 && stepRate(h) == PR_HALF, "SPEED keeps RIDE (%d) and RIDE keeps SPEED (%d)", rideOf(h), stepRate(h));
        setPhraseRate(h, PR_DOUBLE);
        CHECK(rideOf(h) == 2 && stepRate(h) == PR_HALF && phraseRate(h) == PR_DOUBLE, "... and a phrase's rate keeps both");
        static Project pj;
        makeNewProject(pj);
        setRide(pj.grounds[0].lanes[0], 1);
        static PrintPlan plan;
        plan = PrintPlan{};
        plan.len = 16;
        applyPrint(pj.grounds[0], 0, plan, nullptr, 0);
        CHECK(rideOf(pj.grounds[0].lanes[0]) == 0, "a printed lane rides no more");
    }

    // ANOTHER DRUMMER deals new drums and takes them back: SPEED comes home with the lane's own beat, and the lane rides all the while
    {
        static Project pj;
        makeNewProject(pj);
        dealStarter(pj, cardId("S08"), 0, true);
        static Phrase store[cap::kPhraseBank];
        static PhraseBank bank;
        bank.init(store, cap::kPhraseBank);
        addFactoryPhrases(bank);
        Ground& g = pj.grounds[0];
        uint16_t kept[cap::kLanes];
        uint32_t drums = 0;
        int n = 0;
        for (int l = 0; l < cap::kLanes; ++l) {
            if (!CardTable::drumLane(pj, g, 0, l)) continue;
            for (int i = 0; i < bank.count(); ++i) {   // (as Ui::keepNewDrums)
                if (!CardTable::drumsMayPlay(pj, l, bank.at(i)) || g.lanes[l].phrase == bank.at(i).id || keepPhrase(pj, bank.at(i), kept, n) < 0) continue;
                kept[n++] = bank.at(i).id;
                drums |= 1u << l;
                break;
            }
            setStepRate(g.lanes[l], PR_HALF);
            setRide(g.lanes[l], 2);
        }
        static CardTable table;
        const CardCtx ctx{0, 0, nullptr};
        const Ground was = g;
        const bool landed = table.land(pj, cardId("M30"), ctx);
        bool dealt = false, rides = true, home = true;
        for (int l = 0; l < cap::kLanes; ++l) if (drums >> l & 1) { dealt |= g.lanes[l].phrase != was.lanes[l].phrase; rides &= rideOf(g.lanes[l]) == 2; }
        CHECK(landed && drums && dealt && rides, "new drums ride as the old did (landed %d, lanes %x, dealt %d)", landed, (unsigned)drums, dealt);
        for (CardSlot at : {CardSlot::When, CardSlot::What, CardSlot::Where}) if (table.idAt(at)) table.lift(pj, at, ctx);
        for (int l = 0; l < cap::kLanes; ++l) home &= g.lanes[l].rates == was.lanes[l].rates && g.lanes[l].source == was.lanes[l].source;
        CHECK(home, "... and SPEED and RIDE are the lane's own once the card has gone");
    }

    // a phrase lane rides as a lane of steps does: the same hits at the clock's times, each the phrase step named; early ones too
    {
        gPlain = false;
        const std::vector<Heard> pw = play(0, false, 32, 0, 2, PR_NORMAL), pr = play(1, true, 32, 0, 2, PR_NORMAL);
        const std::vector<int> a = pitches(pw, 0), b = pitches(pr, 0);
        bool ok = a.size() == 32 && b.size() == 32;
        for (size_t i = 0; ok && i < 32; ++i) ok = b[i] == a[31 - i];
        CHECK(ok, "a phrase lane reads its phrase in the world's order (%d hits as written, %d ridden)", (int)a.size(), (int)b.size());
        CHECK(ticks(pr, 0) == ticks(pw, 0), "... at the clock's times");
        const std::vector<int> ea = pitches(play(0, false, 32, -6, 2, PR_NORMAL), 0), eb = pitches(play(1, true, 32, -6, 2, PR_NORMAL), 0);
        bool early2 = ea.size() == 32 && eb.size() == 33 && eb[32] == ea[31];
        for (size_t i = 0; early2 && i < 32; ++i) early2 = eb[i] == ea[31 - i];
        CHECK(early2, "... and its early hits ride with it, none twice (%d as written, %d ridden)", (int)ea.size(), (int)eb.size());
        gPlain = true;
        CHECK(pitches(play(1, true, 32, 0, 2, PR_NORMAL), 0) == a, "all home, the phrase plays as written");
        gPlain = false;
        for (int rate : {(int)PR_HALF, (int)PR_DOUBLE})
            CHECK(pitches(play(1, true, 32, 0, 2, rate), 0) == pitches(play(0, false, 32, 0, 2, rate), 0), "a phrase at another rate (%d) reads the plain order", rate);
    }

    worlds::lend(nullptr);
    printf("ride: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
