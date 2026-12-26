// Making the next part of a song (app/NextPart.h): its chords, then lane by lane what its role does in that part.
#include "app/NextPart.h"

#include <string.h>

#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/Print.h"
#include "app/Roles.h"
#include "engines/Registry.h"

namespace app {
namespace {

constexpr int kBar = cap::kStepsPerBar, kBeat = cap::kStepsPerBeat, kHalf = kBar / 2;
constexpr int kLowest = 48;   // count-ok: C3, a MIDI note: under it a line is a bass
constexpr int kPartBars = cap::kMaxSteps / kBar;   // a part's own lines are this long, a lane's worth

// What a lane does in a part.
enum class Do : uint8_t {
    Keep,    // what it did
    Out,     // silent
    More,    // a hit or two more a bar, in its longest gaps
    Held,    // one long note a chord
    Four,    // a beat it nearly had, whole; else more
    Half,    // half the pace: the strongest place of each bar
    Beats,   // only its hits on one place of the beat, where most of them are
    Long,    // its own hits, each until the next, and few of them
    Roll,    // what it did, and a roll into the last bar line when ENERGY is at PEAK
    Tail,    // silent but for that roll
    Drive,   // short, every eighth and between
    Stab,    // its first bar, short, every bar
    Hook,    // the tune's own opening, higher, with room after it
    Echo,    // the opening once, long, and an answer
    Riff,    // the opening's first notes, short, every other bar
    Answer,  // the opening upside down at half the pace
};
struct Moves { Do by[kNextParts]; };   // in NextPart's order: chorus, breakdown, drop, bridge
constexpr Moves kMoves[] = {   // in Role's order
    {{Do::Keep, Do::Out, Do::Keep, Do::Keep}},     // none (role() never says it)
    {{Do::Keep, Do::Out, Do::Four, Do::Half}},     // kick
    {{Do::Roll, Do::Tail, Do::Roll, Do::Half}},    // snare
    {{Do::More, Do::Out, Do::More, Do::Beats}},    // hat
    {{Do::Keep, Do::Out, Do::Keep, Do::Beats}},    // ride
    {{Do::Keep, Do::Out, Do::Keep, Do::Keep}},     // perc
    {{Do::Keep, Do::Out, Do::Keep, Do::Out}},      // tom
    {{Do::More, Do::Held, Do::Drive, Do::Held}},   // bass
    {{Do::More, Do::Long, Do::Stab, Do::Long}},    // chord
    {{Do::Hook, Do::Echo, Do::Riff, Do::Answer}},  // lead
    {{Do::Keep, Do::Held, Do::Out, Do::Keep}},     // pad
    {{Do::Keep, Do::Keep, Do::Keep, Do::Keep}},    // arp (never a sound's role)
};
static_assert(sizeof(kMoves) / sizeof(kMoves[0]) == (size_t)kRoleCount, "a row per Role");

// Four chords a part may turn to, as degrees from I. A chord the scale makes diminished drops its row, so one table serves every mode.
struct Turn {
    uint8_t degree[kPartBars];
    uint8_t of(int i, int n, bool chorus) const { return degree[n < kPartBars && i && !chorus ? kPartBars - 1 : i]; }   // the i-th of n: of two, a bridge takes where it starts and where it ends
};
constexpr Turn kChorusDark[] = {{{5, 6, 0, 0}}, {{5, 2, 6, 0}}, {{3, 5, 0, 6}}, {{5, 6, 0, 2}}, {{2, 6, 0, 5}}, {{3, 0, 6, 0}}, {{0, 5, 2, 6}}, {{2, 3, 0, 0}}, {{1, 0, 6, 0}}};
constexpr Turn kChorusBright[] = {{{3, 4, 0, 5}}, {{5, 3, 0, 4}}, {{3, 0, 4, 5}}, {{3, 4, 5, 0}}, {{1, 4, 0, 5}}, {{3, 0, 4, 0}}, {{0, 4, 5, 3}}, {{6, 3, 0, 0}}, {{3, 6, 0, 0}}};
constexpr Turn kBridgeDark[] = {{{3, 0, 3, 4}}, {{5, 5, 3, 4}}, {{3, 3, 6, 6}}, {{2, 2, 3, 6}}, {{6, 5, 3, 4}}, {{3, 6, 5, 4}}, {{3, 3, 2, 6}}, {{2, 1, 2, 6}}};
constexpr Turn kBridgeBright[] = {{{5, 2, 3, 4}}, {{1, 1, 3, 4}}, {{5, 5, 3, 4}}, {{2, 5, 1, 4}}, {{3, 3, 1, 4}}, {{5, 3, 5, 4}}, {{3, 3, 6, 6}}, {{5, 3, 6, 6}}};

// A hit of a lane's line: where it falls, the step of the Ground it came from (its locks), and the position its note sits on, as its lane counts
// (app/Spelling.h stepNotch; a phrase's step is one already). A part is made in positions: put() spells each into the step it writes.
struct Hit { uint8_t at, from; int8_t notch; StepCore s; };
struct Line {
    Hit hit[cap::kMaxSteps];
    int n = 0;
};

class Maker {
   public:
    Maker(Project& pj, int from, int to, NextPart part, uint32_t take)
        : pj_(pj), a_(pj.grounds[from]), b_(pj.grounds[to]), part_(part),
          s_(((a_.seed ^ (uint32_t)a_.nLocks) + take * 0x9e3779b9u + (uint32_t)part * 0x5bd1e995u) | 1u) {
        for (int i = 0; i < 8; ++i) next();   // count-ok: throws, so near numbers part
    }

    void make() {
        b_ = a_;
        bars_ = a_.bars;
        while (bars_ * 2 <= kPartBars) bars_ *= 2;   // (a part is written out: a Ground of one bar would repeat every second)
        b_.bars = (uint8_t)bars_;
        steps_ = (bars_ < kPartBars ? bars_ : kPartBars) * kBar;
        b_.rest = part_ == NextPart::Breakdown ? (uint8_t)EN_BREAK : part_ == NextPart::Bridge ? a_.rest
                : (uint8_t)clampi(a_.rest + (part_ == NextPart::Drop ? 2 : 1), EN_LIFT, EN_PEAK);
        chords();
        cast();
        for (int l = 0; l < cap::kLanes; ++l) if (lanePlaysOn(pj_, a_, l)) lane(l);
        if (part_ == NextPart::Breakdown) keepTime();
        hold();
        b_.fitted = groundFit(pj_, b_) == b_.bars ? b_.bars : 0;
    }

   private:
    uint32_t next() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return s_; }
    int below(int n) { return (int)((next() >> 8) % (uint32_t)n); }

    Role role(int l) const {
        const Role r = (Role)roleDesc(pj_.sounds[l].role).id;
        if (r != Role::None) return r;   // (a sound with no role: a sample is a drum, a synth a bass or a lead by where it sits)
        return pj_.sounds[l].engine == core::unit::Sampler ? Role::Perc : laneTonic(a_.lanes[l].root, pj_.key) < kLowest ? Role::Bass : Role::Lead;
    }
    Follow follow(int l) const { return Harmony::followOf(a_.lanes[l], pj_.sounds[l].role); }
    bool pitched(int l) const {
        const RoleGroup g = roleDesc((uint8_t)role(l)).group;
        return g == RoleGroup::Harmony || g == RoleGroup::Air;
    }
    bool written(int l) const { const uint8_t s = heardFrom(a_.lanes[l]); return s == SRC_STEPS || s == SRC_EUCLID || s == SRC_PHRASE; }
    bool loop(int l) const {
        const Sound& s = pj_.sounds[l];
        return s.engine == core::unit::Sampler && s.params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] != SLICE_OFF;
    }

    // ---- the chords
    int distinct(uint32_t m) const { return __builtin_popcount(m); }
    bool dim(int degree) const {
        int iv[kMaxChordNotes];
        diatonicChord(pj_.scale, degree, kTriad, iv);
        return iv[2] == 6;
    }
    void setChords(const ChordSlot* c, int n) {   // n chords over the part's bars
        Progression& p = b_.prog;
        p.rate = (uint8_t)(bars_ / n ? bars_ / n : 1);
        p.length = (uint8_t)(n < bars_ ? n : bars_);
        for (int i = 0; i < p.length; ++i) p.slots[i] = c[i];
        for (ChordOwn& o : p.own) o = ChordOwn{};   // (the part's chords are a RATE each: none keeps the length or bass of the chord that was there)
    }
    void chords() {
        const Progression& p = a_.prog;
        uint32_t home = 0;
        for (int i = 0; i < p.length; ++i) home |= 1u << p.slots[i].degree;
        bool moves = scaleSteps(pj_.scale) == 7 || scaleSteps(pj_.scale) == 12;
        for (int l = 0; l < cap::kLanes; ++l) if (pitched(l) && lanePlaysOn(pj_, a_, l) && follow(l) == Follow::Free) moves = false;   // (a lane that keeps its own notes would clash with new chords)
        if (part_ == NextPart::Chorus || part_ == NextPart::Bridge) {
            if (moves && !(part_ == NextPart::Chorus && p.length == 1)) turn(home);   // (a drone stays one until its bridge)
            return;
        }
        ChordSlot own[kPartBars];
        int root = 0;   // a pedal is on I, when the song has it
        for (int i = p.length - 1; i >= 0; --i) if (!p.slots[i].degree) root = i;
        const bool pedal = part_ == NextPart::Drop && p.length > 1 && (p.length < kPartBars || below(2));
        for (int i = 0; i < kPartBars; ++i) own[i] = pedal ? p.slots[i < kPartBars - 1 ? root : p.length - 1 == root ? 0 : p.length - 1] : p.slots[i * (p.length > kPartBars ? kPartBars : p.length) / kPartBars];
        setChords(own, kPartBars);
    }
    void turn(uint32_t home) {
        const Progression& p = a_.prog;
        const bool chorus = part_ == NextPart::Chorus, bright = scaleSteps(pj_.scale) == 12 || scaleHas(pj_.scale, 4);
        const Turn* t = chorus ? (bright ? kChorusBright : kChorusDark) : bright ? kBridgeBright : kBridgeDark;
        constexpr int kChoruses = sizeof(kChorusDark) / sizeof(Turn), kBridges = sizeof(kBridgeDark) / sizeof(Turn);
        static_assert(sizeof(kChorusBright) == sizeof(kChorusDark) && sizeof(kBridgeBright) == sizeof(kBridgeDark), "as many bright as dark");
        const int n = distinct(home) > 2 ? kPartBars : 2;   // a song on two chords keeps their pace
        const Turn* best = nullptr;
        int bestAt = -1000;
        for (const Turn* c = t; c < t + (chorus ? kChoruses : kBridges); ++c) {
            int at = below(5);   // count-ok: about a point and a half either way, so the next take turns elsewhere
            uint32_t has = 0;
            bool same = p.length == n, out = false;
            for (int i = 0; i < n; ++i) {
                const int d = c->of(i, n, chorus);
                out = out || dim(d);
                has |= 1u << d;
                same = same && p.slots[i].degree == d;
                if (home >> d & 1) at += chorus ? 2 : 0;
            }
            if (out || same) continue;
            if (c->of(0, n, chorus) == p.slots[0].degree) at -= 3;                    // it starts somewhere else
            if (c->of(n - 1, n, chorus) == p.slots[0].degree) at -= 3;        // and the way home is a move
            if (chorus && distinct(has & home) * 2 < distinct(home)) at -= 8;    // a chorus is this song's: half its chords at least
            if (!chorus && !(has & ~home)) at -= 8;                              // a bridge brings a new one
            if (at > bestAt) { bestAt = at; best = c; }
        }
        if (!best) return;
        ChordSlot own[kPartBars] = {};
        for (int i = 0; i < n; ++i) {
            own[i].degree = best->of(i, n, chorus);
            for (int j = 0; j < p.length; ++j) if (p.slots[j].degree == own[i].degree) own[i].flags = p.slots[j].flags;   // (borrowed at home, borrowed here)
        }
        setChords(own, n);
    }
    const ChordSlot& chordAt(int step) const {
        const Progression& p = b_.prog;
        return p.slots[step / kBar / (p.rate ? p.rate : 1) % (p.length ? p.length : 1)];
    }
    bool newChord(int step) const { return step == 0 || (step % kBar == 0 && step / kBar % (b_.prog.rate ? b_.prog.rate : 1) == 0); }

    // ---- who does what: one lane leads
    void cast() {
        Line x;
        int best = -1;
        for (int l = 0; l < cap::kLanes; ++l) {
            pad_ = pad_ || (role(l) == Role::Pad && written(l) && lanePlaysOn(pj_, a_, l) && !pj_.sounds[l].mute);
            if (role(l) == Role::Kick && !pj_.sounds[l].mute && lanePlaysOn(pj_, a_, l)) { read(l, x); kick_ = kick_ || !written(l) || x.n * kBar >= steps_; }
            if (role(l) != Role::Lead || !lanePlaysOn(pj_, a_, l) || pj_.sounds[l].mute) continue;
            read(l, x);
            const int n = x.n > 0 && written(l) ? 100 - (x.n > 16 ? x.n : 0) : 1;   // count-ok: a written line before a world's, and a tune before a run of sixteenths
            if (n > best) { second_ = lead_; best = n; lead_ = l; } else second_ = l;
        }
        if (part_ == NextPart::Bridge && second_ >= 0 && written(second_)) { const int l = lead_; lead_ = second_; second_ = l; }   // the other voice sings the bridge
    }

    void lane(int l) {
        const Role r = role(l);
        Do d = kMoves[(int)r].by[(int)part_];
        if (loop(l)) d = part_ == NextPart::Breakdown || part_ == NextPart::Bridge ? Do::Out : Do::Keep;
        else if (r == Role::Lead && l != lead_) d = part_ == NextPart::Chorus ? Do::Keep : part_ == NextPart::Breakdown ? Do::Beats : Do::Out;   // (a run under the tune thins to its beats)
        if (part_ == NextPart::Breakdown && r == Role::Chord && pad_ && a_.rest == EN_BREAK) d = Do::Out;   // (a song as thin as a breakdown already: the pad holds it)
        if (part_ == NextPart::Drop && r == Role::Pad && !kick_) d = Do::Keep;   // (no floor to clear the air for)
        if (heardFrom(a_.lanes[l]) == SRC_FOLLOW) d = part_ == NextPart::Breakdown ? Do::Out : Do::Keep;
        if (!written(l)) {
            if (part_ == NextPart::Chorus && l == lead_) b_.lanes[l].base = (int8_t)clampi(a_.lanes[l].base + 2, lim::kBase.lo, lim::kBase.hi);
            if (d != Do::Out && !(part_ == NextPart::Breakdown && (!pitched(l) || a_.rest == EN_BREAK))) return;   // (into a breakdown a world's drums go and its tune thins by itself, unless the song was that thin already)
            silence(l);
            return;
        }
        if (d == Do::Keep) { if (pitched(l)) fitKept(l); return; }
        silence(l);
        if (d == Do::Out) return;
        Line x;
        read(l, x);
        if (!x.n) return;
        write(l, d, x);
        if (part_ == NextPart::Breakdown && pitched(l) && sustains(l)) soften(l, x);
    }

    void silence(int l) {
        LaneHead& h = b_.lanes[l];
        setSource(h, SRC_STEPS);
        h.lenAway = 0;
        h.euK = h.euR = 0;
        setStepRate(h, PR_NORMAL);   // (its hits are read as they were heard, on the Ground's own steps)
        setRide(h, 0);   // (and so is the order it rode)
        clearLaneLocks(b_, l);
        for (int i = 0; i < cap::kMaxSteps; ++i) freshStep(stepAt(b_, l, i), h.gate);
    }

    // A length or a place in the steps of a lane at SPEED `rate`, in the Ground's, and back.
    static int toGround(int rate, int own) { return rate == PR_HALF ? 2 * own : rate == PR_DOUBLE ? own / 2 : own; }
    static int toOwn(int rate, int at) { return rate == PR_HALF ? at / 2 : rate == PR_DOUBLE ? 2 * at : at; }

    // Lane l's hits over the part's steps, in order and as heard: its loop unrolled at its SPEED, its rhythm or its phrase written out, and what only some
    // passes play settled.
    void read(int l, Line& x) const {
        x.n = 0;
        const LaneHead& h = a_.lanes[l];
        PrintPlan pp;
        const Phrase* ph = heardFrom(h) == SRC_PHRASE ? phraseAt(pj_, h.phrase) : nullptr;
        if (heardFrom(h) == SRC_PHRASE && !ph) return;
        if (heardFrom(h) == SRC_FOLLOW) return;   // (a lane a world plays too: the hits written on it)
        if (ph) planPhrasePrint(*ph, h, pp);
        const int len = ph ? pp.len : h.len, rate = ownRate(h);   // (a phrase's RATE is in its plan)
        const auto plays = [&](int own) { return ph ? stepOn(pp.steps[own % len]) : stepPlays(a_, l, own % len, false); };
        for (int p = 0; len && p < steps_; ++p) {
            int own = toOwn(rate, p);   // the lane's step on this one
            const bool two = rate == PR_DOUBLE && plays(own + 1), late = two && !plays(own);
            if (late) ++own;
            const int i = own % len, pass = own / len;
            if ((rate == PR_HALF && p % 2) || !plays(own)) continue;
            Hit& t = x.hit[x.n];
            t.at = (uint8_t)p;
            t.from = ph ? kNoStep : (uint8_t)i;
            t.s = ph ? pp.steps[i] : stepAt(a_, l, i);
            t.notch = noteOf(ph ? phraseNotch(t.s) : stepNotch(pj_, a_, l, t.s));
            setStepOn(t.s, true);
            if (rate != PR_NORMAL) {
                t.s.gate = gateOf(toGround(rate, gateLen(t.s.gate)));
                t.s.micro = (int8_t)clampi(toGround(rate, t.s.micro) + (late ? cap::kTicksPerStep / 2 : 0), lim::kMicro.lo, lim::kMicro.hi);
                if (two && !late && ratchet(t.s) == 1) t.s.energy = packEnergy(energyLo(t.s), energyHi(t.s), 2);   // (two in one step: a roll, as a phrase at DOUBLE prints)
            }
            if (t.s.cond >= kCondAofB && toOwn(rate, steps_) > len) {   // A of B
                const int of = ((t.s.cond >> 3) & 7) + 1, which = t.s.cond & 7;
                if (pass % of != which) continue;
                t.s.cond = COND_ALWAYS;
            }
            chordHit_[l] = ph && ph->kind == (uint8_t)Role::Chord;
            ++x.n;
        }
    }

    static uint8_t loud(int vel) { return (uint8_t)clampi(vel, 1, 127); }
    static int8_t noteOf(int n) { return (int8_t)clampi(n, lim::kNote.lo, lim::kNote.hi); }
    // One hit in the part, with the locks of the step it came from.
    void put(int l, int at, const Hit& t, int note, int vel, int gate, int lo = EN_BREAK) {
        if (at < 0 || at >= steps_) return;
        StepCore& s = stepAt(b_, l, at);
        const bool there = stepOn(s);
        if (there) return;
        s = t.s;
        setStepNotch(pj_, b_, l, at, noteOf(note));   // (over the part's own chord there: chords() has set them)
        s.vel = loud(vel);
        s.gate = gateOf(gate);
        s.prob = 100;
        s.cond = COND_ALWAYS;
        s.energy = packEnergy(lo, EN_PEAK, 1);
        if (t.at % kBar != at % kBar) s.micro = 0;
        if (t.from != kNoStep) {
            int first;
            const int n = findLocks(a_, stepPos(l, t.from), &first);
            for (int k = 0; k < n; ++k) setLock(b_, stepPos(l, at), a_.locks[first + k].key, a_.locks[first + k].value);
        } else if (chordHit_[l]) setLock(b_, stepPos(l, at), lockKeyOfStep(LS_CHORD), 1);   // count-ok: MAJ, the chord that sounds (Sequencer phraseHits)
    }
    void same(int l, const Hit& t) {   // the hit as it was
        put(l, t.at, t, t.notch, t.s.vel, gateLen(t.s.gate));
        StepCore& s = stepAt(b_, l, t.at);
        s.energy = t.s.energy;
        s.prob = t.s.prob;
        s.cond = t.s.cond;
        s.micro = t.s.micro;
    }

    // ---- notes
    // A KEY lane's note nearest `note` in the chord that sounds at `at`.
    int fit(int l, int note, int at) const {
        if (follow(l) != Follow::Key || scaleSteps(pj_.scale) != 7) return note;
        const ChordSlot& c = chordAt(at);
        for (int off = 0; off < 4; ++off)   // count-ok: a chord tone is never further
            for (const int d : {note - off, note + off}) {
                const int t = mod(b_.lanes[l].base + d - c.degree, 7);
                if (t == 0 || t == 4 || (t == 2 && !(c.flags & kSlotBorrow))) return d;   // (a borrowed chord's third is not the scale's)
            }
        return note;
    }
    bool leans(int at, int gate) const { return at % kBeat == 0 || gate >= kBeat * kGatePerStep; }   // heard against the chord
    void fitKept(int l) {   // a lane kept as it was, over other chords
        const LaneHead& h = a_.lanes[l];
        if (heardFrom(h) == SRC_PHRASE || follow(l) != Follow::Key || (part_ != NextPart::Chorus && part_ != NextPart::Bridge)) return;
        const int rate = ownRate(h), heard = toGround(rate, h.len);   // its length in the Ground's steps
        if (heard % kBar || heard < steps_) return;   // (a loop of its own length meets every chord in turn: it is as it was)
        for (int i = 0; i < h.len; ++i) {
            StepCore& s = stepAt(b_, l, i);
            const int at = toGround(rate, i), gate = toGround(rate, gateLen(s.gate));
            const bool onLine = rate != PR_DOUBLE || i % 2 == 0;   // (half a step on is never on a beat)
            if (!stepPlays(b_, l, i, false) || !leans(onLine ? at : 1, gate)) continue;
            const int was = stepNotch(pj_, b_, l, s), to = noteOf(fit(l, was, at));
            if (to != was) setStepNotch(pj_, b_, l, i, to);   // (one that fits stays as it was written)
        }
    }

    // ---- what a lane does
    static int gap(const Line& x, int i, int end) { return (i + 1 < x.n ? x.hit[i + 1].at : end) - x.hit[i].at; }
    const Hit& loudest(const Line& x) const {
        const Hit* b = &x.hit[0];
        for (int i = 1; i < x.n; ++i) if (x.hit[i].s.vel > b->s.vel) b = &x.hit[i];
        return *b;
    }
    const Hit& before(const Line& x, int at) const {   // the hit sounding at `at`, or the first
        const Hit* b = &x.hit[0];
        for (int i = 0; i < x.n && x.hit[i].at <= at; ++i) b = &x.hit[i];
        return *b;
    }

    void write(int l, Do d, const Line& x) {
        LaneHead& h = b_.lanes[l];
        h.len = (uint8_t)steps_;
        switch (d) {
            case Do::More: more(l, x); break;
            case Do::Held: held(l, x); break;
            case Do::Four: four(l, x); break;
            case Do::Half: half(l, x); break;
            case Do::Beats: beats(l, x); break;
            case Do::Long: longer(l, x); break;
            case Do::Roll: for (int i = 0; i < x.n; ++i) same(l, x.hit[i]);
                roll(l, x); break;
            case Do::Tail: roll(l, x); break;
            case Do::Drive: drive(l, x); break;
            case Do::Stab: for (int b = 0; b < steps_; b += kBar) for (int i = 0; i < x.n && x.hit[i].at < kBar; ++i) {
                    const Hit& t = x.hit[i];
                    put(l, b + t.at, t, t.notch, t.s.vel + 8, gateLen(t.s.gate) < kGatePerStep ? gateLen(t.s.gate) : kGatePerStep);
                }
                break;
            default: tune(l, d, x); break;
        }
    }
    void more(int l, const Line& x) {
        for (int i = 0; i < x.n; ++i) same(l, x.hit[i]);
        const bool pitch = pitched(l);
        for (int b = 0; b < steps_; b += kBar) {
            int in = 0;
            for (int i = 0; i < x.n; ++i) in += x.hit[i].at / kBar == b / kBar;
            for (int k = in < 4 ? 2 : in < 10 ? 1 : 0; k > 0; --k) {   // count-ok: a sparse bar takes two, a full one none
                int at = -1, wide = 3;   // count-ok: a gap under this has no room
                for (int p = b, last = b; p <= b + kBar; ++p) {
                    if (p < b + kBar && !stepOn(stepAt(b_, l, p))) continue;
                    if (p - last > wide) { wide = p - last; at = last + (wide / 2 + 1) / 2 * 2; }
                    last = p;
                }
                if (at < 0) break;
                const Hit& t = before(x, at);
                put(l, at, t, t.notch, t.s.vel * (pitch ? 9 : 7) / 10, gateLen(t.s.gate) < 2 * kGatePerStep ? gateLen(t.s.gate) : 2 * kGatePerStep);
            }
        }
    }
    // Does a held note of lane l go on sounding, or die away like a pluck?
    bool sustains(int l) const {
        int n = 0;
        const core::ParamDef* d = engines::paramsOf(pj_.sounds[l].engine, &n);
        for (int i = 0; i < n; ++i) if (!strcmp(d[i].name, "SUSTAIN")) return pj_.sounds[l].params[i] > 0;
        return false;
    }
    // A line whose notes are held for longer than they were written is louder than it was, and the drop then has nothing to rise from: softer, a bass most.
    void soften(int l, const Line& x) {
        int was = 0, now = 0, n = 0;
        for (int i = 0; i < x.n; ++i) was += gateLen(x.hit[i].s.gate);
        for (int i = 0; i < steps_; ++i) if (const StepCore& s = stepAt(b_, l, i); stepOn(s)) { now += gateLen(s.gate); ++n; }
        if (now * x.n <= was * n) return;
        for (int i = 0; i < steps_; ++i) if (StepCore& s = stepAt(b_, l, i); stepOn(s)) s.vel = loud(role(l) == Role::Bass ? s.vel / 2 : s.vel * 3 / 4);
    }
    void held(int l, const Line& x) {
        const bool low = role(l) == Role::Bass;
        // a bass speaks each bar, a busy one twice (it may be a pluck, and the song has a pulse to keep); a chord rings until the next one
        const int every = low ? (x.n * kBar > 2 * steps_ ? kHalf : kBar) : 0;   // count-ok: over two a bar is busy
        for (int p = 0; p < steps_; p += every ? every : kBar) {
            if (!every && !newChord(p)) continue;
            int end = p + (every ? every : kBar);
            while (!every && end < steps_ && !newChord(end)) end += kBar;
            const Hit& t = before(x, p);
            const bool step = low && part_ == NextPart::Bridge && end % kBar == 0;   // a bridge still walks: a short one into the next bar
            const int second = end - 2;                                          // count-ok: an eighth before the line
            put(l, p, t, low && follow(l) != Follow::Key ? 0 : fit(l, t.notch, p), t.s.vel, ((step ? second : end) - p) * kGatePerStep);
            if (step) put(l, second, t, stepNotch(pj_, b_, l, stepAt(b_, l, p)), t.s.vel * 8 / 10, (end - second) * kGatePerStep * 3 / 4);
        }
    }
    void longer(int l, const Line& x) {
        int last = -kBeat;
        for (int i = 0; i < x.n; ++i) {
            const Hit& t = x.hit[i];
            if (t.at - last < 3) continue;   // count-ok: closer than a dotted eighth is a rhythm, not a chord
            int j = i + 1;
            while (j < x.n && x.hit[j].at - t.at < 3) ++j;   // count-ok: as above
            const int len = (j < x.n ? x.hit[j].at : steps_) - t.at;
            put(l, t.at, t, fit(l, t.notch, t.at), t.s.vel, len * kGatePerStep);
            last = t.at;
        }
    }
    void beats(int l, const Line& x) {
        int n[kBeat] = {}, most = 0;
        for (int i = 0; i < x.n; ++i) ++n[x.hit[i].at % kBeat];
        for (int k = 1; k < kBeat; ++k) if (n[k] > n[most]) most = k;
        for (int i = 0; i < x.n; ++i) if (x.hit[i].at % kBeat == most) {
            same(l, x.hit[i]);
            StepCore& s = stepAt(b_, l, x.hit[i].at);
            s.energy = packEnergy(EN_BREAK, EN_PEAK, 1);
            if (part_ == NextPart::Breakdown) s.vel = loud(s.vel * 8 / 10);
        }
    }
    void four(int l, const Line& x) {
        int beats = 0;
        for (int i = 0; i < x.n; ++i) beats += x.hit[i].at % kBeat == 0;
        if (beats * kBeat * 2 < steps_) { more(l, x); return; }   // (not a song on four: its own pattern, fuller)
        const Hit& t = loudest(x);
        for (int p = 0; p < steps_; p += kBeat) put(l, p, t, t.notch, t.s.vel, gateLen(t.s.gate));
        for (int i = 0; i < x.n; ++i) if (x.hit[i].at % kBeat) same(l, x.hit[i]);
        put(l, steps_ - 2, t, t.notch, t.s.vel * 8 / 10, gateLen(t.s.gate));
    }
    void half(int l, const Line& x) {
        const Hit& t = loudest(x);
        const bool kick = role(l) == Role::Kick;
        for (int p = 0; p < steps_; p += kBar) {
            put(l, kick ? p : p + kHalf, t, t.notch, t.s.vel, gateLen(t.s.gate));
            if (kick && p / kBar % 2) put(l, p + kHalf + 2, t, t.notch, t.s.vel * 8 / 10, gateLen(t.s.gate));
        }
    }
    void roll(int l, const Line& x) {   // two hits a beat, then four, rising
        const Hit& t = loudest(x);
        for (int p = steps_ - kBar; p < steps_; p += p < steps_ - kHalf ? 2 : 1)
            put(l, p, t, t.notch, 60 + (p - (steps_ - kBar)) * 4, gateLen(t.s.gate) < kGatePerStep ? gateLen(t.s.gate) : kGatePerStep, EN_PEAK);
    }
    void drive(int l, const Line& x) {
        static constexpr uint16_t kRuns[] = {0x5D5D, 0xEEEE, 0x5B6D, 0xD5D5};   // a bit per step of the bar, the first lowest
        bool onFour = false;
        for (int k = 0; k < cap::kLanes; ++k) if (role(k) == Role::Kick && written(k)) {
            Line y;
            read(k, y);
            int beats = 0;
            for (int i = 0; i < y.n; ++i) beats += y.hit[i].at % kBeat == 0;
            onFour = beats * kBeat * 2 >= steps_;
        }
        static constexpr uint16_t kSlow[] = {0x0441, 0x4049}, kSteady[] = {0x4949, 0x5549};
        const int way = below(2), bars = steps_ / kBar;   // count-ok: two of each
        const uint16_t run = x.n <= bars ? kSlow[way] : x.n <= 3 * bars ? kSteady[way] : kRuns[onFour ? 1 + 2 * way : 2 * way];   // (as much faster as the song can bear)
        for (int p = 0, k = 0; p < steps_; ++p) {
            if (!(run >> p % kBar & 1)) continue;
            const Hit& t = before(x, p % (2 * kBar));
            const bool own = t.at == p % (2 * kBar);   // on a hit it had: the note it had there
            const int note = own || follow(l) == Follow::Key ? fit(l, t.notch, p) : x.hit[0].notch;
            put(l, p, t, note, own || p % kBeat == 0 ? t.s.vel : t.s.vel * 8 / 10, kGatePerStep * 3 / 4);
            ++k;
        }
    }

    static constexpr int kOpening = 5;   // the most notes an opening has
    // The tune: its opening is the hits of its fullest bar, up to the first long breath and that many notes, and every part says that in its own way.
    void tune(int l, Do d, const Line& x) {
        int bar = 0, most = 0;
        const int first = below(steps_ / kBar);
        for (int k = 0; k < steps_ / kBar; ++k) {
            const int b = (k + first) % (steps_ / kBar);
            int n = 0;
            for (int i = 0; i < x.n; ++i) n += x.hit[i].at / kBar == b;
            n = n > kOpening ? kOpening : n;
            if (n > most) { most = n; bar = b; }
        }
        Hit m[kOpening];
        int gates[kOpening], n = 0, top = -128;
        for (int i = 0; i < x.n && n < kOpening; ++i) {
            const Hit& t = x.hit[i];
            if (t.at / kBar != bar) continue;
            if (n >= 3 && t.at - m[n - 1].at >= 6) break;   // count-ok: three notes and a breath are an opening
            m[n] = t;
            gates[n] = gateLen(t.s.gate);
            top = t.notch > top ? t.notch : top;
            ++n;
        }
        if (!n) return;
        const int from = m[0].at < kBar * (bar + 1) - 8 ? kBar * bar : m[0].at;   // (where in the bar it begins is part of it)
        const int tempo = bpmOf(pj_, a_);
        const int room = clampi((tempo * 3 / 2 + 14) / 15, 6, kBar);   // count-ok: a second and a half of rest, in steps: where a voice comes in
        const auto say = [&](int at, int end, int up, int stretch, int notes, int vel, bool flip, bool rings) {
            for (int i = 0; i < notes && i < n; ++i) {
                const int p = at + (m[i].at - from) * stretch;
                if (p >= end) break;
                const int nextAt = i + 1 < notes && i + 1 < n ? at + (m[i + 1].at - from) * stretch : end;
                int g = gates[i] * stretch;
                if (rings && (nextAt - p) * kGatePerStep > g) g = (nextAt - p) * kGatePerStep;
                if ((end - p) * kGatePerStep < g) g = (end - p) * kGatePerStep;
                int note = (flip ? 2 * m[0].notch - m[i].notch : m[i].notch) + up;
                if (leans(p, g)) note = fit(l, note, p);
                put(l, p, m[i], note, vel < 0 ? m[i].s.vel : vel, g);
            }
        };
        const int two = 2 * kBar < steps_ ? 2 * kBar : steps_;
        // higher, unless it is there already
        int up = 0;
        if (d == Do::Hook) {
            const int steps = follow(l) == Follow::Key && scaleSteps(pj_.scale) == 7 ? 7 : follow(l) == Follow::Chord ? 3 : 12;
            const LaneHead& h = a_.lanes[l];
            const int high = laneTonic(h.root, pj_.key) + (h.base + top) * 12 / steps - tunedBy(pj_.sounds[l].engine, pj_.sounds[l].params, engines::paramsOf);
            const int most12 = 88 - high;   // count-ok: E6, above which a lead is a whistle
            const int want = follow(l) == Follow::Key ? 2 + below(3) : follow(l) == Follow::Chord ? 1 + below(2) : 0;   // count-ok: degrees or tones
            up = most12 >= want * 12 / steps ? want : 0;
        }
        switch (d) {
            case Do::Hook:
                say(0, kBar, up, 1, n, 112, false, false);
                say(kBar, two - room, up, 1, 3, 104, false, true);
                if (steps_ <= two) break;
                say(two, two + kBar, up + (follow(l) == Follow::Key ? 1 : 0), 1, n, 112, false, false);
                if (steps_ > two + kBar) put(l, two + kBar, m[n - 1], fit(l, m[0].notch + up, two + kBar), 116, (kBar - room > 4 ? kBar - room : 4) * kGatePerStep);
                break;
            case Do::Echo:
                if (!pad_) {   // nothing rings under it: it speaks each bar, and answers itself
                    for (int b = 0; b < steps_; b += kBar) say(b, b + kBar, 0, 1, b % two ? 2 : 3, b % two ? 96 : 104, false, true);
                    break;
                }
                say(0, two - room, 0, 1, 3, 104, false, true);
                if (steps_ > two) say(two, two + kBar, 0, 1, 2, 96, false, true);
                break;
            case Do::Riff:
                say(0, kHalf, 0, 1, 3, 112, false, false);
                if (steps_ > two) say(two, two + kHalf, 0, 1, 3, 112, false, false);
                break;
            default:   // Answer
                say(0, two - room, follow(l) == Follow::Key ? -2 : 0, 2, n, 96, true, true);
                if (steps_ > two) say(two, steps_ - room, follow(l) == Follow::Key ? 1 : 0, 2, n, 104, true, true);
                break;
        }
    }

    // A breakdown with almost nothing left (no pad, plucks that die away) keeps the time: one ride, hat or shaker on its own place of the beat, and in a
    // song of drums alone the kick at half its pace.
    void keepTime() {
        int hits = 0;
        bool tune = false;
        for (int l = 0; l < cap::kLanes; ++l) {
            if (pj_.sounds[l].mute || !lanePlaysOn(pj_, b_, l)) continue;
            tune = tune || pitched(l);
            if (heardFrom(b_.lanes[l]) == SRC_STEPS) for (int i = 0; i < b_.lanes[l].len; ++i) hits += stepOn(stepAt(b_, l, i)) && energyLo(stepAt(b_, l, i)) == EN_BREAK;
        }
        if (tune && (pad_ || hits * kBar > 6 * steps_)) return;   // count-ok: over six a bar, something always sounds
        for (const Role r : {Role::Ride, Role::Hat, Role::Perc}) if (alone(r, Do::Beats)) break;
        if (!tune) alone(Role::Kick, Do::Half);
    }
    // The first lane of role `r` with hits written on it does `d`. False: there is none.
    bool alone(Role r, Do d) {
        Line x;
        for (int l = 0; l < cap::kLanes; ++l) {
            if (role(l) != r || pj_.sounds[l].mute || loop(l) || pj_.sounds[l].engine == core::kNoUnit) continue;
            read(l, x);
            if (!x.n) continue;
            silence(l);
            write(l, d, x);
            return true;
        }
        return false;
    }
    // A part that left out everything keeps the lane that says most about the song: its first pitched one, else its first.
    void hold() {
        if (!groundEmpty(pj_, b_)) return;
        int keep = -1;
        for (int l = 0; l < cap::kLanes; ++l) if (lanePlaysOn(pj_, a_, l) && (keep < 0 || (pitched(l) && !pitched(keep)))) keep = l;
        if (keep < 0) return;
        silence(keep);
        b_.lanes[keep] = a_.lanes[keep];
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(b_, keep, i) = stepAt(a_, keep, i);
    }

    Project& pj_;
    const Ground& a_;
    Ground& b_;
    const NextPart part_;
    uint32_t s_;
    int bars_ = 0, steps_ = 0;
    int lead_ = -1, second_ = -1;
    bool pad_ = false, kick_ = false;   // a pad plays, and a kick at least once a bar
    mutable bool chordHit_[cap::kLanes] = {};   // the lane's phrase is a chord phrase
};

}  // namespace

bool makePart(Project& pj, int from, int to, NextPart part, uint32_t take) {
    if (from == to || groundEmpty(pj, pj.grounds[from])) return false;
    Maker(pj, from, to, part, take).make();
    return true;
}

}  // namespace app
