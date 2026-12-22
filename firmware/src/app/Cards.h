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
// What a card added is measured at HOME: the song's own value plus the cards, without what TEMP holds over it. So home less the cards' moves is
// always the song's own, and TEMP (app/Temp.h), which goes back to home, never takes a card along. A card that finds TEMP on its value moves it
// through CardCtx::over.
//
// Roles are resolved once, when the card lands, against what plays: a lane plays when its sound has an engine and is not muted. Ties go to
// the lower lane. busiest: most hits in the last bar (the sequencer counts them); quietest: lowest COLOUR LEVEL; lowest and highest: the
// lane's root note; world A and B: the lanes a world slot drives (or the slot itself, for a world's knobs, seed and CYCLE).
//
// The factory deck is content/deck/cards.json, baked into app/DeckTable.inc by tools/deck.py gen (check fails when the two drift). Ids are
// the deck's: stable, append-only. Everything here runs in the audio interrupt (the sequencer applies landings), header-only, no allocation.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "app/Energy.h"
#include "app/HitRing.h"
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
    SwapPhrases,   // the lowest and the highest lane that play a phrase trade them (PHRASE, LENGTH, ROTATE)
    NextPhrase,    // the lane plays the next phrase of its phrase's KIND that the project holds (Ui::handKey keeps one there first)
    Key,           // by: semitones the project's key moves, round the octave (every KEY and CHORD lane, and the chords, with it)
    Scale,         // arg: the project's scale (a kScales index)
    TurnChords,    // by: slots the Ground's progression starts later, the ones passed over coming last
    Pedal,         // the Ground's progression stays on its first chord
    Turnaround,    // the Ground's TURNAROUND comes on (a held FILL's last bar plays the V)
    Replay,        // by: the last bars the lanes played, played again (app/HitRing.h); arg: mischief, the percent of beats out of place
};
// World: the slots whose type is `arg`. AllButHighest: every lane but the highest-rooted one that plays (Music Box's "top lane only")
// Lane: lane `arg`, whatever it plays (a minted card's move on a lane that held no role: app/Mint.h). Floor, Motion, Harmony, Air: every lane
// whose sound's role is in that group (app/Roles.h, design 16.2): a section of the band.
enum class CardTarget : uint8_t { Selected, Busiest, Quietest, Lowest, Highest, WorldA, WorldB, All, World, None, AllButHighest, Lane, Floor, Motion, Harmony, Air };
constexpr int kCardDos = (int)CardDo::Replay + 1, kCardTargets = (int)CardTarget::Air + 1;   // what this build knows: a stored move past either is a later build's
constexpr uint8_t kKnobMischief = cap::kWorldKnobs, kKnobQuantize = cap::kWorldKnobs + 1;
constexpr int kTableSlots = (int)CardSlot::None;
inline int duckSource(const Project& pj) { return pj.fx.comp[kFxDuckSource]; }   // the lane that pumps the others: a card never ducks it under itself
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
    const MintFx* mint = nullptr;   // a minted card's moves, in its project (cardOf); the deck's are kDeckFx's
    CardFx fx(int i) const;
};

#include "app/DeckTable.inc"   // constexpr CardDef kDeck[]: generated, never edited by hand

constexpr int kDeckCards = (int)(sizeof(kDeck) / sizeof(kDeck[0]));
static_assert(sizeof(kDeckKeys) / sizeof(kDeckKeys[0]) == kDeckCards, "a key per card");
inline CardFx CardDef::fx(int i) const {
    if (!mint) return kDeckFx[fx0 + i];
    const MintFx& f = mint[i];
    return CardFx{(CardDo)f.what, (CardTarget)f.target, f.index, f.ramp, f.by, f.arg};
}
constexpr bool sameKey(const char* a, const char* b) { return *a == *b && (!*a || sameKey(a + 1, b + 1)); }
constexpr uint16_t cardId(const char* key, int i = 0) {   // a card's id by its deck key ("M01"); kNoCard if there is none
    return i >= kDeckCards ? kNoCard : sameKey(kDeckKeys[i], key) ? kDeck[i].id : cardId(key, i + 1);
}
inline const CardDef* deckCard(uint16_t id) {
    return id >= 1 && id <= kDeckCards && kDeck[id - 1].id == id ? &kDeck[id - 1] : nullptr;   // ids run 1..N (deck.py checks)
}

// A project's own cards (Project::minted, made by app/Mint.h). Their ids start far above the deck's and are never used twice in a project.
constexpr uint16_t kMintBase = 0x4000;
static_assert(kDeckCards < kMintBase, "the deck's ids stay under the minted ones");
constexpr bool isMinted(uint16_t id) { return id >= kMintBase; }
inline const MintedCard* mintedById(const Project& pj, uint16_t id) {
    if (isMinted(id))
        for (const MintedCard& m : pj.minted) if (m.id == id) return &m;
    return nullptr;
}
// Card `id` as project `pj` knows it: the deck's, or one of its own, written into `own` (it points into the project: use it and let it go).
inline const CardDef* cardOf(const Project& pj, uint16_t id, CardDef& own) {
    if (!isMinted(id)) return deckCard(id);
    const MintedCard* m = mintedById(pj, id);
    if (!m) return nullptr;
    own = CardDef{id, CardSuit::Move, (CardSlot)m->slot, m->life, m->nFx, 0, m->name, "One of your own.", "Does again what TEMP was holding when you kept it.", m->fx};
    return &own;
}

// One value a card on the table moved. `at`: a lane, or a world slot for the world kinds. Continuous kinds: `did` is what was added.
// Discrete kinds: `old` is what it replaced (a seed: did and old are the 32 bits the seed was XORed with). Mask, Rate, Repeat: `did` is
// the card's value for that lane (Replay: `did` its bars, `old` its mischief).
struct CardMove {
    CardDo what;
    uint8_t at;
    uint8_t index;
    uint8_t fx;      // which of the card's effects (its ramp and `by`)
    int16_t did;
    int16_t old;
};

struct CardLife { uint8_t bars = 0, life = 0; };   // the bars a card on the table has left, of its LIFE (0 of 0: it stays until it is lifted)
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

// Byte `off` of the project belongs to lane `lane`'s sound: the sound itself, or its amp.
constexpr bool ofLaneSound(size_t off, int lane) {
    const size_t s = offsetof(Project, sounds) + (size_t)lane * sizeof(Sound), a = offsetof(Project, fx) + offsetof(FxSettings, amp) + (size_t)lane * sizeof(FxSettings::amp[0]);
    return (off >= s && off < s + sizeof(Sound)) || (off >= a && off < a + sizeof(FxSettings::amp[0]));
}
inline int clampTo(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline int valueAt(const void* at, int wide) { return wide == 2 ? *(const int16_t*)at : *(const uint8_t*)at; }
inline int addTo(void* at, int wide, int d, int lo, int hi) {   // adds `d` to a value of 1 or 2 bytes, clamped; what was really added
    const int v = valueAt(at, wide), nv = clampTo(v + d, lo, hi);
    if (wide == 2) *(int16_t*)at = (int16_t)nv;
    else *(uint8_t*)at = (uint8_t)nv;
    return nv - v;
}

// What may lie over the cards (TEMP). add: moves the value at `at` where it is at home, what plays by the same step, and returns what home
// moved. home: the value there, without what lies over it. swapWorlds: Ground g's two worlds trade places.
class Overlay {
   public:
    virtual int add(void* at, int wide, int d, int lo, int hi) = 0;
    virtual int home(const void* at, int wide) const = 0;
    virtual void swapWorlds(Ground& g) = 0;

   protected:
    ~Overlay() = default;
};
inline void swapWorlds(Ground& g) { const WorldSetup a = g.worlds[0]; g.worlds[0] = g.worlds[1]; g.worlds[1] = a; }

// What a card is resolved against when it lands. `hits`: each lane's hits in the last bar (null: none counted).
constexpr uint8_t kSongsCard = 0x80;   // CardCtx::sel and the table's: the song row landed it, not a hand (songGoes lifts it)
static_assert(cap::kLanes <= kSongsCard, "a lane fits under the song's bit");
struct CardCtx {
    uint8_t ground;
    uint8_t sel;   // the selected lane (| kSongsCard)
    const uint16_t* hits;
    Overlay* over = nullptr;   // null: nothing lies over the song
    // The lanes the song row decides the mute of, and what it says (Transport::songMutes, songMuted); and the lanes another card on the
    // table mutes (CardTable::put fills it). A role falls on a lane that is heard.
    uint16_t songMutes = 0, songMuted = 0, cardMuted = 0;
};

class CardTable {
   public:
    // What the sequencer reads at a step line (made again at every land and lift).
    uint16_t mask[cap::kLanes] = {};    // a bit per step of the bar the lane does not play
    int8_t rate[cap::kLanes] = {};      // 0 as written, +1 twice as fast, -1 half
    uint8_t repeat[cap::kLanes] = {};   // 0 as written; n: each step plays n hits
    uint32_t carded = 0;                // a bit per lane any of the three is set on (most steps: none, one test for all ten lanes)
    uint32_t replays = 0;               // a bit per lane that plays its last bars again
    uint8_t bars[cap::kLanes] = {};     // ... how many, and the mischief in them
    uint8_t mischief[cap::kLanes] = {};
    // Mutes: a bit per lane a card silences (`muted`), never written to Sound::mute, which is the player's (laneMuted, Transport.h). A mute the
    // hand flips or the song sets on such a lane afterwards has the last word (`unmuted`) for as long as a card goes on muting that lane.
    uint16_t muted = 0, unmuted = 0;
    bool mutes(int l) const { return ((muted & ~unmuted) >> l & 1) != 0; }
    void lastWord(int l) { unmuted = (uint16_t)(unmuted | (muted & 1u << l)); }
    bool any() const { return t_[0].id | t_[1].id | t_[2].id; }   // count-ok: the three table slots
    // The lane role `tg` (busiest, quietest, lowest, highest) falls on now, as a card with any move would find it; -1: no lane plays.
    static int roleLane(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c) {
        const uint32_t m = lanes(pj, g, tg, c, CardDef{});
        return m ? __builtin_ctz(m) : -1;
    }

    const CardOnTable& slot(CardSlot s) const { return t_[(int)s]; }
    uint16_t idAt(CardSlot s) const { return t_[(int)s].id; }
    CardLife lifeAt(const Project& pj, CardSlot s) const {
        CardDef own;
        const CardDef* d = cardOf(pj, idAt(s), own);
        if (!d || !d->life) return {};
        const uint32_t gone = slot(s).steps / cap::kStepsPerBar;
        return {(uint8_t)(gone < d->life ? d->life - gone : 0), d->life};
    }

    // Card `id` lands: it takes its slot, covering what was there. False: no such card, a Starter, or a card with nothing to change here
    // (no lane its move works on, every value already at its end: release review B9). A card that is refused leaves the table and the
    // project exactly as they were, so the caller can say so and the card stays in the hand.
    bool land(Project& pj, uint16_t id, const CardCtx& c) {
        CardDef own;
        const CardDef* d = cardOf(pj, id, own);
        if (!d || d->slot == CardSlot::None) return false;
        CardOnTable& t = t_[(int)d->slot];
        const CardOnTable was = t;
        const uint16_t under = t.id;
        const uint8_t underSel = t.sel;
        if (under) undo(pj, t, c.over);
        if (!put(pj, t, *d, c)) {
            undo(pj, t, c.over);
            t = was;
            redo(pj, t, c.over);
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
        undo(pj, t, c.over);
        t = CardOnTable{};
        CardDef own;
        if (const CardDef* d = cardOf(pj, back, own)) {
            CardCtx cc = c;
            cc.sel = backSel;
            put(pj, t, *d, cc);
        }
        derive();
        return true;
    }
    // Card `id` under the one on slot s goes: it does not come back when that one lifts. Nothing that sounds changes. False: it is not there.
    DBOY_COLD bool uncover(CardSlot s, uint16_t id) {
        CardOnTable& t = t_[(int)s];
        if (!t.id || !id || t.covered != id) return false;
        t.covered = kNoCard;
        t.coveredSel = 0;
        return true;
    }
    uint16_t coveredAt(CardSlot s) const { return t_[(int)s].id ? t_[(int)s].covered : kNoCard; }
    // The song's card under a hand's is forgotten: it does not come back when the hand's lifts.
    DBOY_COLD void songForget(CardSlot s) {
        CardOnTable& t = t_[(int)s];
        if (t.covered && (t.coveredSel & kSongsCard)) { t.covered = kNoCard; t.coveredSel = 0; }
    }
    bool isSongs(CardSlot s) const { return t_[(int)s].id && (t_[(int)s].sel & kSongsCard); }
    // The song stops: the cards it landed lift, and a hand's card under one comes back. One of its cards under a hand's is forgotten.
    // `fn(slot, id)` for each that lifts.
    template <class Fn>
    DBOY_COLD void songGoes(Project& pj, const CardCtx& c, Fn&& fn) {
        for (int s = 0; s < kTableSlots; ++s) {
            CardOnTable& t = t_[s];
            songForget((CardSlot)s);
            if (!isSongs((CardSlot)s)) continue;
            const uint16_t id = t.id;
            lift(pj, (CardSlot)s, c);
            fn(s, id);
        }
    }
    // At each step line, after it is read: ramps take one more step, and a card whose LIFE is spent lifts itself if this is a bar line.
    // Returns a bit per slot that lifted (the caller probes it).
    uint32_t step(Project& pj, uint32_t place, const CardCtx& c) {
        uint32_t lifted = 0;
        for (int s = 0; s < kTableSlots; ++s) {
            CardOnTable& t = t_[s];
            if (!t.id) continue;
            ++t.steps;
            CardDef own;
            const CardDef* d = cardOf(pj, t.id, own);
            if (!d) continue;
            if (d->life && t.steps >= (uint32_t)d->life * cap::kStepsPerBar && place % cap::kStepsPerBar == 0) {
                lift(pj, (CardSlot)s, c);
                lifted |= 1u << s;
                continue;
            }
            for (int i = 0; i < t.n; ++i) {
                const CardMove& m = t.moves[i];
                if (d->fx(m.fx).ramp && rampsIn(m.what)) ramp(pj, t, t.moves[i], d->fx(m.fx), c.over);
            }
        }
        return lifted;
    }
    // A kit landed (app/KitSwap.h): the COLOUR values and the DUCK depth under the cards' offsets are the kit's now. Each offset goes on
    // again from the new value, clamped, keeping what it really added, so its lift takes back only that. All of it, as the card says: the old
    // kit may have had less room for it than this one has. (Mute keeps its own: a kit keeps the lanes' mutes.)
    void rebase(Project& pj) {
        for (CardOnTable& t : t_) {
            CardDef own;
            const CardDef* d = cardOf(pj, t.id, own);
            for (int i = 0; i < t.n; ++i) {
                CardMove& m = t.moves[i];
                if (m.what != CardDo::Offset && m.what != CardDo::Duck) continue;
                const int by = d ? want(d->fx(m.fx), t.steps) : m.did;
                m.did = 0;
                add(pj, pj.grounds[t.ground], m, by, nullptr);
            }
        }
        moved = (uint8_t)(moved + 1);
    }
    // The value at `at` becomes `v` under the cards: their offsets come off, and go on again from there as far as its range lets them.
    DBOY_COLD void setUnder(Project& pj, void* at, int wide, int v, int lo, int hi, Overlay* over) {
        const auto put = [&](int d) { return over ? over->add(at, wide, d, lo, hi) : addTo(at, wide, d, lo, hi); };
        const int sum = any() ? added(pj, at) : 0;
        put(v - (over ? over->home(at, wide) : valueAt(at, wide)));
        if (!sum) return;
        for (CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i) {
                CardMove& m = t.moves[i];
                if (!continuous(m.what) || spotOf(pj, pj.grounds[t.ground], m).at != at) continue;
                const int d = m.did;
                m.did = 0;
                add(pj, pj.grounds[t.ground], m, d, over);
            }
        moved = (uint8_t)(moved + 1);
    }
    // What the cards add to a kit's values comes off, and each move remembers it: `rebase` puts it on again, over these values or another kit's.
    DBOY_COLD void unbase(Project& pj) {
        for (CardOnTable& t : t_)
            for (int i = t.n - 1; i >= 0; --i) {
                CardMove& m = t.moves[i];
                if (m.what != CardDo::Offset && m.what != CardDo::Duck) continue;
                const int16_t d = m.did;
                add(pj, pj.grounds[t.ground], m, -d, nullptr);
                m.did = d;
            }
    }
    // How much the cards have added to the value at `at`
    int added(Project& pj, const void* at) const {
        int d = 0;
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i) if (continuous(t.moves[i].what) && spotOf(pj, pj.grounds[t.ground], t.moves[i]).at == at) d += t.moves[i].did;
        return d;
    }
    // fn(at, wide) for every value a card has added to
    template <class Fn>
    void eachAdded(Project& pj, Fn&& fn) const {
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i) if (continuous(t.moves[i].what)) { const Spot p = spotOf(pj, pj.grounds[t.ground], t.moves[i]); fn(p.at, p.wide); }
    }
    // `look()` while every knob value the cards hold is as a lift would leave it; then all is as it was. The caller holds the audio off.
    // Not a world's seed, two worlds that traded places or a progression turned: no knob has a place for those.
    template <class Look>
    DBOY_COLD void beneath(Project& pj, Look&& look) {
        int16_t held[kTableSlots][cap::kCardMoves];
        for (int s = kTableSlots - 1; s >= 0; --s)   // (last first, as undo)
            for (int i = t_[s].n - 1; i >= 0; --i) trade(pj, t_[s], t_[s].moves[i], held[s][i], true);
        look();
        for (int s = 0; s < kTableSlots; ++s)
            for (int i = 0; i < t_[s].n; ++i) trade(pj, t_[s], t_[s].moves[i], held[s][i], false);
    }
    // Ground `gi`, which follows the project's swing, gets its own (TEMPO OWN, L9). A card that holds the project's swing for this Ground holds
    // the Ground's from here: what is heard does not jump, the project's is its own again, and the lift leaves the Ground the value under the card.
    DBOY_COLD void swingOwn(Project& pj, int gi) {
        int held = 0;
        for (CardOnTable& t : t_)
            for (int i = 0; t.id && t.ground == gi && i < t.n; ++i) {
                CardMove& m = t.moves[i];
                if (m.what != CardDo::Swing || !m.index) continue;
                pj.swing = (uint8_t)(pj.swing - m.did);
                m.index = 0;
                held += m.did;
            }
        pj.grounds[gi].swing = (uint8_t)(pj.swing + held);
    }
    // Every card off, as a lift, and nothing comes back: `pj` has its own values again (app/Performers.h: TEMP has gone home before).
    DBOY_COLD void home(Project& pj) {
        for (CardOnTable& t : t_) if (t.id) undo(pj, t, nullptr);
        const uint8_t m = (uint8_t)(moved + 1), s = swapped;
        *this = CardTable{};
        moved = m;
        swapped = s;
    }
    // UNDO keeps the table with the project (app/Undo.h), all but what moves by itself: each slot's count of steps and the counters below. On a card it
    // brings back, LIFE starts again, and a ramp goes on from what it has given.
    size_t stepsAt(CardSlot s) const { return (size_t)((const uint8_t*)&t_[(int)s].steps - (const uint8_t*)this); }
    size_t countersAt() const { return (size_t)((const uint8_t*)&moved - (const uint8_t*)this); }
    DBOY_COLD void cameBack(const Project& pj, CardSlot s) {
        CardOnTable& t = t_[(int)s];
        t.steps = 0;
        CardDef own;
        const CardDef* d = cardOf(pj, t.id, own);
        for (int i = 0; d && i < t.n; ++i) {
            const CardFx& f = d->fx(t.moves[i].fx);
            if (!f.ramp || !rampsIn(t.moves[i].what)) continue;
            while (t.steps < (uint32_t)f.ramp * cap::kStepsPerBar && abs(want(f, t.steps)) < abs(t.moves[i].did)) ++t.steps;
        }
    }
    void changed() { moved = (uint8_t)(moved + 1); }

   private:
    CardOnTable t_[kTableSlots];

   public:   // (last in the table: UNDO leaves out all that follows)
    volatile uint8_t moved = 0;         // counted at every change a card makes to the song: the main loop sees that one came while it worked
    volatile uint8_t swapped = 0;       // the same, when two worlds traded places
    uint32_t replayLanded = 0;          // a bit per lane a Replay has just landed on, for the sequencer to take its bars (Sequencer::replayStep)

   private:

    static bool rampsIn(CardDo w) { return continuous(w); }
    static bool continuous(CardDo w) { return w == CardDo::Offset || w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Pitch || w == CardDo::Duck || w == CardDo::Swing; }
    static bool plays(const Project& pj, const CardCtx& c, int l) {
        const bool muted = (c.cardMuted >> l & 1) || (c.songMutes >> l & 1 ? (c.songMuted >> l & 1) != 0 : pj.sounds[l].mute != 0);
        return pj.sounds[l].engine != core::kNoUnit && !muted;
    }
    // Whether a lane-kind move can be heard on a lane like this. The sequencer applies a rate only where it reads the lane's own steps, and
    // a mask or a chop where a step or a phrase plays; a world's hits pass all three by (Sequencer::step, phraseLane).
    static bool fits(CardDo w, const LaneHead& h) {
        if (w == CardDo::NextPhrase) return h.source == SRC_PHRASE;
        if (w != CardDo::Rate && w != CardDo::Repeat && w != CardDo::Mask && w != CardDo::Replay) return true;
        if (!h.len) return false;
        if (w == CardDo::Replay) return h.source != SRC_FOLLOW;   // (its hits are its target's)
        if (h.source == SRC_STEPS || h.source == SRC_EUCLID) return true;
        if (h.source == SRC_WORLD) return h.combine == COMB_BOTH;
        return h.source == SRC_PHRASE && w != CardDo::Rate;
    }
    // Whether a continuous move has anywhere to go: its value is not already at the end `by` pushes it to.
    static bool room(Project& pj, Ground& g, const CardMove& m, int by, const Overlay* over) {
        const Spot p = spotOf(pj, g, m);
        const int v = over ? over->home(p.at, p.wide) : valueAt(p.at, p.wide);
        return by > 0 ? v < p.hi : by < 0 && v > p.lo;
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
            for (int l = 0; l < cap::kLanes; ++l) sounded = sounded || (c.hits[l] && plays(pj, c, l) && fitsCard(d, tg, g.lanes[l]));
        for (int l = 0; l < cap::kLanes; ++l) {
            const LaneHead& h = g.lanes[l];
            switch (tg) {
                case CardTarget::Selected: if (l == (c.sel & ~kSongsCard)) m |= 1u << l; break;
                case CardTarget::All: m |= 1u << l; break;
                case CardTarget::WorldA: case CardTarget::WorldB:
                    if (h.source == SRC_WORLD && h.world == (tg == CardTarget::WorldA ? 0 : 1)) m |= 1u << l;
                    break;
                case CardTarget::Floor: case CardTarget::Motion: case CardTarget::Harmony: case CardTarget::Air:
                    if ((int)roleDesc(pj.sounds[l].role).group - (int)RoleGroup::Floor == (int)tg - (int)CardTarget::Floor) m |= 1u << l;
                    break;
                case CardTarget::Busiest: case CardTarget::Quietest: case CardTarget::Lowest: case CardTarget::Highest:
                    if (plays(pj, c, l) && fitsCard(d, tg, h) && (!sounded || c.hits[l]) && (best < 0 || keyOf(pj, g, tg, c, l) > keyOf(pj, g, tg, c, best))) best = l;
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
    // SwapPhrases: each of the two lanes keeps its own phrase in its move (`old`; `did` its LENGTH and ROTATE), and the other's place in
    // `index`. Home values, so what TEMP is holding on them never becomes one lane's or the other's.
    static bool swapPhrases(Project& pj, Ground& g, CardOnTable& t, uint8_t fx, const CardCtx& c) {
        const Overlay* over = c.over;
        int lo = -1, hi = -1;
        for (int l = 0; l < cap::kLanes; ++l) {
            if (!plays(pj, c, l) || g.lanes[l].source != SRC_PHRASE) continue;
            if (lo < 0 || g.lanes[l].root < g.lanes[lo].root) lo = l;
            if (hi < 0 || g.lanes[l].root >= g.lanes[hi].root) hi = l;
        }
        if (lo == hi) return false;   // (fewer than two)
        const CardMove a = phraseMove(g, lo, hi, fx, over), b = phraseMove(g, hi, lo, fx, over);
        if (a.old == b.old || t.n + 2 > cap::kCardMoves) return false;
        t.moves[t.n++] = a;
        t.moves[t.n++] = b;
        layPhrase(pj, g, lo, b);
        layPhrase(pj, g, hi, a);
        return true;
    }
    static CardMove phraseMove(const Ground& g, int l, int other, uint8_t fx, const Overlay* over, CardDo what = CardDo::SwapPhrases) {
        const LaneHead& h = g.lanes[l];
        const auto home = [&](const void* at, int wide) { return over ? over->home(at, wide) : valueAt(at, wide); };
        return CardMove{what, (uint8_t)l, (uint8_t)other, fx, (int16_t)(home(&h.len, 1) | home(&h.rotate, 1) << 8), (int16_t)home(&h.phrase, 2)};
    }
    // The project's phrase after `id` of the same KIND, by id and round the end; nullptr: it holds no other.
    static const Phrase* phraseAfter(const Project& pj, uint16_t id) {
        const Phrase* from = phraseAt(pj, id);
        const Phrase *next = nullptr, *first = nullptr;
        for (const Phrase& p : pj.phrases) {
            if (!from || !p.id || p.id == id || p.kind != from->kind) continue;
            if (!first || p.id < first->id) first = &p;
            if (p.id > id && (!next || p.id < next->id)) next = &p;
        }
        return next ? next : first;
    }
    static bool nextPhrase(const Project& pj, Ground& g, int l) {
        LaneHead& h = g.lanes[l];
        const Phrase* p = h.source == SRC_PHRASE ? phraseAfter(pj, h.phrase) : nullptr;
        if (!p) return false;
        h.phrase = p->id;
        h.len = p->len;
        h.rotate = (uint8_t)(h.rotate % p->len);
        return true;
    }
    // Lane `l` plays the phrase move `m` kept, while it still plays a phrase and the project still holds that one.
    static void layPhrase(const Project& pj, Ground& g, int l, const CardMove& m) {
        LaneHead& h = g.lanes[l];
        if (h.source != SRC_PHRASE || findPhrase(pj, (uint16_t)m.old) < 0) return;
        h.phrase = (uint16_t)m.old;
        h.len = (uint8_t)(m.did & 0xff);
        h.rotate = (uint8_t)((uint16_t)m.did >> 8);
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

    // A continuous value and its range, for a move: a COLOUR knob or the DUCK depth (16 bits), or a Ground byte (a world knob, a root, the resting Energy).
    struct Spot { void* at; int wide, lo, hi; };
    static Spot spotOf(Project& pj, Ground& g, const CardMove& m) {
        if (m.what == CardDo::Duck) return {&pj.fx.comp[kFxDuckDepth], 2, 0, fxMax(fxDef(FX_COMP, kFxDuckDepth))};
        if (m.what == CardDo::Offset) { const core::ParamDef& p = engines::colour::kParamDefs[m.index]; return {&pj.sounds[m.at].colour[m.index], 2, p.lo, p.hi}; }
        if (m.what == CardDo::Swing) {   // (a Ground set to follow while the card was down has nothing of the card's left on it, and nowhere to go: it still follows)
            if (m.index) return {&pj.swing, 1, lim::kSwing.lo, lim::kSwing.hi};
            return g.swing == kFollowSwing ? Spot{&g.swing, 1, kFollowSwing, kFollowSwing} : Spot{&g.swing, 1, lim::kSwing.lo, lim::kSwing.hi};
        }
        if (m.what == CardDo::Rest) return {&g.rest, 1, EN_BREAK, EN_PEAK};
        if (m.what == CardDo::Pitch) return {&g.lanes[m.at].root, 1, lim::kRoot.lo, lim::kRoot.hi};
        WorldSetup& w = g.worlds[m.at];
        if (m.index == kKnobQuantize) return {&w.quantize, 1, lim::kQuantize.lo, lim::kQuantize.hi};
        return {m.index == kKnobMischief ? &w.mischief : &w.knobs[m.index], 1, lim::kWorldKnob.lo, lim::kWorldKnob.hi};
    }
    // Adds `d` to a continuous move's value, clamped; keeps what was really added.
    static void add(Project& pj, Ground& g, CardMove& m, int d, Overlay* over) {
        const Spot p = spotOf(pj, g, m);
        m.did = (int16_t)(m.did + (over ? over->add(p.at, p.wide, d, p.lo, p.hi) : addTo(p.at, p.wide, d, p.lo, p.hi)));
    }
    // The resting Energy is the one value cards on two slots move (tests/app/test_performers.cpp), so a clamp may have held one of them back: all of them
    // come off as one sum, and the others go on again from there.
    DBOY_COLD void restOff(Project& pj, CardOnTable& t, Overlay* over) {
        Ground& g = pj.grounds[t.ground];
        int all = 0;
        for (CardOnTable& u : t_) {
            if (u.ground != t.ground) continue;
            for (int i = 0; i < u.n; ++i) if (u.moves[i].what == CardDo::Rest) { all += u.moves[i].did; u.moves[i].did = 0; }
        }
        if (over) over->add(&g.rest, 1, -all, EN_BREAK, EN_PEAK);
        else addTo(&g.rest, 1, -all, EN_BREAK, EN_PEAK);
        for (CardOnTable& u : t_) {
            if (&u == &t || u.ground != t.ground) continue;
            CardDef own;
            const CardDef* d = cardOf(pj, u.id, own);
            for (int i = 0; d && i < u.n; ++i) if (u.moves[i].what == CardDo::Rest) add(pj, g, u.moves[i], want(d->fx(u.moves[i].fx), u.steps), over);
        }
    }
    static int want(const CardFx& f, uint32_t steps) {   // a ramped offset `steps` after its landing
        const uint32_t n = (uint32_t)f.ramp * cap::kStepsPerBar;
        if (!f.ramp || steps >= n) return f.by;
        return (int)((int64_t)f.by * (int64_t)steps / (int64_t)n);
    }
    // One more step of a ramped move: what the ramp owes since the last step (a clamp that held it back is not owed again).
    void ramp(Project& pj, CardOnTable& t, CardMove& m, const CardFx& f, Overlay* over) {
        const int owed = want(f, t.steps) - want(f, t.steps - 1);
        if (!owed) return;
        add(pj, pj.grounds[t.ground], m, owed, over);
        moved = (uint8_t)(moved + 1);
    }

    // beneath: move `m`'s value and the one it keeps change places. A continuous one keeps only what it added: `held` has the value meanwhile.
    static void trade(Project& pj, CardOnTable& t, CardMove& m, int16_t& held, bool off) {
        Ground& g = pj.grounds[t.ground];
        const auto swap = [&m](uint8_t& v) { const uint8_t was = v; v = (uint8_t)m.old; m.old = was; };
        if (continuous(m.what)) {
            const Spot p = spotOf(pj, g, m);
            if (off) { held = (int16_t)valueAt(p.at, p.wide); addTo(p.at, p.wide, -m.did, p.lo, p.hi); }
            else if (p.wide == 2) *(int16_t*)p.at = held;
            else *(uint8_t*)p.at = (uint8_t)held;
            return;
        }
        LaneHead& h = g.lanes[m.at];   // (`at` is a lane or a world slot: a lane there is either way)
        switch (m.what) {
            case CardDo::Length: {
                const CardMove was = m;
                m.old = (int16_t)(h.len | h.euK << 8);
                m.did = h.euR;
                h.len = (uint8_t)was.old;
                h.euK = (uint8_t)((uint16_t)was.old >> 8);
                h.euR = (uint8_t)was.did;
                break;
            }
            case CardDo::SwapPhrases: case CardDo::NextPhrase: {
                if (h.source != SRC_PHRASE) break;
                const CardMove was = m;
                m.old = (int16_t)h.phrase;
                m.did = (int16_t)(h.len | h.rotate << 8);
                h.phrase = (uint16_t)was.old;
                h.len = (uint8_t)was.did;
                h.rotate = (uint8_t)((uint16_t)was.did >> 8);
                break;
            }
            case CardDo::Cycle: swap(g.worlds[m.at].cycle); break;
            case CardDo::Key: swap(pj.key); break;
            case CardDo::Scale: swap(pj.scale); break;
            case CardDo::Pedal: swap(g.prog.length); break;
            case CardDo::Turnaround: swap(g.prog.turnaround); break;
            default: break;
        }
    }

    void push(CardOnTable& t, CardMove m) {
        if (t.n < cap::kCardMoves) t.moves[t.n++] = m;   // (a full slot drops the rest: kCardMoves holds two effects on every lane)
    }
    // The card's moves, made and kept on `t`. False: none of them changes anything that can be heard here.
    DBOY_COLD bool put(Project& pj, CardOnTable& t, const CardDef& d, const CardCtx& ctx) {
        CardCtx c = ctx;
        for (const CardOnTable& o : t_)   // the lanes the other cards mute now
            for (int i = 0; &o != &t && i < o.n; ++i)
                if (o.moves[i].what == CardDo::Mute && !(unmuted >> o.moves[i].at & 1)) c.cardMuted |= (uint16_t)(1u << o.moves[i].at);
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
                tradeWorlds(g, c.over);
                push(t, CardMove{f.what, 0, 0, (uint8_t)i, 0, 0});
                took = true;
                continue;
            }
            if (f.what == CardDo::Rest || f.what == CardDo::Duck || f.what == CardDo::Swing) {   // one value, not a lane's or a world's
                CardMove m{f.what, 0, (uint8_t)(f.what == CardDo::Swing && g.swing == kFollowSwing), (uint8_t)i, 0, 0};   // (index 1: the project's swing)
                took = took || room(pj, g, m, f.by, c.over);
                add(pj, g, m, want(f, 0), c.over);
                push(t, m);
                continue;
            }
            if (f.what == CardDo::SwapPhrases) { took = swapPhrases(pj, g, t, (uint8_t)i, c) || took; continue; }
            if (harmonyKind(f.what)) {
                CardMove m{f.what, 0, 0, (uint8_t)i, 0, 0};
                took = harmony(pj, g, m, f, c.over) || took;
                push(t, m);
                continue;
            }
            const bool world = worldKind(f.what);
            uint32_t at = world ? slots(g, f) : f.target == CardTarget::Lane ? (f.arg < cap::kLanes ? 1u << f.arg : 0u) : lanes(pj, g, f.target, c, d);
            if (f.what == CardDo::Offset && f.index == engines::colour::DUCK) at &= ~(1u << duckSource(pj));
            for (uint32_t b = at; b; b &= b - 1) {
                const int x = __builtin_ctz(b);
                CardMove m{f.what, (uint8_t)x, f.index, (uint8_t)i, 0, 0};
                const bool heard = world || (plays(pj, c, x) && fits(f.what, g.lanes[x]));   // (a world slot here has a world: slots())
                switch (f.what) {
                    case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Pitch:
                        took = took || (heard && room(pj, g, m, f.by, c.over));
                        add(pj, g, m, want(f, 0), c.over);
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
                    case CardDo::NextPhrase:
                        m = phraseMove(g, x, x, (uint8_t)i, c.over, CardDo::NextPhrase);
                        if (!nextPhrase(pj, g, x)) continue;
                        took = took || heard;
                        break;
                    case CardDo::Mute: took = took || heard; break;   // (worked out in derive: the project is not written)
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
                    case CardDo::Replay:
                        m.did = (int16_t)clampTo(f.by, 1, kReplayBars);
                        m.old = (int16_t)clampTo(f.arg, 0, 100);
                        took = took || heard;
                        if (heard) replayLanded |= 1u << x;
                        break;
                    case CardDo::Mask: m.did = (int16_t)f.arg; took = took || (heard && f.arg); break;
                    default: break;
                }
                push(t, m);
            }
        }
        moved = (uint8_t)(moved + 1);
        return took;
    }
    // A card's kept moves made again, after an undo put its values home: the card a refused one would have covered goes back as it was
    // (its lanes, its ramps, its LIFE), not resolved afresh.
    DBOY_COLD void redo(Project& pj, CardOnTable& t, Overlay* over) {
        CardDef own;
        const CardDef* d = cardOf(pj, t.id, own);
        if (!d) return;
        Ground& g = pj.grounds[t.ground];
        for (int i = 0; i < t.n; ++i) {
            CardMove& m = t.moves[i];
            const CardFx& f = d->fx(m.fx);
            switch (m.what) {
                case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Rest: case CardDo::Pitch: case CardDo::Duck: case CardDo::Swing: {
                    const int did = m.did;
                    m.did = 0;
                    add(pj, g, m, did, over);
                    break;
                }
                case CardDo::Length: {
                    LaneHead& h = g.lanes[m.at];
                    h.len = (uint8_t)clampTo(f.by, 1, cap::kMaxSteps);
                    if (h.euK > h.len) h.euK = h.len;
                    h.euR = (uint8_t)(h.euR % h.len);
                    break;
                }
                case CardDo::Mute: break;   // (derive's)
                case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)clampTo(f.by, 0, cap::kGroundBars); break;
                case CardDo::Reseed: g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16); break;
                case CardDo::Swap: tradeWorlds(g, over); break;
                case CardDo::NextPhrase: nextPhrase(pj, g, m.at); break;
                case CardDo::Key: case CardDo::Scale: case CardDo::TurnChords: case CardDo::Pedal: case CardDo::Turnaround: harmony(pj, g, m, f, over); break;
                case CardDo::SwapPhrases:
                    for (int j = 0; j < t.n; ++j) if (t.moves[j].what == m.what && t.moves[j].at == m.index) layPhrase(pj, g, m.at, t.moves[j]);
                    break;
                default: break;
            }
        }
    }
    void tradeWorlds(Ground& g, Overlay* over) {
        if (over) over->swapWorlds(g);
        else swapWorlds(g);
        swapped = (uint8_t)(swapped + 1);
    }
    DBOY_COLD void undo(Project& pj, CardOnTable& t, Overlay* over) {
        Ground& g = pj.grounds[t.ground];
        for (int i = t.n - 1; i >= 0; --i) {   // last first: a value two effects moved comes back as it was
            CardMove& m = t.moves[i];
            switch (m.what) {
                case CardDo::Offset: case CardDo::WorldKnob: case CardDo::Pitch: case CardDo::Duck: case CardDo::Swing: add(pj, g, m, -m.did, over); break;
                case CardDo::Rest: restOff(pj, t, over); break;
                case CardDo::Length: {
                    LaneHead& h = g.lanes[m.at];
                    h.len = (uint8_t)(m.old & 0xff);
                    h.euK = (uint8_t)((uint16_t)m.old >> 8);
                    h.euR = (uint8_t)m.did;
                    break;
                }
                case CardDo::Mute: break;   // (derive's)
                case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)m.old; break;
                case CardDo::Reseed: g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16); break;
                case CardDo::Swap: tradeWorlds(g, over); break;
                case CardDo::SwapPhrases: case CardDo::NextPhrase: layPhrase(pj, g, m.at, m); break;
                case CardDo::Key: case CardDo::Scale: case CardDo::TurnChords: case CardDo::Pedal: case CardDo::Turnaround: harmonyHome(pj, g, m); break;
                default: break;
            }
        }
        t.n = 0;
        moved = (uint8_t)(moved + 1);
    }
    // The harmony's moves (design 14.5): one value each, the song's or its Ground's, kept in `old` as it was at home. False: nothing would change.
    static bool harmonyKind(CardDo w) { return w == CardDo::Key || w == CardDo::Scale || w == CardDo::TurnChords || w == CardDo::Pedal || w == CardDo::Turnaround; }
    static bool harmony(Project& pj, Ground& g, CardMove& m, const CardFx& f, const Overlay* over) {
        Progression& pr = g.prog;
        const auto home = [&](const uint8_t& v) { return (int16_t)(over ? over->home(&v, 1) : v); };
        switch (m.what) {
            case CardDo::Key: m.old = home(pj.key); pj.key = (uint8_t)((m.old + 12 + f.by % 12) % 12); return pj.key != m.old;
            case CardDo::Scale: m.old = home(pj.scale); pj.scale = (uint8_t)(f.arg < kScaleCount ? f.arg : m.old); return pj.scale != m.old;
            case CardDo::Pedal: m.old = home(pr.length); pr.length = 1; return m.old > 1;
            case CardDo::Turnaround: m.old = home(pr.turnaround); pr.turnaround = 1; return !m.old;
            default:   // TurnChords: `did`, the slots it turned, and `old`, by how many: turned back the same way, whatever LENGTH is by then
                m.did = pr.length;
                m.old = (int16_t)(pr.length > 1 ? (f.by % pr.length + pr.length) % pr.length : 0);
                turn(pr, m.did, m.old);
                return m.old != 0;
        }
    }
    static void harmonyHome(Project& pj, Ground& g, const CardMove& m) {
        if (m.what == CardDo::Key) pj.key = (uint8_t)m.old;
        else if (m.what == CardDo::Scale) pj.scale = (uint8_t)m.old;
        else if (m.what == CardDo::Pedal) g.prog.length = (uint8_t)m.old;
        else if (m.what == CardDo::Turnaround) g.prog.turnaround = (uint8_t)m.old;
        else turn(g.prog, m.did, m.did - m.old);
    }
    static void turn(Progression& pr, int n, int by) {   // the first `n` slots, `by` places toward the start
        const Progression was = pr;
        for (int i = 0; i < n; ++i) pr.slots[i] = was.slots[(i + by) % n];
    }
    static uint32_t mixOf(uint32_t a, uint32_t b) {   // never 0, so a reseed always moves the seed
        uint32_t x = a * 0x9E3779B9u ^ b;
        x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13;
        return x ? x : 1u;
    }
    void derive() {
        for (int l = 0; l < cap::kLanes; ++l) { mask[l] = 0; rate[l] = 0; repeat[l] = 0; }
        carded = replays = 0;
        muted = 0;
        for (int s = 0; s < kTableSlots; ++s)
            for (int i = 0; i < t_[s].n; ++i) {
                const CardMove& m = t_[s].moves[i];
                if (m.what == CardDo::Mask) mask[m.at] |= (uint16_t)m.did;
                else if (m.what == CardDo::Rate) rate[m.at] = (int8_t)m.did;
                else if (m.what == CardDo::Repeat) repeat[m.at] = (uint8_t)m.did;
                else if (m.what == CardDo::Replay) { replays |= 1u << m.at; bars[m.at] = (uint8_t)m.did; mischief[m.at] = (uint8_t)m.old; continue; }
                else { if (m.what == CardDo::Mute) muted |= (uint16_t)(1u << m.at); continue; }
                carded |= 1u << m.at;
            }
        unmuted &= muted;
    }
};


// Whether a stored move is one this build can make without reading past a table (a file is not trusted).
inline bool mintFxValid(const MintFx& f) {
    if (f.what >= kCardDos || f.target >= kCardTargets) return false;
    const CardDo w = (CardDo)f.what;
    if (w == CardDo::Offset && f.index >= engines::colour::kParams) return false;
    if (w == CardDo::WorldKnob && f.index > kKnobQuantize) return false;
    return (CardTarget)f.target != CardTarget::Lane || f.arg < cap::kLanes;
}
// A loaded project's own cards: each has an id of its own, a table slot and only moves this build can make (the others are dropped, and a
// card left with none is too); the hand lets go of a minted id the project no longer has; the count is past every number in use.
DBOY_COLD inline void sanitizeMinted(Project& pj) {
    for (int i = 0; i < cap::kMintedCards; ++i) {
        MintedCard& m = pj.minted[i];
        bool keep = isMinted(m.id) && m.slot < kTableSlots;
        for (int j = 0; j < i; ++j) keep = keep && pj.minted[j].id != m.id;
        int n = 0;
        for (int k = 0; keep && k < m.nFx && k < cap::kMintFx; ++k)
            if (mintFxValid(m.fx[k])) m.fx[n++] = m.fx[k];
        if (!keep || !n) { memset(&m, 0, sizeof(m)); continue; }
        memset(&m.fx[n], 0, sizeof(MintFx) * (size_t)(cap::kMintFx - n));
        m.nFx = (uint8_t)n;
        m.pad = 0;
        m.name[sizeof(m.name) - 1] = 0;
        for (size_t k = strlen(m.name); k < sizeof(m.name); ++k) m.name[k] = 0;
        if ((uint16_t)(m.id - kMintBase) > pj.mints) pj.mints = (uint16_t)(m.id - kMintBase);
    }
    for (uint16_t& id : pj.hand) if (isMinted(id) && !mintedById(pj, id)) id = kNoCard;
}

}  // namespace app
