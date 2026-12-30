// Cards on the table: a card is a sparse change that names its target by role, never a raw slot. Over the Ground lie
// one When, one What and one Where card. A card covers the one on its slot, one level deep, and lifting it brings that
// one back. After its LIFE (bars; 0: until lifted) it lifts on the bar line. An offset may ramp in over N bars; a lift
// always jumps.
//
// Every value a card changes is a move, kept on its table slot. A continuous move keeps what was really added after the
// clamp, and a lift takes away only that, so the player's own turn meanwhile stays. A discrete one keeps what it
// replaced. Masks, rates and repeats change no stored value: the sequencer reads them from the table.
//
// Moves are measured at HOME: the song's value plus the cards, without what TEMP (app/Temp.h) holds over it. A card
// that finds TEMP on its value must move it through CardCtx::over.
//
// Roles are resolved once, at the landing, among the lanes that play; ties go to the lower lane.
//
// Landing, lifting and stepping run in the audio interrupt: no allocation. app/DeckTable.inc: tools/deck.py gen.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/Energy.h"
#include "app/HitRing.h"
#include "app/Model.h"
#include "app/ProjectParts.h"
#include "core/Capacity.h"
#include "core/Cold.h"
#include "core/Id.h"
#include "engines/ColourParams.h"

namespace app {

// Append-only (tests/core/check_ids.py): the deck table and a project's hand store these
enum class CardSuit : uint8_t { Starter, Dare, Move };
enum class CardSlot : uint8_t { When, What, Where, None };   // None: a Starter, never on the table
enum class CardDo : uint8_t {
    Offset,   // index: COLOUR's ParamDef index
    Mute,
    WorldKnob,   // index: the world's knob, kKnobMischief or kKnobQuantize
    Reseed,
    Cycle,   // by: bars
    Rate,   // by: +1 double, -1 half
    Mask,   // arg: a bit per silent step of the bar (bit 0: the downbeat)
    Swap,
    Rest,   // by: levels
    Repeat,   // by: hits each step splits into
    Pitch,   // by: semitones on ROOT
    Length,   // by: steps
    Duck,   // the project's COMP DUCK DEPTH, not a sound's COLOUR DUCK
    Swing,   // by: percent on the Ground's swing
    SwapPhrases,   // the lowest and the highest phrase lane trade PHRASE, LENGTH, ROTATE
    NextPhrase,   // of the same KIND; Ui::handKey must keep one in the project first
    Key,   // by: semitones, round the octave
    Scale,   // arg: a kScales index
    TurnChords,   // by: slots the progression starts later; those passed over come last
    Pedal,   // stays on the first chord
    Turnaround,   // a held FILL's last bar plays the V
    Replay,   // by: bars (app/HitRing.h); arg: percent of beats out of place
    NewDrums,   // other phrases of their KIND on the drum lanes but the selected; Ui::handKey must keep them first
};
// Busiest, Quietest: by hits in the last bar, by COLOUR LEVEL. Lowest, Highest, AllButHighest: by root. World: the
// slots whose type is `arg`. Lane: lane `arg`, for a minted card. Floor to Air: by the sound's role (app/Roles.h).
enum class CardTarget : uint8_t {
    Selected,
    Busiest,
    Quietest,
    Lowest,
    Highest,
    WorldA,
    WorldB,
    All,
    World,
    None,
    AllButHighest,
    Lane,
    Floor,
    Motion,
    Harmony,
    Air,
    WorldC,
    WorldD
};
// -1: none
inline int worldSlotOf(CardTarget t) {
    if (t == CardTarget::WorldA || t == CardTarget::WorldB) return (int)t - (int)CardTarget::WorldA;
    return t == CardTarget::WorldC || t == CardTarget::WorldD ? (int)t - (int)CardTarget::WorldC + 2 : -1;
}
// a stored move past either comes from a later build
constexpr int kCardDos = (int)CardDo::NewDrums + 1, kCardTargets = (int)CardTarget::WorldD + 1;
constexpr uint8_t kKnobMischief = cap::kWorldKnobs, kKnobQuantize = cap::kWorldKnobs + 1;
constexpr int kTableSlots = (int)CardSlot::None;
inline int duckSource(const Project& pj) { return pj.fx.comp[kFxDuckSource]; }   // no card ducks it under itself
constexpr uint16_t kNoCard = 0;

struct CardFx {
    CardDo what;
    CardTarget target;
    uint8_t index;
    uint8_t ramp;   // bars to reach `by`; 0: at once
    int16_t by;
    uint16_t arg;
};
struct CardDef {
    uint16_t id;
    CardSuit suit;
    CardSlot slot;
    uint8_t life;   // bars; 0: until lifted
    uint8_t nFx;
    uint8_t fx0;
    const char* name;
    const char* line;
    const char* plain;
    const MintFx* mint = nullptr;   // a minted card's; null: in kDeckFx
    CardFx fx(int i) const;
};

const CardDef* deckCard(uint16_t id);   // null: no such card in this build

// A project never uses an id twice.
constexpr uint16_t kMintBase = 0x4000;
constexpr bool isMinted(uint16_t id) { return id >= kMintBase; }
inline const MintedCard* mintedById(const Project& pj, uint16_t id) {
    if (isMinted(id))
        for (const MintedCard& m : pj.minted)
            if (m.id == id) return &m;
    return nullptr;
}
// A minted card is written into `own`, which points into the project: don't keep it.
inline const CardDef* cardOf(const Project& pj, uint16_t id, CardDef& own) {
    if (!isMinted(id)) return deckCard(id);
    const MintedCard* m = mintedById(pj, id);
    if (!m) return nullptr;
    own = CardDef{id,
                  CardSuit::Move,
                  (CardSlot)m->slot,
                  m->life,
                  m->nFx,
                  0,
                  m->name,
                  "One of your own.",
                  "Does again what TEMP was holding when you kept it.",
                  m->fx};
    return &own;
}

// One value a card moved. `at`: a lane, or a world slot for the world kinds. Continuous: `did` was added. Discrete:
// `old` was replaced (a seed: did and old are the 32 bits it was XORed with). Mask, Rate, Repeat: `did` is the lane's
// value. Replay: `did` bars, `old` mischief.
struct CardMove {
    CardDo what;
    uint8_t at;
    uint8_t index;
    uint8_t fx;   // index into the card's effects
    int16_t did;
    int16_t old;
};

struct CardLife {
    uint8_t bars = 0, life = 0;
};   // bars left of its LIFE; 0 of 0: until lifted
struct CardOnTable {
    uint16_t id = kNoCard;
    uint16_t covered = kNoCard;   // comes back when this one lifts
    uint8_t ground = 0;   // where it landed and its moves apply
    uint8_t sel = 0;   // CardCtx::sel at its landing; coveredSel: the covered card's
    uint8_t coveredSel = 0;
    uint8_t n = 0;
    uint32_t steps = 0;
    CardMove moves[cap::kCardMoves];
};

constexpr bool ofLaneSound(size_t off, int lane) {
    const size_t s = parts::soundAt(lane),
                 a = parts::kFx + offsetof(FxSettings, amp) + (size_t)lane * sizeof(FxSettings::amp[0]);
    return (off >= s && off < s + sizeof(Sound)) || (off >= a && off < a + sizeof(FxSettings::amp[0]));
}
[[nodiscard]] inline int clampTo(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline int valueAt(const void* at, int wide) { return wide == 2 ? *(const int16_t*)at : *(const uint8_t*)at; }
inline int addTo(void* at, int wide, int d, int lo, int hi) {   // clamped; returns what was really added
    const int v = valueAt(at, wide), nv = clampTo(v + d, lo, hi);
    if (wide == 2) *(int16_t*)at = (int16_t)nv;
    else *(uint8_t*)at = (uint8_t)nv;
    return nv - v;
}

// What may lie over the cards (TEMP). add: moves the value at home and returns by how much. home: the value beneath.
class Overlay {
   public:
    virtual int add(void* at, int wide, int d, int lo, int hi) = 0;
    virtual int home(const void* at, int wide) const = 0;
    virtual void swapWorlds(Ground& g) = 0;

   protected:
    ~Overlay() = default;
};
inline void swapWorlds(Ground& g) {
    const WorldSetup a = g.worlds[0];
    g.worlds[0] = g.worlds[1];
    g.worlds[1] = a;
}

constexpr uint8_t kSongsCard = 0x80;   // in CardCtx::sel: the song landed it, not a hand
// The rest of CardCtx::sel: the lane, and NewDrums' ROLL, kept so a take or a returning card deals the same beat.
constexpr uint8_t kSelLane = 0x0f, kRolls = 8;
constexpr int kRollShift = 4;
static_assert(cap::kLanes <= kSelLane + 1 && ((kRolls - 1) << kRollShift | kSelLane) < kSongsCard,
              "a lane and a roll fit under the song's bit");
struct CardCtx {
    uint8_t ground;
    uint8_t sel;
    const uint16_t* hits;   // each lane's in the last bar; null: none counted
    Overlay* over = nullptr;   // null: nothing lies over the song
    // songMutes, songMuted: as in Transport; cardMuted: by another card on the table (CardTable::put fills it)
    uint16_t songMutes = 0, songMuted = 0, cardMuted = 0;
};

class CardTable {
   public:
    // Read by the sequencer at a step line; rebuilt at every land and lift
    uint16_t mask[cap::kLanes] = {};   // a bit per silent step of the bar
    int8_t rate[cap::kLanes] = {};   // +1 double, -1 half
    uint8_t repeat[cap::kLanes] = {};   // hits each step plays; 0: as written
    uint32_t carded = 0;   // a bit per lane that has any of the three
    // lanes that repeat their last bars: how many, and the mischief
    uint32_t replays = 0;
    uint8_t bars[cap::kLanes] = {};
    uint8_t mischief[cap::kLanes] = {};
    // A bit per lane a card silences. Never written to Sound::mute, the player's; a later mute by hand or song wins
    // (`unmuted`).
    uint16_t muted = 0, unmuted = 0;
    bool mutes(int l) const { return ((muted & ~unmuted) >> l & 1) != 0; }
    void lastWord(int l) { unmuted = (uint16_t)(unmuted | (muted & 1u << l)); }
    // For the main loop, which has the bank: may NewDrums deal to lane `l`, may `p` go there, and its score
    static bool drumLane(const Project& pj, const Ground& g, int sel, int l);
    static bool drumsMayPlay(const Project& pj, int l, const Phrase& p);
    static uint32_t drumsScore(int sel, int l, uint16_t id) { return drumScore(sel, l, id); }
    // Phrases the cards took off a lane, which must stay in the project for their lift (keepPhrase). Returns how many.
    int phrasesUnder(uint16_t* out, int room) const;
    bool any() const { return t_[0].id | t_[1].id | t_[2].id; }
    // -1: no lane plays
    static int roleLane(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c);

    const CardOnTable& slot(CardSlot s) const { return t_[(int)s]; }
    uint16_t idAt(CardSlot s) const { return t_[(int)s].id; }
    CardLife lifeAt(const Project& pj, CardSlot s) const;

    // False: no such card, a Starter, or nothing to change; the table and the project are then untouched.
    bool land(Project& pj, uint16_t id, const CardCtx& c);
    // The card it covered lands again, resolved afresh. False: the slot is empty.
    DBOY_COLD bool lift(Project& pj, CardSlot s, const CardCtx& c);
    // Card `id`, covered on slot s, will not come back.
    DBOY_COLD bool uncover(CardSlot s, uint16_t id);
    uint16_t coveredAt(CardSlot s) const { return t_[(int)s].id ? t_[(int)s].covered : kNoCard; }
    DBOY_COLD void songForget(CardSlot s);
    bool isSongs(CardSlot s) const { return t_[(int)s].id && (t_[(int)s].sel & kSongsCard); }
    // a bit a slot: its cards are the song's from here (a take)
    DBOY_COLD void songTakes(uint32_t places) {
        for (int s = 0; s < kTableSlots; ++s) {
            CardOnTable& t = t_[s];
            if (!t.id || !(places >> s & 1)) continue;
            t.sel |= kSongsCard;
            if (t.covered) t.coveredSel |= kSongsCard;
        }
    }
    // The song stops: its cards lift, and a hand's card under one comes back. `fn(slot, id)` for each lift.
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
    // Call after each step line is read: ramps take a step; on a bar line spent cards lift. Returns a bit per lifted
    // slot.
    uint32_t step(Project& pj, uint32_t place, const CardCtx& c);
    // After a kit landed (app/KitSwap.h): each offset goes on again, in full, from the kit's value. Not Mute: a kit
    // keeps the lanes' mutes.
    void rebase(Project& pj) { rebase(pj, pj.sounds, pj.fx); }
    DBOY_COLD void setUnder(Project& pj, void* at, int wide, int v, int lo, int hi, Overlay* over);
    // Takes the cards' offsets off a kit's values: call `rebase` after
    DBOY_COLD void unbase(Project& pj) { unbase(pj.sounds, pj.fx); }
    // The same two on sounds the project does not hold; `pj` has the cards it made itself. The table's moves then say
    // what went onto these.
    void rebase(const Project& pj, Sound* sounds, FxSettings& fx);
    void unbase(Sound* sounds, FxSettings& fx);
    bool addsToKit() const {
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i)
                if (inKit(t.moves[i].what)) return true;
        return false;
    }
    void stepsOf(const CardTable& c) {
        for (int s = 0; s < kTableSlots; ++s) t_[s].steps = c.t_[s].steps;
    }
    // Lane `l` has a take that already holds the cards' work: their lifts leave it alone
    DBOY_COLD void leaveLane(int l);
    int added(Project& pj, const void* at) const {
        int d = 0;
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i)
                if (continuous(t.moves[i].what) && spotOf(pj, pj.grounds[t.ground], t.moves[i]).at == at)
                    d += t.moves[i].did;
        return d;
    }
    template <class Fn>
    void eachAdded(Project& pj, Fn&& fn) const {
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i)
                if (continuous(t.moves[i].what)) {
                    const Spot p = spotOf(pj, pj.grounds[t.ground], t.moves[i]);
                    fn(p.at, p.wide);
                }
    }
    // Runs `look()` with the cards' knob values off, as a lift would leave them. The caller must hold the audio off.
    // World seeds, traded worlds and turned progressions stay: no knob shows those.
    template <class Look>
    DBOY_COLD void beneath(Project& pj, Look&& look) {
        int16_t held[kTableSlots][cap::kCardMoves];
        for (int s = kTableSlots - 1; s >= 0; --s)   // last first, as undo
            for (int i = t_[s].n - 1; i >= 0; --i) trade(pj, t_[s], t_[s].moves[i], held[s][i], true);
        look();
        for (int s = 0; s < kTableSlots; ++s)
            for (int i = 0; i < t_[s].n; ++i) trade(pj, t_[s], t_[s].moves[i], held[s][i], false);
    }
    // Ground `gi` followed the project's swing and gets its own (TEMPO OWN), as does a card on that swing: what is
    // heard does not jump.
    DBOY_COLD void swingOwn(Project& pj, int gi);
    // Every card off for good. TEMP must have gone home before (app/Performers.h).
    DBOY_COLD void home(Project& pj);
    // UNDO keeps the table (app/Undo.h) without each slot's steps and the counters below: a card it brings back starts
    // its LIFE again, and a ramp goes on from where it was.
    size_t stepsAt(CardSlot s) const { return (size_t)((const uint8_t*)&t_[(int)s].steps - (const uint8_t*)this); }
    size_t countersAt() const { return (size_t)((const uint8_t*)&moved - (const uint8_t*)this); }
    DBOY_COLD void cameBack(const Project& pj, CardSlot s);
    void changed() { moved = (uint8_t)(moved + 1); }

   private:
    CardOnTable t_[kTableSlots];

   public:   // last in the table: UNDO leaves out all that follows
    volatile uint8_t moved = 0;   // counted at every change to the song, for the main loop
    volatile uint8_t swapped = 0;   // counted when two worlds trade places, for the main loop
    uint32_t drumsLanded = 0;   // a bit per lane, for the sequencer (landOne)
    uint32_t replayLanded = 0;   // the same (Sequencer::replayStep)

   private:
    static bool rampsIn(CardDo w) { return continuous(w); }
    static bool continuous(CardDo w) {
        return w == CardDo::Offset || w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Pitch ||
            w == CardDo::Duck || w == CardDo::Swing;
    }
    static bool plays(const Project& pj, const CardCtx& c, int l);
    // A rate is heard only on the lane's own steps, a mask or a repeat on steps or a phrase; none on a world's hits.
    static bool fits(CardDo w, const LaneHead& h);
    static constexpr bool fitsAnyLane(CardDo w) {
        return w != CardDo::NextPhrase && w != CardDo::Rate && w != CardDo::Repeat && w != CardDo::Mask &&
            w != CardDo::Replay;
    }
    static bool room(Project& pj, Ground& g, const CardMove& m, int by, const Overlay* over);
    bool shared(const CardOnTable& t, const CardMove& m) const;
    DBOY_COLD void takeOff(Project& pj, CardOnTable& t, CardMove& m, Overlay* over);

    // The playing lanes that every move of card `d` on role `tg` works on: a role is one lane for the whole card.
    DBOY_COLD static uint32_t mayTake(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c,
                                      const CardDef& d);
    // Picks a role from mayTake, there from the lanes that sounded in the last bar, if any did.
    DBOY_COLD static uint32_t lanes(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c,
                                    const CardDef& d);
    static int keyOf(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, int l);
    // Each lane keeps its own phrase in its move (`old`; `did`: LENGTH and ROTATE) and the other lane in `index`. Home
    // values, so what TEMP holds never becomes a lane's.
    static bool swapPhrases(Project& pj, Ground& g, CardOnTable& t, uint8_t fx, const CardCtx& c);
    static CardMove phraseMove(const Ground& g, int l, int other, uint8_t fx, const Overlay* over,
                               CardDo what = CardDo::SwapPhrases);
    // nullptr: the project holds no other of that KIND
    static const Phrase* phraseAfter(const Project& pj, uint16_t id);
    static bool nextPhrase(const Project& pj, Ground& g, int l);
    // the lane's source, phrase, LENGTH, ROTATE and RATE
    static CardMove drumMove(const Ground& g, int l, uint8_t fx, const Overlay* over);
    // Only if the lane still plays a phrase and the project still holds this one
    static void layPhrase(const Project& pj, Ground& g, int l, const CardMove& m);
    // The same roll finds the same phrase whatever else the project holds
    static uint32_t drumScore(int sel, int l, uint16_t id) {
        return mixOf((uint32_t)(sel >> kRollShift & (kRolls - 1)) << 8 | (uint32_t)l, id);
    }
    static const Phrase* drumPhrase(const Project& pj, const LaneHead& h, int sel, int l, uint16_t not_);
    static void layDrums(LaneHead& h, const Phrase& p);
    static uint32_t slots(const Ground& g, const CardFx& f);
    static bool worldKind(CardDo w) { return w == CardDo::WorldKnob || w == CardDo::Reseed || w == CardDo::Cycle; }

    // wide: bytes, 2 for a COLOUR knob or the DUCK depth, 1 for a Ground byte
    struct Spot {
        void* at;
        int wide, lo, hi;
    };
    static Spot spotOf(Project& pj, Ground& g, const CardMove& m);
    __attribute__((always_inline)) static bool inKit(CardDo w) { return w == CardDo::Offset || w == CardDo::Duck; }
    static int16_t& kitAt(Sound* sounds, FxSettings& fx, const CardMove& m, int& lo, int& hi);   // of a move inKit
    static int16_t addInKit(Sound* sounds, FxSettings& fx, const CardMove& m, int d);
    static void add(Project& pj, Ground& g, CardMove& m, int d, Overlay* over);
    // For a value that cards on two slots move, where a clamp may have held one back: all come off as one sum, and the
    // others go on again.
    DBOY_COLD void restOff(Project& pj, CardOnTable& t, Overlay* over);
    static int want(const CardFx& f, uint32_t steps);
    // What a clamp held back is not made up later.
    void ramp(Project& pj, CardOnTable& t, CardMove& m, const CardFx& f, Overlay* over);

    // For beneath: the value and the one the move keeps change places. A continuous move keeps only what it added, so
    // `held` has the value.
    static void trade(Project& pj, CardOnTable& t, CardMove& m, int16_t& held, bool off);

    void push(CardOnTable& t, CardMove m) {
        if (t.n < cap::kCardMoves) t.moves[t.n++] = m;   // kCardMoves holds two effects on every lane
    }
    // False: none of its moves can be heard here.
    DBOY_COLD bool put(Project& pj, CardOnTable& t, const CardDef& d, const CardCtx& ctx);
    // After undo: the card a refused one would have covered goes back as it was, not resolved afresh
    DBOY_COLD void redo(Project& pj, CardOnTable& t, Overlay* over);
    void tradeWorlds(Ground& g, Overlay* over);
    DBOY_COLD void undo(Project& pj, CardOnTable& t, Overlay* over);
    static bool harmonyKind(CardDo w) {
        return w == CardDo::Key || w == CardDo::Scale || w == CardDo::TurnChords || w == CardDo::Pedal ||
            w == CardDo::Turnaround;
    }
    static bool harmony(Project& pj, Ground& g, CardMove& m, const CardFx& f, const Overlay* over);
    static void harmonyHome(Project& pj, Ground& g, const CardMove& m);
    static void turn(Progression& pr, int n, int by);
    static uint32_t mixOf(uint32_t a, uint32_t b);
    void derive();
};

// A file is not trusted: true if this build can make the move without reading past a table
inline bool mintFxValid(const MintFx& f) {
    if (f.what >= kCardDos || f.target >= kCardTargets) return false;
    const CardDo w = (CardDo)f.what;
    if (w == CardDo::Offset && f.index >= engines::colour::kParams) return false;
    if (w == CardDo::WorldKnob && f.index > kKnobQuantize) return false;
    return (CardTarget)f.target != CardTarget::Lane || f.arg < cap::kLanes;
}
// After a load: drops what this build can't make, repeated ids and empty cards, and brings the id count past every one
// in use.
DBOY_COLD inline void sanitizeMinted(Project& pj) {
    int at = 0;
    for (int i = 0; i < cap::kMintedCards; ++i) {
        MintedCard& m = pj.minted[i];
        bool keep = isMinted(m.id) && m.slot < kTableSlots;
        for (int j = 0; j < at; ++j) keep = keep && pj.minted[j].id != m.id;
        int n = 0;
        for (int k = 0; keep && k < m.nFx && k < cap::kMintFx; ++k)
            if (mintFxValid(m.fx[k])) m.fx[n++] = m.fx[k];
        if (!keep || !n) continue;
        memset(&m.fx[n], 0, sizeof(MintFx) * (size_t)(cap::kMintFx - n));
        m.nFx = (uint8_t)n;
        m.pad = 0;
        m.name[sizeof(m.name) - 1] = 0;
        for (size_t k = strlen(m.name); k < sizeof(m.name); ++k) m.name[k] = 0;
        if ((uint16_t)(m.id - kMintBase) > pj.mints) pj.mints = (uint16_t)(m.id - kMintBase);
        if (at != i) pj.minted[at] = m;
        ++at;
    }
    memset(&pj.minted[at], 0, sizeof(MintedCard) * (size_t)(cap::kMintedCards - at));
    for (uint16_t& id : pj.hand)
        if (isMinted(id) && !mintedById(pj, id)) id = kNoCard;
}

}   // namespace app
