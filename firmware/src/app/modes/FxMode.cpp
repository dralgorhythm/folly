#include "app/modes/FxMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"

namespace app {

// A view's value i for `part`: the sends are the sound's (sendOf: DELAY and REVERB live in its COLOUR), the rest the effects' own
static int valueOf(const Project& pj, int view, int part, int i) { return view == FX_SENDS ? sendOf(pj, part, i) : fxValues(pj.fx, view, part)[i]; }
static void setValue(Project& pj, int view, int part, int i, int v) {
    if (view == FX_SENDS) setSend(pj, part, i, v);
    else fxValues(pj.fx, view, part)[i] = (int16_t)v;
}

void FxMode::bindings(Bind b[8]) const {
    if (view_ == FX_SENDS) { setBind(b, 0, FxLane); for (int i = 0; i < kSendsUsed; ++i) setBind(b, 1 + i, FxParam, i); return; }
    for (int i = 0; i < kFxParams; ++i) setBind(b, i, FxParam, i);
}

void FxMode::fix() {
    if (!(p_.ps.lockOn && p_.ps.mode == Mode::Fx)) return;
    if (view_ != FX_SENDS && view_ != FX_AMP) view_ = FX_SENDS;
}

// whether any part sends to effect `e` (0 delay, 1 reverb, 2 chorus) in the project's own settings
bool FxMode::sendUsedElsewhere(int e) const {
    return (sendsInUse(p_.project()) >> e) & 1;
}

// A knob's key in the Ground's lock pool: only the DELAY and REVERB sends lock (as the sound's COLOUR); -1 for the rest
int FxMode::lockKey(int arg) const {
    const int k = fxLockKey(view_, arg);
    return k < 0 ? -1 : p_.lockKeyFor(app::lockPage((uint8_t)k), app::lockParam((uint8_t)k));
}

bool FxMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    switch (bd.id) {
        case FxLane:
            c.label.add("LANE"); c.value.add("LANE ").num(p_.ps.sel + 1); c.col = kPartHex[p_.curSound()];
            c.dis = p_.ps.lockOn;
            if (c.dis) c.disabledMsg = "LOCKED TO ITS LANE";
            return true;
        case FxParam: {
            const FxParamDef& d = fxDef(view_, bd.arg);
            const int fp = p_.ps.lockOn ? p_.ps.lockLane : p_.curSound();   // a step's lock is for its lane's sound
            const bool lk = p_.lockPos() >= 0;
            const int lkey = lockKey(bd.arg);
            const bool locked = p_.lockHas(lkey);
            const int v = locked ? Panel::fromLock(lkey, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)lkey, 0)) : valueOf(pj, view_, fp, bd.arg);
            c.label.add(d.name);
            formatFx(c.value, d, v);
            c.bar = d.list ? (d.nList > 1 ? (float)v / (float)(d.nList - 1) : 0.0f) : v / 127.0f;
            if (view_ == FX_AMP) c.col = kPartHex[fp];
            c.lock = locked;
            if (lk && lkey < 0) { c.dis = true; c.disabledMsg = "ONLY DELAY AND REVERB SENDS LOCK" GLYPH_DOT "THE REST IS SHARED"; }   // a lock holds only a sound's DELAY and REVERB (COLOUR)
            if (lk && view_ == FX_AMP && valueOf(pj, view_, fp, 0) == 0) { c.dis = true; c.disabledMsg = "THE AMP IS OFF" GLYPH_DOT "SET ITS MODEL FIRST"; }    // an amp that is off has nothing to lock
            // the delay's TIME only counts when MODE is FREE: otherwise the tempo sets it (turning it says why nothing happens)
            if (view_ == FX_DELAY && bd.arg == 1 && pj.fx.delay[0] != 0) {
                c.dis = true;
                c.disabledMsg = "TIME FOLLOWS THE TEMPO" GLYPH_DOT "SET MODE TO FREE TO USE IT";
                c.value.clear();
                c.value.fixed(delayMs(pj.fx.delay[0], pj.fx.delay[1], pj.bpm), 0).add(" ms");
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
        case FxLane:
            p_.selectLane(clampi(p_.ps.sel + sg, 0, kLanes - 1));
            return true;
        case FxParam: {
            Project& pj = p_.project();
            const FxParamDef& fd = fxDef(view_, arg);
            const int hi = fxMax(fd);
            const int step = (fd.list || hi <= 24) ? sg : d;
            const int pos = p_.lockPos();
            if (pos >= 0) {   // the step's own: held for the step, then the sound's value is back
                const int lkey = lockKey(arg);
                if (lkey < 0) return true;
                const bool first = !p_.lockHas(lkey);
                const int val = first ? valueOf(pj, view_, p_.ps.lockLane, arg) : Panel::fromLock(lkey, lockValue(p_.pattern(), pos, (uint8_t)lkey, 0));
                bool ok;
                {
                    const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
                    ok = setLock(p_.pattern(), pos, (uint8_t)lkey, Panel::toLock(lkey, clampi(val + step, 0, hi)));
                }
                if (!ok) p_.say(Panel::lockRefusal(p_.pattern(), pos));
                else if (first && view_ == FX_SENDS && !sendUsedElsewhere(arg)) p_.say("NOTHING ELSE SENDS TO THIS EFFECT" GLYPH_DOT "ITS CPU IS NOT IN THE BUDGET");
                p_.ps.markLockEdited();
                return true;
            }
            setValue(pj, view_, p_.curSound(), arg, clampi(valueOf(pj, view_, p_.curSound(), arg) + step, 0, hi));
            return true;
        }
        default: return false;
    }
}

bool FxMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != FxLane) return false;
    value = p_.ps.sel; lo = 0; hi = kLanes - 1;
    return true;
}

bool FxMode::gap(const Bind& bd, float& g) const {
    if (bd.id != FxParam) return false;
    const FxParamDef& d = fxDef(view_, bd.arg);
    g = d.list && d.nList > 1 ? 1.0f / (float)(d.nList - 1) : 0.0f;
    return true;
}

// The bar describe() sets on an FX PARAM knob, without building the cell (Ui::knobPlace). Must track describe() above.
float FxMode::bar(const Bind& bd) const {
    if (bd.id != FxParam) return -1.0f;
    const FxParamDef& d = fxDef(view_, bd.arg);
    const int fp = p_.ps.lockOn ? p_.ps.lockLane : p_.curSound();
    const int lkey = lockKey(bd.arg);
    const int v = p_.lockHas(lkey) ? Panel::fromLock(lkey, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)lkey, 0)) : valueOf(p_.project(), view_, fp, bd.arg);
    return d.list ? (d.nList > 1 ? (float)v / (float)(d.nList - 1) : 0.0f) : v / 127.0f;
}

// FX has no lane work of its own: ADD, COPY, PASTE and OK do nothing here. UP and DOWN walk the views, CLEAR resets the one on show.
bool FxMode::key(Key k) {
    switch (k) {
        case Key::Up: case Key::Down: {
            if (p_.ps.lockOn) view_ = view_ == FX_SENDS ? FX_AMP : FX_SENDS;   // a lock: only SENDS and AMP
            else view_ = clampi(view_ + (k == Key::Up ? -1 : 1), 0, FX_VIEWS - 1);
            p_.dirty();
            return true;
        }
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
    Project& pj = p_.project();
    FxSettings def;
    defaultFx(def);
    const int n = view_ == FX_SENDS ? kSendsUsed : kFxParams;
    const int part = p_.curSound();
    int16_t v[kFxParams], d[kFxParams];   // (sends default to 0)
    for (int i = 0; i < n; ++i) { v[i] = (int16_t)valueOf(pj, view_, part, i); d[i] = view_ == FX_SENDS ? 0 : fxValues(def, view_, part)[i]; }
    bool same = true;
    for (int i = 0; i < n; ++i) same = same && v[i] == d[i];
    if (same) { p_.say("ALREADY AT THE DEFAULTS"); return; }
    Str<40> lab;
    lab.add(fxViewName(view_)).add(" RESET");
    p_.undoStack().fxSnap(lab.c_str(), view_, part, v, n);   // only what the reset replaced comes back: edits made after it stay (n: SENDS has only kSends values per part)
    {   // the effects read these in the audio interrupt: all eight change together
        const AudioHold hold(p_.engine());
        for (int i = 0; i < n; ++i) setValue(pj, view_, part, i, d[i]);
    }
    Text t;
    t.add(fxViewName(view_));
    if (view_ == FX_AMP || view_ == FX_SENDS) t.add(" LANE ").num(p_.ps.sel + 1);
    t.add(" BACK TO DEFAULTS" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    p_.say(t.c_str());
}

// a step's lock: the views of the lane's own part, SENDS and AMP
void FxMode::lockView() {
    if (view_ != FX_SENDS && view_ != FX_AMP) view_ = FX_SENDS;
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
