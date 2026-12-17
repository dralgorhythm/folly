#include "app/modes/FxMode.h"

#include "app/Panel.h"

namespace app {

#define DOT " \xC2\xB7 "      // " · "
#define RING "\xE2\x97\x8B"  // "○", the CLEAR key as it is printed

void FxMode::bindings(Bind b[8]) const {
    if (view_ == FX_SENDS) { setBind(b, 0, B::FxPart); for (int i = 0; i < kSendsUsed; ++i) setBind(b, 1 + i, B::FxParam, i); return; }
    for (int i = 0; i < kFxParams; ++i) setBind(b, i, B::FxParam, i);
}

void FxMode::fix() {
    if (!(p_.ps.lockOn && p_.ps.mode == Mode::Fx)) return;
    p_.ps.part = p_.pattern().lanes[p_.ps.lockLane].part;
    if (view_ != FX_SENDS && view_ != FX_AMP) view_ = FX_SENDS;
}

// whether any part sends to effect `e` (0 delay, 1 reverb, 2 chorus) in the project's own settings
bool FxMode::sendUsedElsewhere(int e) const {
    for (int p = 0; p < kParts; ++p) if (p_.pj_.fx.send[p][e] > 0) return true;
    return false;
}

bool FxMode::describe(const Bind& bd, int, Cell& c) {
    const Project& pj = p_.pj_;
    switch (bd.id) {
        case B::FxPart:
            c.label.add("PART"); c.value.add(kPartName[p_.ps.part]).add(p_.isSamplerPart(p_.ps.part) ? " SAMPLER" : " SYNTH"); c.col = kPartHex[p_.ps.part];
            c.dis = p_.ps.lockOn;
            if (c.dis) c.disabledMsg = "A STEP LOCK IS FOR THE LANE'S OWN PART";
            return true;
        case B::FxParam: {
            const FxParamDef& d = fxDef(view_, bd.arg);
            const int fp = p_.ps.lockOn ? p_.pattern().lanes[p_.ps.lockLane].part : p_.ps.part;   // a step's lock is for its lane's part
            const int16_t* vals = fxValues(pj.fx, view_, fp);
            Step* lk = p_.lockStep();
            const int lkey = fxLockKey(view_, bd.arg);
            const bool locked = lk && lkey >= 0 && lk->hasLock((uint8_t)lkey);
            const int v = locked ? lk->lockValue((uint8_t)lkey, 0) : vals[bd.arg];
            c.label.add(d.name);
            formatFx(c.value, d, v);
            c.bar = d.list ? (d.nList > 1 ? (float)v / (float)(d.nList - 1) : 0.0f) : v / 127.0f;
            if (view_ == FX_AMP) c.col = kPartHex[fp];
            c.lock = locked;
            if (lk && lkey < 0) { c.dis = true; c.disabledMsg = "ONLY SENDS AND AMP KNOBS CAN BE LOCKED" DOT "THE REST IS SHARED"; }   // a lock holds only a part's sends and amp knobs
            if (lk && view_ == FX_AMP && vals[0] == 0) { c.dis = true; c.disabledMsg = "THE AMP IS OFF" DOT "SET ITS MODEL FIRST"; }    // an amp that is off has nothing to lock
            // the delay's TIME only counts when MODE is FREE: otherwise the tempo sets it (turning it says why nothing happens)
            if (view_ == FX_DELAY && bd.arg == 1 && vals[0] != 0) {
                c.dis = true;
                c.disabledMsg = "TIME FOLLOWS THE TEMPO" DOT "SET MODE TO FREE TO USE IT";
                c.value.clear();
                c.value.fixed(delayMs(vals[0], vals[1], pj.bpm), 0).add(" ms");
            }
            return true;
        }
        default: return false;
    }
}

bool FxMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    const int arg = bd.arg;
    switch (bd.id) {
        case B::FxPart:
            p_.ps.part = clampi(p_.ps.part + sg, 0, kParts - 1);
            for (int i = 0; i < kLanes; ++i) if (p_.pattern().lanes[i].part == p_.ps.part) { p_.ps.sel = i; break; }
            return true;
        case B::FxParam: {
            Project& pj = p_.pj_;
            const FxParamDef& fd = fxDef(view_, arg);
            const int hi = fxMax(fd);
            const int step = (fd.list || hi <= 24) ? sg : d;
            if (Step* lk = p_.lockStep()) {   // the step's own: held for the step, then the part's value is back
                const int lkey = fxLockKey(view_, arg);
                if (lkey < 0) return true;
                const int fp = p_.pattern().lanes[p_.ps.lockLane].part;
                const int16_t* base = fxValues(pj.fx, view_, fp);
                const bool first = !lk->hasLock((uint8_t)lkey);
                const int val = lk->lockValue((uint8_t)lkey, base[arg]);
                if (!lk->setLock((uint8_t)lkey, (int16_t)clampi(val + step, 0, hi))) p_.say("A STEP HOLDS 8 LOCKS");
                else if (first && view_ == FX_SENDS && !sendUsedElsewhere(arg)) p_.say("NOTHING ELSE SENDS TO THIS EFFECT" DOT "ITS CPU IS NOT IN THE BUDGET");
                p_.ps.lockEdited = true;
                return true;
            }
            int16_t* vals = fxValues(pj.fx, view_, p_.ps.part);
            vals[arg] = (int16_t)clampi(vals[arg] + step, 0, hi);
            return true;
        }
        default: return false;
    }
}

bool FxMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != B::FxPart) return false;
    value = p_.ps.part; lo = 0; hi = kParts - 1;
    return true;
}

bool FxMode::gap(const Bind& bd, float& g) const {
    if (bd.id != B::FxParam) return false;
    const FxParamDef& d = fxDef(view_, bd.arg);
    g = d.list && d.nList > 1 ? 1.0f / (float)(d.nList - 1) : 0.0f;
    return true;
}

// The bar describe() sets on an FX PARAM knob, without building the cell (Ui::knobPlace). Must track describe() above.
float FxMode::bar(const Bind& bd) const {
    if (bd.id != B::FxParam) return -1.0f;
    const FxParamDef& d = fxDef(view_, bd.arg);
    const int fp = p_.ps.lockOn ? p_.pattern().lanes[p_.ps.lockLane].part : p_.ps.part;
    const int16_t* vals = fxValues(p_.pj_.fx, view_, fp);
    Step* lk = p_.lockStep();
    const int lkey = fxLockKey(view_, bd.arg);
    const int v = (lk && lkey >= 0 && lk->hasLock((uint8_t)lkey)) ? lk->lockValue((uint8_t)lkey, 0) : vals[bd.arg];
    return d.list ? (d.nList > 1 ? (float)v / (float)(d.nList - 1) : 0.0f) : v / 127.0f;
}

// FX has no lane work of its own: ADD, COPY, PASTE and OK do nothing here. UP and DOWN walk the views, CLEAR resets the one on show.
bool FxMode::key(Key k) {
    switch (k) {
        case Key::Spare: cycleView(); return true;
        case Key::Up: case Key::Down: {
            if (p_.ps.lockOn) view_ = view_ == FX_SENDS ? FX_AMP : FX_SENDS;   // a lock: only SENDS and AMP
            else view_ = clampi(view_ + (k == Key::Up ? -1 : 1), 0, FX_VIEWS - 1);
            p_.dirty();
            return true;
        }
        case Key::PartK:
            if (!p_.ps.lockOn) return false;
            p_.say("A STEP LOCK IS FOR THE LANE'S OWN PART");
            return true;
        case Key::Ok: case Key::Add: case Key::Copy: case Key::Paste: return true;
        case Key::Clear:
            if (p_.ps.shift || p_.ps.lockOn) return false;   // (SHIFT + CLEAR is the undo; a lock clears its own)
            reset();
            return true;
        default: return false;
    }
}

// CLEAR puts the view's settings (the part's, for AMP and SENDS) back to their defaults (undoable)
void FxMode::reset() {
    Project& pj = p_.pj_;
    FxSettings def;
    defaultFx(def);
    const int n = view_ == FX_SENDS ? kSendsUsed : kFxParams;
    int16_t* v = fxValues(pj.fx, view_, p_.ps.part);
    const int16_t* d = fxValues(def, view_, p_.ps.part);
    bool same = true;
    for (int i = 0; i < n; ++i) same = same && v[i] == d[i];
    if (same) { p_.say("ALREADY AT THE DEFAULTS"); return; }
    Str<40> lab;
    lab.add(fxViewName(view_)).add(" RESET");
    p_.undo_.fxSnap(lab.c_str(), view_, p_.ps.part, v, n);   // only what the reset replaced comes back: edits made after it stay (n: SENDS has only kSends values per part)
    p_.engine_.holdAudio(true);               // the effects read these in the audio interrupt: all eight change together
    for (int i = 0; i < n; ++i) v[i] = d[i];
    p_.engine_.holdAudio(false);
    Text t;
    t.add(fxViewName(view_));
    if (view_ == FX_AMP || view_ == FX_SENDS) t.add(" PART ").add(kPartName[p_.ps.part]);
    t.add(" BACK TO DEFAULTS" DOT "SHIFT + " RING " UNDOES");
    p_.say(t.c_str());
}

// a step's lock: the views of the lane's own part, SENDS and AMP
void FxMode::lockView() {
    if (view_ != FX_SENDS && view_ != FX_AMP) view_ = FX_SENDS;
    p_.ps.part = p_.pattern().lanes[p_.ps.lockLane].part;
}

void FxMode::cycleView() {
    if (p_.ps.lockOn) {
        view_ = view_ == FX_SENDS ? FX_AMP : FX_SENDS;
        lockView();
    } else {
        view_ = (view_ + 1) % FX_VIEWS;
    }
    announce();
}

void FxMode::entered() {
    if (p_.ps.lockOn) lockView();
    announce();
}

void FxMode::announce() {
    Text t;
    t.add("FX ").num(view_ + 1).add("/").num(FX_VIEWS).add(": ").add(fxViewName(view_));
    p_.say(t.c_str());
    p_.dirty();
}

}  // namespace app
