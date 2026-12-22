// Cards (P05 #170, design L15, L16, L26) on the demo set, through the sequencer: each card kind lands on its bar line and lifts exactly.
// Each case plays the demo twice, once with the card and once untouched. The card lands on bar 3's line (posted in bar 2) and lifts on bar 6's
// (posted in bar 5), unless its LIFE lifts it first. What is held: the land and lift probes fall on those lines; the hits before the landing
// are the untouched run's; a card that changes what plays changes it while it is on (the test has teeth); from the lift on, a lane card's hits
// are the untouched run's again; and after the lift every value the card moved is the untouched run's (the sounds and the Ground, byte for
// byte). A world keeps the state it grew under the card (a world card is not a TEMP), so world cards are held on their values, not the hits
// after them. A ramped card reaches its full offset exactly N bars after its landing.
//   ctest --test-dir tests/build -R cards_play
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "PlayRun.h"
#include "app/Cards.h"
#include "app/Deck.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kSeqBar = cap::kStepsPerBar * cap::kTicksPerStep;   // the sequencer's (probes, hits)
constexpr uint32_t kLandBar = 2, kLiftBar = 5;   // posted in the middle of the bar before these (0-based, since PLAY)

struct Result {
    std::vector<play::Hit> hits;
    std::vector<core::ProbeEvent> cards;
    std::vector<std::pair<int, int>> knob;   // (step since PLAY, world A's COUPLING) at each block
    app::Project end;
    uint32_t refusals = 0;   // cards that landed with nothing to change (Transport::cardRefusals)
    uint16_t refused = 0;
};

uint16_t idOf(const char* key) {
    for (int i = 0; i < app::kDeckCards; ++i) if (!strcmp(app::kDeckKeys[i], key)) return app::kDeck[i].id;
    CHECK(false, "no card %s", key);
    return 0;
}

// `tight`: both worlds start with QUANTIZE at its top.
Result run(uint16_t id, bool lift, bool tight = false) {
    std::string err;
    play::Script s;
    const bool ok = play::parseScript("project demo\nbars 14\n1.1.0 key Play down\n1.1.0 key Play up\n", "cards", s, err);
    CHECK(ok, "%s", err.c_str());
    play::Runner r(s);
    // posted from the main loop in the middle of the bar before (by the sequencer's step: the demo's Grounds have their own tempos)
    const int post = (int)((kLandBar - 1) * cap::kStepsPerBar + cap::kStepsPerBar / 2), postLift = (int)((kLiftBar - 1) * cap::kStepsPerBar + cap::kStepsPerBar / 2);
    const app::CardDef* d = app::deckCard(id);
    bool posted = false, liftPosted = false;
    Result out;
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        if (tight) for (app::Ground& g : rr.pj->grounds) for (app::WorldSetup& w : g.worlds) w.quantize = app::lim::kQuantize.hi;
        work();
        if (id && !posted && rr.tp.gstep >= post) {
            posted = true;
            CHECK(rr.tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 2, 0, id}), "posted");
        }
        if (id && lift && !liftPosted && rr.tp.gstep >= postLift) {
            liftPosted = true;
            CHECK(rr.tp.landings.push(core::Landing{core::LandKind::CardLift, core::LandGrid::Bar, (uint8_t)d->slot, 0, 0}), "posted the lift");
        }
        const app::WorldSetup& w = rr.pj->grounds[rr.tp.pat].worlds[0];
        out.knob.push_back({(int)rr.tp.gstep, w.knobs[2]});
    };
    r.run(s);
    for (const std::string& e : r.errors) CHECK(false, "%s", e.c_str());
    for (const std::string& p : r.rec.problems) CHECK(false, "%s", p.c_str());
    out.hits = r.rec.hits;
    out.cards = r.rec.cards;
    out.end = *r.pj;
    out.refusals = r.tp.cardRefusals;
    out.refused = r.tp.cardRefused;
    return out;
}

std::vector<play::Hit> from(const std::vector<play::Hit>& v, uint32_t t0, uint32_t t1 = ~0u, int lane = -1) {
    std::vector<play::Hit> o;
    for (const play::Hit& h : v) if (h.tick >= t0 && h.tick < t1 && (lane < 0 || h.lane == lane)) o.push_back(h);
    return o;
}
bool same(const std::vector<play::Hit>& a, const std::vector<play::Hit>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].tick != b[i].tick || a[i].lane != b[i].lane || a[i].vel != b[i].vel || a[i].rank != b[i].rank) return false;
    return true;
}
bool sameValues(const app::Project& a, const app::Project& b) {
    return !memcmp(a.sounds, b.sounds, sizeof(a.sounds)) && !memcmp(a.grounds, b.grounds, sizeof(a.grounds));
}

enum Kind { Lane, Values };   // Lane: the hits after the lift are the untouched run's; Values: only the values the card moved
struct Case { const char* key; Kind kind; bool changesHits; };

void lands(const char* key, Kind kind, bool changesHits, const Result& u) {
    const uint16_t id = idOf(key);
    const app::CardDef* d = app::deckCard(id);
    const Result a = run(id, true);
    const uint32_t land = kLandBar * kSeqBar, lift = d->life ? land + d->life * kSeqBar : kLiftBar * kSeqBar;
    CHECK(a.cards.size() == 2, "%s: one land and one lift (%zu probes)", key, a.cards.size());
    if (a.cards.size() != 2) return;
    CHECK(a.cards[0].kind == core::ProbeKind::CardLand && a.cards[0].tick == land && a.cards[0].a == (uint8_t)d->slot && a.cards[0].c == (id & 0xff),
          "%s: lands on bar %u's line (tick %u, wanted %u)", key, kLandBar + 1, a.cards[0].tick, land);
    CHECK(a.cards[1].kind == core::ProbeKind::CardLift && a.cards[1].tick == lift, "%s: lifts on tick %u, wanted %u", key, a.cards[1].tick, lift);
    CHECK(same(from(a.hits, 0, land), from(u.hits, 0, land)), "%s: hits before the landing", key);
    if (changesHits) CHECK(!same(from(a.hits, land, lift), from(u.hits, land, lift)), "%s: the card changed what played (teeth)", key);
    else CHECK(same(from(a.hits, land, lift), from(u.hits, land, lift)), "%s: the card moved values only, no hit", key);
    if (kind == Lane) CHECK(same(from(a.hits, lift), from(u.hits, lift)), "%s: from the lift on, the untouched run's hits", key);
    CHECK(sameValues(a.end, u.end), "%s: after the lift every value is the untouched run's", key);
}

}  // namespace

int main() {
    const Result u = run(0, false);
    CHECK(!u.hits.empty(), "the demo plays");
    lands("M02", Lane, false, u);    // Throw It to the Hall: an offset (REVERB send) on the busiest lane
    lands("D10", Lane, false, u);    // Far Away: two offsets on all lanes
    lands("D09", Lane, true, u);     // Pull the Rug: mutes the busiest lane
    lands("D01", Lane, true, u);     // Nothing on the One: masks beat one on all lanes
    lands("D02", Lane, true, u);     // Nap Time: halves the busiest lane
    lands("D03", Lane, true, u);     // Espresso: doubles the quietest lane whose steps play (B9: the demo's quietest is a world's, where a rate does nothing)
    lands("M13", Lane, true, u);     // Chop It Up: repeat + BITS, LIFE 2 (lifts itself)
    lands("M04", Values, true, u);   // Fresh Dice: reseeds world A (it restarts on the bar line)
    lands("D04", Values, true, u);   // Trade Skies: swaps the worlds
    lands("D05", Values, true, u);   // Short Memory: CYCLE 1
    lands("M05", Values, true, u);   // Lock It In: QUANTIZE on both worlds
    lands("M03", Lane, true, u);     // Let It Rumble: the lowest lane at double rate (the demo has no Aftershock)
    lands("M07", Values, false, u);  // Lift: the resting Energy, ramped over 4 bars
    lands("M14", Lane, true, u);     // Stutter: the busiest lane at double rate, LIFE 1 (T58, #443)
    lands("M15", Lane, false, u);    // Chipmunk: the highest lane an octave up (the same hits, higher notes)
    lands("M16", Lane, false, u);    // Pump: DUCK under the kick (gain only)
    lands("M17", Lane, true, u);     // Music Box: only the highest lane, Energy down, LIFE 2
    lands("D13", Lane, true, u);     // Wrong Foot: the selected lane 7 steps long

    // B9: a card with nothing to change where it lands is refused on its line. With both worlds already at QUANTIZE 100, Lock It In
    // has nowhere to go: no card probe, one refusal for the panel to speak, and every hit and value is the untouched run's.
    {
        const uint16_t id = idOf("M05");
        const Result u = run(app::kNoCard, false, true), a = run(id, false, true);
        CHECK(a.cards.empty() && a.refusals == 1 && a.refused == id, "Lock It In on tight worlds: refused once (%zu probes, %u refusals)", a.cards.size(), a.refusals);
        CHECK(same(a.hits, u.hits) && sameValues(a.end, u.end), "and nothing it would have touched moved");
    }

    // Fireflies Wake: COUPLING +60 over 8 bars reaches its full offset exactly 8 bars after its landing (and not a step before)
    {
        const Result a = run(idOf("M01"), false);
        const int landStep = (int)(kLandBar * cap::kStepsPerBar), full = landStep + 8 * cap::kStepsPerBar;
        int home = -1, atFull = -1, before = -1;
        for (const auto& k : a.knob) {
            if (k.first == landStep - 1) home = k.second;
            if (k.first == full - 1) before = k.second;
            if (k.first == full) atFull = k.second;
        }
        CHECK(home >= 0 && atFull == (home + 60 > 127 ? 127 : home + 60), "Fireflies Wake: full (+60) at bar 11 (%d -> %d)", home, atFull);
        CHECK(before >= 0 && before < atFull, "Fireflies Wake: still short a step before (%d)", before);
    }
    printf(fails ? "cards: %d failed\n" : "cards: every kind lands and lifts exactly\n", fails);
    return fails ? 1 : 0;
}
