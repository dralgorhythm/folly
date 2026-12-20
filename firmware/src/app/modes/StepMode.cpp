#include "app/modes/StepMode.h"

#include "app/Panel.h"

namespace app {

bool StepMode::trackerOn() const { return p_.ps.mode == Mode::Step && sub_ == 2; }
bool StepMode::inScaleNow() const { return scale_ && p_.project().scale > 0 && !p_.isSamplerPart(p_.ps.sel); }

void StepMode::bindings(Bind b[8]) const {
    const bool smp = p_.isSamplerPart(p_.ps.sel);
    const bool sliced = smp && p_.soundValue(p_.ps.sel, PG_SLC, SLC_MODE) != SLICE_OFF;
    if (sub_ == 2) {
        setBind(b, 0, BD::Velocity); setBind(b, 1, BD::Gate); setBind(b, 2, BD::Prob);
        setBind(b, 4, TrNote); setBind(b, 5, TrOctave);
        if (!smp) { setBind(b, 3, TrInScale); setBind(b, 6, BD::Chord); setBind(b, 7, BD::Inversion); }
        else {
            setBind(b, 6, B::StepSample);
            if (sliced) setBind(b, 7, StepSlice);
        }
    } else if (sub_ == 1 && smp) {
        // a drum lane's second view: the sample per step (a sample lock, SMP:0)
        setBind(b, 0, B::Root, 1); setBind(b, 4, B::StepSample); setBind(b, 5, BD::Pitch); setBind(b, 6, BD::Velocity); setBind(b, 7, BD::Prob);
        if (sliced) setBind(b, 1, StepSlice);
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
    const LaneHead& ln = p_.lane();
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    const bool smp = p_.isSamplerPart(p_.ps.sel);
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
            c.col = kPartHex[p_.ps.sel];
            return true;
        case StepSlice: {
            const int own = lockValue(p_.pattern(), pos, (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE), 0);
            c.label.add("STEP SLICE");
            if (own > 0) c.value.num(own); else c.value.add("AUTO");
            c.lock = own > 0;
            c.col = kPartHex[p_.ps.sel];
            return true;
        }
        default: return false;
    }
}

bool StepMode::apply(const Bind& bd, int d) {
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    Ground& g = p_.pattern();
    const int sg = signOf(d);
    switch (bd.id) {
        case TrNote: move(d, false); return true;
        case TrOctave: move(sg, true); return true;
        case TrInScale: scale_ = d > 0; return true;
        case B::StepSample: p_.pickTurn(p_.pickFor(Panel::PickStep), sg); return true;
        case StepSlice: {
            const uint8_t key = (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE);
            const SliceMap* m = findSlices(p_.project(), lockValue(g, pos, Panel::kSampleKey, (int16_t)p_.laneSample(p_.ps.sel)));
            const int v = clampi(lockValue(g, pos, key, 0) + sg, 0, m ? m->count : kSlices);
            bool ok = true;
            {
                const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
                if (v == 0) removeLock(g, pos, key);
                else ok = setLock(g, pos, key, (int16_t)v);
            }
            if (!ok) p_.say(Panel::lockRefusal(g, pos));
            else if (v && m) p_.previewer().auditionSlice(m->sample, v - 1);
            p_.ps.markLockEdited();
            return true;
        }
        default: return false;
    }
}

bool StepMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    const Ground& g = p_.pattern();
    switch (bd.id) {
        case TrNote: case TrOctave: value = note(); lo = lim::kNote.lo; hi = lim::kNote.hi; return true;
        case TrInScale: value = scale_ ? 1 : 0; lo = 0; hi = 1; return true;
        case StepSlice: {
            const SliceMap* m = findSlices(p_.project(), lockValue(g, pos, Panel::kSampleKey, (int16_t)p_.laneSample(p_.ps.sel)));
            value = lockValue(g, pos, (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE), 0); lo = 0; hi = m ? m->count : kSlices;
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

// the tracker's keys first (there UP and DOWN are rows); then OK toggles the cursor's step, SHIFT + an arrow moves the cursor. The arrows alone are the faces (Ui::stepFace)
bool StepMode::key(Key k) {
    if (trackerOn() && trackerKey(k)) return true;
    switch (k) {
        case Key::Ok: p_.step(p_.ps.sel, p_.ps.cursor).flags ^= kStepOn; p_.dirty(); return true;   // (the tracker's OK is trackerKey's)
        case Key::Left: case Key::Right: {   // SHIFT + an arrow: the cursor along the lane's steps (the arrows alone are the faces)
            if (!p_.ps.shift) return false;
            const int n = p_.lane().len;
            p_.ps.cursor = (p_.ps.cursor + (k == Key::Right ? 1 : n - 1)) % n;
            p_.ps.stepPage = p_.ps.cursor / 8;
            p_.dirty();
            return true;
        }
        default: return false;
    }
}

// The faces in the panel map's order (Views.cpp): STEPS, TRACKER, CHORD (a sampler lane: SAMPLES). sub_ keeps its old numbers (the web state reads them).
void StepMode::setFace(int f) {
    sub_ = f == 0 ? 0 : f == 1 ? 2 : 1;
    if (sub_ == 2) enter();
    p_.dirty();
}

}  // namespace app
