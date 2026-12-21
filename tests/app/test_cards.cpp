// Cards on the table (app/Cards.h; P05 #170, design L15, L16, L26): each card kind lands and lifts exactly, a card covers one level deep,
// a ramped offset reaches its full value exactly N bars after landing, and a card with a LIFE lifts itself on the bar line.
#include <stdio.h>
#include <string.h>

#include "Check.h"
#include "app/Cards.h"
#include "engines/Registry.h"

using namespace app;

static const CardDef& byKey(const char* key) {
    for (int i = 0; i < kDeckCards; ++i) if (!strcmp(kDeckKeys[i], key)) return kDeck[i];
    printf("no card %s\n", key);
    return kDeck[0];
}
static uint16_t id(const char* key) { return byKey(key).id; }

static Project pj, before;
static uint16_t hits[cap::kLanes];
static CardCtx ctx() { return CardCtx{0, 2, hits}; }

static void fresh() {
    makeProject(pj, engines::paramsOf);
    for (int l = 0; l < cap::kLanes; ++l) {
        pj.sounds[l].engine = core::unit::Drum;   // every lane plays
        pj.sounds[l].colour[engines::colour::LEVEL] = (int16_t)(-100 - 10 * l);   // lane 0 loudest
        pj.grounds[0].lanes[l].root = (uint8_t)(36 + 3 * l);
        hits[l] = (uint16_t)(l == 3 ? 9 : 2);   // lane 3 is the busiest
    }
    pj.grounds[0].worlds[0].type = core::unit::Fireflies;
    pj.grounds[0].worlds[0].knobs[2] = 20;
    pj.grounds[0].worlds[0].seed = 1234;
    pj.grounds[0].worlds[0].cycle = 4;
    pj.grounds[0].worlds[1].type = core::unit::Sandpile;
    pj.grounds[0].worlds[1].seed = 99;
    pj.grounds[0].rest = EN_GROUND;
    before = pj;
}
static bool same() { return !memcmp(&pj, &before, sizeof(pj)); }
static int colour(int lane, int p) { return pj.sounds[lane].colour[p]; }

int main() {
    using engines::colour::Param;
    CardTable t;

    // ---- an offset on every lane, and a turn made under it stays
    fresh();
    ok(t.land(pj, id("D07"), ctx()), "Underwater lands");
    bool all = true;
    for (int l = 0; l < cap::kLanes; ++l) all &= colour(l, engines::colour::FILTER) == before.sounds[l].colour[engines::colour::FILTER] - 700 ||
                                                 colour(l, engines::colour::FILTER) == engines::colour::kParamDefs[engines::colour::FILTER].lo;
    ok(all && t.idAt(CardSlot::What) == id("D07"), "Underwater: FILTER down 700 on all lanes (clamped)");
    pj.sounds[5].colour[engines::colour::RESO] += 33;   // the player turns something else meanwhile
    ok(t.lift(pj, CardSlot::What, ctx()), "Underwater lifts");
    pj.sounds[5].colour[engines::colour::RESO] -= 33;
    ok(same(), "Underwater: lifting puts every FILTER back exactly");

    // ---- roles: busiest, quietest, lowest, highest, selected
    fresh();
    t.land(pj, id("D09"), ctx());
    ok(pj.sounds[3].mute == 1 && pj.sounds[2].mute == 0, "Pull the Rug mutes the busiest lane (3)");
    t.lift(pj, CardSlot::Where, ctx());
    ok(same(), "Pull the Rug lifts exactly");
    t.land(pj, id("M12"), ctx());
    ok(colour(9, engines::colour::DELAY) == before.sounds[9].colour[engines::colour::DELAY] + 450, "Answer Back: DELAY on the quietest lane (9)");
    t.lift(pj, CardSlot::Where, ctx());
    t.land(pj, id("M10"), ctx());
    ok(colour(0, engines::colour::DRIVE) == before.sounds[0].colour[engines::colour::DRIVE] + 350, "Warm Coat: DRIVE on the lowest lane (0)");
    t.lift(pj, CardSlot::What, ctx());
    t.land(pj, id("M11"), ctx());
    ok(colour(9, engines::colour::ENV) == before.sounds[9].colour[engines::colour::ENV] + 500, "Sparkle: ENV on the highest lane (9)");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "role cards lift exactly");
    pj.sounds[3].mute = 1;   // a muted lane is not a candidate
    before = pj;
    t.land(pj, id("D09"), ctx());
    ok(pj.sounds[3].mute == 1 && t.slot(CardSlot::Where).n == 1 && t.slot(CardSlot::Where).moves[0].at != 3, "busiest skips a muted lane");
    t.lift(pj, CardSlot::Where, ctx());
    ok(same(), "...and lifts exactly");

    // ---- covering, one level deep
    fresh();
    t.land(pj, id("D07"), ctx());                   // Underwater
    t.land(pj, id("D08"), ctx());                   // Blown Speaker covers it
    ok(t.slot(CardSlot::What).covered == id("D07") && colour(0, engines::colour::FILTER) == before.sounds[0].colour[engines::colour::FILTER],
       "a card covers the one on its slot (Underwater's moves taken away)");
    t.lift(pj, CardSlot::What, ctx());
    ok(t.idAt(CardSlot::What) == id("D07") && colour(3, engines::colour::BITS) == before.sounds[3].colour[engines::colour::BITS], "lifting brings the covered card back");
    t.lift(pj, CardSlot::What, ctx());
    ok(same() && !t.idAt(CardSlot::What), "...and lifting that one leaves the Ground as it was");
    t.land(pj, id("D07"), ctx());
    t.land(pj, id("D08"), ctx());
    t.land(pj, id("M09"), ctx());                   // a third: Underwater drops
    t.lift(pj, CardSlot::What, ctx());
    ok(t.idAt(CardSlot::What) == id("D08"), "one level deep: the third card brings back the second");
    t.lift(pj, CardSlot::What, ctx());
    ok(same() && !t.idAt(CardSlot::What), "...and the first is gone");

    // ---- slots are independent
    t.land(pj, id("D07"), ctx());
    t.land(pj, id("D01"), ctx());
    t.land(pj, id("M02"), ctx());
    ok(t.idAt(CardSlot::When) == id("D01") && t.idAt(CardSlot::What) == id("D07") && t.idAt(CardSlot::Where) == id("M02"), "one When, one What, one Where");
    t.lift(pj, CardSlot::When, ctx()); t.lift(pj, CardSlot::What, ctx()); t.lift(pj, CardSlot::Where, ctx());
    ok(same(), "all three lift exactly");
    ok(!t.land(pj, id("S01"), ctx()), "a Starter is never a table card");

    // ---- the kinds the sequencer reads: mask, rate, repeat
    t.land(pj, id("D01"), ctx());
    bool masked = true;
    for (int l = 0; l < cap::kLanes; ++l) masked &= t.mask[l] == 1;
    ok(masked, "Nothing on the One masks beat one on all lanes");
    t.lift(pj, CardSlot::When, ctx());
    ok(t.mask[0] == 0, "...lifted, nothing is masked");
    t.land(pj, id("D02"), ctx());
    ok(t.rate[3] == -1 && t.rate[2] == 0, "Nap Time halves the busiest lane");
    t.land(pj, id("D03"), ctx());
    ok(t.rate[9] == 1 && t.rate[3] == 0, "Espresso covers it: the quietest lane doubles, the busiest is back");
    t.lift(pj, CardSlot::When, ctx());
    t.lift(pj, CardSlot::When, ctx());
    ok(t.rate[3] == 0 && t.rate[9] == 0 && same(), "rate cards lift exactly");

    // ---- world kinds: own knob (ramped), host knob, reseed, CYCLE, swap
    Ground& g = pj.grounds[0];
    t.land(pj, id("M01"), ctx());   // Fireflies Wake: COUPLING +60 over 8 bars
    ok(g.worlds[0].knobs[2] == 20, "Fireflies Wake lands with nothing added yet");
    for (uint32_t s = 1; s <= 4 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(g.worlds[0].knobs[2] == 50, "...half way after 4 bars");
    for (uint32_t s = 4 * cap::kStepsPerBar + 1; s < 8 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(g.worlds[0].knobs[2] == 79, "...a step short of 8 bars, still short");
    t.step(pj, 8 * cap::kStepsPerBar, ctx());
    ok(g.worlds[0].knobs[2] == 80, "...the full offset exactly 8 bars after landing");
    for (uint32_t s = 0; s < 3 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(g.worlds[0].knobs[2] == 80, "...and it holds");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "Fireflies Wake lifts in one jump");
    t.land(pj, id("M05"), ctx());
    ok(g.worlds[0].quantize == 64 && g.worlds[1].quantize == 64, "Lock It In raises QUANTIZE on both worlds");
    t.lift(pj, CardSlot::When, ctx());
    t.land(pj, id("M04"), ctx());
    ok(g.worlds[0].seed != 1234 && g.worlds[1].seed == 99, "Fresh Dice reseeds world A only");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "...and the old seed comes back");
    t.land(pj, id("D05"), ctx());
    ok(g.worlds[0].cycle == 1 && g.worlds[1].cycle == 1, "Short Memory: CYCLE 1 on both worlds");
    t.lift(pj, CardSlot::When, ctx());
    t.land(pj, id("D04"), ctx());
    ok(g.worlds[0].type == core::unit::Sandpile && g.worlds[1].type == core::unit::Fireflies, "Trade Skies swaps the worlds");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "world cards lift exactly");

    // ---- resting Energy, ramped over 4 bars
    t.land(pj, id("M07"), ctx());
    for (uint32_t s = 1; s < 4 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(g.rest == EN_GROUND, "Lift: the rest level is still Ground a step short of 4 bars");
    t.step(pj, 4 * cap::kStepsPerBar, ctx());
    ok(g.rest == EN_LIFT, "...Lift exactly 4 bars after landing");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "...and back to Ground");

    // ---- LIFE: Chop It Up lifts itself on the bar line after 2 bars
    t.land(pj, id("M13"), ctx());
    ok(t.repeat[3] == 4 && colour(3, engines::colour::BITS) == before.sounds[3].colour[engines::colour::BITS] + 500, "Chop It Up: the busiest lane chops in fours, BITS up");
    uint32_t lifted = 0, at = 0;
    for (uint32_t s = 5; s < 5 + 4 * cap::kStepsPerBar && !lifted; ++s) { lifted = t.step(pj, s, ctx()); at = s; }   // landed at step 4 of the bar
    ok(lifted == 1u << (int)CardSlot::What && at == 3 * cap::kStepsPerBar, "...it lifts itself on the first bar line after its 2 bars");
    ok(same() && t.repeat[3] == 0 && !t.idAt(CardSlot::What), "...exactly as a hand lift does");
    t.land(pj, id("D07"), ctx());
    t.land(pj, id("M13"), ctx());
    for (uint32_t s = 1; s <= 2 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(t.idAt(CardSlot::What) == id("D07"), "a spent card brings back the one it covered");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "...which lifts exactly");

    // ---- T58 (#443): Stutter, Chipmunk, Pump, Music Box, Wrong Foot
    t.land(pj, id("M14"), ctx());
    ok(t.rate[3] == 1, "Stutter doubles the busiest lane");
    lifted = 0;
    for (uint32_t s = 1; s <= cap::kStepsPerBar && !lifted; ++s) lifted = t.step(pj, s, ctx());
    ok(lifted && t.rate[3] == 0 && same(), "...and lets go on the bar line after one bar");
    t.land(pj, id("M15"), ctx());
    ok(g.lanes[9].root == before.grounds[0].lanes[9].root + 12, "Chipmunk: the highest lane's root up an octave");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "...and back");
    g.lanes[9].root = (uint8_t)(lim::kRoot.hi - 5);
    before = pj;
    t.land(pj, id("M15"), ctx());
    ok(g.lanes[9].root == lim::kRoot.hi, "Chipmunk clamps at the top of the range");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "...and the lift takes back only what it added");
    fresh();
    pj.fx.comp[kFxDuckDepth] = 0;
    before = pj;
    t.land(pj, id("M16"), ctx());
    ok(pj.fx.comp[kFxDuckDepth] == 127 && colour(1, engines::colour::DUCK) == before.sounds[1].colour[engines::colour::DUCK] + 700,
       "Pump: DUCK DEPTH full and DUCK up on the lanes");
    ok(colour(kDuckSourceLane, engines::colour::DUCK) == before.sounds[kDuckSourceLane].colour[engines::colour::DUCK], "...never on the kick that pumps them");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "Pump lifts exactly");
    t.land(pj, id("M17"), ctx());
    bool rest = true;
    for (int l = 0; l < 9; ++l) rest &= pj.sounds[l].mute == 1;
    ok(rest && pj.sounds[9].mute == 0 && g.rest == EN_BREAK && colour(9, engines::colour::REVERB) == before.sounds[9].colour[engines::colour::REVERB] + 500,
       "Music Box: only the highest lane plays, Energy down one, its REVERB up");
    for (uint32_t s = 1; s <= 2 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(same() && !t.idAt(CardSlot::Where), "...for two bars, then it lifts itself exactly");
    g.lanes[2].len = 16; g.lanes[2].euK = 9; g.lanes[2].euR = 12;
    before = pj;
    t.land(pj, id("D13"), ctx());
    ok(g.lanes[2].len == 7 && g.lanes[2].euK == 7 && g.lanes[2].euR == 5, "Wrong Foot: the selected lane is 7 steps (Euclid kept inside them)");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "...and its length, hits and rotation come back");

    // ---- the deck: every card resolves, ids run 1..N
    bool ids = true;
    for (int i = 0; i < kDeckCards; ++i) ids &= cardById((uint16_t)(i + 1)) == &kDeck[i];
    ok(ids && !cardById(0) && !cardById((uint16_t)(kDeckCards + 1)), "the deck's ids run 1..N");
    return done();
}
