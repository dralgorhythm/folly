// Cards on the table (design section 6, L15, L16, L26): a card is a sparse change that names its target by role, never a raw slot.
//
// The table is typed: one When, one What and one Where card over the Ground. A card that lands on a slot covers the card there, and lifting
// it brings that one back (one level deep: a third card drops the first). A card may carry a LIFE in bars (0 stays until lifted): when it is
// spent the card lifts itself on the bar line, exactly as a hand lift does. An offset may ramp in over N bars from its landing, stepping once
// per step; a lift is always a plain jump.
//
// How a card moves things: every value it changes is a move, kept on its table slot. A continuous value (a COLOUR knob, a world knob, the
// resting Energy) moves by an offset, clamped, and the move keeps what was actually added, so a lift takes away exactly that and a turn the
// player made meanwhile stays. A discrete value (a mute, a CYCLE, a seed, the two world slots) keeps the value it replaced and a lift puts it
// back. Masks, rates and repeats change no stored value: the sequencer reads them from the table (mask, rate, repeat), made again from the
// moves at every land and lift.
//
// Roles are resolved once, when the card lands, against what plays: a lane plays when its sound has an engine and is not muted. Ties go to
// the lower lane. busiest: most hits in the last bar (the sequencer counts them); quietest: lowest COLOUR LEVEL; lowest and highest: the
// lane's root note; world A and B: the lanes a world slot drives (or the slot itself, for a world's knobs, seed and CYCLE).
//
// The factory deck is content/deck/cards.json, baked into app/DeckTable.inc by tools/deck.py gen (check fails when the two drift). Ids are
// the deck's: stable, append-only. Everything here runs in the audio interrupt (the sequencer applies landings), header-only, no allocation.
#pragma once
#include <stdint.h>

#include "app/Energy.h"
#include "app/Model.h"
#include "core/Capacity.h"
#include "core/Cold.h"
#include "core/Id.h"
#include "engines/ColourParams.h"

namespace app {

// Append-only (tests/core/check_ids.py): the deck table and a project's hand store these by value.
enum class CardSuit : uint8_t { Starter, Dare, Move };
enum class CardSlot : uint8_t { When, What, Where, None };   // None: a Starter (it makes a Ground; it is never on the table)
enum class CardDo : uint8_t {
    Offset,     // index: COLOUR's ParamDef index; by: the offset
    Mute,       // the lanes go silent
    WorldKnob,  // index: the world's own knob 0..kWorldKnobs-1, or kKnobMischief, kKnobQuantize; by: the offset
    Reseed,     // the world slots start from a new seed
    Cycle,      // by: CYCLE in bars
    Rate,       // by: +1 doubles the lane's rate, -1 halves it
    Mask,       // arg: a bit per step of the bar (bit 0 is the downbeat) the lanes do not play
    Swap,       // the two world slots trade places
    Rest,       // by: levels on the Ground's resting Energy (L21)
    Repeat,     // by: hits each of the lane's steps splits into (a chop)
    Pitch,      // by: semitones on the lane's root (lim::kRoot)
    Length,     // by: the lane's LENGTH in steps (the old one comes back on the lift)
    Duck,       // by: the offset on the project's COMP DUCK DEPTH (the pump's master: every sound's COLOUR DUCK is its own amount)
    Swing,      // by: percent on the swing the Ground plays at: its own, or the project's when it follows
};
// World: the slots whose type is `arg`. AllButHighest: every lane but the highest-rooted one that plays (Music Box's "top lane only")
enum class CardTarget : uint8_t { Selected, Busiest, Quietest, Lowest, Highest, WorldA, WorldB, All, World, None, AllButHighest };
constexpr uint8_t kKnobMischief = cap::kWorldKnobs, kKnobQuantize = cap::kWorldKnobs + 1;
constexpr int kTableSlots = (int)CardSlot::None;
constexpr int kDuckSourceLane = 0;   // DUCK's source (audio::Instrument duckSource_: lane 1, the kick, until X10b's DUCK row): a card never ducks it under itself
constexpr uint16_t kNoCard = 0;

struct CardFx {
    CardDo what;
    CardTarget target;
    uint8_t index;
    uint8_t ramp;    // bars to reach `by` from the landing; 0 lands it whole
    int16_t by;
    uint16_t arg;
};
struct CardDef {
    uint16_t id;
    CardSuit suit;
    CardSlot slot;
    uint8_t life;    // bars before it lifts itself (L26); 0 stays
    uint8_t nFx;
    uint8_t fx0;     // its first effect in kDeckFx (the next nFx are its own)
    const char* name;
    const char* line;
    const char* plain;
    const CardFx& fx(int i) const;
};

#include "app/DeckTable.inc"   // constexpr CardDef kDeck[]: generated, never edited by hand

constexpr int kDeckCards = (int)(sizeof(kDeck) / sizeof(kDeck[0]));
static_assert(sizeof(kDeckKeys) / sizeof(kDeckKeys[0]) == kDeckCards, "a key per card");
inline const CardFx& CardDef::fx(int i) const { return kDeckFx[fx0 + i]; }
constexpr bool sameKey(const char* a, const char* b) { return *a == *b && (!*a || sameKey(a + 1, b + 1)); }
constexpr uint16_t cardId(const char* key, int i = 0) {   // a card's id by its deck key ("M01"); kNoCard if there is none
    return i >= kDeckCards ? kNoCard : sameKey(kDeckKeys[i], key) ? kDeck[i].id : cardId(key, i + 1);
}
inline const CardDef* cardById(uint16_t id) {
    return id >= 1 && id <= kDeckCards && kDeck[id - 1].id == id ? &kDeck[id - 1] : nullptr;   // ids run 1..N (deck.py checks)
}

// One value a card on the table moved. `at`: a lane, or a world slot for the world kinds. Continuous kinds: `did` is what was added.
// Discrete kinds: `old` is what it replaced (a seed: did and old are the 32 bits the seed was XORed with). Mask, Rate, Repeat: `did` is
// the card's value for that lane.
struct CardMove {
    CardDo what;
    uint8_t at;
    uint8_t index;
    uint8_t fx;      // which of the card's effects (its ramp and `by`)
    int16_t did;
    int16_t old;
};

struct CardOnTable {
    uint16_t id = kNoCard;
    uint16_t covered = kNoCard;   // the card it covers, back when it lifts
    uint8_t ground = 0;           // the Ground it landed in: its moves on Ground values are there
    uint8_t sel = 0;              // the selected lane it was played with (Selected); the covered card's, for its return
    uint8_t coveredSel = 0;
    uint8_t n = 0;                // moves
    uint32_t steps = 0;           // step lines since it landed (ramps, LIFE)
    CardMove moves[cap::kCardMoves];
};

// What a card is resolved against when it lands. `hits`: each lane's hits in the last bar (null: none counted).
struct CardCtx {
    uint8_t ground;
    uint8_t sel;
    const uint16_t* hits;
};

class CardTable {
   public:
    // What the sequencer reads at a step line (made again at every land and lift).
    uint16_t mask[cap::kLanes] = {};    // a bit per step of the bar the lane does not play
    int8_t rate[cap::kLanes] = {};      // 0 as written, +1 twice as fast, -1 half
    uint8_t repeat[cap::kLanes] = {};   // 0 as written; n: each step plays n hits
    uint32_t carded = 0;                // a bit per lane any of the three is set on (most steps: none, one test for all ten lanes)
    bool any() const { return t_[0].id | t_[1].id | t_[2].id; }   // count-ok: the three table slots

    const CardOnTable& slot(CardSlot s) const { return t_[(int)s]; }
    uint16_t idAt(CardSlot s) const { return t_[(int)s].id; }

    // Card `id` lands: it takes its slot, covering what was there. False: no such card, a Starter, or a card with nothing to change here
    // (no lane its move works on, every value already at its end: release review B9). A card that is refused leaves the table and the
    // project exactly as they were, so the caller can say so and the card stays in the hand.
    bool land(Project& pj, uint16_t id, const CardCtx& c) {
        const CardDef* d = cardById(id);
        if (!d || d->slot == CardSlot::None) return false;
        CardOnTable& t = t_[(int)d->slot];
        const CardOnTable was = t;
        const uint16_t under = t.id;
        const uint8_t underSel = t.sel;
        if (under) undo(pj, t);
        if (!put(pj, t, *d, c)) {
            undo(pj, t);
            t = was;
            redo(pj, t);
            return false;
        }
        t.covered = under;
        t.coveredSel = underSel;
        derive();
        return true;
    }
    // The card on slot s lifts: a plain jump home, and the card it covered lands again (resolved again, now). False: the slot is empty.
    DBOY_COLD bool lift(Project& pj, CardSlot s, const CardCtx& c) {
        CardOnTable& t = t_[(int)s];
        if (!t.id) return false;
        const uint16_t back = t.covered;
        const uint8_t backSel = t.coveredSel;
        undo(pj, t);
        t = CardOnTable{};
        if (const CardDef* d = cardById(back)) {
            CardCtx cc = c;
            cc.sel = backSel;
            put(pj, t, *d, cc);
        }
        derive();
        return true;
    }
    // At each step line, after it is read: ramps take one more step, and a card whose LIFE is spent lifts itself if this is a bar line.
    // Returns a bit per slot that lifted (the caller probes it).
    uint32_t step(Project& pj, uint32_t place, const CardCtx& c) {
        uint32_t lifted = 0;
        for (int s = 0; s < kTableSlots; ++s) {
            CardOnTable& t = t_[s];
            if (!t.id) continue;
            ++t.steps;
            const CardDef* d = cardById(t.id);
            if (!d) continue;
            if (d->life && t.steps >= (uint32_t)d->life * cap::kStepsPerBar && place % cap::kStepsPerBar == 0) {
                lift(pj, (CardSlot)s, c);
                lifted |= 1u << s;
                continue;
            }
            for (int i = 0; i < t.n; ++i) {
                const CardMove& m = t.moves[i];
                if (d->fx(m.fx).ramp && rampsIn(m.what)) ramp(pj, t, t.moves[i], d->fx(m.fx));
            }
        }
        return lifted;
    }
    // A kit landed (app/KitSwap.h): the COLOUR values and the DUCK depth under the cards' offsets are the kit's now. Each offset goes on
    // again from the new value, clamped, keeping what it really added, so its lift takes back only that. (Mute keeps its own: a kit keeps
    // the lanes' mutes.)
    void rebase(Project& pj) {
        for (CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i) {
                CardMove& m = t.moves[i];
                if (m.what != CardDo::Offset && m.what != CardDo::Duck) continue;
                const int d = m.did;
                m.did = 0;
                add(pj, pj.grounds[t.ground], m, d);
            }
    }
    // Every card off, as a lift, and nothing comes back: `pj` has its own values again (app/Performers.h). The resting Energy is the one value
    // two slots move (tests/app/test_performers.cpp): theirs goes back as one sum, so a clamp on the way cannot leave part of it behind.
    DBOY_COLD void home(Project& pj) {
        int rest[cap::kGrounds] = {};
        for (CardOnTable& t : t_) {
            for (int i = 0; i < t.n; ++i) if (t.moves[i].what == CardDo::Rest) { rest[t.ground] += t.moves[i].did; t.moves[i].did = 0; }
            undo(pj, t);
        }
        for (int g = 0; g < cap::kGrounds; ++g) if (rest[g]) pj.grounds[g].rest = (uint8_t)clampTo(pj.grounds[g].rest - rest[g], EN_BREAK, EN_PEAK);
        *this = CardTable{};
    }

   private:
    CardOnTable t_[kTableSlots];

    static bool rampsIn(CardDo w) { return continuous(w); }
    static bool continuous(CardDo w) { return w == CardDo::Offset || w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Pitch || w == CardDo::Duck || w == CardDo::Swing; }
    static bool plays(const Project& pj, int l) { return pj.sounds[l].engine != core::kNoUnit && !pj.sounds[l].mute; }
    // Whether a lane-kind move can be heard on a lane like this. The sequencer applies a rate only where it reads the lane's own steps, and
    // a mask or a chop where a step or a phrase plays; a world's hits pass all three by (Sequencer::step, phraseLane).
    static bool fits(CardDo w, const LaneHead& h) {
        if (w != CardDo::Rate && w != CardDo::Repeat && w != CardDo::Mask) return true;
        if (!h.len) return false;
        if (h.source == SRC_STEPS || h.source == SRC_EUCLID) return true;
        if (h.source == SRC_WORLD) return h.combine == COMB_BOTH;
        return h.source == SRC_PHRASE && w != CardDo::Rate;
    }
    // Whether a continuous move has anywhere to go: its value is not already at the end `by` pushes it to.
    static bool room(Project& pj, Ground& g, const CardMove& m, int by) {
        int lo = 0, hi = 0, v = 0;
        if (const int16_t* p = value(pj, m, &lo, &hi)) v = *p;
        else if (const uint8_t* b = byteValue(pj, g, m, &lo, &hi)) v = *b;
        return by > 0 ? v < hi : by < 0 && v > lo;
    }

    // Whether every move card `d` makes on role `tg` works on a lane like this: the role is one lane for the whole card.
    static bool fitsCard(const CardDef& d, CardTarget tg, const LaneHead& h) {
        for (int i = 0; i < d.nFx; ++i)
            if (d.fx(i).target == tg && !fits(d.fx(i).what, h)) return false;
        return true;
    }
    // The lanes a lane-kind effect targets, as a bit each. A role (busiest, quietest, lowest, highest) is picked among the lanes that play
    // and that every move the card makes on that role works on, so a rate card never spends itself on a lane a world plays; and among
    // those, the ones that sounded in the last bar when any did, so "the quietest lane" is one that can be heard.
    DBOY_COLD static uint32_t lanes(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, const CardDef& d) {
        if (tg == CardTarget::AllButHighest) {
            const uint32_t top = lanes(pj, g, CardTarget::Highest, c, d);
            return top ? ((1u << cap::kLanes) - 1u) & ~top : 0;   // (nothing plays: no top lane, and the card does nothing)
        }
        uint32_t m = 0;
        int best = -1;
        bool sounded = false;
        if (c.hits)
            for (int l = 0; l < cap::kLanes; ++l) sounded = sounded || (c.hits[l] && plays(pj, l) && fitsCard(d, tg, g.lanes[l]));
        for (int l = 0; l < cap::kLanes; ++l) {
            const LaneHead& h = g.lanes[l];
            switch (tg) {
                case CardTarget::Selected: if (l == c.sel) m |= 1u << l; break;
                case CardTarget::All: m |= 1u << l; break;
                case CardTarget::WorldA: case CardTarget::WorldB:
                    if (h.source == SRC_WORLD && h.world == (tg == CardTarget::WorldA ? 0 : 1)) m |= 1u << l;
                    break;
                case CardTarget::Busiest: case CardTarget::Quietest: case CardTarget::Lowest: case CardTarget::Highest:
                    if (plays(pj, l) && fitsCard(d, tg, h) && (!sounded || c.hits[l]) && (best < 0 || keyOf(pj, g, tg, c, l) > keyOf(pj, g, tg, c, best))) best = l;
                    break;
                default: break;
            }
        }
        return best >= 0 ? 1u << best : m;
    }
    static int keyOf(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, int l) {
        return tg == CardTarget::Busiest ? (c.hits ? c.hits[l] : 0) : tg == CardTarget::Quietest ? -pj.sounds[l].colour[engines::colour::LEVEL]
             : tg == CardTarget::Lowest ? -(int)g.lanes[l].root : (int)g.lanes[l].root;
    }
    // The world slots a world-kind effect targets.
    static uint32_t slots(const Ground& g, const CardFx& f) {
        uint32_t m = 0;
        for (int s = 0; s < cap::kWorldSlots; ++s) {
            const bool on = f.target == CardTarget::All || (f.target == CardTarget::WorldA && s == 0) || (f.target == CardTarget::WorldB && s == 1)
                         || (f.target == CardTarget::World && g.worlds[s].type == f.arg);
            if (on && g.worlds[s].type != core::kNoUnit) m |= 1u << s;
        }
        return m;
    }
    static bool worldKind(CardDo w) { return w == CardDo::WorldKnob || w == CardDo::Reseed || w == CardDo::Cycle; }

    // A continuous value and its range, for a move: a COLOUR knob (16 bits), or a Ground byte (a world knob, the resting Energy).
    static int16_t* value(Project& pj, const CardMove& m, int* lo, int* hi) {
        if (m.what == CardDo::Duck) { *lo = 0; *hi = fxMax(fxDef(FX_COMP, kFxDuckDepth)); return &pj.fx.comp[kFxDuckDepth]; }
        if (m.what != CardDo::Offset) return nullptr;
        const core::ParamDef& p = engines::colour::kParamDefs[m.index];
        *lo = p.lo; *hi = p.hi;
        return &pj.sounds[m.at].colour[m.index];
    }
    static uint8_t* byteValue(Project& pj, Ground& g, const CardMove& m, int* lo, int* hi) {
        if (m.what == CardDo::Swing) {   // the Ground's own, unless it was set to follow while the card was down: then there is nothing of the card's left on it
            *lo = lim::kSwing.lo; *hi = lim::kSwing.hi;
            return m.index ? &pj.swing : g.swing == kFollowSwing ? nullptr : &g.swing;
        }
        if (m.what == CardDo::Rest) { *lo = EN_BREAK; *hi = EN_PEAK; return &g.rest; }
        if (m.what == CardDo::Pitch) { *lo = lim::kRoot.lo; *hi = lim::kRoot.hi; return &g.lanes[m.at].root; }
        WorldSetup& w = g.worlds[m.at];
        if (m.index == kKnobQuantize) { *lo = lim::kQuantize.lo; *hi = lim::kQuantize.hi; return &w.quantize; }
        *lo = lim::kWorldKnob.lo; *hi = lim::kWorldKnob.hi;
        return m.index == kKnobMischief ? &w.mischief : &w.knobs[m.index];
    }
    // Adds `d` to a continuous move's value, clamped; keeps what was really added.
    static void add(Project& pj, Ground& g, CardMove& m, int d) {
        int lo = 0, hi = 0;
        if (int16_t* v = value(pj, m, &lo, &hi)) {
            const int nv = clampTo(*v + d, lo, hi);
            m.did = (int16_t)(m.did + nv - *v);
            *v = (int16_t)nv;
        } else if (uint8_t* b = byteValue(pj, g, m, &lo, &hi)) {
            const int nv = clampTo(*b + d, lo, hi);
            m.did = (int16_t)(m.did + nv - *b);
            *b = (uint8_t)nv;
        }
    }
    static int clampTo(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
    static int want(const CardFx& f, uint32_t steps) {   // a ramped offset `steps` after its landing
        const uint32_t n = (uint32_t)f.ramp * cap::kStepsPerBar;
        if (!f.ramp || steps >= n) return f.by;
        return (int)((int64_t)f.by * (int64_t)steps / (int64_t)n);
    }
    // One more step of a ramped move: what the ramp owes since the last step (a clamp that held it back is not owed again).
    static void ramp(Project& pj, CardOnTable& t, CardMove& m, const CardFx& f) {
        const int owed = want(f, t.steps) - want(f, t.steps - 1);
        if (owed) add(pj, pj.grounds[t.ground], m, owed);
    }

    void push(CardOnTable& t, CardMove m) {
        if (t.n < cap::kCardMoves) t.moves[t.n++] = m;   // (a full slot drops the rest: kCardMoves holds two effects on every lane)
    }
    // The card's moves, made and kept on `t`. False: none of them changes anything that can be heard here.
    DBOY_COLD bool put(Project& pj, CardOnTable& t, const CardDef& d, const CardCtx& c) {
        bool took = d.nFx == 0;   // (a dare with no move is an instruction to the player: it sits on the table)
        t.id = d.id;
        t.ground = c.ground < cap::kGrounds ? c.ground : 0;
        t.sel = c.sel;
        t.n = 0;
        t.steps = 0;
        Ground& g = pj.grounds[t.ground];
        for (int i = 0; i < d.nFx; ++i) {
            const CardFx& f = d.fx(i);
            if (f.what == CardDo::Swap) {
                if (g.worlds[0].type == core::kNoUnit && g.worlds[1].type == core::kNoUnit) continue;
                const WorldSetup a = g.worlds[0];
                g.worlds[0] = g.worlds[1];
                g.worlds[1] = a;
                push(t, CardMove{f.what, 0, 0, (uint8_t)i, 0, 0});
                took = true;
                continue;
            }
            if (f.what == CardDo::Rest || f.what == CardDo::Duck || f.what == CardDo::Swing) {   // one value, not a lane's or a world's
                CardMove m{f.what, 0, (uint8_t)(f.what == CardDo::Swing && g.swing == kFollowSwing), (uint8_t)i, 0, 0};   // (index 1: the project's swing)
                took = took || room(pj, g, m, f.by);
                add(pj, g, m, want(f, 0));
                push(t, m);
                continue;
            }
            const bool world = worldKind(f.what);
            uint32_t at = world ? slots(g, f) : lanes(pj, g, f.target, c, d);
            if (f.what == CardDo::Offset && f.index == engines::colour::DUCK) at &= ~(1u << kDuckSourceLane);
            for (uint32_t b = at; b; b &= b - 1) {
                const int x = __builtin_ctz(b);
                CardMove m{f.what, (uint8_t)x, f.index, (uint8_t)i, 0, 0};
                const bool heard = world || (plays(pj, x) && fits(f.what, g.lanes[x]));   // (a world slot here has a world: slots())
                switch (f.what) {
                    case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Pitch:
                        took = took || (heard && room(pj, g, m, f.by));
                        add(pj, g, m, want(f, 0));
                        break;
                    case CardDo::Length: {   // (Euclid's hits and rotation stay inside the new length; all three come back on the lift)
                        LaneHead& h = g.lanes[x];
                        m.old = (int16_t)(h.len | h.euK << 8);
                        m.did = h.euR;
                        took = took || (heard && h.len != clampTo(f.by, 1, cap::kMaxSteps));
                        h.len = (uint8_t)clampTo(f.by, 1, cap::kMaxSteps);
                        if (h.euK > h.len) h.euK = h.len;
                        h.euR = (uint8_t)(h.euR % h.len);
                        break;
                    }
                    case CardDo::Mute: took = took || heard; m.old = pj.sounds[x].mute; pj.sounds[x].mute = 1; break;
                    case CardDo::Cycle:
                        m.old = g.worlds[x].cycle;
                        g.worlds[x].cycle = (uint8_t)clampTo(f.by, 0, cap::kGroundBars);
                        took = took || g.worlds[x].cycle != m.old;
                        break;
                    case CardDo::Reseed: {
                        const uint32_t k = mixOf(d.id, g.worlds[x].seed);   // a new seed, and the same XOR takes it back
                        g.worlds[x].seed ^= k;
                        m.did = (int16_t)(k & 0xffff);
                        m.old = (int16_t)(k >> 16);
                        took = true;
                        break;
                    }
                    case CardDo::Rate: case CardDo::Repeat: m.did = f.by; took = took || (heard && f.by); break;
                    case CardDo::Mask: m.did = (int16_t)f.arg; took = took || (heard && f.arg); break;
                    default: break;
                }
                push(t, m);
            }
        }
        return took;
    }
    // A card's kept moves made again, after an undo put its values home: the card a refused one would have covered goes back as it was
    // (its lanes, its ramps, its LIFE), not resolved afresh.
    DBOY_COLD void redo(Project& pj, CardOnTable& t) {
        const CardDef* d = cardById(t.id);
        if (!d) return;
        Ground& g = pj.grounds[t.ground];
        for (int i = 0; i < t.n; ++i) {
            CardMove& m = t.moves[i];
            const CardFx& f = d->fx(m.fx);
            switch (m.what) {
                case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Rest: case CardDo::Pitch: case CardDo::Duck: case CardDo::Swing: {
                    const int did = m.did;
                    m.did = 0;
                    add(pj, g, m, did);
                    break;
                }
                case CardDo::Length: {
                    LaneHead& h = g.lanes[m.at];
                    h.len = (uint8_t)clampTo(f.by, 1, cap::kMaxSteps);
                    if (h.euK > h.len) h.euK = h.len;
                    h.euR = (uint8_t)(h.euR % h.len);
                    break;
                }
                case CardDo::Mute: pj.sounds[m.at].mute = 1; break;
                case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)clampTo(f.by, 0, cap::kGroundBars); break;
                case CardDo::Reseed: g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16); break;
                case CardDo::Swap: { const WorldSetup a = g.worlds[0]; g.worlds[0] = g.worlds[1]; g.worlds[1] = a; break; }
                default: break;
            }
        }
    }
    DBOY_COLD void undo(Project& pj, CardOnTable& t) {
        Ground& g = pj.grounds[t.ground];
        for (int i = t.n - 1; i >= 0; --i) {   // last first: a value two effects moved comes back as it was
            CardMove& m = t.moves[i];
            switch (m.what) {
                case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Rest: case CardDo::Pitch: case CardDo::Duck: case CardDo::Swing: add(pj, g, m, -m.did); break;
                case CardDo::Length: {
                    LaneHead& h = g.lanes[m.at];
                    h.len = (uint8_t)(m.old & 0xff);
                    h.euK = (uint8_t)((uint16_t)m.old >> 8);
                    h.euR = (uint8_t)m.did;
                    break;
                }
                case CardDo::Mute: pj.sounds[m.at].mute = (uint8_t)m.old; break;
                case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)m.old; break;
                case CardDo::Reseed: g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16); break;
                case CardDo::Swap: { const WorldSetup a = g.worlds[0]; g.worlds[0] = g.worlds[1]; g.worlds[1] = a; break; }
                default: break;
            }
        }
        t.n = 0;
    }
    static uint32_t mixOf(uint32_t a, uint32_t b) {   // never 0, so a reseed always moves the seed
        uint32_t x = a * 0x9E3779B9u ^ b;
        x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13;
        return x ? x : 1u;
    }
    void derive() {
        for (int l = 0; l < cap::kLanes; ++l) { mask[l] = 0; rate[l] = 0; repeat[l] = 0; }
        carded = 0;
        for (int s = 0; s < kTableSlots; ++s)
            for (int i = 0; i < t_[s].n; ++i) {
                const CardMove& m = t_[s].moves[i];
                if (m.what == CardDo::Mask) mask[m.at] |= (uint16_t)m.did;
                else if (m.what == CardDo::Rate) rate[m.at] = (int8_t)m.did;
                else if (m.what == CardDo::Repeat) repeat[m.at] = (uint8_t)m.did;
                else continue;
                carded |= 1u << m.at;
            }
    }
};

}  // namespace app
