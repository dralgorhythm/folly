// Cards on the table (app/Cards.h): each kind of card lands and lifts exactly, whatever it covers or is refused over.
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "Check.h"
#include "app/Cards.h"
#include "engines/Registry.h"
#include "app/Deck.h"

using namespace app;

static const CardDef& byKey(const char* key) {
    for (int i = 0; i < kDeckCards; ++i)
        if (!strcmp(kDeckKeys[i], key)) return kDeck[i];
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
        pj.sounds[l].engine = core::unit::Drum;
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
// Something for every kind of move to do
static void phrasesAndChords() {
    const Role roles[4] = {Role::Kick, Role::Kick, Role::Kick, Role::Bass};
    for (int l = 0; l < 4; ++l) {
        pj.sounds[l].role = (uint8_t)roles[l];
        Phrase& p = pj.phrases[l];
        p.id = (uint16_t)(l + 1);
        p.kind = (uint8_t)roleDesc((uint8_t)roles[l]).phraseKind;
        p.len = (uint8_t)(16 - 2 * l);
        LaneHead& h = pj.grounds[0].lanes[l];
        setSource(h, SRC_PHRASE);
        h.phrase = p.id;
        h.len = p.len;
    }
    pj.fx.comp[kFxDuckDepth] = 40;   // room to go up
    Progression& prog = pj.grounds[0].prog;
    prog.length = 4;
    for (int i = 0; i < 4; ++i) prog.slots[i].degree = (uint8_t)i;
}
static bool same() { return !memcmp(&pj, &before, sizeof(pj)); }
static int colour(int lane, int p) { return pj.sounds[lane].colour[p]; }

int main() {
    using engines::colour::Param;
    CardTable t;

    // ---- an offset on every lane
    fresh();
    ok(t.land(pj, id("D07"), ctx()), "Deep Water lands");
    bool all = true;
    for (int l = 0; l < cap::kLanes; ++l)
        all &= colour(l, engines::colour::FILTER) == before.sounds[l].colour[engines::colour::FILTER] - 700 ||
            colour(l, engines::colour::FILTER) == engines::colour::kParamDefs[engines::colour::FILTER].lo;
    ok(all && t.idAt(CardSlot::What) == id("D07"), "Deep Water: FILTER down 700 on all lanes (clamped)");
    pj.sounds[5].colour[engines::colour::RESO] += 33;
    ok(t.lift(pj, CardSlot::What, ctx()), "Deep Water lifts");
    pj.sounds[5].colour[engines::colour::RESO] -= 33;
    ok(same(), "Deep Water: lifting puts every FILTER back exactly");

    // ---- roles
    fresh();
    t.land(pj, id("D09"), ctx());
    ok(t.mutes(3) && !t.mutes(2) && !pj.sounds[3].mute,
       "Pull the Rug mutes the busiest lane (3), and writes no mute in the project");
    t.lift(pj, CardSlot::Where, ctx());
    ok(same(), "Pull the Rug lifts exactly");
    t.land(pj, id("M12"), ctx());
    ok(colour(9, engines::colour::DELAY) == before.sounds[9].colour[engines::colour::DELAY] + 450,
       "Answer Back: DELAY on the quietest lane (9)");
    t.lift(pj, CardSlot::Where, ctx());
    t.land(pj, id("M10"), ctx());
    ok(colour(0, engines::colour::DRIVE) == before.sounds[0].colour[engines::colour::DRIVE] + 350,
       "Warm Coat: DRIVE on the lowest lane (0)");
    t.lift(pj, CardSlot::What, ctx());
    t.land(pj, id("M11"), ctx());
    ok(colour(9, engines::colour::ENV) == before.sounds[9].colour[engines::colour::ENV] + 800 &&
           colour(9, engines::colour::FILTER) == before.sounds[9].colour[engines::colour::FILTER] - 350,
       "Sparkle: the highest lane's (9) filter closes, and its ENV opens it on each hit");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "role cards lift exactly");
    pj.sounds[3].mute = 1;
    before = pj;
    t.land(pj, id("D09"), ctx());
    ok(pj.sounds[3].mute == 1 && t.slot(CardSlot::Where).n == 1 && t.slot(CardSlot::Where).moves[0].at != 3,
       "busiest skips a muted lane");
    t.lift(pj, CardSlot::Where, ctx());
    ok(same(), "...and lifts exactly");

    // ---- covering
    fresh();
    t.land(pj, id("D07"), ctx());   // Deep Water
    t.land(pj, id("D08"), ctx());
    ok(t.slot(CardSlot::What).covered == id("D07") &&
           colour(0, engines::colour::FILTER) == before.sounds[0].colour[engines::colour::FILTER],
       "a card covers the one on its slot (Deep Water's moves taken away)");
    t.lift(pj, CardSlot::What, ctx());
    ok(t.idAt(CardSlot::What) == id("D07") &&
           colour(3, engines::colour::BITS) == before.sounds[3].colour[engines::colour::BITS],
       "lifting brings the covered card back");
    t.lift(pj, CardSlot::What, ctx());
    ok(same() && !t.idAt(CardSlot::What), "...and lifting that one leaves the Ground as it was");
    t.land(pj, id("D07"), ctx());
    t.land(pj, id("D08"), ctx());
    t.land(pj, id("M09"), ctx());
    t.lift(pj, CardSlot::What, ctx());
    ok(t.idAt(CardSlot::What) == id("D08"), "one level deep: the third card brings back the second");
    t.lift(pj, CardSlot::What, ctx());
    ok(same() && !t.idAt(CardSlot::What), "...and the first is gone");

    t.land(pj, id("D07"), ctx());
    t.land(pj, id("D01"), ctx());
    t.land(pj, id("M02"), ctx());
    ok(t.idAt(CardSlot::When) == id("D01") && t.idAt(CardSlot::What) == id("D07") &&
           t.idAt(CardSlot::Where) == id("M02"),
       "one When, one What, one Where");
    t.lift(pj, CardSlot::When, ctx());
    t.lift(pj, CardSlot::What, ctx());
    t.lift(pj, CardSlot::Where, ctx());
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

    // ---- world kinds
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
    ok(g.worlds[0].type == core::unit::Sandpile && g.worlds[1].type == core::unit::Fireflies,
       "Trade Skies swaps the worlds");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "world cards lift exactly");

    // ---- resting Energy
    t.land(pj, id("M07"), ctx());
    for (uint32_t s = 1; s < 4 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(g.rest == EN_GROUND, "Lift: the rest level is still Ground a step short of 4 bars");
    t.step(pj, 4 * cap::kStepsPerBar, ctx());
    ok(g.rest == EN_LIFT, "...Lift exactly 4 bars after landing");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "...and back to Ground");

    // ---- LIFE: Chop It Up's is 2 bars
    t.land(pj, id("M13"), ctx());
    ok(t.repeat[3] == 4 && colour(3, engines::colour::BITS) == before.sounds[3].colour[engines::colour::BITS] + 350,
       "Chop It Up: the busiest lane chops in fours, BITS up");
    uint32_t lifted = 0, at = 0;
    // landed at step 4 of the bar
    for (uint32_t s = 5; s < 5 + 4 * cap::kStepsPerBar && !lifted; ++s) {
        lifted = t.step(pj, s, ctx());
        at = s;
    }
    ok(lifted == 1u << (int)CardSlot::What && at == 3 * cap::kStepsPerBar,
       "...it lifts itself on the first bar line after its 2 bars");
    ok(same() && t.repeat[3] == 0 && !t.idAt(CardSlot::What), "...exactly as a hand lift does");
    t.land(pj, id("D07"), ctx());
    t.land(pj, id("M13"), ctx());
    for (uint32_t s = 1; s <= 2 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(t.idAt(CardSlot::What) == id("D07"), "a spent card brings back the one it covered");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "...which lifts exactly");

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
    ok(pj.fx.comp[kFxDuckDepth] == 127 &&
           colour(1, engines::colour::DUCK) == before.sounds[1].colour[engines::colour::DUCK] + 700,
       "Pump: DUCK DEPTH full and DUCK up on the lanes");
    ok(colour(duckSource(pj), engines::colour::DUCK) == before.sounds[duckSource(before)].colour[engines::colour::DUCK],
       "...never on the kick that pumps them");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "Pump lifts exactly");
    t.land(pj, id("M17"), ctx());
    bool rest = true;
    for (int l = 0; l < 9; ++l) rest &= t.mutes(l) && !pj.sounds[l].mute;
    ok(rest && !t.mutes(9) && g.rest == EN_BREAK &&
           colour(9, engines::colour::REVERB) == before.sounds[9].colour[engines::colour::REVERB] + 500,
       "Music Box: only the highest lane plays, Energy down one, its REVERB up");
    for (uint32_t s = 1; s <= 2 * cap::kStepsPerBar; ++s) t.step(pj, s, ctx());
    ok(same() && !t.idAt(CardSlot::Where), "...for two bars, then it lifts itself exactly");
    g.lanes[2].len = 16;
    g.lanes[2].euK = 9;
    g.lanes[2].euR = 12;
    before = pj;
    t.land(pj, id("D13"), ctx());
    ok(g.lanes[2].len == 7 && g.lanes[2].euK == 7 && g.lanes[2].euR == 5,
       "Wrong Foot: the selected lane is 7 steps (Euclid kept inside them)");
    t.lift(pj, CardSlot::When, ctx());
    ok(same(), "...and its length, hits and rotation come back");

    // ---- a card with nothing to change is refused
    fresh();
    pj.grounds[0].worlds[0].quantize = lim::kQuantize.hi;
    pj.grounds[0].worlds[1].quantize = lim::kQuantize.hi;
    before = pj;
    ok(!t.land(pj, id("M05"), ctx()) && same() && !t.any(),
       "Lock It In with QUANTIZE already at its top: refused, nothing moved");
    pj.grounds[0].worlds[1].quantize = 90;
    ok(t.land(pj, id("M05"), ctx()) && pj.grounds[0].worlds[1].quantize == lim::kQuantize.hi,
       "with room on one world it lands");
    t.lift(pj, CardSlot::When, ctx());
    for (const bool own : {true, false}) {
        fresh();
        pj.swing = 8;
        pj.grounds[0].swing = own ? 40 : kFollowSwing;
        pj.grounds[0].worlds[0].quantize = 0;
        pj.grounds[0].worlds[1].quantize = 40;
        before = pj;
        ok(t.land(pj, id("M06"), ctx()) && pj.grounds[0].worlds[1].quantize == 0 &&
               swingOf(pj, pj.grounds[0]) == (own ? lim::kSwing.hi : 26) &&
               (own ? pj.swing == 8 : pj.grounds[0].swing == kFollowSwing),
           own ? "Loosen Up: the Ground's own swing, up to its top"
               : "Loosen Up: the project's swing where the Ground follows");
        t.lift(pj, CardSlot::When, ctx());
        ok(same(), "...and it lifts exactly");
    }
    fresh();
    pj.swing = 8;
    pj.grounds[0].swing = 20;
    t.land(pj, id("M06"), ctx());
    pj.grounds[0].swing = kFollowSwing;
    t.lift(pj, CardSlot::When, ctx());
    ok(pj.grounds[0].swing == kFollowSwing && pj.swing == 8,
       "Loosen Up lifted from a Ground that now follows: it still follows, the project's swing untouched");
    fresh();
    t.land(pj, id("M03"), ctx());
    ok(t.rate[0] == 1, "Let It Rumble: the lowest lane (0) at double rate");
    t.lift(pj, CardSlot::When, ctx());
    ok(t.land(pj, id("D11"), ctx()) && t.idAt(CardSlot::When) == id("D11"),
       "One Finger has no move and still sits on the table (an instruction to the player)");
    t.lift(pj, CardSlot::When, ctx());
    // it needs steps the sequencer reads
    fresh();
    pj.grounds[0].lanes[9].over = 1;
    pj.grounds[0].lanes[9].combine = COMB_WORLD;
    ok(t.land(pj, id("D03"), ctx()) && t.rate[8] == 1 && !t.rate[9],
       "Espresso: the quietest lane is a world's, so it doubles the next quietest that has steps");
    t.lift(pj, CardSlot::When, ctx());
    for (int l = 0; l < cap::kLanes; ++l) {
        pj.grounds[0].lanes[l].over = 1;
        pj.grounds[0].lanes[l].combine = COMB_WORLD;
    }
    before = pj;
    ok(!t.land(pj, id("D03"), ctx()) && same() && !t.any(), "every lane a world's: Espresso is refused");
    pj.grounds[0].lanes[4].combine = COMB_BOTH;
    ok(t.land(pj, id("M14"), ctx()) && t.rate[4] == 1, "a world lane that also plays its steps takes a rate (Stutter)");
    t.lift(pj, CardSlot::When, ctx());
    // two moves on one role land on one lane
    fresh();
    pj.grounds[0].lanes[3].over = 1;
    pj.grounds[0].lanes[3].combine = COMB_WORLD;
    hits[6] = 5;
    before = pj;
    ok(t.land(pj, id("M13"), ctx()) && t.repeat[6] == 4 &&
           colour(6, engines::colour::BITS) != before.sounds[6].colour[engines::colour::BITS] &&
           colour(3, engines::colour::BITS) == before.sounds[3].colour[engines::colour::BITS],
       "Chop It Up: chop and BITS both on the busiest lane that has steps (6)");
    t.lift(pj, CardSlot::What, ctx());
    ok(same(), "...and it lifts exactly");
    // a role is one lane for the whole card, also when its first move changes which lane holds it
    fresh();
    {
        MintedCard& m = pj.minted[0];
        m = MintedCard{};
        m.id = kMintBase + 1;
        m.slot = (uint8_t)CardSlot::What;
        m.nFx = 2;
        m.fx[0] = MintFx{(uint8_t)CardDo::Pitch, (uint8_t)CardTarget::Lowest, 0, 0, 12, 0};
        m.fx[1] = MintFx{(uint8_t)CardDo::Offset, (uint8_t)CardTarget::Lowest, engines::colour::DRIVE, 0, 300, 0};
        CardTable own;
        ok(own.land(pj, m.id, ctx()) && pj.grounds[0].lanes[0].root == 48 &&
               colour(0, engines::colour::DRIVE) == before.sounds[0].colour[engines::colour::DRIVE] + 300 &&
               colour(1, engines::colour::DRIVE) == before.sounds[1].colour[engines::colour::DRIVE],
           "a minted card lifts the lowest lane an octave and drives that lane, not the one that is lowest now");
    }
    hits[6] = 2;
    // a role is a lane that sounded in the last bar, when any did
    fresh();
    hits[9] = 0;
    hits[8] = 0;
    t.land(pj, id("M12"), ctx());
    ok(colour(7, engines::colour::DELAY) == before.sounds[7].colour[engines::colour::DELAY] + 450,
       "Answer Back: the quietest lane that sounded (7), not a silent one");
    t.lift(pj, CardSlot::Where, ctx());
    hits[9] = 2;
    hits[8] = 2;
    {
        const CardCtx stopped{0, 2, nullptr};
        t.land(pj, id("M12"), stopped);
        ok(colour(9, engines::colour::DELAY) == before.sounds[9].colour[engines::colour::DELAY] + 450,
           "stopped (no hits counted): the quietest lane that plays");
        t.lift(pj, CardSlot::Where, stopped);
    }
    // two cards of the player's own on one value, near an end of it: whichever goes first, the value is the player's
    // again, and what a kit takes home is too
    for (const int base : {-1000, -700, -100, 0, 100, 700, 1000})
        for (const int one : {-600, -202, 202, 600})
            for (const int two : {-600, -202, 202, 600})
                for (int way = 0; way < 8; ++way) {
                    fresh();
                    const core::ParamDef& p = engines::colour::kParamDefs[engines::colour::DRIVE];
                    for (Sound& s : pj.sounds) s.colour[engines::colour::DRIVE] = (int16_t)clampTo(base, p.lo, p.hi);
                    before = pj;
                    const CardSlot slots[] = {CardSlot::What, CardSlot::Where};
                    for (int i = 0; i < 2; ++i) {
                        MintedCard& m = pj.minted[i];
                        m = MintedCard{};
                        m.id = (uint16_t)(kMintBase + 1 + i);
                        m.slot = (uint8_t)slots[i];
                        m.nFx = 1;
                        m.fx[0] = MintFx{(uint8_t)CardDo::Offset,  (uint8_t)CardTarget::All,
                                         engines::colour::DRIVE,   0,
                                         (int16_t)(i ? two : one), 0};
                    }
                    CardTable own;
                    const int first = way & 1, off = way >> 1 & 1;
                    // at an end a card can move nothing: refused
                    own.land(pj, pj.minted[first].id, ctx());
                    own.land(pj, pj.minted[1 - first].id, ctx());
                    if (way & 4) {
                        own.unbase(pj);
                        ok(!memcmp(pj.sounds, before.sounds, sizeof pj.sounds),
                           "two cards on one value: home, the player's");
                        own.rebase(pj);
                    }
                    const bool both = own.idAt(CardSlot::What) && own.idAt(CardSlot::Where);
                    own.lift(pj, slots[off], ctx());
                    ok(!both ||
                           colour(0, engines::colour::DRIVE) ==
                               clampTo(before.sounds[0].colour[engines::colour::DRIVE] + (off ? one : two), p.lo, p.hi),
                       "two cards on one value, one lifts: the other adds all it asks");
                    if (way & 1) own.lift(pj, slots[1 - off], ctx());
                    else own.home(pj);
                    ok(!memcmp(pj.sounds, before.sounds, sizeof pj.sounds),
                       "two cards on one value come off to the player's");
                }
    // a refused card leaves the one beneath: its lanes, its ramp, its LIFE
    fresh();
    ok(t.land(pj, id("M14"), ctx()) && t.rate[3] == 1, "Stutter down on the busiest lane (3)");
    for (uint32_t s2 = 1; s2 <= 5; ++s2) t.step(pj, s2, ctx());
    hits[3] = 2;
    hits[5] = 9;
    for (int l = 0; l < cap::kLanes; ++l) {
        pj.grounds[0].lanes[l].over = 1;
        pj.grounds[0].lanes[l].combine = COMB_WORLD;
    }
    const Project held = pj;
    ok(!t.land(pj, id("D03"), ctx()) && !memcmp(&pj, &held, sizeof pj) && t.idAt(CardSlot::When) == id("M14") &&
           t.rate[3] == 1 && !t.rate[5] && t.slot(CardSlot::When).steps == 5,
       "Espresso refused over Stutter: Stutter stays on lane 3 with its LIFE as it was");
    hits[3] = 9;
    hits[5] = 2;
    fresh();
    t = CardTable{};
    ok(t.land(pj, id("D07"), ctx()), "Deep Water down");
    const Project under = pj;
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = 1;   // nothing plays: Sparkle has no highest lane
    const Project muted = pj;
    ok(!t.land(pj, id("M11"), ctx()) && !memcmp(&pj, &muted, sizeof pj) && t.idAt(CardSlot::What) == id("D07") &&
           t.slot(CardSlot::What).n == cap::kLanes,
       "Sparkle refused over Deep Water: every FILTER offset is still down and still Deep Water's");
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = 0;
    ok(!memcmp(&pj, &under, sizeof pj) && t.lift(pj, CardSlot::What, ctx()) && same(),
       "and Deep Water still lifts exactly");
    t = CardTable{};

    uint32_t verbs = 0;
    for (int i = 0; i < kDeckCards; ++i) {
        const CardDef& d = kDeck[i];
        if (d.slot == CardSlot::None) continue;
        fresh();
        pj.minted[0] = MintedCard{};   // FILTER by nothing: always refused
        pj.minted[0].id = kMintBase + 1;
        pj.minted[0].slot = (uint8_t)d.slot;
        pj.minted[0].nFx = 1;
        pj.minted[0].fx[0] =
            MintFx{(uint8_t)CardDo::Offset, (uint8_t)CardTarget::Selected, engines::colour::FILTER, 0, 0, 0};
        phrasesAndChords();
        before = pj;
        CardTable one;
        if (!one.land(pj, d.id, ctx())) continue;
        // a ramp has given something by then
        for (uint32_t s2 = 1; s2 <= cap::kStepsPerBar / 2; ++s2) one.step(pj, s2, ctx());
        const Project down = pj;
        bool silent = false;   // no knob has a place for these: Cards.h, beneath
        for (int k = 0; k < d.nFx; ++k) {
            const CardDo what = d.fx(k).what;
            verbs |= 1u << (int)what;
            silent = silent || what == CardDo::Reseed || what == CardDo::Swap || what == CardDo::TurnChords;
        }
        bool under = true;
        one.beneath(pj, [&] { under = silent || same(); });
        under = under && !memcmp(&pj, &down, sizeof pj);
        const bool refused = !one.land(pj, kMintBase + 1, ctx());
        const bool kept = refused && !memcmp(&pj, &down, sizeof pj) && one.idAt(d.slot) == d.id;
        const bool lifted = one.lift(pj, d.slot, ctx()) && same();
        if (!under || !kept || !lifted)
            printf("%s %s: %s\n", kDeckKeys[i], d.name,
                   !under      ? "beneath() doesn't show what it covers, or doesn't put it back"
                       : !kept ? "not as it landed after a refused card"
                               : "lifting it leaves the project changed");
        ok(under && kept && lifted,
           "a card shows what is beneath it, stays as it landed under a refused one, and lifts exactly");
    }
    for (int k = 0; k < kCardDos; ++k)
        if (!(verbs >> k & 1)) printf("CardDo %d: no card of the deck that lands here does it\n", k);
    ok(verbs == (1u << kCardDos) - 1u, "every kind of move has been under a refused card");

    // ---- the deck: main's cards run 1..N
    bool ids = true;
    for (int i = 0; i < kDeckCards; ++i)
        ids &= deckCard(kDeck[i].id) == &kDeck[i] && (i >= kDeckRun || kDeck[i].id == i + 1);
    ok(ids && kDeckRun > 0 && !deckCard(0) && !deckCard((uint16_t)(kDeckRun + 1)),
       "the deck's ids run 1..N, and each card is found by its own");
    // a build that is not main's adds its own after them, numbered from the kept range in any order (tools/id_ranges.py
    // CARDS_KEPT)
    {
        const CardDef own[] = {{1, CardSuit::Dare, CardSlot::None, 0, 0, 0, "a", "", ""},
                               {2, CardSuit::Dare, CardSlot::None, 0, 0, 0, "b", "", ""},
                               {3, CardSuit::Dare, CardSlot::None, 0, 0, 0, "c", "", ""},
                               {10417, CardSuit::Dare, CardSlot::None, 0, 0, 0, "d", "", ""},
                               {10000, CardSuit::Dare, CardSlot::None, 0, 0, 0, "e", "", ""}};
        const int n = 5, run = deckRun(own, n);
        bool found = run == 3;
        for (int i = run; i < n; ++i) found &= ownCard(own + run, n - run, own[i].id) == &own[i];
        bool none = true;
        for (const int id :
             {0, 1, 3, 4, 5, 9999, 10001, 10416, 10418, 10999, 11000, (int)kMintBase - 1, (int)kMintBase, 0xFFFF})
            none &= !ownCard(own + run, n - run, (uint16_t)id);
        ok(found && none && underMints(own, n),
           "a deck with cards of its own after main's: the run ends where they begin, each is found by its number, and no other number finds one");
        bool real = true;   // on main no card has a kept number
        for (int id = 10000; id <= 10999; ++id) {
            const CardDef* has = nullptr;
            for (int i = 0; i < kDeckCards; ++i)
                if (kDeck[i].id == id) has = &kDeck[i];
            real &= deckCard((uint16_t)id) == has;
        }
        ok(real, "a kept number finds this deck's card of that number, or none");
    }
    return done();
}
