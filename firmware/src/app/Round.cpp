// Dealing a Round (app/Round.h): the arc, which Ground and which lanes each part of it plays, and its cards.
#include "app/Round.h"

#include <stdlib.h>

#include "app/Cards.h"
#include "app/Energy.h"
#include "app/Roles.h"
#include "app/Row.h"
#include "app/Deck.h"

namespace app {
namespace {

constexpr int kSeconds = 180;                     // about as long as a Round lasts
constexpr int kPartBars = 8;                      // a part of the arc, before its Ground's own length and chords round it
constexpr int kPartsLo = 7, kPartsHi = 14;        // count-ok: parts of a Round, each a slot of the row
static_assert(kPartsHi <= cap::kRowSlots, "a Round fits the row");

constexpr int kHalves = 2;                         // a part changes its lanes once, half way

enum class Part : uint8_t { Open, Build, Peak, Break, End };

struct Shape {
    uint8_t busy;        // which Ground it wants: 0 the sparsest, kBusiest the busiest
    uint8_t lanes[kHalves];    // how many of the Ground's lanes sound in its first and its second half, percent
    uint8_t hits;        // how full it may get: hits a bar, as a percent of the song's fullest Ground (a lane past it stays out)
    uint8_t card;        // the chance it has a card, percent
};
constexpr int kBusiest = 8;
constexpr Shape kShapes[] = {   // in Part's order
    {0, {40, 60}, 65, 40}, {5, {65, 85}, 90, 85}, {kBusiest, {100, 100}, 200, 75}, {2, {15, 30}, 30, 70}, {1, {50, 25}, 50, 0},
};

struct Dice {
    uint32_t s;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int below(int n) { return (int)((next() >> 8) % (uint32_t)n); }
    bool chance(int percent) { return below(100) < percent; }
};
template <class T>
void shuffle(Dice& d, T* a, int n) {
    for (int i = n - 1; i > 0; --i) { const int j = d.below(i + 1); const T t = a[i]; a[i] = a[j]; a[j] = t; }
}

// ---- what a Ground holds
struct Lay {
    uint16_t lanes = 0;                              // a bit per lane that plays here and that the player has not muted
    uint16_t hits[cap::kLanes] = {};                 // about how many a bar, for the roles of a card
    uint16_t bars[cap::kLanes] = {};                 // a bit per bar the lane surely sounds in
    int weight = 0;                                  // hits a bar, all lanes
};
constexpr int kWorldHits = 4;   // a world lane's hits a bar are the world's own: a middling guess, and no bar it can be counted on for
bool sure(const Ground& g, const StepCore& s) { return s.prob >= 100 && s.cond == 0 && g.rest >= energyLo(s) && g.rest <= energyHi(s); }

Lay layOf(const Project& pj, const Ground& g) {
    Lay r;
    const int steps = g.bars * cap::kStepsPerBar;
    for (int l = 0; l < cap::kLanes; ++l) {
        if (pj.sounds[l].mute || !lanePlaysOn(pj, g, l)) continue;
        r.lanes |= (uint16_t)(1u << l);
        const LaneHead& h = g.lanes[l];
        int n = 0;
        if (heardFrom(h) == SRC_STEPS || heardFrom(h) == SRC_EUCLID || (heardFrom(h) == SRC_WORLD && h.combine == COMB_BOTH)) {
            for (int at = 0; at < 2 * steps && h.len; ++at) {   // in half steps, for a lane at DOUBLE
                const int p = at / 2;
                OwnPlace o;
                if (!ownPlace(ownRate(h), (uint32_t)p, 0, (uint32_t)steps, at & 1, o)) continue;
                const int i = (int)(o.place % h.len);
                if (!stepPlays(g, l, i, false)) continue;
                ++n;
                if (sure(g, stepAt(g, l, i))) r.bars[l] |= (uint16_t)(1u << (p / cap::kStepsPerBar));
            }
            n = (n + g.bars - 1) / g.bars;
        }
        if (heardFrom(h) != SRC_STEPS && heardFrom(h) != SRC_EUCLID) n += kWorldHits;
        r.hits[l] = (uint16_t)n;
        r.weight += n;
    }
    return r;
}

int bits(uint32_t m) { return __builtin_popcount(m); }
int gcdOf(int a, int b) { while (b) { const int t = a % b; a = b; b = t; } return a; }

// How many times a part plays its Ground: about kPartBars, in whole turns of the Ground and, when they fit, of its chords, so a chord is not cut short.
int timesOf(const Ground& g) {
    const Progression& p = g.prog;
    const int turn = p.advance == ADV_BAR && p.length > 1 ? (progSteps(p) + cap::kStepsPerBar - 1) / cap::kStepsPerBar : 1;
    int unit = g.bars / gcdOf(g.bars, turn) * turn;
    if (unit > 2 * kPartBars) unit = g.bars;
    int n = (kPartBars + unit / 2) / unit;
    if (n < 1) n = 1;
    return clampi(n * unit / g.bars, lim::kRowTimes.lo, lim::kRowTimes.hi);
}

class Dealer {
   public:
    Dealer(Project& pj, int number) : pj_(pj), d_{0x9e3779b9u * (uint32_t)number ^ 0x5bd1e995u} { for (int i = 0; i < 8; ++i) d_.next(); }   // count-ok: throws, so near numbers part

    bool deal() {
        int beats = 0;
        for (int g = 0; g < cap::kGrounds; ++g) {
            lay_[g] = layOf(pj_, pj_.grounds[g]);
            if (!lay_[g].lanes) continue;
            used_[nUsed_++] = (uint8_t)g;
            beats += bpmOf(pj_, pj_.grounds[g]);
        }
        if (!nUsed_) return false;
        for (int i = 1; i < nUsed_; ++i)   // the sparsest first
            for (int j = i; j > 0 && lay_[used_[j]].weight < lay_[used_[j - 1]].weight; --j) { const uint8_t t = used_[j]; used_[j] = used_[j - 1]; used_[j - 1] = t; }
        const int partSeconds10 = kPartBars * 4 * 600 / (beats / nUsed_);   // count-ok: four beats a bar, tenths of a second
        parts_ = clampi((kSeconds * 10 + partSeconds10 / 2) / partSeconds10, kPartsLo, kPartsHi);
        plan();
        cards();
        floorFirst_ = d_.chance(40);

        while (pj_.rowLen) rowSlotRemove(pj_, pj_.rowLen - 1);
        pj_.rowLoop = 0;
        for (int s = 0; s < parts_; ++s) if (!lay(s)) break;
        if (fill_) unpair(core::LandKind::Fill);   // (the row was full: what the last part left down has nothing to end it)
        if (lift_ >= 0) unpair(core::LandKind::CardLand);
        sanitizeRow(pj_);
        return true;
    }

   private:
    // The arc: an opening, then builds, peaks and breaks, a last break, build and two peaks, and an end.
    void plan() {
        static constexpr Part kMiddle[] = {Part::Build, Part::Peak, Part::Peak, Part::Break};
        constexpr int kTurn = (int)(sizeof(kMiddle) / sizeof(kMiddle[0]));
        static constexpr Part kLast[] = {Part::Break, Part::Build, Part::Peak, Part::Peak, Part::End};
        constexpr int kTail = (int)(sizeof(kLast) / sizeof(kLast[0]));
        const int mid = parts_ - 1 - kTail;
        plan_[0] = Part::Open;
        for (int i = 0; i < mid; ++i) plan_[1 + i] = i == mid - 1 && kMiddle[i % kTurn] != Part::Peak ? Part::Peak : kMiddle[i % kTurn];   // (into a break: always from a peak)
        for (int i = 0; i < kTail; ++i) plan_[1 + mid + i] = kLast[i];
    }
    // The cards, in the order they come: the player's hand first, then the rest of the deck, each shuffled.
    void cards() {
        const auto add = [this](uint16_t id) {
            CardDef own;
            const CardDef* d = cardOf(pj_, id, own);
            if (!d || d->slot == CardSlot::None || !d->nFx) return;
            for (int i = 0; i < nCards_; ++i) if (cards_[i] == id) return;
            cards_[nCards_++] = id;
        };
        for (int i = 0; i < cap::kHandSlots; ++i) add(pj_.hand[i]);
        const int hand = nCards_;
        for (const CardDef& c : kDeck) add(c.id);
        shuffle(d_, cards_, hand);
        shuffle(d_, cards_ + hand, nCards_ - hand);
    }
    int ground(Part p) {
        int best = used_[0], bestAt = 1 << 20;
        for (int i = 0; i < nUsed_; ++i) {
            const int g = used_[i], busy = nUsed_ > 1 ? i * kBusiest / (nUsed_ - 1) : 0;
            const int at = abs(busy - kShapes[(int)p].busy) * 4 + plays_[g] * 5 + (g == last_ ? 5 : 0) + d_.below(9);
            if (at < bestAt) { best = g; bestAt = at; }
        }
        ++plays_[best];
        last_ = best;
        return best;
    }
    // When a lane comes in, by what it does in the band: the lower, the sooner.
    int place(Part p, int lane) const {
        static constexpr uint8_t kAir[] = {24, 36, 24, 12, 0}, kFloor[] = {12, 0, 12, 36, 48};   // count-ok: RoleGroup's order: none, floor, motion, harmony, air
        const int group = (int)roleDesc(pj_.sounds[lane].role).group;
        return (floorFirst_ && p != Part::Break ? kFloor : kAir)[group] + jitter_[lane];   // (a break lets the drums go, whatever opened the song)
    }
    // The lanes that sound: those of `keep`, then by place up to `percent` of the Ground's, and more until no bar of the Ground is sure to be silent.
    uint32_t lanes(Part p, const Ground& g, const Lay& y, int percent, uint32_t keep) const {
        const uint32_t whole = (1u << g.bars) - 1u;
        const int full = lay_[used_[nUsed_ - 1]].weight * kShapes[(int)p].hits / 100;
        uint32_t can = 0, in = keep & y.lanes, sounds = 0;
        int hits = 0;
        for (int l = 0; l < cap::kLanes; ++l) {
            can |= y.bars[l];
            if (in >> l & 1) { sounds |= y.bars[l]; hits += y.hits[l]; }
        }
        can &= whole;
        const int want = (bits(y.lanes) * percent + 50) / 100;
        for (int n = bits(in); n < cap::kLanes && (n < want || !in || (sounds & can) != can); ++n) {
            int best = -1;
            for (int l = 0; l < cap::kLanes; ++l) {
                if (!((uint32_t)y.lanes >> l & 1) || (in >> l & 1)) continue;
                if (in && (n >= want || hits + y.hits[l] > full) && !(y.bars[l] & can & ~sounds)) continue;   // (past the count: only a lane that fills a silent bar)
                if (best < 0 || place(p, l) < place(p, best)) best = l;
            }
            if (best < 0) break;
            in |= 1u << best;
            sounds |= y.bars[best];
            hits += y.hits[best];
        }
        return in;
    }
    bool event(int slot, uint32_t step, core::LandKind k, int a, int v) {
        return rowEventAdd(pj_, slot, step, core::Landing{k, core::LandGrid::Step, (uint8_t)a, 0, (uint16_t)v});
    }
    // The lanes of `y` not in `in` go silent, the others sound. The song's first line says it for every lane that plays anywhere, so a Round that
    // goes round again starts as it began.
    void mutes(int slot, uint32_t step, const Lay& y, uint32_t in) {
        for (int l = 0; l < cap::kLanes; ++l) {
            const uint32_t b = 1u << l;
            bool first = false;
            if (!slot && !step) for (int i = 0; i < nUsed_; ++i) first = first || (lay_[used_[i]].lanes & b);
            if (!first && !(y.lanes & b)) continue;
            const bool off = (y.lanes & b) && !(in & b);
            if (first || off != ((muted_ & b) != 0)) event(slot, step, core::LandKind::MuteSet, l, off);
            muted_ = off ? muted_ | b : muted_ & ~b;
        }
    }
    // Whether card `id` changes something on Ground g with lanes `in` sounding, whichever of them hit in the bar before: tried, and taken home.
    bool works(uint16_t id, int g, const Lay& y, uint32_t in, int sel) {
        uint8_t was[cap::kLanes];
        for (int l = 0; l < cap::kLanes; ++l) { was[l] = pj_.sounds[l].mute; pj_.sounds[l].mute = !(in >> l & 1); }
        bool ok = true;
        for (int pass = 0; pass < 2 && ok; ++pass) {   // count-ok: with the hits counted, and with none
            CardTable t;
            ok = t.land(pj_, id, CardCtx{(uint8_t)g, (uint8_t)sel, pass ? nullptr : y.hits});
            uint32_t can = 0, sounds = 0;   // (and what it leaves sounding still leaves no bar silent)
            for (int l = 0; l < cap::kLanes; ++l) {
                if (in >> l & 1) can |= y.bars[l];
                if (!pj_.sounds[l].mute && !t.mutes(l)) sounds |= y.bars[l];
            }
            ok = ok && sounds == can;
            t.home(pj_);
        }
        for (int l = 0; l < cap::kLanes; ++l) pj_.sounds[l].mute = was[l];
        return ok;
    }
    static bool silences(const CardDef& c) {
        for (int i = 0; i < c.nFx; ++i) if (c.fx(i).what == CardDo::Mute) return true;
        return false;
    }
    static bool thins(const CardDef& c) {   // fewer hits: not what a peak is for
        for (int i = 0; i < c.nFx; ++i) {
            const CardFx& f = c.fx(i);
            if (f.what == CardDo::Mask || (f.by < 0 && (f.what == CardDo::Rate || f.what == CardDo::Rest))) return true;
        }
        return silences(c);
    }
    // A card for this part, or none. A Move takes the whole part, a Dare its second half. A card that mutes never spans a line where lanes come and go.
    void card(Part p, int slot, int g, const Lay& y, const uint32_t in[kHalves], uint32_t half, uint32_t steps) {
        for (int i = 0; i < nCards_; ++i) {
            CardDef own;
            const CardDef* d = cardOf(pj_, cards_[i], own);
            const bool whole = d->suit == CardSuit::Move && slot && !silences(*d);
            const uint32_t on = in[whole ? 0 : 1];
            if (silences(*d) && bits(on) < 4) continue;   // count-ok: lanes, enough for one to go
            if (p == Part::Peak && thins(*d)) continue;
            int sel = d_.below(cap::kLanes);
            while (!(on >> sel & 1)) sel = (sel + 1) % cap::kLanes;
            if (!works(d->id, g, y, on, sel)) continue;
            const uint32_t at = whole ? 0 : half, lasts = steps - at;
            if (!event(slot, at, core::LandKind::CardLand, sel, d->id)) return;
            if (!d->life || (uint32_t)d->life * cap::kStepsPerBar > lasts) lift_ = (int)d->slot;   // (a shorter LIFE lifts it by itself)
            for (; i + 1 < nCards_; ++i) cards_[i] = cards_[i + 1];   // once a Round
            --nCards_;
            return;
        }
    }
    // The row's last change of kind `k` goes.
    void unpair(core::LandKind k) {
        for (int i = pj_.nRowEvents - 1; i >= 0; --i) if (pj_.rowEvents[i].what.kind == k) { rowEventRemove(pj_, i); return; }
    }
    // One part: its slot, and what lands in it. False: the row is full, and the Round ends with the part before.
    bool lay(int s) {
        const Part p = plan_[s];
        const Shape& shape = kShapes[(int)p];
        // (what one part can ask for: a lift, FILL up and down, a card, and every lane twice)
        constexpr int kMost = 2 * cap::kLanes + 5;   // count-ok: see above
        if (pj_.nRowEvents + kMost > cap::kRowEvents) return false;
        const int before = last_;
        const int g = p == Part::Peak && s && plan_[s - 1] == Part::Build && d_.chance(35) ? last_ : ground(p);   // (now and then the build was this Ground all along)
        const Ground& gr = pj_.grounds[g];
        const Lay& y = lay_[g];
        if (!rowSlotInsert(pj_, s, g)) return false;
        pj_.row[s].times = (uint8_t)timesOf(gr);
        const uint32_t len = (uint32_t)gr.bars * cap::kStepsPerBar, steps = rowSlotSteps(pj_, s);
        const uint32_t half = pj_.row[s].times > 1 ? pj_.row[s].times / 2 * len : (uint32_t)(gr.bars / 2) * cap::kStepsPerBar;
        // what the part before left down goes first
        if (lift_ >= 0) { event(s, 0, core::LandKind::CardLift, lift_, 0); lift_ = -1; }
        if (fill_) { event(s, 0, core::LandKind::Fill, FH_NONE, 0); fill_ = false; }
        for (uint8_t& j : jitter_) j = (uint8_t)d_.below(14);   // count-ok: a little over a group's step, so two groups can swap: no two breaks are the same
        uint32_t in[kHalves];   // (a build goes on from what the break or the opening on its own Ground left sounding)
        in[0] = lanes(p, gr, y, shape.lanes[0], p == Part::Build && g == before ? ~muted_ : 0);
        in[1] = lanes(p, gr, y, shape.lanes[1], shape.lanes[1] > shape.lanes[0] ? in[0] : 0);
        mutes(s, 0, y, in[0]);
        if (half) mutes(s, half, y, in[1]);
        if (d_.chance(shape.card)) card(p, s, g, y, in, half, steps);
        if (s + 1 < parts_ && plan_[s + 1] == Part::Peak && p != Part::Peak) {   // the last bar rises into it
            event(s, steps - cap::kStepsPerBar, core::LandKind::Fill, FH_FILL, 0);
            fill_ = true;
        }
        return true;
    }

    Project& pj_;
    Dice d_;
    Lay lay_[cap::kGrounds];
    uint8_t used_[cap::kGrounds] = {};    // the Grounds with something in them, the sparsest first
    int nUsed_ = 0;
    uint8_t plays_[cap::kGrounds] = {};
    int last_ = -1;
    int parts_ = 0;
    Part plan_[kPartsHi] = {};
    uint16_t cards_[kDeckCards + cap::kHandSlots] = {};
    int nCards_ = 0;
    bool floorFirst_ = false;             // the song opens on the drums, not on the tune
    uint8_t jitter_[cap::kLanes] = {};
    uint32_t muted_ = 0;                  // the lanes the song has silent now
    int lift_ = -1;                       // the table slot whose card the next part lifts
    bool fill_ = false;                   // FILL is down: the next part lets go
};

}  // namespace

bool dealRound(Project& pj, int number) { return Dealer(pj, number).deal(); }

}  // namespace app
