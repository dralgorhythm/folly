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
    NewDrums,      // every drum lane but the selected one plays another phrase of its sound's KIND, whatever it played before (Ui::handKey keeps them there first)
};
// World: the slots whose type is `arg`. AllButHighest: every lane but the highest-rooted one that plays (Music Box's "top lane only")
// Lane: lane `arg`, whatever it plays (a minted card's move on a lane that held no role: app/Mint.h). Floor, Motion, Harmony, Air: every lane
// whose sound's role is in that group (app/Roles.h, design 16.2): a section of the band.
enum class CardTarget : uint8_t { Selected, Busiest, Quietest, Lowest, Highest, WorldA, WorldB, All, World, None, AllButHighest, Lane, Floor, Motion, Harmony, Air, WorldC, WorldD };
// The world slot a target names, -1 none
inline int worldSlotOf(CardTarget t) {
    if (t == CardTarget::WorldA || t == CardTarget::WorldB) return (int)t - (int)CardTarget::WorldA;
    return t == CardTarget::WorldC || t == CardTarget::WorldD ? (int)t - (int)CardTarget::WorldC + 2 : -1;   // count-ok: the two after A and B
}
constexpr int kCardDos = (int)CardDo::NewDrums + 1, kCardTargets = (int)CardTarget::WorldD + 1;   // what this build knows: a stored move past either is a later build's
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

// The deck itself (kDeck, its keys, cardId("M01")) is in app/Deck.h: a file that names a card or walks the deck includes that, so a new or
// changed card does not compile every file that only lands cards again. Both are defined in app/Deck.cpp.
const CardDef* deckCard(uint16_t id);   // the deck's card with that id, or null: also for an id of another build's deck (app/Deck.h)

// A project's own cards (Project::minted, made by app/Mint.h). Their ids start far above the deck's and are never used twice in a project.
constexpr uint16_t kMintBase = 0x4000;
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
    const size_t s = parts::soundAt(lane), a = parts::kFx + offsetof(FxSettings, amp) + (size_t)lane * sizeof(FxSettings::amp[0]);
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
// moved. home: the value there, without what lies over it. swapWorlds: Ground g's first two worlds trade places.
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
// Under the song's bit: the lane, and which ROLL of NewDrums this is. The roll travels with the lane, in the landing, the song's row and on the table, so
// a take and a card that comes back deal the beat that was heard.
constexpr uint8_t kSelLane = 0x0f, kRolls = 8;
constexpr int kRollShift = 4;
static_assert(cap::kLanes <= kSelLane + 1 && ((kRolls - 1) << kRollShift | kSelLane) < kSongsCard, "a lane and a roll fit under the song's bit");
struct CardCtx {
    uint8_t ground;
    uint8_t sel;   // the selected lane (| its roll << kRollShift | kSongsCard)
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
    // NewDrums, for the main loop, which has the bank: whether it deals to lane `l`; whether `p` may be dealt there, and how high it scores.
    static bool drumLane(const Project& pj, const Ground& g, int sel, int l);
    static bool drumsMayPlay(const Project& pj, int l, const Phrase& p);
    static uint32_t drumsScore(int sel, int l, uint16_t id) { return drumScore(sel, l, id); }
    // The phrases the cards on the table took off a lane, for their lift: they stay in the project (keepPhrase). Returns how many.
    int phrasesUnder(uint16_t* out, int room) const;
    bool any() const { return t_[0].id | t_[1].id | t_[2].id; }   // count-ok: the three table slots
    // The lane role `tg` (busiest, quietest, lowest, highest) falls on now, as a card with any move would find it; -1: no lane plays.
    static int roleLane(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c);

    const CardOnTable& slot(CardSlot s) const { return t_[(int)s]; }
    uint16_t idAt(CardSlot s) const { return t_[(int)s].id; }
    CardLife lifeAt(const Project& pj, CardSlot s) const;

    // Card `id` lands: it takes its slot, covering what was there. False: no such card, a Starter, or a card with nothing to change here
    // (no lane its move works on, every value already at its end: release review B9). A card that is refused leaves the table and the
    // project exactly as they were, so the caller can say so and the card stays in the hand.
    bool land(Project& pj, uint16_t id, const CardCtx& c);
    // The card on slot s lifts: a plain jump home, and the card it covered lands again (resolved again, now). False: the slot is empty.
    DBOY_COLD bool lift(Project& pj, CardSlot s, const CardCtx& c);
    // Card `id` under the one on slot s goes: it does not come back when that one lifts. Nothing that sounds changes. False: it is not there.
    DBOY_COLD bool uncover(CardSlot s, uint16_t id);
    uint16_t coveredAt(CardSlot s) const { return t_[(int)s].id ? t_[(int)s].covered : kNoCard; }
    // The song's card under a hand's is forgotten: it does not come back when the hand's lifts.
    DBOY_COLD void songForget(CardSlot s);
    bool isSongs(CardSlot s) const { return t_[(int)s].id && (t_[(int)s].sel & kSongsCard); }
    // What lies on these places (a bit each) came into the song with a take: it is the song's from here.
    DBOY_COLD void songTakes(uint32_t places) {
        for (int s = 0; s < kTableSlots; ++s) {
            CardOnTable& t = t_[s];
            if (!t.id || !(places >> s & 1)) continue;
            t.sel |= kSongsCard;
            if (t.covered) t.coveredSel |= kSongsCard;
        }
    }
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
    uint32_t step(Project& pj, uint32_t place, const CardCtx& c);
    // A kit landed (app/KitSwap.h): the COLOUR values and the DUCK depth under the cards' offsets are the kit's now. Each offset goes on
    // again from the new value, clamped, keeping what it really added, so its lift takes back only that. All of it, as the card says: the old
    // kit may have had less room for it than this one has. (Mute keeps its own: a kit keeps the lanes' mutes.)
    void rebase(Project& pj);
    // The value at `at` becomes `v` under the cards: their offsets come off, and go on again from there as far as its range lets them.
    DBOY_COLD void setUnder(Project& pj, void* at, int wide, int v, int lo, int hi, Overlay* over);
    // What the cards add to a kit's values comes off, and each move remembers it: `rebase` puts it on again, over these values or another kit's.
    DBOY_COLD void unbase(Project& pj);
    // Lane `l` begins again with nothing of what the cards did to it (a take is on it, and has all that in it): their lifts leave it alone.
    DBOY_COLD void leaveLane(int l);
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
    DBOY_COLD void swingOwn(Project& pj, int gi);
    // Every card off, as a lift, and nothing comes back: `pj` has its own values again (app/Performers.h: TEMP has gone home before).
    DBOY_COLD void home(Project& pj);
    // UNDO keeps the table with the project (app/Undo.h), all but what moves by itself: each slot's count of steps and the counters below. On a card it
    // brings back, LIFE starts again, and a ramp goes on from what it has given.
    size_t stepsAt(CardSlot s) const { return (size_t)((const uint8_t*)&t_[(int)s].steps - (const uint8_t*)this); }
    size_t countersAt() const { return (size_t)((const uint8_t*)&moved - (const uint8_t*)this); }
    DBOY_COLD void cameBack(const Project& pj, CardSlot s);
    void changed() { moved = (uint8_t)(moved + 1); }

   private:
    CardOnTable t_[kTableSlots];

   public:   // (last in the table: UNDO leaves out all that follows)
    volatile uint8_t moved = 0;         // counted at every change a card makes to the song: the main loop sees that one came while it worked
    volatile uint8_t swapped = 0;       // the same, when two worlds traded places
    uint32_t drumsLanded = 0;           // a bit per lane NewDrums has just given a phrase, or its own beat back: the sequencer takes it at once (landOne)
    uint32_t replayLanded = 0;          // a bit per lane a Replay has just landed on, for the sequencer to take its bars (Sequencer::replayStep)

   private:

    static bool rampsIn(CardDo w) { return continuous(w); }
    static bool continuous(CardDo w) { return w == CardDo::Offset || w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Pitch || w == CardDo::Duck || w == CardDo::Swing; }
    static bool plays(const Project& pj, const CardCtx& c, int l);
    // Whether a lane-kind move can be heard on a lane like this. The sequencer applies a rate only where it reads the lane's own steps, and
    // a mask or a chop where a step or a phrase plays; a world's hits pass all three by (Sequencer::step, phraseLane).
    static bool fits(CardDo w, const LaneHead& h);
    static constexpr bool fitsAnyLane(CardDo w) { return w != CardDo::NextPhrase && w != CardDo::Rate && w != CardDo::Repeat && w != CardDo::Mask && w != CardDo::Replay; }
    // Whether a continuous move has anywhere to go: its value is not already at the end `by` pushes it to.
    static bool room(Project& pj, Ground& g, const CardMove& m, int by, const Overlay* over);

    // The lanes that play and that every move card `d` makes on role `tg` works on, a bit each: the role is one lane for the whole card.
    DBOY_COLD static uint32_t mayTake(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, const CardDef& d);
    // The lanes a lane-kind effect targets, as a bit each. A role (busiest, quietest, lowest, highest) is picked among the lanes that play
    // and that every move the card makes on that role works on, so a rate card never spends itself on a lane a world plays; and among
    // those, the ones that sounded in the last bar when any did, so "the quietest lane" is one that can be heard.
    DBOY_COLD static uint32_t lanes(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, const CardDef& d);
    static int keyOf(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, int l);
    // SwapPhrases: each of the two lanes keeps its own phrase in its move (`old`; `did` its LENGTH and ROTATE), and the other's place in
    // `index`. Home values, so what TEMP is holding on them never becomes one lane's or the other's.
    static bool swapPhrases(Project& pj, Ground& g, CardOnTable& t, uint8_t fx, const CardCtx& c);
    static CardMove phraseMove(const Ground& g, int l, int other, uint8_t fx, const Overlay* over, CardDo what = CardDo::SwapPhrases);
    // The project's phrase after `id` of the same KIND, by id and round the end; nullptr: it holds no other.
    static const Phrase* phraseAfter(const Project& pj, uint16_t id);
    static bool nextPhrase(const Project& pj, Ground& g, int l);
    static CardMove drumMove(const Ground& g, int l, uint8_t fx, const Overlay* over);   // the lane's own source, phrase, LENGTH, ROTATE and RATE
    // Lane `l` plays the phrase move `m` kept, while it still plays a phrase and the project still holds that one.
    static void layPhrase(const Project& pj, Ground& g, int l, const CardMove& m);
    // NewDrums' phrase for lane `l`: of those `each` walks, the one that scores highest for this roll and lane. The same roll finds the same phrase
    // while the project holds it, whatever else it holds.
    static uint32_t drumScore(int sel, int l, uint16_t id) { return mixOf((uint32_t)(sel >> kRollShift & (kRolls - 1)) << 8 | (uint32_t)l, id); }
    static const Phrase* drumPhrase(const Project& pj, const LaneHead& h, int sel, int l, uint16_t not_);
    static void layDrums(LaneHead& h, const Phrase& p);
    // The world slots a world-kind effect targets.
    static uint32_t slots(const Ground& g, const CardFx& f);
    static bool worldKind(CardDo w) { return w == CardDo::WorldKnob || w == CardDo::Reseed || w == CardDo::Cycle; }

    // A continuous value and its range, for a move: a COLOUR knob or the DUCK depth (16 bits), or a Ground byte (a world knob, a root, the resting Energy).
    struct Spot { void* at; int wide, lo, hi; };
    static Spot spotOf(Project& pj, Ground& g, const CardMove& m);
    // Adds `d` to a continuous move's value, clamped; keeps what was really added.
    static void add(Project& pj, Ground& g, CardMove& m, int d, Overlay* over);
    // The resting Energy is the one value cards on two slots move (tests/app/test_performers.cpp), so a clamp may have held one of them back: all of them
    // come off as one sum, and the others go on again from there.
    DBOY_COLD void restOff(Project& pj, CardOnTable& t, Overlay* over);
    static int want(const CardFx& f, uint32_t steps);
    // One more step of a ramped move: what the ramp owes since the last step (a clamp that held it back is not owed again).
    void ramp(Project& pj, CardOnTable& t, CardMove& m, const CardFx& f, Overlay* over);

    // beneath: move `m`'s value and the one it keeps change places. A continuous one keeps only what it added: `held` has the value meanwhile.
    static void trade(Project& pj, CardOnTable& t, CardMove& m, int16_t& held, bool off);

    void push(CardOnTable& t, CardMove m) {
        if (t.n < cap::kCardMoves) t.moves[t.n++] = m;   // (a full slot drops the rest: kCardMoves holds two effects on every lane)
    }
    // The card's moves, made and kept on `t`. False: none of them changes anything that can be heard here.
    DBOY_COLD bool put(Project& pj, CardOnTable& t, const CardDef& d, const CardCtx& ctx);
    // A card's kept moves made again, after an undo put its values home: the card a refused one would have covered goes back as it was
    // (its lanes, its ramps, its LIFE), not resolved afresh.
    DBOY_COLD void redo(Project& pj, CardOnTable& t, Overlay* over);
    void tradeWorlds(Ground& g, Overlay* over);
    DBOY_COLD void undo(Project& pj, CardOnTable& t, Overlay* over);
    // The harmony's moves (design 14.5): one value each, the song's or its Ground's, kept in `old` as it was at home. False: nothing would change.
    static bool harmonyKind(CardDo w) { return w == CardDo::Key || w == CardDo::Scale || w == CardDo::TurnChords || w == CardDo::Pedal || w == CardDo::Turnaround; }
    static bool harmony(Project& pj, Ground& g, CardMove& m, const CardFx& f, const Overlay* over);
    static void harmonyHome(Project& pj, Ground& g, const CardMove& m);
    static void turn(Progression& pr, int n, int by);
    static uint32_t mixOf(uint32_t a, uint32_t b);
    void derive();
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
// card left with none is too; what is left closes up, as the file keeps it); the hand lets go of a minted id the project no longer has; the
// count is past every number in use.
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
    for (uint16_t& id : pj.hand) if (isMinted(id) && !mintedById(pj, id)) id = kNoCard;
}

}  // namespace app
