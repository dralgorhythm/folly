#include "app/modes/StepMode.h"

#include "app/Ui.h"

namespace app {

void StepMode::bindings(Bind b[8]) const {
    const Lane& ln = ui_.lane();
    const bool smp = ui_.isSamplerPart(ln.part);
    auto set = [&](int i, B id, int arg = 0) { b[i].id = id; b[i].arg = (int8_t)arg; };
    if (sub_ == 2) {
        set(0, B::Velocity); set(1, B::GateB); set(2, B::Prob);
        set(4, B::TrNote); set(5, B::TrOctave);
        if (!smp) { set(3, B::TrInScale); set(6, B::ChordB); set(7, B::Inv); }
        else {
            set(6, B::StepSample);
            if (ln.smpParam(PG_SLC, SLC_MODE) != SLICE_OFF) set(7, B::StepSlice);
        }
    } else if (sub_ == 1 && smp) {
        // a drum lane's second view: the sample per step (a sample lock, SMP:0)
        set(0, B::Root, 1); set(4, B::StepSample); set(5, B::Pitch); set(6, B::Velocity); set(7, B::Prob);
        if (ln.smpParam(PG_SLC, SLC_MODE) != SLICE_OFF) set(1, B::StepSlice);
    } else if (sub_ == 1) {
        set(0, B::ArpB); set(1, B::ArpRate); set(2, B::ArpOct); set(3, B::ArpGate);
        set(4, B::ChordB); set(5, B::Inv); set(6, B::Voicing); set(7, B::Strum);
    } else {
        set(0, B::Root); set(1, B::Length); set(2, B::Hits); set(3, B::Rotate);
        set(4, B::Note); set(5, B::Velocity); set(6, B::GateB); set(7, B::Prob);
    }
}

bool StepMode::describe(const Bind& bd, int, Cell& c) {
    const Project& pj = ui_.pj_;
    const Lane& ln = ui_.lane();
    const Step& st = ln.st[ui_.cursor_];
    const bool smp = ui_.isSamplerPart(ln.part);
    switch (bd.id) {
        case B::Rotate: c.label.add("ROTATE"); c.value.num(ln.r); return true;
        case B::Note:
            c.label.add(smp ? "PITCH" : "NOTE");
            c.value.sgn(st.note);
            if (smp) c.value.add(" st");
            else noteName(c.dest, scaleNote(ln.root + st.note, pj.key, pj.scale));
            return true;
        case B::Pitch: c.label.add("PITCH"); c.value.sgn(st.note); return true;
        case B::TrNote: {
            const int n = note();
            c.label.add(smp ? "PITCH" : "NOTE");
            c.value.sgn(n);
            if (smp) c.value.add(" st");
            else noteName(c.dest, clampi(scaleNote(ln.root + n, pj.key, pj.scale), 0, 127));   // (what plays: a high root and +24 run out of notes)
            c.warn = stop_ != 0;
            return true;
        }
        case B::TrOctave: {
            const int n = note();
            c.label.add("OCTAVE");
            if (smp) c.value.sgn(n / 12);
            else c.value.num(floorDiv(clampi(scaleNote(ln.root + n, pj.key, pj.scale), 0, 127), 12) - 1);
            c.warn = stop_ != 0;
            return true;
        }
        case B::TrInScale: c.label.add("IN SCALE"); c.value.add(ui_.inScale() ? "ON" : "OFF"); c.dis = pj.scale == 0; return true;
        case B::Velocity: c.label.add("VELOCITY"); c.value.num(st.vel); c.bar = st.vel / 127.0f; return true;
        case B::GateB: c.label.add("GATE"); c.value.fixed(st.gate / 32.0, 2); c.bar = st.gate / 127.0f; return true;
        case B::Prob: c.label.add("PROB"); c.value.num(st.prob).ch('%'); c.bar = st.prob / 100.0f; return true;
        case B::StepSample:
            ui_.browser_.cell(ui_.pickFor(Ui::PickStep), c);
            c.col = kPartHex[ln.part];
            return true;
        case B::StepSlice: {
            const int own = st.lockValue(lockKey(PG_SLC, SLC_SLICE), 0);
            c.label.add("STEP SLICE");
            if (own > 0) c.value.num(own); else c.value.add("AUTO");
            c.lock = own > 0;
            c.col = kPartHex[ln.part];
            return true;
        }
        case B::ArpB: c.label.add("ARP"); c.value.add(kArpModes[ln.arp.mode]); return true;
        case B::ArpRate: c.label.add("ARP RATE"); c.value.ch('x').num(kArpRates[ln.arp.rate]); c.dis = ln.arp.mode == 0; return true;
        case B::ArpOct: c.label.add("ARP OCT"); c.value.num(ln.arp.oct); c.dis = ln.arp.mode == 0; return true;
        case B::ArpGate: c.label.add("ARP GATE"); c.value.num(ln.arp.gate).ch('%'); c.bar = ln.arp.gate / 100.0f; c.dis = ln.arp.mode == 0; return true;
        case B::ChordB: c.label.add("CHORD"); c.value.add(kChords[st.chord].name); return true;
        case B::Inv: c.label.add("INVERSION"); c.value.num(st.inv); c.dis = st.chord == 0; return true;
        case B::Voicing: c.label.add("VOICING"); c.value.add(st.spread ? "OPEN" : "CLOSE"); c.dis = st.chord == 0; return true;
        case B::Strum:
            c.label.add("STRUM"); c.value.num(st.strum).add(" ms"); c.bar = st.strum / 120.0f;
            c.dis = st.chord == 0 || ln.arp.mode > 0;
            return true;
        default: return false;
    }
}

bool StepMode::apply(const Bind& bd, int d) {
    Lane& ln = ui_.lane();
    Step& st = ln.st[ui_.cursor_];
    const int sg = signOf(d);
    switch (bd.id) {
        case B::Rotate: ln.r = (uint8_t)mod(ln.r + sg, ln.n); return true;
        case B::Note:
        case B::Pitch: st.note = (int8_t)clampi(st.note + sg, -24, 24); return true;
        case B::TrNote: move(d, false); return true;
        case B::TrOctave: move(sg, true); return true;
        case B::TrInScale: scale_ = d > 0; return true;
        case B::Velocity: st.vel = (uint8_t)clampi(st.vel + d, 1, 127); return true;
        case B::GateB: st.gate = (uint8_t)clampi(st.gate + d, 1, 127); return true;
        case B::Prob: st.prob = (uint8_t)clampi(st.prob + d, 0, 100); return true;
        case B::StepSample: ui_.pickTurn(ui_.pickFor(Ui::PickStep), sg); return true;
        case B::StepSlice: {
            const uint8_t key = lockKey(PG_SLC, SLC_SLICE);
            const SliceMap* m = findSlices(ui_.pj_, st.lockValue(lockKey(PG_SMP, 0), ln.sample()));
            const int v = clampi(st.lockValue(key, 0) + sg, 0, m ? m->count : kSlices);
            if (v == 0) st.removeLock(key);
            else if (!st.setLock(key, (int16_t)v)) ui_.say("A STEP HOLDS 8 LOCKS");
            else if (m) ui_.preview_.auditionSlice(m->sample, v - 1);
            ui_.lockEdited_ = true;
            return true;
        }
        case B::ArpB: ln.arp.mode = (uint8_t)clampi(ln.arp.mode + sg, 0, kArpModeCount - 1); return true;
        case B::ArpRate: ln.arp.rate = (uint8_t)clampi(ln.arp.rate + sg, 0, kArpRateCount - 1); return true;
        case B::ArpOct: ln.arp.oct = (uint8_t)clampi(ln.arp.oct + sg, 1, 4); return true;
        case B::ArpGate: ln.arp.gate = (uint8_t)clampi(ln.arp.gate + d, 5, 100); return true;
        case B::ChordB: st.chord = (uint8_t)clampi(st.chord + sg, 0, kChordCount - 1); return true;
        case B::Inv: st.inv = (uint8_t)clampi(st.inv + sg, 0, 3); return true;
        case B::Voicing: st.spread = d > 0 ? 1 : 0; return true;
        case B::Strum: st.strum = (uint8_t)clampi(st.strum + sg * 4, 0, 120); return true;
        default: return false;
    }
}

bool StepMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Lane& ln = ui_.lane();
    const Step& st = ln.st[ui_.cursor_];
    switch (bd.id) {
        case B::Rotate: value = ln.r; lo = 0; hi = ln.n - 1; return true;
        case B::Note: case B::Pitch: value = st.note; lo = -24; hi = 24; return true;
        case B::TrNote: case B::TrOctave: value = note(); lo = -24; hi = 24; return true;
        case B::TrInScale: value = scale_ ? 1 : 0; lo = 0; hi = 1; return true;
        case B::StepSlice: {
            const SliceMap* m = findSlices(ui_.pj_, st.lockValue(lockKey(PG_SMP, 0), ln.sample()));
            value = st.lockValue(lockKey(PG_SLC, SLC_SLICE), 0); lo = 0; hi = m ? m->count : kSlices;
            return true;
        }
        case B::ArpB: value = ln.arp.mode; lo = 0; hi = kArpModeCount - 1; return true;
        case B::ArpRate: value = ln.arp.rate; lo = 0; hi = kArpRateCount - 1; return true;
        case B::ArpOct: value = ln.arp.oct; lo = 1; hi = 4; return true;
        case B::ChordB: value = st.chord; lo = 0; hi = kChordCount - 1; return true;
        case B::Inv: value = st.inv; lo = 0; hi = 3; return true;
        case B::Voicing: value = st.spread ? 1 : 0; lo = 0; hi = 1; return true;
        default: return false;
    }
}

bool StepMode::gap(const Bind& bd, float& g) const {
    switch (bd.id) {
        case B::TrOctave: g = 0.25f; return true;   // (twelve of the 48)
        case B::StepSample: {
            const int s = ui_.lib_.catSize(ui_.browser_.folder(ui_.pickFor(Ui::PickStep)));
            g = s > 0 ? 1.0f / (float)s : 0.0f;
            return true;
        }
        default: return false;
    }
}

// the tracker's keys first (there a key is a row or a lane); then the view key again, and the cursor along the lane's steps
bool StepMode::key(Key k) {
    if (ui_.tracker() && trackerKey(k)) return true;
    switch (k) {
        case Key::StepK: cycleView(); return true;
        case Key::Ok: { Step& st = ui_.lane().st[ui_.cursor_]; st.ov = !st.ov; ui_.dirty(); return true; }   // (the tracker's OK is trackerKey's)
        case Key::Left: ui_.cursor_ = (ui_.cursor_ + ui_.lane().n - 1) % ui_.lane().n; ui_.stepPage_ = ui_.cursor_ / 8; ui_.dirty(); return true;
        case Key::Right: ui_.cursor_ = (ui_.cursor_ + 1) % ui_.lane().n; ui_.stepPage_ = ui_.cursor_ / 8; ui_.dirty(); return true;
        default: return false;
    }
}

void StepMode::cycleView() {
    sub_ = (sub_ + 1) % 3;
    if (sub_ == 2) enter();
    ui_.say(sub_ == 2 ? "STEP 3/3: TRACKER" : sub_ ? (ui_.isSamplerPart(ui_.lane().part) ? "STEP 2/3: SAMPLE PER STEP" : "STEP 2/3: CHORD AND ARP") : "STEP 1/3: NOTE DATA");
}

}  // namespace app
