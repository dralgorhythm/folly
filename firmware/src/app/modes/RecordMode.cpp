#include "app/modes/RecordMode.h"

#include "app/Panel.h"
#include "app/Toasts.h"

namespace app {

void RecordMode::bindings(Bind b[8]) const {
    setBind(b, 0, RecSource); setBind(b, 1, BD::RecGain); setBind(b, 2, BD::RecCapture); setBind(b, 3, BD::RecThreshold);
    setBind(b, 4, BD::RecChannel); setBind(b, 5, BD::RecMonitor); setBind(b, 6, BD::RecStop); setBind(b, 7, RecRoom);
}

bool RecordMode::describe(const Bind& bd, int, Cell& c) const {
    const RecSettings& rs = p_.recSession().settings();
    const RecStatus& st = p_.recSession().status();
    switch (bd.id) {
        case RecSource: c.label.add("SOURCE"); c.value.add(rs.source ? "OUTPUT" : "LINE IN"); return true;
        case RecRoom: {
            c.label.add("TIME LEFT");
            c.ro = true;
            if (st.capacity && st.state != REC_IDLE) c.value.fixed((double)(st.capacity - st.frames) / st.rate, 1).add(" s");
            else c.value.add("-");
            return true;
        }
        default: return false;
    }
}

bool RecordMode::apply(const Bind& bd, int d) {
    RecordSession& rec = p_.recSession();
    const int sg = signOf(d);
    switch (bd.id) {
        case RecSource: if (rec.status().state != REC_TAKING && rec.status().state != REC_ARMED) { rec.settings().source = sg > 0 ? 1 : 0; rec.listen(true); } return true;
        case RecRoom: return true;
        default: return false;
    }
}

bool RecordMode::key(Key k) {
    switch (k) {
        case Key::Rec: if (const Toast m = p_.recSession().key(p_.samples().count); m != Toast::None) p_.say(m); return true;   // start, stop, or start over
        case Key::Ok: keepTake(true); return true;
        case Key::Add: case Key::Mute: return true;   // they act on the lane: nothing here should change the project by a slip of the finger
        case Key::Clear:
            if (p_.ps.shift) return false;             // (SHIFT + CLEAR says where UNDO is: the same everywhere)
            if (p_.recSession().discard()) p_.say(Toast::TakeDropped);
            return true;
        default: return false;
    }
}

void RecordMode::keepTake(bool toLane) {
    int n;
    if (!p_.recSession().keep(n)) return;
    if (n < 0) { p_.say(Toast::TakeNotKept); return; }
    const char* name = p_.samples().items[n].name;
    const int li = p_.curLaneIndex();
    if (toLane) {   // three bars, as the screen says: a lane with a synth on it becomes a sampler (UNDO brings the synth back)
        if (!p_.isSamplerPart(li)) p_.switchEngine(li, core::unit::Sampler);
        const int was = p_.laneSample(li);
        p_.setLaneSample(li, n);
        p_.sampleGivesRole(li, was);
    }
    if (const ToastMsg why = p_.recSession().saveNote()) p_.say(why);   // (kept in memory, not on the card: that matters more than where)
    else if (toLane) p_.say(Toast::ToLane, name, li + 1);
    else p_.say(Toast::TakeKept, name);
}

void RecordMode::leave() {
    if (p_.recSession().leaving()) keepTake(false);   // a take is never lost by walking off
    p_.recSession().listen(false);
}

}  // namespace app
