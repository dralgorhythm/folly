#include "app/modes/StepMode.h"

#include "app/Panel.h"

namespace app {

bool StepMode::trackerOn() const { return p_.ps.mode == Mode::Step && sub_ == 2; }
bool StepMode::inScaleNow() const { return scale_ && p_.project().scale > 0 && !p_.isSamplerPart(soundOf(p_.lane())); }

void StepMode::bindings(Bind b[8]) const {
    const Lane& ln = p_.lane();
    const bool smp = p_.isSamplerPart(soundOf(ln));
    if (sub_ == 2) {
        setBind(b, 0, BD::Velocity); setBind(b, 1, BD::Gate); setBind(b, 2, BD::Prob);
        setBind(b, 4, TrNote); setBind(b, 5, TrOctave);
        if (!smp) { setBind(b, 3, TrInScale); setBind(b, 6, BD::Chord); setBind(b, 7, BD::Inversion); }
        else {
            setBind(b, 6, B::StepSample);
            if (ln.smpParam(PG_SLC, SLC_MODE) != SLICE_OFF) setBind(b, 7, StepSlice);
        }
    } else if (sub_ == 1 && smp) {
        // a drum lane's second view: the sample per step (a sample lock, SMP:0)
        setBind(b, 0, B::Root, 1); setBind(b, 4, B::StepSample); setBind(b, 5, BD::Pitch); setBind(b, 6, BD::Velocity); setBind(b, 7, BD::Prob);
        if (ln.smpParam(PG_SLC, SLC_MODE) != SLICE_OFF) setBind(b, 1, StepSlice);
    } else if (sub_ == 1) {
        setBind(b, 0, BD::ArpMode); setBind(b, 1, BD::ArpRate); setBind(b, 2, BD::ArpOct); setBind(b, 3, BD::ArpGate);
        setBind(b, 4, BD::Chord); setBind(b, 5, BD::Inversion); setBind(b, 6, BD::Voicing); setBind(b, 7, BD::Strum);
    } else {
        setBind(b, 0, B::Root); setBind(b, 1, B::Length); setBind(b, 2, B::Hits); setBind(b, 3, BD::Rotate);
        setBind(b, 4, BD::Note); setBind(b, 5, BD::Velocity); setBind(b, 6, BD::Gate); setBind(b, 7, BD::Prob);
    }
}

bool StepMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    const Lane& ln = p_.lane();
    const Step& st = ln.st[p_.ps.cursor];
    const bool smp = p_.isSamplerPart(soundOf(ln));
    switch (bd.id) {
        case TrNote: {
            const int n = note();
            c.label.add(smp ? "PITCH" : "NOTE");
            c.value.sgn(n);
            if (smp) c.value.add(" st");
            else noteName(c.dest, clampi(scaleNote(ln.root + n, pj.key, pj.scale), 0, 127));   // (what plays: a high root and +24 run out of notes)
            c.warn = stop_ != 0;
            return true;
        }
        case TrOctave: {
            const int n = note();
            c.label.add("OCTAVE");
            if (smp) c.value.sgn(n / 12);
            else c.value.num(floorDiv(clampi(scaleNote(ln.root + n, pj.key, pj.scale), 0, 127), 12) - 1);
            c.warn = stop_ != 0;
            return true;
        }
        case TrInScale: c.label.add("IN SCALE"); c.value.add(inScaleNow() ? "ON" : "OFF"); c.idleExempt = true; c.dis = pj.scale == 0; if (c.dis) c.disabledMsg = "SET A KEY AND SCALE ON THE PROJECT SCREEN FIRST"; return true;   // a lane setting: lit even on an empty step
        case B::StepSample:
            p_.browser().cell(p_.pickFor(Panel::PickStep), c);
            c.col = kPartHex[soundOf(ln)];
            return true;
        case StepSlice: {
            const int own = st.lockValue(lockKey(PG_SLC, SLC_SLICE), 0);
            c.label.add("STEP SLICE");
            if (own > 0) c.value.num(own); else c.value.add("AUTO");
            c.lock = own > 0;
            c.col = kPartHex[soundOf(ln)];
            return true;
        }
        default: return false;
    }
}

bool StepMode::apply(const Bind& bd, int d) {
    Lane& ln = p_.lane();
    Step& st = ln.st[p_.ps.cursor];
    const int sg = signOf(d);
    switch (bd.id) {
        case TrNote: move(d, false); return true;
        case TrOctave: move(sg, true); return true;
        case TrInScale: scale_ = d > 0; return true;
        case B::StepSample: p_.pickTurn(p_.pickFor(Panel::PickStep), sg); return true;
        case StepSlice: {
            const uint8_t key = lockKey(PG_SLC, SLC_SLICE);
            const SliceMap* m = findSlices(p_.project(), st.lockValue(lockKey(PG_SMP, 0), ln.sample()));
            const int v = clampi(st.lockValue(key, 0) + sg, 0, m ? m->count : kSlices);
            if (v == 0) st.removeLock(key);
            else if (!st.setLock(key, (int16_t)v)) p_.say("A STEP HOLDS 8 LOCKS");
            else if (m) p_.previewer().auditionSlice(m->sample, v - 1);
            p_.ps.markLockEdited();
            return true;
        }
        default: return false;
    }
}

bool StepMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Lane& ln = p_.lane();
    const Step& st = ln.st[p_.ps.cursor];
    switch (bd.id) {
        case TrNote: case TrOctave: value = note(); lo = lim::kNote.lo; hi = lim::kNote.hi; return true;
        case TrInScale: value = scale_ ? 1 : 0; lo = 0; hi = 1; return true;
        case StepSlice: {
            const SliceMap* m = findSlices(p_.project(), st.lockValue(lockKey(PG_SMP, 0), ln.sample()));
            value = st.lockValue(lockKey(PG_SLC, SLC_SLICE), 0); lo = 0; hi = m ? m->count : kSlices;
            return true;
        }
        default: return false;
    }
}

bool StepMode::gap(const Bind& bd, float& g) const {
    switch (bd.id) {
        case TrOctave: g = 0.25f; return true;   // (twelve of the 48)
        case B::StepSample: {
            const int s = p_.samples().catSize(p_.browser().folder(p_.pickFor(Panel::PickStep)));
            g = s > 1 ? 1.0f / (float)(s - 1) : 0.0f;   // stops at 1/(s-1), as the same browser knob elsewhere (Ui B::Root, SoundMode B::Param/Sample)
            return true;
        }
        default: return false;
    }
}

// The bar describe() sets on the STEP SAMPLE knob, without building the cell (Ui::knobPlace). The tracker's note/slice knobs have no bar (they use place()).
float StepMode::bar(const Bind& bd) const {
    return bd.id == B::StepSample ? p_.browser().bar(p_.pickFor(Panel::PickStep)) : -1.0f;
}

// the tracker's keys first (there a key is a row or a lane); then the view key again, and the cursor along the lane's steps
bool StepMode::key(Key k) {
    if (trackerOn() && trackerKey(k)) return true;
    switch (k) {
        case Key::StepK: cycleView(); return true;
        case Key::Ok: { Step& st = p_.lane().st[p_.ps.cursor]; st.ov = !st.ov; p_.dirty(); return true; }   // (the tracker's OK is trackerKey's)
        case Key::Left: p_.ps.cursor = (p_.ps.cursor + p_.lane().n - 1) % p_.lane().n; p_.ps.stepPage = p_.ps.cursor / 8; p_.dirty(); return true;
        case Key::Right: p_.ps.cursor = (p_.ps.cursor + 1) % p_.lane().n; p_.ps.stepPage = p_.ps.cursor / 8; p_.dirty(); return true;
        default: return false;
    }
}

void StepMode::cycleView() {
    sub_ = (sub_ + 1) % 3;
    if (sub_ == 2) enter();
    p_.say(sub_ == 2 ? "STEP 3/3: TRACKER" : sub_ ? (p_.isSamplerPart(soundOf(p_.lane())) ? "STEP 2/3: SAMPLE PER STEP" : "STEP 2/3: CHORD AND ARP") : "STEP 1/3: NOTE DATA");
}

}  // namespace app
