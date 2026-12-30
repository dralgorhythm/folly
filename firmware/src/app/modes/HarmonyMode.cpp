#include "app/modes/HarmonyMode.h"

#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/WorldWord.h"
#include "worlds/Registry.h"

namespace app {

namespace {
// 0 the BAR, then every channel of the world in slot A, of B's and on
int channelsOf(const Ground& g, int slot) {
    const worlds::WorldDesc* d = worlds::find(g.worlds[slot].type);
    return d ? d->channels : 0;
}
int advanceStops(const Ground& g) {
    int n = 1;
    for (int s = 0; s < cap::kWorldSlots; ++s) n += channelsOf(g, s);
    return n;
}
int advanceStop(const Ground& g) {   // -1: a world or channel the Ground no longer has
    if (g.prog.advance != ADV_WORLD) return 0;
    int n = 1;
    for (int s = 0; s < g.prog.world && s < cap::kWorldSlots; ++s) n += channelsOf(g, s);
    return g.prog.world < cap::kWorldSlots && g.prog.channel < channelsOf(g, g.prog.world) ? n + g.prog.channel : -1;
}

static void describeAdvance(const Ground& g, Cell& c) {
    const int at = advanceStop(g), n = advanceStops(g);
    c.label.add("ADVANCE");
    if (n == 1 && at == 0) {
        c.dis = true;
        c.why = Toast::NoWorldInSlot;
    }
    if (at == 0) c.value.add("BAR");
    else if (at < 0) c.value.add("NOTHING");   // the chords stay where they are
    else {
        const int slot = g.prog.world, ch = g.prog.channel;   // read again: another song can have landed since `at`
        const worlds::WorldDesc* d = slot < cap::kWorldSlots ? worlds::find(g.worlds[slot].type) : nullptr;
        const char* name = d && ch < d->channels ? d->channelName[ch] : nullptr;
        if (manyWorlds(g)) c.value.add(worldWord(g, slot).c_str()).ch(' ');
        c.value.add(name ? name : "?");
    }
    c.bar = n > 1 && at > 0 ? at / (float)(n - 1) : 0.0f;
}

static void applyAdvance(Ground& g, int d) {
    const int at = advanceStop(g), n = advanceStops(g);
    int to = clampi((at < 0 ? 0 : at) + (d > 0 ? 1 : -1), 0, n - 1);
    g.prog.advance = to ? ADV_WORLD : ADV_BAR;
    if (!to) return;
    --to;
    int s = 0;
    while (to >= channelsOf(g, s)) to -= channelsOf(g, s++);
    g.prog.world = (uint8_t)s;
    g.prog.channel = (uint8_t)to;
}

constexpr uint8_t kBeatStops[] = {1, 2, 4, 6, 8, 12, 16};
constexpr int kBeatStopN = (int)(sizeof(kBeatStops) / sizeof(kBeatStops[0])), kDegrees = lim::kChordDegree.hi + 1;
int beatStop(int beats) {
    int at = 0;
    for (int i = 0; i < kBeatStopN; ++i)
        if (kBeatStops[i] <= beats) at = i;
    return at;
}
int notesOf(const Project& pj, const Progression& pg, int slot) {
    int iv[kMaxChordNotes];
    const int kind = pg.own[slot].stack;
    return kind && kind <= kChordKinds ? kindChord(pj.scale, pg.slots[slot].degree, kind - 1, iv)
                                       : stackNotes(pg.stack);
}
struct Stop {
    int v, lo, hi;
};
Stop stopOf(const Project& pj, const Progression& pg, int slot, int tag) {
    const ChordSlot& s = pg.slots[slot];
    const ChordOwn& o = pg.own[slot];
    const int n = notesOf(pj, pg, slot);
    switch (tag) {
        case HarmonyMode::Chord: return {s.degree + (s.flags & kSlotBorrow ? kDegrees : 0), 0, 2 * kDegrees - 1};
        case HarmonyMode::Stack: return {o.stack <= kChordKinds ? o.stack : 0, 0, kChordKinds};
        // 0: as long as the Ground's RATE says
        case HarmonyMode::Bars: return {o.beats ? 1 + beatStop(o.beats) : 0, 0, kBeatStopN};
        case HarmonyMode::Push: return {-o.push, -lim::kChordPush.hi, -lim::kChordPush.lo};   // left is earlier
        case HarmonyMode::Bass: return {o.bass == kBassHold ? n : o.bass < n ? o.bass : n - 1, 0, n};
        case HarmonyMode::Voicing: return {ownInv(o) < n ? ownInv(o) : n, 0, n};
        case HarmonyMode::Spread: return {ownSpread(o), 0, kOwnSpreads - 1};
        case HarmonyMode::Octave: return {ownOctave(o), -1, 1};
        default: return {pg.turnaround ? 1 : 0, 0, 1};
    }
}
void setStop(Progression& pg, int slot, int tag, int v) {
    ChordSlot& s = pg.slots[slot];
    ChordOwn& o = pg.own[slot];
    switch (tag) {
        case HarmonyMode::Chord:
            s.degree = (uint8_t)(v % kDegrees);
            s.flags = (uint8_t)(v >= kDegrees ? s.flags | kSlotBorrow : s.flags & ~kSlotBorrow);
            break;
        case HarmonyMode::Stack: o.stack = (uint8_t)v; break;
        case HarmonyMode::Bars: o.beats = v ? kBeatStops[v - 1] : 0; break;
        case HarmonyMode::Push: o.push = (int8_t)-v; break;
        case HarmonyMode::Bass: o.bass = v >= stackNotes(STACK_NINTH) ? kBassHold : (uint8_t)v; break;
        case HarmonyMode::Voicing: o.voice = ownVoice(v, ownSpread(o), ownOctave(o)); break;
        case HarmonyMode::Spread: o.voice = ownVoice(ownInv(o), v, ownOctave(o)); break;
        case HarmonyMode::Octave: o.voice = ownVoice(ownInv(o), ownSpread(o), v); break;
        default: pg.turnaround = (uint8_t)v; break;
    }
}
const char* partName(int semis) {
    static const char* const k[12] = {"ROOT", "9TH", "2ND", "3RD", "3RD", "4TH",
                                      "5TH",  "5TH", "5TH", "6TH", "7TH", "7TH"};
    return semis > 12 ? (semis >= 17 ? "11TH" : "9TH") : k[mod(semis, 12)];
}
}   // namespace

int chordLooks(const Project& pj, const Progression& pg, ChordLook* out) {
    const int len = progLength(pg);
    int prev[kMaxChordNotes] = {}, np = 0, at = 0;
    // twice: the first chord is led from the last, as in every round after the first
    for (int round = 0; round < 2; ++round, at = 0)
        for (int i = 0; i < len; ++i) {
            ChordLook& c = out[i];
            const ChordSlot& s = pg.slots[i];
            const ChordOwn& o = pg.own[i];
            c.borrow = (s.flags & kSlotBorrow) != 0;
            c.degree = s.degree;
            c.scale = (uint8_t)(c.borrow ? parallelScale(pj.scale) : pj.scale);
            int iv[kMaxChordNotes], v[kMaxChordNotes];
            const int kind = o.stack <= kChordKinds ? o.stack : 0;
            const int n =
                kind ? kindChord(c.scale, c.degree, kind - 1, iv) : stackedChord(c.scale, c.degree, pg.stack, iv);
            const int root = chordRoot(0, c.scale, c.degree), inv = ownInv(o);
            np = inv ? voiceChord(root, iv, n, inv - 1 < n ? inv - 1 : n - 1, 0, v)
                     : voiceLead(prev, np, root, iv, n, 0, 19, v);
            memcpy(prev, v, sizeof(v));
            c.turn = 0;
            for (int k = 0; k < n; ++k)
                if (mod(v[0] - root - iv[k], 12) == 0) c.turn = (uint8_t)k;
            spreadVoicing(v, np, ownSpread(o) ? ownSpread(o) - 1 : pg.spread);
            c.n = (uint8_t)np;
            for (int k = 0; k < kMaxChordNotes; ++k) {
                c.note[k] = (int8_t)(k < np ? v[k] + 12 * ownOctave(o) : 0);
                c.iv[k] = (int8_t)(k < n ? iv[k] : 0);
            }
            c.root = (int8_t)root;
            c.bass = (int8_t)(o.bass == kBassHold ? (i ? bassBy(root, mod(out[i - 1].bass, 12)) : root)
                                  : o.bass        ? bassBy(root, root + iv[o.bass < n ? o.bass : n - 1])
                                                  : root);
            c.at = (int16_t)at;
            // a World gives no lengths: a berth each
            c.steps = (int16_t)(pg.advance == ADV_WORLD ? cap::kStepsPerBar : slotSteps(pg, i));
            c.push = (int8_t)(pg.advance == ADV_WORLD ? 0 : o.push);
            at += c.steps;
        }
    if (len > 1 && pg.own[0].bass == kBassHold) out[0].bass = (int8_t)bassBy(out[0].root, mod(out[len - 1].bass, 12));
    return len;
}

void chordTitle(const Project& pj, const ChordLook& c, Str<12>& roman, Str<16>& name) {
    int iv[kMaxChordNotes];
    for (int k = 0; k < kMaxChordNotes; ++k) iv[k] = c.iv[k];
    romanName(roman, c.degree, chordType(iv, c.n));
    chordName(name, pj.key + c.root, iv, c.n, pj);
    if (mod(c.bass - c.root, 12)) name.add("/").add(spelt(pj.key + c.bass + 12, pj));
}

void HarmonyMode::bindings(Bind b[8]) const {
    if (!upper_ || face_ != HARMONY) {
        for (int i = 0; i < 8; ++i) setBind(b, i, Chord + i);
        return;
    }
    setBind(b, 0, BD::Key);
    setBind(b, 1, BD::ProgStack);
    setBind(b, 2, BD::ProgRate);
    setBind(b, 3, Advance);
    setBind(b, 4, BD::Scale);
    setBind(b, 5, BD::ProgWander);
    setBind(b, 6, BD::ProgSpread);
    setBind(b, 7, Turnaround);
}

bool HarmonyMode::describe(const Bind& bd, int, Cell& c) const {
    if (bd.id < Advance || bd.id > Turnaround) return false;
    const Ground& g = p_.pattern();
    if (bd.id == Advance) {
        describeAdvance(g, c);
        return true;
    }
    static const char* const kLabels[] = {"CHORD",   "STACK",  "BARS",   "PUSH",      "BASS",
                                          "VOICING", "SPREAD", "OCTAVE", "TURNAROUND"};
    const Project& pj = p_.project();
    const Progression& pg = g.prog;
    const int s = slot();
    const Stop at = stopOf(pj, pg, s, bd.id);
    c.label.add(kLabels[bd.id - Chord]);
    if (atNext() && bd.id != Turnaround) {   // the NEXT berth holds no chord yet: CHORD ties one up, the others say so
        if (bd.id == Chord) c.value.add("NEW CHORD");
        else {
            c.dis = true;
            c.why = Toast::TurnChordFirst;
        }
        return true;
    }
    c.bar = (float)(at.v - at.lo) / (float)(at.hi - at.lo);
    ChordLook looks[cap::kChordSlots] = {};   // a song may land in mid-picture
    // those that name a note or a turn
    if (bd.id == Chord || bd.id == Bass || bd.id == Voicing) chordLooks(pj, pg, looks);
    const ChordLook& look = looks[s];
    switch (bd.id) {
        case Chord: {
            Str<12> roman;
            Str<16> name;
            chordTitle(pj, look, roman, name);
            c.value.add(name.c_str());
            if (look.borrow) c.col = 0xd0a0f0;   // gfx/pages/Page.h kBorrow
            break;
        }
        case Stack: {
            static const char* const k[kChordKinds + 1] = {"GROUND'S", "FIFTH", "SUS2",  "SUS4", "TRIAD",
                                                           "SEVENTH",  "NINTH", "SIXTH", "ADD9"};
            c.value.add(k[at.v]);
            break;
        }
        case Bars: {
            static const char* const k[kBeatStopN] = {"A BEAT", "HALF A BAR", "1 BAR", "1.5 BARS",
                                                      "2 BARS", "3 BARS",     "4 BARS"};
            const int beats = pg.own[s].beats, rate = pg.rate > 0 ? pg.rate : 1;
            if (!at.v) c.value.add("GROUND'S: ").num(rate).add(rate == 1 ? " BAR" : " BARS");
            else if (beats == kBeatStops[at.v - 1]) c.value.add(k[at.v - 1]);
            else c.value.num(beats).add(" BEATS");
            break;
        }
        case Push: {
            static const char* const k[] = {"1/8 EARLY", "1/16 EARLY", "ON ITS LINE", "1/16 LATE"};
            c.value.add(k[at.v - at.lo]);
            break;
        }
        case Bass:
            c.value.add(at.v == at.hi ? "HOLD" : partName(look.iv[at.v]))
                .add(GLYPH_DOT)
                .add(spelt(pj.key + look.bass + 12, pj));
            break;
        case Voicing: {
            static const char* const k[kMaxChordNotes] = {"ROOT", "1ST", "2ND", "3RD", "4TH"};
            const int v = at.v ? at.v - 1 : look.turn < kMaxChordNotes ? look.turn : 0;
            c.value.add(at.v ? "" : "NEAR" GLYPH_DOT).add(k[v]).add(v ? " INV" : " POS");
            break;
        }
        case Spread: {
            static const char* const k[kOwnSpreads] = {"GROUND'S", "CLOSE", "OPEN", "WIDE"};
            c.value.add(k[at.v]);
            break;
        }
        case Octave: c.value.add(at.v < 0 ? "LOW" : at.v ? "HIGH" : "MIDDLE"); break;
        default: c.value.add(at.v ? "ON" : "OFF"); break;
    }
    if ((bd.id == Bars || bd.id == Push) && pg.advance == ADV_WORLD) {
        c.dis = true;
        c.why = Toast::WorldMovesChords;
    }
    return true;
}

bool HarmonyMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id < Advance || bd.id > Turnaround) return false;
    if (bd.id == Advance) {
        const int at = advanceStop(p_.pattern());
        lo = 0;
        value = at < 0 ? 0 : at;
        hi = advanceStops(p_.pattern()) - 1;
        return true;
    }
    const Stop at = stopOf(p_.project(), p_.pattern().prog, slot(), bd.id);
    value = at.v;
    lo = at.lo;
    hi = at.hi;
    return true;
}

bool HarmonyMode::apply(const Bind& bd, int d) {
    if (bd.id < Advance || bd.id > Turnaround) return false;
    Ground& g = p_.pattern();
    if (bd.id == Advance) {
        applyAdvance(g, d);
        return true;
    }
    if (atNext() && bd.id != Turnaround) {   // the NEXT berth: CHORD ties one up there, as the last one is, and turns
                                             // it; no other knob has a chord to turn
        if (bd.id != Chord) return true;
        Progression& pg = g.prog;
        const int len = progLength(pg);
        pg.slots[len] = pg.slots[len - 1];
        pg.own[len] = ChordOwn{};
        pg.length = (uint8_t)(len + 1);   // (and where you stand is now a boat)
        p_.say(Toast::ChordTied, len + 1);
        hear_ = edit_ = true;
        p_.dirty();
    }
    const int s = slot();
    const Stop at = stopOf(p_.project(), g.prog, s, bd.id);
    const int to = clampi(at.v + (d > 0 ? 1 : -1), at.lo, at.hi);
    if (to == at.v) return true;
    setStop(g.prog, s, bd.id, bd.id == Bass && to == at.hi ? kBassHold : to);
    hear_ = bd.id != Turnaround && bd.id != Bars && bd.id != Push;
    edit_ = true;
    p_.dirty();
    return true;
}

int HarmonyMode::cursor() const {
    if (ground_ != p_.transport().pat) return 0;
    // all full: no berth past them
    const int len = progLength(p_.pattern().prog), last = len < cap::kChordSlots ? len : len - 1;
    return at_ < last ? at_ : last;
}

bool HarmonyMode::atNext() const { return cursor() == progLength(p_.pattern().prog); }

int HarmonyMode::slot() const {
    const int at = cursor(), len = progLength(p_.pattern().prog);
    return at < len ? at : len - 1;
}

void HarmonyMode::to(int at) {
    at_ = (uint8_t)at;
    ground_ = (uint8_t)p_.transport().pat;
    p_.dirty();
}

void HarmonyMode::jump(int boat) { to(clampi(boat, 0, progLength(p_.pattern().prog))); }

int HarmonyMode::writeSlot(int degree, bool borrow) {
    Progression& pg = p_.pattern().prog;
    const int len = progLength(pg), at = cursor();
    if (at == len) {
        if (len == cap::kChordSlots) return -1;
        pg.own[len] = ChordOwn{};
        pg.slots[len].flags = 0;
        pg.length = (uint8_t)(len + 1);
    }
    pg.slots[at].degree = (uint8_t)clampi(degree, lim::kChordDegree.lo, lim::kChordDegree.hi);
    pg.slots[at].flags = (uint8_t)(borrow ? pg.slots[at].flags | kSlotBorrow : pg.slots[at].flags & ~kSlotBorrow);
    to(at + 1);
    edit_ = true;
    return at;
}

void HarmonyMode::open(int spot) {
    face_ = (uint8_t)(spot > HARMONY && spot <= TAUGHT ? spot : HARMONY);
    p_.dirty();
}

bool HarmonyMode::key(Key k) {
    if (face_ != HARMONY) return false;
    Progression& pg = p_.pattern().prog;
    const int len = progLength(pg), at = cursor(), s = slot();
    edit_ = edit_ || (k == Key::Paste && held_) || k == Key::Clear || k == Key::Ok;
    switch (k) {
        case Key::Left:
        case Key::Right: {
            const int next = at + (k == Key::Right ? 1 : -1);
            if (next < 0) p_.say(Toast::LineStart);
            else if (next > (len < cap::kChordSlots ? len : len - 1))
                p_.say(at < len ? Toast::NoBerthLeft : Toast::LineEnd);
            else to(next);
            return true;
        }
        case Key::Copy:
            if (at == len) {
                p_.say(Toast::NoChordHere);
                return true;
            }   // at the NEXT berth no boat is marked
            heldSlot_ = pg.slots[s];
            heldOwn_ = pg.own[s];
            held_ = true;
            p_.say(Toast::ChordCopied, s + 1);
            return true;
        case Key::Paste: {
            if (!held_) {
                p_.say(Toast::NoChordCopied);
                return true;
            }
            if (len == cap::kChordSlots) {
                p_.say(Toast::NoBerthLeft);
                return true;
            }
            p_.undoing().name("TIE UP A CHORD");
            {
                const AudioHold hold(p_.engine());   // the sequencer reads the row between two blocks, never half moved
                for (int i = len; i > s + 1; --i) {
                    pg.slots[i] = pg.slots[i - 1];
                    pg.own[i] = pg.own[i - 1];
                }
                pg.slots[s + 1] = heldSlot_;
                pg.own[s + 1] = heldOwn_;
                pg.length = (uint8_t)(len + 1);
            }
            to(at == len ? len + 1 : s + 1);
            p_.say(Toast::ChordTied, s + 2);
            return true;
        }
        case Key::Clear: {
            if (at == len) {
                p_.say(Toast::NoChordHere);
                return true;
            }
            if (len == 1) {
                p_.say(Toast::OneChordStays);
                return true;
            }
            p_.undoing().name("UNTIE A CHORD");
            {
                const AudioHold hold(p_.engine());
                for (int i = s; i < len - 1; ++i) {
                    pg.slots[i] = pg.slots[i + 1];
                    pg.own[i] = pg.own[i + 1];
                }
                pg.own[len - 1] = ChordOwn{};   // for the next one tied up there
                pg.length = (uint8_t)(len - 1);
            }
            to(s);
            p_.say(Toast::ChordUntied, s + 1);
            return true;
        }
        case Key::Ok:
            if (at == len) {
                p_.say(Toast::NoChordHere);
                return true;
            }
            p_.undoing().name("BORROW");
            pg.slots[s].flags ^= kSlotBorrow;
            p_.say(pg.slots[s].flags & kSlotBorrow ? Toast::Borrowed : Toast::InKey);
            return true;
        default: return false;
    }
}

}   // namespace app
