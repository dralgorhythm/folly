#include "app/modes/SourceMode.h"

#include <string.h>

#include "app/Accent.h"
#include "app/Harmony.h"
#include "app/Lean.h"
#include "app/Panel.h"
#include "app/PhraseBank.h"
#include "app/Print.h"
#include "app/Roles.h"
#include "app/Theory.h"
#include "app/Toasts.h"
#include "app/modes/WorldMode.h"
#include "worlds/Registry.h"

namespace app {

namespace {
enum Place : uint8_t { P_STEPS, P_EUCLID, P_WORLD_A, P_WORLD_B, P_FOLLOW, P_PHRASE, kPlaces };
const char* const kPlaceNames[kPlaces] = {"STEPS", "EUCLID", "WORLD A", "WORLD B", "FOLLOW LANE", "PHRASE"};
static_assert(kPlaces - 1 == 5, "SourceMode::kMostPlaces: a place of the picker for every source");   // count-ok: the header's constant, checked
const char* const kRateNames[kPhraseRates] = {"NORMAL", "HALF", "DOUBLE"};
const char* const kCombineNames[kCombines] = {"WORLD", "BOTH", "AGREE", "SILENCE"};
const char* const kOnFillNames[] = {"OFF", "ACCENT", "ROLL", "BOTH"};
static_assert(sizeof(kOnFillNames) / sizeof(kOnFillNames[0]) == kEnergyResponses, "a name per FILL response");
// PITCH: a name per setting, by its id (Theory.h Follow: a file's, never renumbered), the short one for AUTO's tag; and the order the knob walks them
// in, from the lane's own notes to the ones that follow.
const char* const kFollowNames[] = {"OWN NOTES", "FOLLOWS KEY", "FOLLOWS CHORD", "AUTO", "IN KEY", "TO CHORD"};
const char* const kFollowTags[] = {"OWN", "KEY", "CHORD", "AUTO", "IN KEY", "TO CHORD"};
static_assert(sizeof(kFollowNames) / sizeof(kFollowNames[0]) == kFollows && sizeof(kFollowTags) / sizeof(kFollowTags[0]) == kFollows, "a name per PITCH setting");
constexpr Follow kPitchStops[] = {Follow::Free, Follow::InKey, Follow::ToChord, Follow::Key, Follow::Chord, Follow::Auto};
static_assert(sizeof(kPitchStops) / sizeof(kPitchStops[0]) == kFollows, "a stop per PITCH setting");
int pitchStop(uint8_t pitch) {
    for (int k = 0; k < kFollows; ++k) if ((uint8_t)kPitchStops[k] == pitch) return k;
    return 0;
}

// The next phrase KIND from `k` in direction `dir` that `bank` has a phrase of (NONE: none)
uint8_t nextKind(const PhraseShelf& bank, uint8_t k, int dir) {
    for (int step = 1; step < kRoleCount; ++step) {
        const uint8_t c = (uint8_t)(((int)k + dir * step + kRoleCount) % kRoleCount);
        if (isPhraseKind(c) && bank.next(-1, 1, c) >= 0) return c;
    }
    return (uint8_t)Role::None;
}

// The rate a lane's RATE knob turns: its phrase's, or its own steps'
uint8_t rateOf(const LaneHead& h) { return heardFrom(h) == SRC_PHRASE ? phraseRate(h) : stepRate(h); }
}  // namespace

void SourceMode::setFace(int f) {
    face_ = (uint8_t)(f == NOTES ? NOTES : SOURCE);
    p_.dirty();
}

int SourceMode::sourcePlace(const LaneHead& h) {
    switch (heardFrom(h)) {
        case SRC_EUCLID: return P_EUCLID;
        case SRC_WORLD: return h.world ? P_WORLD_B : P_WORLD_A;
        case SRC_FOLLOW: return P_FOLLOW;
        case SRC_PHRASE: return P_PHRASE;
        default: return P_STEPS;
    }
}

const char* SourceMode::sourceName(int place) { return place >= 0 && place < kPlaces ? kPlaceNames[place] : "-"; }

int SourceMode::bankNeighbour(int dir, uint8_t kind) const {
    const PhraseShelf bank(p_.phrases(), p_.project());
    const int at = bank.find(p_.lane().phrase);
    if (dir == 0) return at;
    int i = bank.next(at < 0 ? (dir > 0 ? -1 : bank.count()) : at, dir, kind);
    if (i < 0) i = bank.next(dir > 0 ? -1 : bank.count(), dir, kind);   // round the bank
    return i == at ? -1 : i;
}

void SourceMode::take(int bi) {
    const PhraseShelf bank(p_.phrases(), p_.project());
    if (bi < 0 || bi >= bank.count()) return;
    const Phrase& ph = bank.at(bi);
    if (!p_.takePhrase(p_.ps.sel, ph)) { p_.say(Toast::PhraseTableFull); return; }
    // The knob key held means now: the lane takes it at the next step line (core/Landing.h), else on the bar line (the sequencer's own latch)
    Transport& tp = p_.transport();
    const bool now = p_.ps.knobKey && tp.playing;
    if (now && !tp.landings.push(core::Landing{core::LandKind::PhraseNow, core::LandGrid::Step, (uint8_t)p_.ps.sel, 0, 0})) {
        p_.say(Toast::TooManyWaiting);
        return;
    }
    if (!now) waitFor(p_.ps.sel);
    else waits_ &= (uint16_t)~(1u << p_.ps.sel);   // (at once: it is heard at the next step)
    p_.say(now ? Toast::NameNow : Toast::NameAtBar, ph.name);
}

void SourceMode::waitFor(int lane) {
    const Transport& tp = p_.transport();
    if (!tp.playing) return;   // (stopped, it is there at once)
    waits_ |= (uint16_t)(1u << lane);
    waitStep_ = tp.shownStep;
}

// The lane's source becomes `place` for the first time in this choice: what turning the knob there did before it waited for the hand
void SourceMode::landOn(int to) {
    LaneHead& h = p_.lane();
    switch (to) {
        case P_EUCLID: lanePlays(h, SRC_EUCLID); break;
        case P_WORLD_A: case P_WORLD_B: lanePlays(h, SRC_WORLD); h.world = (uint8_t)(to == P_WORLD_B); break;
        case P_FOLLOW:
            if (h.follow >= kLanes || h.follow == p_.ps.sel) h.follow = (uint8_t)(p_.ps.sel ? p_.ps.sel - 1 : 1);   // (never itself)
            lanePlays(h, SRC_FOLLOW);
            break;
        case P_PHRASE: {
            const bool known = h.lenAway != 0;
            const Phrase* const had = phraseAt(p_.project(), h.phrase);
            lanePlays(h, SRC_PHRASE);
            if (!had) {   // a lane new to phrases starts on the first of its sound's kind (a PAD, which has none: a chord's; no role: the bank's first)
                const uint8_t role = p_.sound().role;
                const Role kind = role == (uint8_t)Role::Pad ? Role::Chord : roleDesc(role).phraseKind;
                const int first = PhraseShelf(p_.phrases(), p_.project()).next(-1, 1, (uint8_t)kind);
                take(first < 0 ? 0 : first);
            } else {
                if (!known) h.len = (uint8_t)clampi(had->len, 1, cap::kMaxSteps);
                waitFor(p_.ps.sel);   // (the phrase it had: that too starts on the bar line)
            }
            break;
        }
        default: lanePlays(h, SRC_STEPS); break;
    }
    fitHits(h);   // (a phrase may have been shorter than the rhythm before it)
}

// The hand has rested on a source, or something else is about to happen: the lane takes it. One the choice has been on before comes back whole,
// as the lane was on it, so STEPS has the length it had before a phrase cut the lane to its own (issue 1899).
void SourceMode::rest() {
    if (!pick_.turning()) return;
    LaneHead& h = p_.lane();
    if (memcmp(&h, &last_, sizeof last_)) { pick_.end(); return; }   // (another song, UNDO or a load came first: the click was for a lane that is gone)
    const int from = sourcePlace(h), to = pick_.land();
    p_.dirty();
    if (to == from) return;
    pick_.keep(from, h);
    const LaneHead* const was = pick_.kept(to);
    if (was && (was->source != SRC_PHRASE || phraseAt(p_.project(), was->phrase))) {   // (a phrase the project has let go since is taken afresh)
        const AudioHold hold(p_.engine());   // (the sequencer reads the head: all of it, or none)
        h = *was;
        if (heardFrom(h) == SRC_PHRASE) waitFor(p_.ps.sel);
    } else {
        landOn(to);
    }
    last_ = h;
    p_.undoing().more();
}

void SourceMode::settle() {
    const Transport& tp = p_.transport();
    if (waits_) {   // until the playhead is in another bar, or has gone round (a Ground of one bar)
        const int16_t at = tp.shownStep;
        if (!tp.playing || at / cap::kStepsPerBar != waitStep_ / cap::kStepsPerBar || at < waitStep_) waits_ = 0;
        else waitStep_ = at;
    }
    const bool here = p_.ps.mode == Mode::Source;
    if (pick_.on()) {
        const bool same = pickLane_ == p_.ps.sel && pickGround_ == tp.pat;
        if (same && pick_.turning() && (!here || pick_.due(p_.clock().nowMs()))) rest();   // (a page key let go at once still gets what the knob was turned to)
        // Something else has written the lane (UNDO, REDO, a load, a key): what the choice kept is of a lane that is no more
        if (!same || !here || memcmp(&p_.lane(), &last_, sizeof last_)) pick_.end();
    }
    if (here && !pick_.on()) open();   // on its page the choice is open before the first click, which is part of it (one UNDO)
}

void SourceMode::open() {
    const LaneHead& h = p_.lane();
    pick_.begin(sourcePlace(h), h);
    pickLane_ = (int8_t)p_.ps.sel;
    pickGround_ = (int8_t)p_.transport().pat;
    last_ = h;
}

// A knob is about to turn, before the page's bindings are read for it: the choice is open, and a knob that is not SOURCE's finds the page
// of the source the knob was left on (KIND, not the HITS that stood there a moment ago)
void SourceMode::before(int enc) {
    settle();
    if (!pick_.turning()) return;
    Bind b[8];   // count-ok: bindings' signature
    for (Bind& k : b) k = Bind();
    bindings(b);
    if (b[enc].id != Src) rest();
}

// Nine dots + three bars: the lane's own steps become a phrase of this project, one more on the PHRASE knob of every lane. The lane plays on as it
// was, and its own SOURCE knob turned to PHRASE finds the new one.
void SourceMode::keepSteps() {
    LaneHead& h = p_.lane();
    if (heardFrom(h) != SRC_STEPS && heardFrom(h) != SRC_EUCLID) { p_.say(Toast::OwnStepsOnly); return; }
    Phrase ph;
    int lost = 0;
    if (!stepsToPhrase(p_.project(), p_.pattern(), p_.ps.sel, (uint8_t)p_.sound().role, p_.isSamplerPart(p_.ps.sel), ph, lost)) { p_.say(Toast::LaneEmpty, p_.ps.sel + 1); return; }
    ph.id = nextOwnPhrase(p_.project());
    if (!ph.id) { p_.say(Toast::PhraseTableFull); return; }
    const bool replaces = findPhrase(p_.project(), ph.id) >= 0;
    Str<kPhraseName> name;
    name.add("MINE ").num(ph.id - kOwnPhraseId0 + 1);
    memcpy(ph.name, name.c_str(), (size_t)name.n + 1);
    p_.undoing().name("KEEP PHRASE");
    if (!p_.takePhrase(p_.ps.sel, ph)) { p_.say(Toast::PhraseTableFull); return; }
    h.rotate = 0;
    setPhraseRate(h, stepRate(h));
    if (lost) p_.say(Toast::KeptLocksLost, lost); else p_.say(replaces ? Toast::NameReplaced : Toast::NameKept, ph.name);
    p_.dirty();
}

void SourceMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    const LaneHead& h = p_.lane();
    if (face_ == NOTES) {
        setBind(b, 0, Pitch); setBind(b, 1, Base); setBind(b, 2, Range); setBind(b, 3, Stray);
        setBind(b, 4, Reach); setBind(b, 5, OnFill); setBind(b, 6, B::Root); setBind(b, 7, B::Length);
        return;
    }
    setBind(b, 0, Src);
    setBind(b, 5, B::Length);
    switch (heardFrom(h)) {
        case SRC_PHRASE: setBind(b, 1, Kind); setBind(b, 2, Pick); setBind(b, 3, Rotate); setBind(b, 4, Rate); break;
        case SRC_WORLD: setBind(b, 1, Combine); setBind(b, 2, Channel); setBind(b, 3, Range); setBind(b, 4, Stray); setBind(b, 5, Reach); break;
        case SRC_FOLLOW: setBind(b, 1, Target); break;
        default: setBind(b, 1, B::Hits); setBind(b, 2, EuRotate); setBind(b, 3, OnFill); setBind(b, 4, Rate); break;   // (STRAY: on NOTES)
    }
    setBind(b, 6, Lilt);
    setBind(b, 7, Lean);
}

bool SourceMode::describe(const Bind& bd, int, Cell& c) const {
    const LaneHead& h = p_.lane();
    switch (bd.id) {
        case Src:
            c.label.add("SOURCE");
        {   // a World's stop says which World it is here; the knob is ahead of the lane until the hand rests, and says so
            const int at = shown(h);
            if (at == P_WORLD_A || at == P_WORLD_B) {   // the World by its own name, and which of the Ground's two beside the knob's
                const worlds::WorldDesc* const w = worlds::find(p_.pattern().worlds[at == P_WORLD_B].type);
                if (w) c.value.upper(w->name); else c.value.add("NO WORLD YET");
                c.tag.add(at == P_WORLD_B ? "B" : "A");
            } else c.value.add(sourceName(at));
            c.pend = at != sourcePlace(h);
            c.bar = at / (float)(kPlaces - 1);
        }
            return true;
        case Kind: {
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            const uint8_t k = ph ? ph->kind : (uint8_t)Role::None;
            c.label.add("KIND");
            c.value.add(k < kRoleCount && k ? kRoles[k].name : "ANY");
            return true;
        }
        case Pick: {
            c.label.add("PHRASE");
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            if (!ph) { c.value.add("NONE"); return true; }
            c.value.add(ph->name);
            const PhraseShelf bank(p_.phrases(), p_.project());
            const int at = bank.find(h.phrase);
            if (at >= 0) {
                int nth = 0, of = 0;
                for (int i = 0; i < bank.count(); ++i)
                    if (bank.at(i).kind == ph->kind) { ++of; if (i <= at) ++nth; }
                c.tag.num(nth).ch('/').num(of);
                c.bar = of > 1 ? (nth - 1) / (float)(of - 1) : 0.0f;
            }
            return true;
        }
        case Rotate: {
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            c.label.add("ROTATE");
            c.value.num(h.rotate);
            c.bar = ph && ph->len > 1 ? h.rotate / (float)(ph->len - 1) : 0.0f;
            return true;
        }
        case Rate:
            c.label.add("RATE");
            if (loopRuns(p_.project(), h, p_.ps.sel)) { c.value.add("-"); c.dis = true; c.why = Toast::LoopHasItsTime; return true; }
            c.value.add(kRateNames[rateOf(h)]);
            c.bar = rateOf(h) / (float)(kPhraseRates - 1);
            return true;
        case EuRotate:
            c.label.add("ROTATE");
            c.value.num(h.euR);
            c.bar = h.len > 1 ? h.euR / (float)(h.len - 1) : 0.0f;
            c.dis = !laneHits(p_.pattern(), p_.ps.sel);   // (nothing to turn round)
            if (c.dis) c.why = Toast::HitsFirst;
            return true;
        case Combine:
            c.label.add("COMBINE");
            c.value.add(kCombineNames[h.combine < kCombines ? h.combine : 0]);
            c.bar = h.combine / (float)(kCombines - 1);
            return true;
        case Channel: describeChannel(p_.pattern(), h, c); return true;
        case Target:
            c.label.add("LANE");
            c.value.num(h.follow + 1);
            c.bar = h.follow / (float)(kLanes - 1);
            return true;
        case Pitch: {
            // IN KEY with SCALE off has no scale to fit a note to, so it plays as OWN NOTES does: the knob says so, and an AUTO that comes to it says OWN
            const Follow lens = lensOf(p_.project(), h, p_.ps.sel);
            const bool plain = lens == Follow::InKey && !p_.project().scale;
            c.label.add("PITCH");
            c.value.add(kFollowNames[h.pitch < kFollows ? h.pitch : 0]);
            if ((Follow)h.pitch == Follow::Auto) c.tag.add(kFollowTags[plain ? 0 : (int)lens]);   // what AUTO means on this sound
            else if (plain) c.value.add(", SCALE OFF"), c.idle = true;
            c.bar = pitchStop(h.pitch) / (float)(kFollows - 1);
            return true;
        }
        case Base:
            c.label.add("BASE");
            if (Harmony::followOf(h, p_.sound().role) == Follow::Free) { c.value.add("-"); c.dis = true; c.why = Toast::NeedsPitchOnKey; return true; }
            c.value.sgn(h.base);
            c.bar = (h.base - lim::kBase.lo) / (float)(lim::kBase.hi - lim::kBase.lo);
            return true;
        case Range:
            c.label.add("RANGE");
            if (heardFrom(h) != SRC_WORLD) { c.value.add("-"); c.dis = true; c.why = Toast::WorldLanesOnly; return true; }
            if (Harmony::followOf(h, p_.sound().role) == Follow::Free) { c.value.add("-"); c.dis = true; c.why = Toast::NeedsPitchOnKey; return true; }
            c.value.num(h.range);
            c.bar = h.range / (float)lim::kRange.hi;
            return true;
        case Reach:
            c.label.add("REACH");
            if (heardFrom(h) != SRC_WORLD) { c.value.add("-"); c.dis = true; c.why = Toast::WorldLanesOnly; return true; }
            if (Harmony::followOf(h, p_.sound().role) == Follow::Free) { c.value.add("-"); c.dis = true; c.why = Toast::NeedsPitchOnKey; return true; }
            c.value.ch('+').num(h.reach);
            c.bar = h.reach / (float)lim::kReach.hi;
            return true;
        case Stray:
            c.label.add("STRAY");
            if (Harmony::followOf(h, p_.sound().role) == Follow::Free) { c.value.add("-"); c.dis = true; c.why = Toast::NeedsPitchOnKey; return true; }
            c.value.num(h.stray).ch('%');
            c.bar = h.stray / (float)lim::kStray.hi;
            return true;
        case OnFill:
            c.label.add("FILL");
            if (!hasFill(h)) { c.value.add("-"); c.dis = true; c.why = Toast::OwnStepsOnly; return true; }
            c.value.add(kOnFillNames[h.energy < kEnergyResponses ? h.energy : 0]);
            c.bar = h.energy / (float)(kEnergyResponses - 1);
            return true;
        case Lean: {   // the whole lane, in percent of a step: said as STEP's NUDGE says one step
            const int l = leanOf(p_.project(), h, p_.ps.sel);
            c.label.add("LEAN");
            nudgeWords(c, l);
            c.bar = (l - lim::kLean.lo) / (float)(lim::kLean.hi - lim::kLean.lo);
            return true;
        }
        case Lilt: {   // which hits are lifted, and how far: right of the middle every third step, left of it the beats
            c.label.add("LILT");
            if (!h.accent) { c.value.add("OFF"); c.bar = 0.5f; return true; }
            c.value.num(h.accent < 0 ? -h.accent : h.accent).ch('%');
            c.dest.add(h.accent < 0 ? "BEATS" : "THREES");
            c.bar = (h.accent - lim::kAccent.lo) / (float)(lim::kAccent.hi - lim::kAccent.lo);
            return true;
        }
        default: return false;
    }
}

bool SourceMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const LaneHead& h = p_.lane();
    lo = 0;
    switch (bd.id) {
        case Src: value = shown(h); hi = kPlaces - 1; return true;
        case Rate: value = rateOf(h); hi = kPhraseRates - 1; return true;
        case Combine: value = h.combine; hi = kCombines - 1; return true;
        case Target: value = h.follow; hi = kLanes - 1; return true;
        case Channel: return placeChannel(p_.pattern(), h, value, hi);
        case Pitch: value = pitchStop(h.pitch); hi = kFollows - 1; return true;
        case Base: value = h.base; lo = lim::kBase.lo; hi = lim::kBase.hi; return true;
        case Range: value = h.range; hi = lim::kRange.hi; return true;
        case Reach: value = h.reach; hi = lim::kReach.hi; return true;
        case Stray: value = h.stray; hi = lim::kStray.hi; return true;
        case OnFill: value = h.energy; hi = kEnergyResponses - 1; return true;
        case Lilt: value = h.accent / kLiltStep; lo = lim::kAccent.lo / kLiltStep; hi = lim::kAccent.hi / kLiltStep; return true;
        case Lean: value = leanOf(p_.project(), h, p_.ps.sel); lo = leanFloor(p_.project(), h, p_.ps.sel); hi = lim::kLean.hi; return true;
        default: return false;
    }
}

bool SourceMode::apply(const Bind& bd, int d) {
    if (!pick_.on()) open();
    if (bd.id != Src) rest();   // (KIND and PHRASE turn the phrase of the source the knob was left on)
    const bool chooses = visit(bd) != 0;
    const bool took = turned(bd, d);
    if (chooses && bd.id != Src && pick_.cameTo() != sourcePlace(p_.lane())) p_.undoing().name("SOURCE");   // (one UNDO takes the source back too: it says so)
    if (chooses) { if (!pick_.turning()) last_ = p_.lane(); }   // (KIND, PHRASE: the choice's own writing)
    else pick_.end();   // another knob: the choice is made
    return took;
}

bool SourceMode::turned(const Bind& bd, int d) {
    LaneHead& h = p_.lane();
    const int sg = d > 0 ? 1 : -1;
    switch (bd.id) {
        case Src: {   // the name moves with every click; the lane takes it once the hand rests (rest)
            pick_.turn(clampi(shown(h) + sg, 0, kPlaces - 1), p_.clock().nowMs());
            return true;
        }
        case Kind: {
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            const PhraseShelf bank(p_.phrases(), p_.project());
            const uint8_t k = nextKind(bank, ph ? ph->kind : (uint8_t)Role::None, sg);
            if (k != (uint8_t)Role::None) take(bank.next(-1, 1, k));
            return true;
        }
        case Pick: {
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            const int bi = bankNeighbour(sg, ph ? ph->kind : (uint8_t)Role::None);
            if (bi >= 0) take(bi);
            return true;
        }
        case Rotate: {
            const Phrase* ph = phraseAt(p_.project(), h.phrase);
            const int n = ph && ph->len ? ph->len : cap::kPhraseSteps;
            h.rotate = (uint8_t)((h.rotate + sg + n) % n);
            return true;
        }
        case Rate: {
            if (loopRuns(p_.project(), h, p_.ps.sel)) return true;
            const int to = clampi(rateOf(h) + sg, 0, kPhraseRates - 1);
            if (heardFrom(h) == SRC_PHRASE) setPhraseRate(h, to); else setStepRate(h, to);
            return true;
        }
        case EuRotate:
            if (!h.len) return true;
            if (heardFrom(h) == SRC_STEPS) {
                const AudioHold hold(p_.engine());   // (the lock pool shifts under the sequencer)
                turnSteps(p_.pattern(), p_.ps.sel, sg);
            }
            h.euR = (uint8_t)((h.euR + sg + h.len) % h.len);   // (written steps: how far they have been turned)
            return true;
        case Combine: h.combine = (uint8_t)clampi(h.combine + sg, 0, kCombines - 1); return true;
        case Channel: turnChannel(p_.pattern(), h, sg); return true;
        case Target: {
            int t = h.follow;
            do t = (t + sg + kLanes) % kLanes; while (t == p_.ps.sel);
            h.follow = (uint8_t)t;
            return true;
        }
        case Pitch: h.pitch = (uint8_t)kPitchStops[clampi(pitchStop(h.pitch) + sg, 0, kFollows - 1)]; return true;   // (the lens alone: no note is rewritten, so it turns back)
        case Base: if (Harmony::followOf(h, p_.sound().role) != Follow::Free) h.base = (int8_t)clampi(h.base + d, lim::kBase.lo, lim::kBase.hi); return true;
        case Range: case Reach: case Stray: {
            if (bd.id != Stray && heardFrom(h) != SRC_WORLD) return true;
            if (Harmony::followOf(h, p_.sound().role) == Follow::Free) return true;   // (a FREE lane's notes have no harmony to spread over or leave)
            uint8_t& v = bd.id == Range ? h.range : bd.id == Reach ? h.reach : h.stray;
            v = (uint8_t)clampi(v + d, 0, (bd.id == Range ? lim::kRange : bd.id == Reach ? lim::kReach : lim::kStray).hi);
            return true;
        }
        case Lean: {
            const int was = leanOf(p_.project(), h, p_.ps.sel), to = clampi(was + d, leanFloor(p_.project(), h, p_.ps.sel), lim::kLean.hi);
            h.lean = (int8_t)(was * to < 0 ? 0 : to);   // (a fast turn stops on the grid, the one place a hand looks for)
            return true;
        }
        case Lilt: {
            const int was = h.accent, to = clampi(was + d * kLiltStep, lim::kAccent.lo, lim::kAccent.hi);
            h.accent = (int8_t)(was * to < 0 ? 0 : to);   // (as LEAN: a fast turn stops in the middle)
            return true;
        }
        case OnFill: if (hasFill(h)) h.energy = (uint8_t)clampi(h.energy + sg, 0, kEnergyResponses - 1); return true;
        default: return false;
    }
}

const PhraseChords* SourceMode::chords() const {
    const LaneHead& h = p_.lane();
    return heardFrom(h) == SRC_PHRASE ? p_.phrases().chordsOf(h.phrase) : nullptr;
}

bool SourceMode::key(Key k) {
    if (k != Key::Ok) return false;
    if (p_.ps.shift) { keepSteps(); return true; }
    const PhraseChords* c = chords();
    if (!c) return false;
    p_.undoing().name("CHORDS");
    {
        const AudioHold hold(p_.engine());   // (the sequencer deals from it)
        takeChords(p_.pattern().prog, *c);
    }
    p_.say(Toast::ChordsFrom, p_.phrases().at(p_.phrases().find(p_.lane().phrase)).name);
    p_.dirty();
    return true;
}

}  // namespace app
