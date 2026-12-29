#include "app/Harmony.h"
#include "app/PlayKeys.h"

#include <string.h>

#include "core/Random.h"

// The progression moves every RATE bars (ADVANCE BAR), or on the first bar line after a hit on its world channel
// (ADVANCE WORLD). The next chord is dealt a step before its line, for a step read early and the HARMONY page.
namespace app {

using core::ProbeKind;

void Harmony::start(core::Tick at, uint32_t seed) {
    seed_ = seed;
    advanceAt_ = kNoAdvance;
    advanceSpent_ = 0;
    turn_ = TurnOff;
    five_ = false;
    deal(chord_, playing(), at, nullptr, (uint32_t)tp_.pstep);
    queued_ = chord_;
    lineAfter(chord_);
    memset(voiceN_, 0, sizeof(voiceN_));
    memset(voiceSerial_, 0, sizeof(voiceSerial_));
    publish();
}

void Harmony::barStep(core::Tick tick, int ps) {
    const int gi = playing();
    const bool bar = ps % cap::kStepsPerBar == 0;
    // dealt now if no step dealt it: a Ground landing
    if ((bar || tick == lineAt_) && tick != chord_.at) {
        dealLine(tick, gi);
        chord_ = queued_;
        if (five_ && !bar) five(chord_);
        else five_ = false;
        lineAfter(chord_);
        publish();
    }
    if (turn_ != TurnOff || five_ || tp_.fillLanded == FH_FILL) turnStep(ps);
    if (tick + (core::Tick)cap::kTicksPerStep == lineAt_ && (ps + 1) % cap::kStepsPerBar != 0) dealQueued(lineAt_, gi);
    if ((ps + 1) % cap::kStepsPerBar == 0) {
        const int next =
            ps + 1 >= pj_.grounds[gi].bars * cap::kStepsPerBar && tp_.nextPat >= 0 && tp_.nextPat < kGrounds
            ? tp_.nextPat
            : gi;
        dealQueued(tick + (core::Tick)cap::kTicksPerStep, next);
        // dealt early by a world hit, before the V
        if (five_ && queued_.ground == chord_.ground && !(queued_.flags & kChordTurn)) {
            resolve();
            publish();
        }
    }
}

// TURNAROUND: the last bar of a held FILL plays the V from the next beat, and the bar line it drops on the I. Let go
// before the line, the chord comes back on the next beat.
void Harmony::turnStep(int ps) {
    const bool hold = tp_.fillLanded == FH_FILL, line = ps % cap::kStepsPerBar == 0;
    if (line && turn_ != TurnOff) turn_ = hold ? TurnHeld : TurnOff;
    else if (turn_ == TurnOff || turn_ == TurnRise) turn_ = hold ? TurnRise : TurnOff;
    else turn_ = hold ? TurnHeld : TurnFinish;
    if (ps % cap::kStepsPerBeat != 0) return;
    const bool want = pj_.grounds[playing()].prog.turnaround && (turn_ == TurnRise || turn_ == TurnFinish);
    if (want == five_) return;
    HeardChord& c = chord_;
    if (want) five(c);
    else {
        c.degree = underDegree_;
        c.flags = underFlags_;
    }
    five_ = want;
    c.stays = false;
    c.pscale = 0xff;   // its tones: chordAt, on the next note that needs them
    c.serial = nextSerial();
    if (queued_.at <= c.at) queued_ = c;
    publish();
}

void Harmony::five(HeardChord& c) {
    underDegree_ = c.degree;
    underFlags_ = c.flags;
    const int sc = pj_.scale;   // a key with no leading note borrows its parallel's V
    c.degree = lim::kChordDegree.lo + 4;
    c.flags = (uint8_t)(kChordTurn | (!scaleHas(sc, 11) && scaleHas(parallelScale(sc), 11) ? kChordBorrow : 0));
}

void Harmony::lineAfter(const HeardChord& c) {
    const Progression& p = pj_.grounds[c.ground < kGrounds ? c.ground : 0].prog;
    const int toBar = cap::kStepsPerBar - (int)(c.pos % cap::kStepsPerBar),
              left = p.advance == ADV_WORLD ? toBar : chordSpot(p, c.pos).left;
    lineAt_ = left < toBar ? c.at + (core::Tick)(left * cap::kTicksPerStep) : kNoAdvance;
}

// `from`: the chord before (a held bass)
void Harmony::own(HeardChord& c, const Progression& p, int slot, const HeardChord* from) {
    const ChordOwn& o = p.own[slot];
    c.kind = o.stack <= kChordKinds ? o.stack : 0;
    c.inv = (uint8_t)ownInv(o);
    c.spread = (uint8_t)ownSpread(o);
    c.oct = (int8_t)ownOctave(o);
    c.bassOf = o.bass;
    c.held = (int8_t)(o.bass == kBassHold && from ? mod(from->bass, 12) : -1);
}

void Harmony::resolve() {
    queued_.degree = lim::kChordDegree.lo;
    queued_.flags = kChordTurn;
    queued_.stays = false;
    queued_.pscale = 0xff;
    queued_.serial = nextSerial();
}

// Deals into `c` the chord for the line at `at` on Ground `gi`. `from`: the chord before it on the same Ground, or
// null: start `startPos` steps in.
void Harmony::deal(HeardChord& c, int gi, core::Tick at, const HeardChord* from, uint32_t startPos) {
    const Progression& p = pj_.grounds[gi].prog;
    const int len = progLength(p);
    const uint32_t pos = from ? from->pos + (uint32_t)((at - from->at) / (core::Tick)cap::kTicksPerStep) : startPos;
    const int bar = (int)(pos / cap::kStepsPerBar);
    int slot;
    core::Tick start;
    if (p.advance == ADV_WORLD) {
        const bool go = from && advanceAt_ != kNoAdvance && advanceAt_ + (core::Tick)cap::kTicksPerStep <= at;
        // every hit before this bar line is spent
        if (go) {
            advanceAt_ = kNoAdvance;
            advanceSpent_ = at;
        }
        slot = from ? (from->slot + (go ? 1 : 0)) % len : 0;
        start = from && !go ? from->wanderAt : at;
    } else {
        const ChordSpot spot = chordSpot(p, pos);
        slot = spot.slot;
        start = at - (core::Tick)(spot.into * cap::kTicksPerStep);
    }
    const ChordSlot& s = p.slots[slot];
    c.flags = (s.flags & kSlotBorrow) ? kChordBorrow : 0;
    c.degree = s.degree;
    if (p.wander && (int)core::below(core::rnd(seed_, (uint8_t)kLanes, start, core::purpose::Wander), 100) < p.wander) {
        c.degree = (uint8_t)wanderDegree(c.degree);
        c.flags |= kChordWandered;
    }
    c.stays = from && from->stays && from->wanderAt == start;   // tapped in this slot, still going
    if (c.stays) {
        c.degree = from->degree;
        c.flags = from->flags;
    }
    c.at = at;
    c.wanderAt = start;
    c.bar = (uint16_t)bar;
    c.pos = pos;
    c.ground = (uint8_t)gi;
    c.slot = (uint8_t)slot;
    if (p.own[slot].bass == kBassHold && from == &chord_ && chord_.pscale != pj_.scale) dealTones(chord_);
    own(c, p, slot, from);
    c.pscale = 0xff;
    c.serial = nextSerial();
}

void Harmony::dealTones(HeardChord& c) {
    c.pscale = pj_.scale;
    c.scale = (uint8_t)((c.flags & kChordBorrow) ? parallelScale(pj_.scale) : pj_.scale);
    c.root = chordRoot(0, c.scale, c.degree);
    if (c.kind) c.n = (uint8_t)kindChord(c.scale, c.degree, c.kind - 1, c.iv);
    else {
        diatonicChord(c.scale, c.degree, kMaxChordNotes, c.iv);
        c.n = 0;
    }
    c.tri = (uint8_t)(c.kind && c.n < kTriad ? c.n : kTriad);
    const int notes = c.n ? c.n : stackNotes(pj_.grounds[c.ground < kGrounds ? c.ground : 0].prog.stack);
    c.all = (uint8_t)notes;
    c.bass = c.bassOf == kBassHold ? (c.held >= 0 ? bassBy(c.root, c.held) : c.root)
        : c.bassOf                 ? bassBy(c.root, c.root + c.iv[c.bassOf < notes ? c.bassOf : notes - 1])
                                   : c.root;
    c.tag = lens::tagOf(c.degree, (c.flags & kChordBorrow) != 0, lens::shapeOf(c.kind ? c.kind - 1 : -1));
    c.serial = nextSerial();   // a lane's led voicing must be led again
}

// Out of line: only a lane away from home or on FOLLOWS CHORD costs the step block a call.
__attribute__((noinline)) int Harmony::moved(int li, const LaneHead& lh, Follow lens, int note, uint8_t marks,
                                             core::Tick at) {
    const lens::Lane l{lens, laneHome(lh), lh.base, pj_.scale, pj_.sounds[li].role == (uint8_t)Role::Bass};
    if (lens != Follow::Chord) return lens::plays(note, marks, l, nullptr);
    const lens::Chord c = chordAt(at).lens();
    return lens::plays(note, marks, l, &c);
}

__attribute__((noinline)) int Harmony::toChord(int pitch, core::Tick at) {
    const lens::Chord c = chordAt(at).lens();
    return pj_.key + lens::toChord(pitch - pj_.key, c);
}

// Only where a scale has the seven degrees the chords are counted by. TURNAROUND's V leads home, so it stays there.
DBOY_COLD int Harmony::carried(int pitch, core::Tick at, int way) const {
    const int n = carryAt(at);
    if (!n || scaleSteps(pj_.scale) != lens::kDegrees) return pitch;
    return pj_.key + lens::inKey(pitch - pj_.key, pj_.scale, pj_.scale, n * way);
}

DBOY_COLD uint8_t Harmony::degreeIn(int degree, core::Tick at, int way) const {
    const int n = scaleSteps(pj_.scale) == lens::kDegrees ? carryAt(at) * way : 0;
    return (uint8_t)((degree + n + lens::kDegrees) % lens::kDegrees);
}

DBOY_COLD void Harmony::carryNotes(int li, Follow lens, bool fits, core::Tick at, int* notes, int n) {
    if (!movesAlong(lens, pj_.sounds[li].role)) return;
    for (int k = 0; k < n; ++k) {
        if (fits && lens == Follow::InKey) notes[k] = pj_.key + lens::pulled(notes[k] - pj_.key, pj_.scale);
        if (fits && lens == Follow::ToChord) notes[k] = toChord(notes[k], at);
        notes[k] = carried(notes[k], at);
    }
}

// A tapped chord replaces the one dealt for this line or, landing at once, the one sounding, until the next change
// (without kChordStays, the next bar line). kChordWrite (REC) also writes it into the slot.
void Harmony::tap(core::Tick t, const core::Landing& l) {
    // a song queues no Ground: at its slot's end the chord dealt is the old Ground's
    if (tp_.pstep % cap::kStepsPerBar == 0 && t != chord_.at) dealLine(t, playing());
    HeardChord& c = queued_.at == t && queued_.at > chord_.at ? queued_ : chord_;
    uint8_t degree = (uint8_t)(l.a & 7) < lim::kChordDegree.hi + 1 ? (uint8_t)(l.a & 7) : 0;
    if (carries_) degree = degreeIn(degree, t, -1);   // the chord named is the one heard, in a moved part too
    const bool borrow = (l.a & core::kChordTapBorrow) != 0;
    c.degree = degree;
    c.flags = borrow ? kChordBorrow : 0;
    c.stays = l.v & core::kChordStays;
    c.pscale = 0xff;
    c.serial = nextSerial();
    // in a bar's last step the next bar is dealt already
    if (c.stays && &c == &chord_ && queued_.at > c.at && queued_.ground == c.ground && queued_.wanderAt == c.wanderAt) {
        queued_.degree = degree;
        queued_.flags = c.flags;
        queued_.stays = true;
        queued_.pscale = 0xff;
        queued_.serial = nextSerial();
    }
    // it may be untied since it was dealt
    if ((l.v & core::kChordWrite) && c.slot < progLength(pj_.grounds[c.ground < kGrounds ? c.ground : 0].prog)) {
        ChordSlot& s = pj_.grounds[c.ground < kGrounds ? c.ground : 0].prog.slots[c.slot];
        s.degree = degree;
        s.flags = (uint8_t)(borrow ? s.flags | kSlotBorrow : s.flags & ~kSlotBorrow);
        tp_.landed = tp_.landed + 1;
    }
    publish();
    probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
}

DBOY_COLD int PlayKeys::tonic(const LaneHead& h, uint8_t role, int key, int scale) {
    const Follow f = Harmony::followOf(h, role);
    return laneTonic(h.root, key) +
        (f == Follow::Free ? 0 : 12 * floorDiv(h.base, f == Follow::Chord ? kTriad : scaleSteps(scale)));
}

// Stopped: sounding() is this chord until PLAY.
DBOY_COLD void Harmony::hear(int a, int slot) {
    chord_.degree = (uint8_t)((a & 7) < lim::kChordDegree.hi + 1 ? a & 7 : 0);
    chord_.flags = a & core::kChordTapBorrow ? kChordBorrow : 0;
    chord_.ground = (uint8_t)playing();
    const Progression& p = pj_.grounds[chord_.ground].prog;
    HeardChord before = chord_;
    if (slot < cap::kChordSlots && p.own[slot].bass == kBassHold && progLength(p) > 1) {
        const int b = (slot + progLength(p) - 1) % progLength(p);
        before.degree = p.slots[b].degree;
        before.flags = p.slots[b].flags & kSlotBorrow ? kChordBorrow : 0;
        own(before, p, b, nullptr);
        dealTones(before);
    }
    if (slot < cap::kChordSlots) own(chord_, p, slot, &before);
    else chord_.kind = chord_.inv = chord_.spread = chord_.bassOf = 0, chord_.oct = 0;
    chord_.pscale = 0xff;
    chord_.serial = nextSerial();
    publish();
}

bool Harmony::dealLine(core::Tick at, int gi) {
    if (queued_.at == at && queued_.ground == gi) return false;   // a world hit run ahead dealt it already
    deal(queued_, gi, at, chord_.ground == gi ? &chord_ : nullptr, 0);
    return true;
}

void Harmony::dealQueued(core::Tick at, int gi) {
    if (!dealLine(at, gi)) return;
    if (five_ && chord_.ground == gi) resolve();
    publish();
}

void Harmony::begins(core::Tick at) {
    deal(queued_, playing(), at, nullptr, 0);
    publish();
}

void Harmony::publish() {
    tp_.chordSlot = chord_.slot;
    tp_.chordDegree = carries_ ? degreeIn(chord_.degree, chord_.at, 1) : chord_.degree;
    tp_.chordWritten = chord_.degree;
    tp_.chordFlags = chord_.flags;
    tp_.chordBar = chord_.bar;
}

// KEY: the degree, or for a chord step the scale's own chord on it. CHORD: a chord tone; a chord step, or any step with
// the arp on, plays the whole chord, led from the lane's last voicing, then SPREAD.
int Harmony::stepNotes(int li, const LaneHead& lh, Follow f, int stepNote, int chord, int inv, int spread,
                       const HeardChord& c, int* out) {
    const int notch = lh.base + stepNote;
    const int ct = clampi(chord, 0, kChordCount - 1);
    if (f == Follow::Chord) {
        if (ct == 0 && lh.arp.mode == 0) {
            out[0] = laneNote(li, lh.root, f, notch, c);
            return 1;
        }
        return chordVoicing(li, c, laneTonic(lh.root, pj_.key), notch, out);
    }
    const int root = note(lh.root, f, notch, c);
    const int n = kChords[ct].count;
    if (n < kTriad) return chordNotes(root, ct, inv, spread, out);
    int iv[kMaxChordNotes];
    diatonicChord(pj_.scale, notch, n, iv);
    if (n == kNinth) easeNinth(iv);
    return voiceChord(root, iv, n, inv, spread, out);
}

int Harmony::rootAmong(const LaneHead& lh, Follow f, bool sampler, int stepNote, int above, core::Tick at,
                       const int* notes, int n, bool moves) {
    const int root = f == Follow::Free ? (sampler ? 0 : lh.root) + stepNote
        : f == Follow::Key             ? note(lh.root, f, lh.base + stepNote, chordAt(at)) + above
                                       : laneTonic(lh.root, pj_.key) + chordAt(at).bass;
    const int there = moves ? carried(root, at) : root;
    int at0 = 0;
    for (int k = n - 1; k >= 0; --k)
        if (mod(notes[k] - there, 12) == 0) at0 = k;
    return at0;
}

// Led to the inversion nearest the lane's last, within a window above its tonic so a loop never drifts, then SPREAD.
// Led once per chord and notch.
int Harmony::chordVoicing(int li, const HeardChord& c, int tonic, int notch, int* out) {
    const Progression& p = pj_.grounds[c.ground].prog;
    const int n = c.n ? c.n : stackNotes(p.stack), spread = c.spread ? c.spread - 1 : p.spread;
    const int oct = 12 * floorDiv(notch, n);
    const uint16_t key = (uint16_t)((notch & 0xff) | (p.stack & 0xf) << 8 | (p.spread & 0xf) << 12);
    if (voiceSerial_[li] != c.serial || voiceKey_[li] != key) {
        int v[kMaxChordNotes], iv[kMaxChordNotes];
        memcpy(iv, c.iv, sizeof(iv));
        if (!c.n && p.stack == STACK_NINTH) easeNinth(iv);
        const int lo = tonic + oct;
        // pinned: the turn the slot names
        if (c.inv)
            voiceN_[li] = (uint8_t)voiceChord(tonic + c.root + oct, iv, n, c.inv - 1 < n ? c.inv - 1 : n - 1, 0, v);
        // 19: a ninth fits any inversion
        else voiceN_[li] = (uint8_t)voiceLead(voice_[li], voiceN_[li], tonic + c.root + oct, iv, n, lo, lo + 19, v);
        memcpy(voice_[li], v, sizeof(v));
        voiceSerial_[li] = c.serial;
        voiceKey_[li] = key;
    }
    memcpy(out, voice_[li], sizeof(int) * (size_t)voiceN_[li]);
    spreadVoicing(out, voiceN_[li], spread);
    if (c.oct)
        for (int k = 0; k < voiceN_[li]; ++k) out[k] += 12 * c.oct;
    return voiceN_[li];
}

// FREE: the lane's root. KEY and CHORD: the value picks a notch within RANGE of BASE, and STRAY may move it.
int Harmony::worldNote(int li, int gi, const LaneHead& lh, int value, core::Tick at, int& notch) {
    const int note = worldNoteAtHome(li, gi, lh, value, at, notch);
    return carries() && movesAlong(lensOf(lh, pj_.sounds[li].role, false), pj_.sounds[li].role) ? carried(note, at)
                                                                                                : note;
}
int Harmony::worldNoteAtHome(int li, int gi, const LaneHead& lh, int value, core::Tick at, int& notch) {
    const Follow f = followOf(lh, pj_.sounds[li].role);
    if (f == Follow::Free) {   // as it is on OWN NOTES, fitted on IN KEY and TO CHORD
        notch = 0;
        const Follow lens = lensOf(lh, pj_.sounds[li].role, false);
        return lens == Follow::InKey  ? scaleNote(lh.root, pj_.key, pj_.scale)
            : lens == Follow::ToChord ? toChord(lh.root, at)
                                      : lh.root;
    }
    notch = hitNotch(value, lh.base, lh.range) - lh.base;
    const core::Tick bar = at - at % core::kTicksPerBar;
    // a hit run ahead past the bar line, before its step dealt the chord there
    if (bar > chord_.at && queued_.at < bar) dealQueued(bar, gi);
    return strayed(li, lh.stray, f, laneNote(li, lh.root, f, lh.base + notch, chordAt(at)), at, 0);
}

// The k-th note of a step draws nth(.., 2k) and its direction nth(.., 2k + 1).
__attribute__((noinline)) int Harmony::strayed(int li, int pct, Follow f, int note, core::Tick t, uint32_t k) const {
    if (!pct) return note;
    const uint32_t r0 = core::rnd(seed_, (uint8_t)li, t, core::purpose::Stray);
    if ((int)core::below(core::nth(r0, 2 * k), 100) >= pct) return note;
    const int off = stray(note, f, pj_.key, pj_.scale, 0, core::nth(r0, 2 * k + 1) & 1 ? 1 : -1);
    probe(ProbeKind::Stray, t, li, (int8_t)(off - note), clampi(note, 0, 127));
    return off;
}

}   // namespace app
