#include "app/modes/FxMode.h"

#include "app/Fmt.h"
#include "app/KnobTravel.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"
#include "engines/ColourParams.h"

namespace app {

static_assert((int)SLOT_DELAY == (int)FX_DELAY && (int)SLOT_REVERB == (int)FX_REVERB && (int)SLOT_CHORUS == (int)FX_CHORUS, "a slot's effect is its FX view");
static_assert((FX_VIEWS - 1) * FxMode::kArgStride + kFxValues - 1 <= 127, "a packed knob fits Bind::arg");

namespace {
// The desk's picks for an effect in a slot (design 12.1a): slot A shows all four, slot B the first three. The delay's MODE is its tempo division
// (the default follows the tempo: TIME is dead there), CHARACTER sits at a fixed place on A.
constexpr int kDeskPicks = 4;      // count-ok: slot A's knobs on the desk
constexpr int kDeskPicksB = 3;     // count-ok: slot B's
constexpr int8_t kPicks[SLOT_EFFECTS][kDeskPicks] = {
    {0, 2, 3, kFxCharacter},   // DELAY: MODE, FEEDBACK, TONE, CHARACTER
    {1, 2, 3, kFxCharacter},   // REVERB: DECAY, DAMP, PRE-DELAY, CHARACTER
    {0, 1, 3, 4},              // CHORUS: RATE, DEPTH, FEEDBACK, WIDTH
};
int slotView(const Project& pj, int s) {
    const int e = pj.fx.slots[s];
    return e >= 0 && e < SLOT_EFFECTS ? e : s;   // (sanitized on load; the default order otherwise)
}
bool hasModel(int view) { return view == FX_DELAY || view == FX_REVERB; }   // the chorus has one model and no CHARACTER
constexpr int kLaneDuckKey = kLockColour + engines::colour::DUCK;
}  // namespace

const char* FxMode::rowName(int row) {
    static const char* const n[ROWS] = {"SETUP", "SEND A", "SEND B", "AMP", "DUCK", "MIX", "COMP"};
    return row >= 0 && row < ROWS ? n[row] : "";
}

int FxMode::rowKnobs(const Project& pj, int row, int out[kKnobs]) {
    for (int i = 0; i < kKnobs; ++i) out[i] = -1;
    const int a = slotView(pj, 0), b = slotView(pj, 1);
    switch (row) {
        case ROW_SETUP:   // setup: what each slot holds and its MODEL; CHARACTER beside it; PUNCH's MODEL
            out[0] = pack(FX_SLOTS, 0);
            if (hasModel(a)) { out[1] = pack(a, kFxModel); out[2] = pack(a, kFxCharacter); }
            out[3] = pack(FX_SLOTS, 1);
            if (hasModel(b)) { out[4] = pack(b, kFxModel); out[5] = pack(b, kFxCharacter); }
            out[6] = pack(FX_PUNCH, kPunchModel);
            return 7;   // count-ok: the knobs above
        case ROW_SEND_A: case ROW_SEND_B: {
            const int v = row == ROW_SEND_A ? a : b;
            for (int i = 0; i < kFxParams; ++i) out[i] = pack(v, i);
            return kFxParams;
        }
        case ROW_INSERT: for (int i = 0; i < kFxParams; ++i) out[i] = pack(FX_AMP, i); return kFxParams;
        case ROW_DUCK:   // the pump: which lane sets it off, how far the lane on screen dips (LaneColour: bindings()), the depth of all, the way back
            out[0] = pack(FX_COMP, kFxDuckSource); out[2] = pack(FX_COMP, kFxDuckDepth); out[3] = pack(FX_COMP, kFxDuckRelease);
            return kFxParams / 2;
        case ROW_MIX:   // what acts on the whole mix: PUNCH and the master WIDTH
            out[0] = pack(FX_PUNCH, kPunchAmount); out[1] = pack(FX_PUNCH, kPunchReso);
            out[2] = pack(FX_PUNCH, kPunchWidth);   // the master WIDTH (also MIX's last knob)
            return 3;   // count-ok: the knobs above
        case ROW_COMP: for (int i = 0; i < kFxParams; ++i) out[i] = pack(FX_COMP, i); return kFxParams;
        default: return 0;
    }
}

int FxMode::rowOff(const Project& pj, int row) {
    return row == ROW_SEND_A ? slotView(pj, 0) : row == ROW_SEND_B ? slotView(pj, 1) : row == ROW_DUCK ? (int)OFF_DUCK : row == ROW_MIX ? (int)OFF_PUNCH : -1;
}

int FxMode::deskKnobs(const Project& pj, int out[kKnobs]) {
    const int a = slotView(pj, 0), b = slotView(pj, 1);
    for (int i = 0; i < kDeskPicks; ++i) out[i] = pack(a, kPicks[a][i]);
    for (int i = 0; i < kDeskPicksB; ++i) out[kDeskPicks + i] = pack(b, kPicks[b][i]);
    out[kKnobs - 1] = pack(FX_PUNCH, kPunchAmount);
    return kKnobs;
}

void FxMode::bindings(Bind b[8]) const {
    int k[kKnobs];
    if (face_ == DESK) deskKnobs(p_.project(), k);
    else rowKnobs(p_.project(), row_, k);
    for (int i = 0; i < kKnobs; ++i) if (k[i] >= 0) setBind(b, i, FxParam, k[i]);
    if (face_ == SLOTS && row_ == ROW_DUCK) setBind(b, 1, LaneColour, engines::colour::DUCK);
}

int FxMode::partOf(int view) const {
    if (view != FX_AMP) return 0;
    return p_.ps.lockOn ? p_.ps.lockLane : p_.curSound();   // a step's lock is for its lane's sound
}

// A knob's key in the Ground's lock pool: every effect value that is not setup (app/ParamIds.h kFxLocks); -1 for the rest
int FxMode::lockKey(int arg) const {
    const int k = fxLockKey(viewOf(arg), indexOf(arg));
    return k < 0 ? -1 : p_.lockKeyFor(app::lockPage((uint8_t)k), app::lockParam((uint8_t)k));
}

int FxMode::laneColour(int param) const {
    const int own = p_.project().sounds[partOf(FX_AMP)].colour[param], key = kLockColour + param;
    return p_.lockHas(key) ? lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0) : own;
}

// Whether some lane dips: its sound's DUCK, or one of its steps'.
bool FxMode::anyDuck() const {
    const Project& pj = p_.project();
    const Ground& g = p_.pattern();
    for (int s = 0; s < kSounds; ++s) if (s != pj.fx.comp[kFxDuckSource] && pj.sounds[s].colour[engines::colour::DUCK] > 0) return true;
    for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].key == kLaneDuckKey && g.locks[i].value > 0) return true;
    return false;
}

bool FxMode::stepsBring(int key) const {
    const Ground& g = p_.pattern();
    for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].key == key) return true;
    return false;
}

void FxMode::lockTo(int key, int v) {
    const int pos = p_.lockPos();
    bool ok;
    {
        const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
        ok = setLock(p_.pattern(), pos, (uint8_t)key, (int16_t)v);
    }
    if (!ok) p_.say(Panel::lockRefusal(p_.pattern(), pos));
    p_.ps.markLockEdited();
}

bool FxMode::describe(const Bind& bd, int i, Cell& c) const {
    if (bd.id == LaneColour) {
        const core::ParamDef& d = engines::colour::kParamDefs[bd.arg];
        const int s = partOf(FX_AMP), v = laneColour(bd.arg);
        const bool send = bd.arg == engines::colour::DELAY || bd.arg == engines::colour::REVERB;   // (named by what its slot holds)
        c.label.add(send ? sendName(p_.project(), bd.arg == engines::colour::REVERB) : d.name).ch(' ').num(s + 1);
        formatDisplay(c.value, d, v);
        c.bar = travelOf(d, d.hi, v);
        c.col = kPartHex[s];
        c.lock = p_.lockHas(kLockColour + bd.arg);
        c.idle = bd.arg == engines::colour::DUCK && s == p_.project().fx.comp[kFxDuckSource];   // the source never ducks itself
        return true;
    }
    if (bd.id != FxParam) return false;
    const Project& pj = p_.project();
    const int view = viewOf(bd.arg), idx = indexOf(bd.arg), fp = partOf(view);
    const bool lk = p_.lockPos() >= 0;
    const int lkey = lockKey(bd.arg);
    const bool locked = p_.lockHas(lkey);
    const int v = locked ? Panel::fromLock(lkey, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)lkey, 0)) : fxValues(pj.fx, view, fp)[idx];
    // the setup row names each slot's MODEL and CHARACTER by its slot; the desk names slot B's knobs by their effect's first letter
    const bool setup = p_.ps.mode == Mode::Fx && face_ == SLOTS && row_ == ROW_SETUP;   // (MIX shows PUNCH and WIDTH too, whichever row was left open here)
    if (setup && view != FX_SLOTS && view != FX_PUNCH) c.label.add(i < 3 ? "A " : "B ");   // count-ok: slot A's three knobs
    if (setup && view == FX_PUNCH) c.label.add("PUNCH ");
    c.label.add(fxLabel(pj.fx, view, idx));
    if (view == FX_PUNCH && idx == kPunchAmount && punchAmount(v) == 0) c.value.add("OFF");   // (the centre: 63 and 64 read 0, app/FxParams.h)
    else if (view == FX_PUNCH && idx == kPunchWidth && mixWidth(v) == 1.0f) c.value.add("100%");   // (likewise: exactly as it came in)
    else formatFxValue(c.value, pj.fx, view, idx, v);
    c.bar = fxPlace(pj.fx, view, idx, v);
    if (view == FX_AMP) c.col = kPartHex[fp];
    c.lock = locked;
    if (lk && lkey < 0) {   // setup (the slots, MODEL, CAB) does not lock
        c.dis = true;
        c.why = Toast::SetupNotLockable;
    }
    if (lk && view == FX_AMP && fxValues(pj.fx, view, fp)[0] == 0) { c.dis = true; c.why = Toast::AmpIsOff; }   // an amp that is off has nothing to lock
    if (fxIgnored(pj.fx, view, idx)) { c.dis = true; c.why = Toast::NotUsedByModel; }
    // the delay's TIME only counts when MODE is FREE: otherwise the tempo sets it (turning it says why nothing happens)
    if (view == FX_DELAY && idx == 1 && pj.fx.delay[0] != 0) {
        c.dis = true;
        c.why = Toast::TimeFollowsTempo;
        c.value.clear();
        c.value.fixed(delayMs(pj.fx.delay[0], pj.fx.delay[1], bpmOf(pj, p_.pattern())), 0).add(" ms");
    }
    return true;
}

bool FxMode::apply(const Bind& bd, int d) {
    if (bd.id == LaneColour) {
        const core::ParamDef& def = engines::colour::kParamDefs[bd.arg];
        const int v = turnedParam(def, def.hi, laneColour(bd.arg), d);
        if (p_.lockPos() >= 0) lockTo(kLockColour + bd.arg, v);
        else p_.project().sounds[p_.curSound()].colour[bd.arg] = (int16_t)v;
        return true;
    }
    if (bd.id != FxParam) return false;
    const int view = viewOf(bd.arg), idx = indexOf(bd.arg);
    Project& pj = p_.project();
    if (face_ == DESK) lastRow_ = view == FX_PUNCH ? ROW_MIX : view == slotView(pj, 1) ? ROW_SEND_B : ROW_SEND_A;   // OK opens it
    const int pos = p_.lockPos();
    if (pos >= 0) {   // the step's own: held for the step, then the project's value is back
        const int lkey = lockKey(bd.arg);
        if (lkey < 0) return true;
        const bool first = !p_.lockHas(lkey);
        const int val = first ? fxValues(pj.fx, view, partOf(view))[idx] : Panel::fromLock(lkey, lockValue(p_.pattern(), pos, (uint8_t)lkey, 0));
        lockTo(lkey, Panel::toLock(lkey, fxTurned(pj.fx, view, idx, val, d)));
        return true;
    }
    if (view == FX_SLOTS) {   // one instance per effect: asking a slot for the other's effect swaps them (fx::FxSection::setSlot)
        const int now = pj.fx.slots[idx], want = fxTurned(pj.fx, view, idx, now, d);
        if (want == now) return true;
        const int other = idx ^ 1;
        const AudioHold hold(p_.engine());   // (both slots change together)
        if (pj.fx.slots[other] == want) pj.fx.slots[other] = (int16_t)now;
        pj.fx.slots[idx] = (int16_t)want;
        p_.dirty();   // (the knobs above follow the slot)
        return true;
    }
    int16_t& slot = fxValues(pj.fx, view, partOf(view))[idx];
    const int16_t to = (int16_t)fxTurned(pj.fx, view, idx, slot, d);
    if (idx == kFxModel && hasModel(view)) {
        if (to == slot) return true;
        const AudioHold hold(p_.engine());   // (its CHARACTER goes with it: at DIGITAL's 0, PINGPONG would not cross and LORES would not crush)
        setFxModel(pj.fx, view, to);
        return true;
    }
    if (view == FX_PUNCH && idx == kPunchModel) {
        const AudioHold hold(p_.engine());
        setPunchModel(pj.fx, to);
        return true;
    }
    slot = to;
    stepsKeep(bd.arg);
    return true;
}

void FxMode::stepsKeep(int arg) {   // (the kick's steps may hold DUCK DEPTH: the knob turns and nothing is heard)
    const int view = viewOf(arg), idx = indexOf(arg), key = lockKey(arg);
    if (key < 0) return;
    const FxSettings& fx = p_.project().fx;
    const Ground& g = p_.pattern();
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) n += g.locks[i].key == key && (view != FX_AMP || g.locks[i].pos / cap::kMaxSteps == p_.curSound());
    if (n) p_.say(Toast::StepsKeep, fxLabel(fx, view, idx), n);
    else if (view == FX_COMP && idx >= kFxDuckDepth && !anyDuck()) p_.say(Toast::NoLaneDucks);   // (nor PUMP's four, with every lane's own DUCK at 0)
}

int FxMode::shown(int arg) const {
    const int key = lockKey(arg);
    return p_.lockHas(key) ? Panel::fromLock(key, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0)) : fxValues(p_.project().fx, viewOf(arg), partOf(viewOf(arg)))[indexOf(arg)];
}

void FxMode::put(int arg, int v) {
    const int key = lockKey(arg);
    if (p_.lockPos() >= 0) { if (key >= 0) lockTo(key, Panel::toLock(key, v)); return; }
    fxValues(p_.project().fx, viewOf(arg), partOf(viewOf(arg)))[indexOf(arg)] = (int16_t)v;
    stepsKeep(arg);
}

bool FxMode::place(const Bind&, int&, int&, int&) const { return false; }

bool FxMode::gap(const Bind& bd, float& g) const {
    if (bd.id == LaneColour) { g = 0.0f; return true; }   // (it glides)
    if (bd.id != FxParam) return false;
    const int n = fxStops(p_.project().fx, viewOf(bd.arg), indexOf(bd.arg));
    g = n > 1 ? 1.0f / (float)(n - 1) : 0.0f;
    return true;
}

// The bar describe() sets on an FX knob, without building the cell (Ui::knobPlace). Must track describe() above.
float FxMode::bar(const Bind& bd) const {
    if (bd.id == LaneColour) { const core::ParamDef& d = engines::colour::kParamDefs[bd.arg]; return travelOf(d, d.hi, laneColour(bd.arg)); }
    if (bd.id != FxParam) return -1.0f;
    const int view = viewOf(bd.arg), idx = indexOf(bd.arg);
    const int lkey = lockKey(bd.arg);
    const int v = p_.lockHas(lkey) ? Panel::fromLock(lkey, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)lkey, 0)) : fxValues(p_.project().fx, view, partOf(view))[idx];
    return fxPlace(p_.project().fx, view, idx, v);
}

void FxMode::setFace(int f) {
    face_ = (uint8_t)(f == SLOTS ? SLOTS : DESK);
    p_.dirty();
}

// FX has no lane work of its own: ADD, COPY and PASTE do nothing here. On SLOTS ▲ ▼ pick the row (on the desk they are the lanes) and CLEAR resets it.
bool FxMode::key(Key k) {
    switch (k) {
        case Key::Up: case Key::Down:
            if (face_ != SLOTS) return false;
            row_ = (uint8_t)clampi(row_ + (k == Key::Up ? -1 : 1), 0, ROWS - 1);
            p_.say(Toast::Name, rowName(row_));
            p_.dirty();
            return true;
        case Key::Ok:   // the desk opens the row of the knob turned last (B4); SLOTS goes back to the desk
            if (p_.ps.shift) {
                const int fx = face_ == SLOTS ? rowOff(p_.project(), row_) : -1;
                if (fx >= 0) switchOff(fx, fx < SLOT_EFFECTS ? fxViewName(fx) : fx == OFF_DUCK ? "DUCK" : "PUNCH");
                else p_.say(Toast::NothingToSave);
                return true;
            }
            if (face_ == DESK) { row_ = lastRow_; face_ = SLOTS; p_.say(Toast::Name, rowName(row_)); }
            else { face_ = DESK; p_.say(Toast::Desk); }
            p_.dirty();
            return true;
        case Key::Clear:
            if (p_.ps.shift || p_.ps.lockOn) return false;   // (SHIFT + CLEAR says where UNDO is; a lock clears its own)
            if (face_ == DESK) { p_.say(Toast::ClearWorksOnSlots); return true; }
            reset();
            return true;
        default: return false;
    }
}

void FxMode::switchOff(int fx, const char* name) {
    Ground& g = p_.pattern();
    const uint8_t bit = (uint8_t)(1u << fx);
    Str<24> lab;
    lab.add(name).add(g.fxOff & bit ? " ON" : " OFF");
    p_.undoing().name(lab.c_str());
    g.fxOff ^= bit;   // (one byte: the audio reads it whole)
    p_.say(g.fxOff & bit ? Toast::OffHere : Toast::OnHere, name, (int)(&g - p_.project().grounds) + 1);
    p_.dirty();
}

// CLEAR on SLOTS puts the row's effect (the lane's amp, for INSERT) back to its defaults (undoable). The setup row is never reset at once.
void FxMode::reset() {
    if (row_ == ROW_SETUP) { p_.say(Toast::NothingToClear); return; }
    Project& pj = p_.project();
    const int view = row_ == ROW_SEND_A ? slotView(pj, 0) : row_ == ROW_SEND_B ? slotView(pj, 1) : row_ == ROW_INSERT ? FX_AMP : row_ == ROW_MIX ? FX_PUNCH : FX_COMP;   // (DUCK: COMP's values past its knobs)
    FxSettings def;
    defaultFx(def);
    const int part = partOf(view), from = row_ == ROW_DUCK ? kFxParams : 0, n = row_ == ROW_DUCK ? kCompValues - kFxParams : fxCount(view);
    int16_t* v = fxValues(pj.fx, view, part);
    const int16_t* d = fxValues(def, view, part);
    bool same = true;
    for (int i = from; i < from + n; ++i) same = same && v[i] == d[i];
    if (same) { p_.say(Toast::AlreadyDefaults); return; }
    const char* const name = row_ == ROW_DUCK ? rowName(row_) : fxViewName(view);
    Str<40> lab;
    lab.add(name).add(" RESET");
    p_.undoing().name(lab.c_str());
    {   // the effects read these in the audio interrupt: all of them change together
        const AudioHold hold(p_.engine());
        for (int i = from; i < from + n; ++i) v[i] = d[i];
    }
    if (view == FX_AMP) p_.say(Toast::AmpReset, p_.ps.sel + 1);
    else p_.say(Toast::FxReset, name);
}

void FxMode::entered() {
    if (p_.ps.lockOn) face_ = DESK;   // a step's lock opens on the desk; ◁ ▷ reach SLOTS, whose knobs lock too
    announce();
}

void FxMode::announce() {
    if (face_ == DESK) p_.say(Toast::Desk);
    else p_.say(Toast::Name, rowName(row_));

    p_.dirty();
}

}  // namespace app
