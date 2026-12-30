// What a card does when it lands, ramps, lifts and comes back (app/Cards.h).
#include "core/capacity/Hand.h"
#include "app/Cards.h"

#include <string.h>

#include "app/Params.h"
#include "app/Roles.h"

namespace app {

int CardTable::roleLane(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c) {
    const uint32_t m = lanes(pj, g, tg, c, CardDef{});
    return m ? __builtin_ctz(m) : -1;
}

CardLife CardTable::lifeAt(const Project& pj, CardSlot s) const {
    CardDef own;
    const CardDef* d = cardOf(pj, idAt(s), own);
    if (!d || !d->life) return {};
    const uint32_t gone = slot(s).steps / cap::kStepsPerBar;
    return {(uint8_t)(gone < d->life ? d->life - gone : 0), d->life};
}

bool CardTable::land(Project& pj, uint16_t id, const CardCtx& c) {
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

DBOY_COLD bool CardTable::lift(Project& pj, CardSlot s, const CardCtx& c) {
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

DBOY_COLD bool CardTable::uncover(CardSlot s, uint16_t id) {
    CardOnTable& t = t_[(int)s];
    if (!t.id || !id || t.covered != id) return false;
    t.covered = kNoCard;
    t.coveredSel = 0;
    return true;
}

DBOY_COLD void CardTable::songForget(CardSlot s) {
    CardOnTable& t = t_[(int)s];
    if (t.covered && (t.coveredSel & kSongsCard)) {
        t.covered = kNoCard;
        t.coveredSel = 0;
    }
}

uint32_t CardTable::step(Project& pj, uint32_t place, const CardCtx& c) {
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

// always_inline, and no Spot: UNDO walks a table four times while the audio waits
__attribute__((always_inline)) inline int16_t& CardTable::kitAt(Sound* sounds, FxSettings& fx, const CardMove& m,
                                                                int& lo, int& hi) {
    if (m.what == CardDo::Duck) {
        lo = 0;
        hi = fxMax(fxDef(FX_COMP, kFxDuckDepth));
        return fx.comp[kFxDuckDepth];
    }
    const core::ParamDef& p = engines::colour::kParamDefs[m.index];
    lo = p.lo;
    hi = p.hi;
    return sounds[m.at].colour[m.index];
}

__attribute__((always_inline)) inline int16_t CardTable::addInKit(Sound* sounds, FxSettings& fx, const CardMove& m,
                                                                  int d) {
    int lo, hi;
    int16_t& v = kitAt(sounds, fx, m, lo, hi);
    const int was = v, now = clampTo(was + d, lo, hi);
    v = (int16_t)now;
    return (int16_t)(now - was);
}

void CardTable::rebase(const Project& pj, Sound* sounds, FxSettings& fx) {
    for (CardOnTable& t : t_) {
        CardDef own;
        const CardDef* d = cardOf(pj, t.id, own);
        int of = -1, by = 0;   // a move's effect is mostly the last one's, on the next lane
        for (CardMove *m = t.moves, *end = m + t.n; m != end; ++m) {
            if (!inKit(m->what)) continue;
            if (!d) by = m->did;
            else if (of != m->fx) by = want(d->fx(of = m->fx), t.steps);
            m->did = addInKit(sounds, fx, *m, by);
        }
    }
    moved = (uint8_t)(moved + 1);
}

DBOY_COLD void CardTable::setUnder(Project& pj, void* at, int wide, int v, int lo, int hi, Overlay* over) {
    const auto put = [&](int d) { return over ? over->add(at, wide, d, lo, hi) : addTo(at, wide, d, lo, hi); };
    put(v - (over ? over->home(at, wide) : valueAt(at, wide)));
    if (!any()) return;
    bool on = false;
    for (CardOnTable& t : t_) {
        CardDef own;
        const CardDef* c = cardOf(pj, t.id, own);
        for (int i = 0; i < t.n; ++i) {
            CardMove& m = t.moves[i];
            if (!continuous(m.what) || spotOf(pj, pj.grounds[t.ground], m).at != at) continue;
            const int d = c ? want(c->fx(m.fx), t.steps) : m.did;   // in full: an end may have held some of it back
            m.did = 0;
            on = true;
            add(pj, pj.grounds[t.ground], m, d, over);
        }
    }
    if (on) moved = (uint8_t)(moved + 1);
}

// Two cards on one value come off in another order than they went on: on the way the value may pass its end.
void CardTable::unbase(Sound* sounds, FxSettings& fx) {
    for (const bool last : {false, true}) {
        bool out = false;
        for (const CardOnTable& t : t_)
            for (int i = 0; i < t.n; ++i) {
                if (!inKit(t.moves[i].what)) continue;
                int lo, hi;
                int16_t& v = kitAt(sounds, fx, t.moves[i], lo, hi);
                const int now = last ? clampTo(v, lo, hi) : v - t.moves[i].did;
                v = (int16_t)now;
                out = out || now < lo || now > hi;
            }
        if (!out) return;
    }
}

// Another card moves the value of `t`'s move `m` too.
bool CardTable::shared(const CardOnTable& t, const CardMove& m) const {
    for (const CardOnTable& u : t_)
        for (int i = 0; &u != &t && i < u.n; ++i)
            if (u.moves[i].at == m.at && u.moves[i].what == m.what && u.moves[i].index == m.index &&
                (u.ground == t.ground || inKit(m.what) || (m.what == CardDo::Swing && m.index)))
                return true;
    return false;
}

// Move `i` comes off from under the other cards' moves; those after it are off already.
DBOY_COLD void CardTable::takeOff(Project& pj, CardOnTable& t, int i, Overlay* over) {
    const Spot p = spotOf(pj, pj.grounds[t.ground], t.moves[i]);
    const int own = (over ? over->home(p.at, p.wide) : valueAt(p.at, p.wide)) - added(pj, p.at);
    t.n = (uint8_t)i;
    setUnder(pj, p.at, p.wide, own, p.lo, p.hi, over);
}

DBOY_COLD void CardTable::leaveLane(int l) {
    constexpr uint32_t kOfLane = 1u << (int)CardDo::Offset | 1u << (int)CardDo::Mute | 1u << (int)CardDo::Rate |
        1u << (int)CardDo::Mask | 1u << (int)CardDo::Repeat |
        // a phrase goes back only on a lane that plays one
        1u << (int)CardDo::Pitch | 1u << (int)CardDo::Length | 1u << (int)CardDo::Replay;
    for (CardOnTable& t : t_) {
        int n = 0;
        for (int i = 0; i < t.n; ++i)
            if (!(kOfLane >> (int)t.moves[i].what & 1) || t.moves[i].at != l) t.moves[n++] = t.moves[i];
        t.n = (uint8_t)n;
    }
    derive();
    changed();
}

DBOY_COLD void CardTable::swingOwn(Project& pj, int gi) {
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

DBOY_COLD void CardTable::home(Project& pj) {
    for (CardOnTable& t : t_) {
        if (t.id) undo(pj, t, nullptr);
        t = CardOnTable{};
    }
    const uint8_t m = (uint8_t)(moved + 1), s = swapped;
    *this = CardTable{};
    moved = m;
    swapped = s;
}

DBOY_COLD void CardTable::cameBack(const Project& pj, CardSlot s) {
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

bool CardTable::plays(const Project& pj, const CardCtx& c, int l) {
    const bool muted =
        (c.cardMuted >> l & 1) || (c.songMutes >> l & 1 ? (c.songMuted >> l & 1) != 0 : pj.sounds[l].mute != 0);
    return pj.sounds[l].engine != core::kNoUnit && !muted;
}

// A lane on its way in or out of a World counts as in it: the way takes a bar at most.
bool CardTable::fits(CardDo w, const LaneHead& h) {
    if (w == CardDo::NextPhrase) return heardFrom(h) == SRC_PHRASE;
    if (fitsAnyLane(w)) return true;
    if (!h.len) return false;
    if (w == CardDo::Replay) return heardFrom(h) != SRC_FOLLOW;   // its hits are its target's
    if (heardFrom(h) == SRC_STEPS || heardFrom(h) == SRC_EUCLID) return true;
    if (heardFrom(h) == SRC_WORLD) return h.combine == COMB_BOTH;
    return heardFrom(h) == SRC_PHRASE && w != CardDo::Rate;
}

bool CardTable::room(Project& pj, Ground& g, const CardMove& m, int by, const Overlay* over) {
    const Spot p = spotOf(pj, g, m);
    const int v = over ? over->home(p.at, p.wide) : valueAt(p.at, p.wide);
    return by > 0 ? v < p.hi : by < 0 && v > p.lo;
}

DBOY_COLD uint32_t CardTable::mayTake(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c,
                                      const CardDef& d) {
    static_assert(kCardDos <= 32, "a bit per kind of move");
    uint32_t picky = 0;
    for (int i = 0; i < d.nFx; ++i) {
        const CardFx f = d.fx(i);
        if (f.target == tg && !fitsAnyLane(f.what)) picky |= 1u << (int)f.what;
    }
    uint32_t m = 0;
    for (int l = 0; l < cap::kLanes; ++l) {
        bool ok = plays(pj, c, l);
        for (uint32_t k = picky; ok && k; k &= k - 1) ok = fits((CardDo)__builtin_ctz(k), g.lanes[l]);
        if (ok) m |= 1u << l;
    }
    return m;
}

DBOY_COLD uint32_t CardTable::lanes(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c,
                                    const CardDef& d) {
    constexpr uint32_t kEvery = (1u << cap::kLanes) - 1u;
    if (tg == CardTarget::All) return kEvery;
    if (tg == CardTarget::Selected) return 1u << (c.sel & kSelLane) & kEvery;
    if (tg == CardTarget::AllButHighest) {
        const uint32_t top = lanes(pj, g, CardTarget::Highest, c, d);
        return top ? kEvery & ~top : 0;
    }
    uint32_t m = 0;
    if (tg == CardTarget::Busiest || tg == CardTarget::Quietest || tg == CardTarget::Lowest ||
        tg == CardTarget::Highest) {
        uint32_t may = mayTake(pj, g, tg, c, d), sounded = 0;
        if (c.hits)
            for (uint32_t b = may; b; b &= b - 1)
                if (c.hits[__builtin_ctz(b)]) sounded |= b & -b;
        if (sounded) may = sounded;
        int best = 0;
        for (uint32_t b = may; b; b &= b - 1) {
            const int key = keyOf(pj, g, tg, c, __builtin_ctz(b));
            if (!m || key > best) {
                best = key;
                m = b & -b;
            }
        }
        return m;
    }
    for (int l = 0; l < cap::kLanes; ++l) {
        const LaneHead& h = g.lanes[l];
        switch (tg) {
            case CardTarget::WorldA:
            case CardTarget::WorldB:
            case CardTarget::WorldC:
            case CardTarget::WorldD:
                if (heardFrom(h) == SRC_WORLD && h.world == worldSlotOf(tg)) m |= 1u << l;
                break;
            case CardTarget::Floor:
            case CardTarget::Motion:
            case CardTarget::Harmony:
            case CardTarget::Air:
                if ((int)roleDesc(pj.sounds[l].role).group - (int)RoleGroup::Floor == (int)tg - (int)CardTarget::Floor)
                    m |= 1u << l;
                break;
            default: break;
        }
    }
    return m;
}

int CardTable::keyOf(const Project& pj, const Ground& g, CardTarget tg, const CardCtx& c, int l) {
    return tg == CardTarget::Busiest ? (c.hits ? c.hits[l] : 0)
        : tg == CardTarget::Quietest ? -pj.sounds[l].colour[engines::colour::LEVEL]
        : tg == CardTarget::Lowest   ? -(int)g.lanes[l].root
                                     : (int)g.lanes[l].root;
}

bool CardTable::swapPhrases(Project& pj, Ground& g, CardOnTable& t, uint8_t fx, const CardCtx& c) {
    const Overlay* over = c.over;
    int lo = -1, hi = -1;
    for (int l = 0; l < cap::kLanes; ++l) {
        if (!plays(pj, c, l) || heardFrom(g.lanes[l]) != SRC_PHRASE) continue;
        if (lo < 0 || g.lanes[l].root < g.lanes[lo].root) lo = l;
        if (hi < 0 || g.lanes[l].root >= g.lanes[hi].root) hi = l;
    }
    if (lo == hi) return false;   // fewer than two
    const CardMove a = phraseMove(g, lo, hi, fx, over), b = phraseMove(g, hi, lo, fx, over);
    if (a.old == b.old || t.n + 2 > cap::kCardMoves) return false;
    t.moves[t.n++] = a;
    t.moves[t.n++] = b;
    layPhrase(pj, g, lo, b);
    layPhrase(pj, g, hi, a);
    return true;
}

CardMove CardTable::phraseMove(const Ground& g, int l, int other, uint8_t fx, const Overlay* over, CardDo what) {
    const LaneHead& h = g.lanes[l];
    const auto home = [&](const void* at, int wide) { return over ? over->home(at, wide) : valueAt(at, wide); };
    return CardMove{what,
                    (uint8_t)l,
                    (uint8_t)other,
                    fx,
                    (int16_t)(home(&h.len, 1) | home(&h.rotate, 1) << 8),
                    (int16_t)home(&h.phrase, 2)};
}

const Phrase* CardTable::phraseAfter(const Project& pj, uint16_t id) {
    const Phrase* from = phraseAt(pj, id);
    const Phrase *next = nullptr, *first = nullptr;
    for (const Phrase& p : pj.phrases) {
        if (!from || !p.id || p.id == id || p.kind != from->kind) continue;
        if (!first || p.id < first->id) first = &p;
        if (p.id > id && (!next || p.id < next->id)) next = &p;
    }
    return next ? next : first;
}

bool CardTable::nextPhrase(const Project& pj, Ground& g, int l) {
    LaneHead& h = g.lanes[l];
    const Phrase* p = heardFrom(h) == SRC_PHRASE ? phraseAfter(pj, h.phrase) : nullptr;
    if (!p) return false;
    h.phrase = p->id;
    h.len = p->len;
    h.rotate = (uint8_t)(h.rotate % p->len);
    return true;
}

void CardTable::layPhrase(const Project& pj, Ground& g, int l, const CardMove& m) {
    LaneHead& h = g.lanes[l];
    if (h.under != SRC_PHRASE || findPhrase(pj, (uint16_t)m.old) < 0) return;
    h.phrase = (uint16_t)m.old;
    h.len = (uint8_t)(m.did & 0xff);
    h.rotate = (uint8_t)((uint16_t)m.did >> 8);
}

// Has a drum's role. Not one that follows another (it gets the new beat anyway) or a sliced loop (its beat is in the
// sample).
bool CardTable::drumLane(const Project& pj, const Ground& g, int sel, int l) {
    const Sound& s = pj.sounds[l];
    const RoleGroup group = roleDesc(s.role).group;
    if (l == (sel & kSelLane) || s.engine == core::kNoUnit || heardFrom(g.lanes[l]) == SRC_FOLLOW) return false;
    if (s.engine == core::unit::Sampler && s.params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] != SLICE_OFF)
        return false;
    return group == RoleGroup::Floor || group == RoleGroup::Motion;
}

bool CardTable::drumsMayPlay(const Project& pj, int l, const Phrase& p) {
    // CHOP and LOOP phrases are written for sliced samples
    return p.id && p.len && p.kind == (uint8_t)roleDesc(pj.sounds[l].role).phraseKind && !strstr(p.name, "CHOP") &&
        !strstr(p.name, "LOOP");
}

const Phrase* CardTable::drumPhrase(const Project& pj, const LaneHead& h, int sel, int l, uint16_t not_) {
    const Phrase* best = nullptr;
    for (const Phrase& p : pj.phrases)
        if (drumsMayPlay(pj, l, p) && !(heardFrom(h) == SRC_PHRASE && p.id == not_) &&
            (!best || drumScore(sel, l, p.id) > drumScore(sel, l, best->id)))
            best = &p;
    return best;
}

void CardTable::layDrums(LaneHead& h, const Phrase& p) {
    laneLent(h, SRC_PHRASE, p.len);
    h.phrase = p.id;
    h.rotate = 0;
    setPhraseRate(h, PR_NORMAL);
}

// The length a LENGTH move is on: the phrase's or the lane's own, whichever played as the card landed. PATTERN may have
// been turned since.
constexpr uint8_t kOnPhrase = 1, kNoOwnLength = 2;   // bits of a LENGTH move's index
static uint8_t& lenOf(LaneHead& h, const CardMove& m) {
    return (h.under == SRC_PHRASE) == ((m.index & kOnPhrase) != 0) ? h.len : h.lenAway;
}
// A phrase lane with no length of its own takes the one it plays while the card lies, or it would keep the card's when
// PATTERN turns.
static void ownLength(LaneHead& h, CardMove& m) {
    if (h.under != SRC_PHRASE || h.lenAway) return;
    h.lenAway = h.len;
    m.index |= kNoOwnLength;
}
static void noOwnLength(LaneHead& h, const CardMove& m) {
    if ((m.index & kNoOwnLength) && h.under == SRC_PHRASE && h.lenAway == h.len) h.lenAway = 0;
}

CardMove CardTable::drumMove(const Ground& g, int l, uint8_t fx, const Overlay* over) {
    const LaneHead& h = g.lanes[l];
    const auto home = [&](const void* at) { return over ? over->home(at, 1) : valueAt(at, 1); };
    CardMove m = phraseMove(g, l, l, fx, over, CardDo::NewDrums);
    // laneLent leaves the lane its own length
    if (home(&h.under) != SRC_PHRASE) m.did = (int16_t)((m.did & ~0xff) | home(&h.lenAway));
    m.index = (uint8_t)(home(&h.under) | home(&h.over) << 3 | home(&h.rates) << 4);
    return m;
}

int CardTable::phrasesUnder(uint16_t* out, int room) const {
    int n = 0;
    for (const CardOnTable& t : t_)
        for (int i = 0; i < t.n && n < room; ++i) {
            const CardMove& m = t.moves[i];
            if (m.what == CardDo::NextPhrase || m.what == CardDo::SwapPhrases ||
                (m.what == CardDo::NewDrums && (m.index & kLentSource) == SRC_PHRASE))
                out[n++] = (uint16_t)m.old;
        }
    return n;
}

uint32_t CardTable::slots(const Ground& g, const CardFx& f) {
    uint32_t m = 0;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        const bool on = f.target == CardTarget::All || worldSlotOf(f.target) == s ||
            (f.target == CardTarget::World && g.worlds[s].type == f.arg);
        if (on && g.worlds[s].type != core::kNoUnit) m |= 1u << s;
    }
    return m;
}

CardTable::Spot CardTable::spotOf(Project& pj, Ground& g, const CardMove& m) {
    if (inKit(m.what)) {
        int lo, hi;
        int16_t& v = kitAt(pj.sounds, pj.fx, m, lo, hi);
        return {&v, 2, lo, hi};
    }
    // A Ground set to follow while the card was down holds nothing of the card's, and must go on following
    if (m.what == CardDo::Swing) {
        if (m.index) return {&pj.swing, 1, lim::kSwing.lo, lim::kSwing.hi};
        return g.swing == kFollowSwing ? Spot{&g.swing, 1, kFollowSwing, kFollowSwing}
                                       : Spot{&g.swing, 1, lim::kSwing.lo, lim::kSwing.hi};
    }
    if (m.what == CardDo::Rest) return {&g.rest, 1, EN_BREAK, EN_PEAK};
    if (m.what == CardDo::Pitch) return {&g.lanes[m.at].root, 1, lim::kRoot.lo, lim::kRoot.hi};
    WorldSetup& w = g.worlds[m.at];
    if (m.index == kKnobQuantize) return {&w.quantize, 1, lim::kQuantize.lo, lim::kQuantize.hi};
    return {m.index == kKnobMischief ? &w.mischief : &w.knobs[m.index], 1, lim::kWorldKnob.lo, lim::kWorldKnob.hi};
}

void CardTable::add(Project& pj, Ground& g, CardMove& m, int d, Overlay* over) {
    const Spot p = spotOf(pj, g, m);
    m.did = (int16_t)(m.did + (over ? over->add(p.at, p.wide, d, p.lo, p.hi) : addTo(p.at, p.wide, d, p.lo, p.hi)));
}

DBOY_COLD void CardTable::restOff(Project& pj, CardOnTable& t, Overlay* over) {
    Ground& g = pj.grounds[t.ground];
    int all = 0;
    for (CardOnTable& u : t_) {
        if (u.ground != t.ground) continue;
        for (int i = 0; i < u.n; ++i)
            if (u.moves[i].what == CardDo::Rest) {
                all += u.moves[i].did;
                u.moves[i].did = 0;
            }
    }
    if (over) over->add(&g.rest, 1, -all, EN_BREAK, EN_PEAK);
    else addTo(&g.rest, 1, -all, EN_BREAK, EN_PEAK);
    for (CardOnTable& u : t_) {
        if (&u == &t || u.ground != t.ground) continue;
        CardDef own;
        const CardDef* d = cardOf(pj, u.id, own);
        for (int i = 0; d && i < u.n; ++i)
            if (u.moves[i].what == CardDo::Rest) add(pj, g, u.moves[i], want(d->fx(u.moves[i].fx), u.steps), over);
    }
}

int CardTable::want(const CardFx& f, uint32_t steps) {
    const uint32_t n = (uint32_t)f.ramp * cap::kStepsPerBar;
    if (!f.ramp || steps >= n) return f.by;
    return (int)((int64_t)f.by * (int64_t)steps / (int64_t)n);
}

void CardTable::ramp(Project& pj, CardOnTable& t, CardMove& m, const CardFx& f, Overlay* over) {
    const int owed = want(f, t.steps) - want(f, t.steps - 1);
    if (!owed) return;
    add(pj, pj.grounds[t.ground], m, owed, over);
    moved = (uint8_t)(moved + 1);
}

void CardTable::trade(Project& pj, CardOnTable& t, CardMove& m, int16_t& held, bool off) {
    Ground& g = pj.grounds[t.ground];
    const auto swap = [&m](uint8_t& v) {
        const uint8_t was = v;
        v = (uint8_t)m.old;
        m.old = was;
    };
    if (continuous(m.what)) {
        const Spot p = spotOf(pj, g, m);
        if (off) {
            held = (int16_t)valueAt(p.at, p.wide);
            addTo(p.at, p.wide, -m.did, p.lo, p.hi);
        } else if (p.wide == 2) *(int16_t*)p.at = held;
        else *(uint8_t*)p.at = (uint8_t)held;
        return;
    }
    LaneHead& h = g.lanes[m.at];   // a lane or a world slot: the index is good either way
    switch (m.what) {
        case CardDo::Length: {
            const CardMove was = m;
            const bool knew = h.lenAway != 0;
            ownLength(h, m);
            uint8_t& len = lenOf(h, m);
            m.old = (int16_t)(len | h.euK << 8);
            m.did = h.euR;
            len = (uint8_t)was.old;
            h.euK = (uint8_t)((uint16_t)was.old >> 8);
            h.euR = (uint8_t)was.did;
            if (knew) noOwnLength(h, m);
            break;
        }
        case CardDo::SwapPhrases:
        case CardDo::NextPhrase: {
            if (h.under != SRC_PHRASE) break;
            const CardMove was = m;
            m.old = (int16_t)h.phrase;
            m.did = (int16_t)(h.len | h.rotate << 8);
            h.phrase = (uint16_t)was.old;
            h.len = (uint8_t)was.did;
            h.rotate = (uint8_t)((uint16_t)was.did >> 8);
            break;
        }
        case CardDo::NewDrums: {
            if (off) held = h.under == SRC_PHRASE;   // not when its PATTERN was turned since
            if (!held) break;
            const CardMove was = m;
            const uint8_t lay = h.over;
            m.index = (uint8_t)(h.under | h.over << 3 | h.rates << 4);
            m.old = (int16_t)h.phrase;
            m.did = (int16_t)(h.rotate << 8);
            m.did =
                (int16_t)(m.did |
                          laneLent(h, (uint8_t)((was.index & (kLentSource | kLentOver)) | (off && lay ? kLentOver : 0)),
                                   (uint8_t)was.did));
            setRates(h, was.index >> 4);
            h.phrase = (uint16_t)was.old;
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

DBOY_COLD bool CardTable::put(Project& pj, CardOnTable& t, const CardDef& d, const CardCtx& ctx) {
    CardCtx c = ctx;
    for (const CardOnTable& o : t_)   // lanes the other cards mute
        for (int i = 0; &o != &t && i < o.n; ++i)
            if (o.moves[i].what == CardDo::Mute && !(unmuted >> o.moves[i].at & 1))
                c.cardMuted |= (uint16_t)(1u << o.moves[i].at);
    bool took = d.nFx == 0;   // a dare with no move only tells the player what to do
    t.id = d.id;
    t.ground = c.ground < cap::kGrounds ? c.ground : 0;
    t.sel = c.sel;
    t.n = 0;
    t.steps = 0;
    Ground& g = pj.grounds[t.ground];
    // The lanes of target `known`: a card's moves on one role share a lane, whatever the first of them changed
    CardTarget known = CardTarget::None;
    uint32_t on = 0;
    for (int i = 0; i < d.nFx; ++i) {
        const CardFx f = d.fx(i);
        if (f.what == CardDo::Swap) {
            if (g.worlds[0].type == core::kNoUnit && g.worlds[1].type == core::kNoUnit) continue;
            tradeWorlds(g, c.over);
            push(t, CardMove{f.what, 0, 0, (uint8_t)i, 0, 0});
            took = true;
            continue;
        }
        if (f.what == CardDo::Rest || f.what == CardDo::Duck || f.what == CardDo::Swing) {
            // index 1: the project's swing
            CardMove m{f.what, 0, (uint8_t)(f.what == CardDo::Swing && g.swing == kFollowSwing), (uint8_t)i, 0, 0};
            took = took || room(pj, g, m, f.by, c.over);
            add(pj, g, m, want(f, 0), c.over);
            push(t, m);
            continue;
        }
        if (f.what == CardDo::SwapPhrases) {
            took = swapPhrases(pj, g, t, (uint8_t)i, c) || took;
            continue;
        }
        if (f.what == CardDo::NewDrums) {
            for (int l = 0; l < cap::kLanes; ++l) {
                if (!drumLane(pj, g, t.sel, l)) continue;
                const CardMove m = drumMove(g, l, (uint8_t)i, c.over);
                const Phrase* p = drumPhrase(pj, g.lanes[l], t.sel, l, (uint16_t)m.old);
                if (!p) continue;   // no phrase of its KIND
                layDrums(g.lanes[l], *p);
                push(t, m);
                drumsLanded |= 1u << l;
                took = took || plays(pj, c, l);
            }
            continue;
        }
        if (harmonyKind(f.what)) {
            CardMove m{f.what, 0, 0, (uint8_t)i, 0, 0};
            took = harmony(pj, g, m, f, c.over) || took;
            push(t, m);
            continue;
        }
        const bool world = worldKind(f.what);
        const bool lane = f.target == CardTarget::Lane;   // each move its own
        if (!world && !lane && f.target != known) {
            known = f.target;
            on = lanes(pj, g, known, c, d);
        }
        uint32_t at = world ? slots(g, f) : lane ? (f.arg < cap::kLanes ? 1u << f.arg : 0u) : on;
        if (f.what == CardDo::Offset && f.index == engines::colour::DUCK) at &= ~(1u << duckSource(pj));
        for (uint32_t b = at; b; b &= b - 1) {
            const int x = __builtin_ctz(b);
            CardMove m{f.what, (uint8_t)x, f.index, (uint8_t)i, 0, 0};
            const bool heard = world || (plays(pj, c, x) && fits(f.what, g.lanes[x]));
            switch (f.what) {
                case CardDo::Offset:
                case CardDo::WorldKnob:
                case CardDo::Pitch:
                    took = took || (heard && room(pj, g, m, f.by, c.over));
                    add(pj, g, m, want(f, 0), c.over);
                    break;
                case CardDo::Length: {
                    LaneHead& h = g.lanes[x];
                    m.index = h.under == SRC_PHRASE ? kOnPhrase : 0;   // see lenOf
                    m.old = (int16_t)(h.len | h.euK << 8);
                    ownLength(h, m);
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
                case CardDo::Mute: took = took || heard; break;   // derive() mutes; the project is not written
                case CardDo::Cycle:
                    m.old = g.worlds[x].cycle;
                    g.worlds[x].cycle = (uint8_t)clampTo(f.by, 0, cap::kGroundBars);
                    took = took || g.worlds[x].cycle != m.old;
                    break;
                case CardDo::Reseed: {
                    const uint32_t k = mixOf(d.id, g.worlds[x].seed);   // undo repeats this XOR
                    g.worlds[x].seed ^= k;
                    m.did = (int16_t)(k & 0xffff);
                    m.old = (int16_t)(k >> 16);
                    took = true;
                    break;
                }
                case CardDo::Rate:
                case CardDo::Repeat:
                    m.did = f.by;
                    took = took || (heard && f.by);
                    break;
                case CardDo::Replay:
                    m.did = (int16_t)clampTo(f.by, 1, kReplayBars);
                    m.old = (int16_t)clampTo(f.arg, 0, 100);
                    took = took || heard;
                    if (heard) replayLanded |= 1u << x;
                    break;
                case CardDo::Mask:
                    m.did = (int16_t)f.arg;
                    took = took || (heard && f.arg);
                    break;
                default: break;
            }
            push(t, m);
        }
    }
    moved = (uint8_t)(moved + 1);
    return took;
}

DBOY_COLD void CardTable::redo(Project& pj, CardOnTable& t, Overlay* over) {
    CardDef own;
    const CardDef* d = cardOf(pj, t.id, own);
    if (!d) return;
    Ground& g = pj.grounds[t.ground];
    for (int i = 0; i < t.n; ++i) {
        CardMove& m = t.moves[i];
        const CardFx& f = d->fx(m.fx);
        switch (m.what) {
            case CardDo::Offset:
            case CardDo::WorldKnob:
            case CardDo::Rest:
            case CardDo::Pitch:
            case CardDo::Duck:
            case CardDo::Swing: {
                const int did = m.did;
                m.did = 0;
                add(pj, g, m, did, over);
                break;
            }
            case CardDo::Length: {
                LaneHead& h = g.lanes[m.at];
                ownLength(h, m);
                lenOf(h, m) = (uint8_t)clampTo(f.by, 1, cap::kMaxSteps);
                if (h.euK > h.len) h.euK = h.len;
                h.euR = (uint8_t)(h.euR % h.len);
                break;
            }
            case CardDo::Mute: break;   // derive() does it
            case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)clampTo(f.by, 0, cap::kGroundBars); break;
            case CardDo::Reseed:
                g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16);
                break;
            case CardDo::Swap: tradeWorlds(g, over); break;
            case CardDo::NextPhrase: nextPhrase(pj, g, m.at); break;
            case CardDo::NewDrums:
                if (const Phrase* p = drumPhrase(pj, g.lanes[m.at], t.sel, m.at, (uint16_t)m.old))
                    layDrums(g.lanes[m.at], *p);
                drumsLanded |= 1u << m.at;
                break;
            case CardDo::Key:
            case CardDo::Scale:
            case CardDo::TurnChords:
            case CardDo::Pedal:
            case CardDo::Turnaround: harmony(pj, g, m, f, over); break;
            case CardDo::SwapPhrases:
                for (int j = 0; j < t.n; ++j)
                    if (t.moves[j].what == m.what && t.moves[j].at == m.index) layPhrase(pj, g, m.at, t.moves[j]);
                break;
            default: break;
        }
    }
}

void CardTable::tradeWorlds(Ground& g, Overlay* over) {
    if (over) over->swapWorlds(g);
    else swapWorlds(g);
    swapped = (uint8_t)(swapped + 1);
}

DBOY_COLD void CardTable::undo(Project& pj, CardOnTable& t, Overlay* over) {
    Ground& g = pj.grounds[t.ground];
    for (int i = t.n - 1; i >= 0; --i) {   // last first, so a value two effects moved comes back right
        CardMove& m = t.moves[i];
        switch (m.what) {
            case CardDo::Offset:
            case CardDo::WorldKnob:
            case CardDo::Pitch:
            case CardDo::Duck:
            case CardDo::Swing:
                if (shared(t, m)) takeOff(pj, t, i, over);
                else add(pj, g, m, -m.did, over);
                break;
            case CardDo::Rest: restOff(pj, t, over); break;
            case CardDo::Length: {
                LaneHead& h = g.lanes[m.at];
                lenOf(h, m) = (uint8_t)(m.old & 0xff);
                noOwnLength(h, m);
                h.euK = (uint8_t)((uint16_t)m.old >> 8);
                h.euR = (uint8_t)m.did;
                break;
            }
            case CardDo::Mute: break;   // derive() does it
            case CardDo::Cycle: g.worlds[m.at].cycle = (uint8_t)m.old; break;
            case CardDo::Reseed:
                g.worlds[m.at].seed ^= (uint32_t)(uint16_t)m.did | ((uint32_t)(uint16_t)m.old << 16);
                break;
            case CardDo::Swap: tradeWorlds(g, over); break;
            case CardDo::SwapPhrases:
            case CardDo::NextPhrase: layPhrase(pj, g, m.at, m); break;
            case CardDo::NewDrums: {
                LaneHead& h = g.lanes[m.at];
                const uint8_t source = m.index & kLentSource;
                // its PATTERN was turned since: leave it
                if (h.under != SRC_PHRASE || (source == SRC_PHRASE && findPhrase(pj, (uint16_t)m.old) < 0)) break;
                // keeps a World the player gave it since
                laneLent(h, (uint8_t)((m.index & (kLentSource | kLentOver)) | (h.over ? kLentOver : 0)),
                         (uint8_t)(m.did & 0xff));
                setRates(h, m.index >> 4);
                h.phrase = (uint16_t)m.old;
                h.rotate = (uint8_t)((uint16_t)m.did >> 8);
                drumsLanded |= 1u << m.at;
                break;
            }
            case CardDo::Key:
            case CardDo::Scale:
            case CardDo::TurnChords:
            case CardDo::Pedal:
            case CardDo::Turnaround: harmonyHome(pj, g, m); break;
            default: break;
        }
    }
    t.n = 0;
    moved = (uint8_t)(moved + 1);
}

bool CardTable::harmony(Project& pj, Ground& g, CardMove& m, const CardFx& f, const Overlay* over) {
    Progression& pr = g.prog;
    const auto home = [&](const uint8_t& v) { return (int16_t)(over ? over->home(&v, 1) : v); };
    switch (m.what) {
        case CardDo::Key:
            m.old = home(pj.key);
            pj.key = (uint8_t)((m.old + 12 + f.by % 12) % 12);
            return pj.key != m.old;
        case CardDo::Scale:
            m.old = home(pj.scale);
            pj.scale = (uint8_t)(f.arg < kScaleCount ? f.arg : m.old);
            return pj.scale != m.old;
        case CardDo::Pedal:
            m.old = home(pr.length);
            pr.length = 1;
            return m.old > 1;
        case CardDo::Turnaround:
            m.old = home(pr.turnaround);
            pr.turnaround = 1;
            return !m.old;
        default:   // TurnChords: `did` slots turned `old` places, so undo works whatever LENGTH is by then
            m.did = pr.length;
            m.old = (int16_t)(pr.length > 1 ? (f.by % pr.length + pr.length) % pr.length : 0);
            turn(pr, m.did, m.old);
            return m.old != 0;
    }
}

void CardTable::harmonyHome(Project& pj, Ground& g, const CardMove& m) {
    if (m.what == CardDo::Key) pj.key = (uint8_t)m.old;
    else if (m.what == CardDo::Scale) pj.scale = (uint8_t)m.old;
    else if (m.what == CardDo::Pedal) g.prog.length = (uint8_t)m.old;
    else if (m.what == CardDo::Turnaround) g.prog.turnaround = (uint8_t)m.old;
    else turn(g.prog, m.did, m.did - m.old);
}

void CardTable::turn(Progression& pr, int n, int by) {   // the first `n` slots, `by` places toward the start
    const Progression was = pr;
    for (int i = 0; i < n; ++i) {
        pr.slots[i] = was.slots[(i + by) % n];
        pr.own[i] = was.own[(i + by) % n];
    }
}

uint32_t CardTable::mixOf(uint32_t a, uint32_t b) {   // never 0, so a reseed always moves the seed
    uint32_t x = a * 0x9E3779B9u ^ b;
    x ^= x >> 16;
    x *= 0x85EBCA6Bu;
    x ^= x >> 13;
    return x ? x : 1u;
}

void CardTable::derive() {
    for (int l = 0; l < cap::kLanes; ++l) {
        mask[l] = 0;
        rate[l] = 0;
        repeat[l] = 0;
    }
    carded = replays = 0;
    muted = 0;
    for (int s = 0; s < kTableSlots; ++s)
        for (int i = 0; i < t_[s].n; ++i) {
            const CardMove& m = t_[s].moves[i];
            if (m.what == CardDo::Mask) mask[m.at] |= (uint16_t)m.did;
            else if (m.what == CardDo::Rate) rate[m.at] = (int8_t)m.did;
            else if (m.what == CardDo::Repeat) repeat[m.at] = (uint8_t)m.did;
            else if (m.what == CardDo::Replay) {
                replays |= 1u << m.at;
                bars[m.at] = (uint8_t)m.did;
                mischief[m.at] = (uint8_t)m.old;
                continue;
            } else {
                if (m.what == CardDo::Mute) muted |= (uint16_t)(1u << m.at);
                continue;
            }
            carded |= 1u << m.at;
        }
    unmuted &= muted;
}

}   // namespace app
