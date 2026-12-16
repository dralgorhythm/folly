#include "app/modes/RecordMode.h"

#include "app/Ui.h"

namespace app {

void RecordMode::bindings(Bind b[8]) const {
    auto set = [&](int i, auto id, int arg = 0) { b[i] = Bind::of(id, arg); };
    set(0, B::RecSource); set(1, BD::RecGain); set(2, BD::RecCapture); set(3, BD::RecThreshold);
    set(4, BD::RecChannel); set(5, BD::RecMonitor); set(6, BD::RecStop); set(7, B::RecRoom);
}

bool RecordMode::describe(const Bind& bd, int, Cell& c) {
    const RecSettings& rs = ui_.recSess_.settings();
    const RecStatus& st = ui_.recSess_.status();
    switch (bd.id) {
        case B::RecSource: c.label.add("SOURCE"); c.value.add(rs.source ? "OUTPUT" : "LINE IN"); return true;
        case B::RecRoom: {
            c.label.add("ROOM");
            c.ro = true;
            if (st.capacity && st.state != REC_IDLE) c.value.fixed((double)(st.capacity - st.frames) / st.rate, 1).add(" s");
            else c.value.add("-");
            return true;
        }
        default: return false;
    }
}

bool RecordMode::apply(const Bind& bd, int d) {
    RecordSession& rec = ui_.recSess_;
    const int sg = signOf(d);
    switch (bd.id) {
        case B::RecSource: if (rec.status().state != REC_TAKING && rec.status().state != REC_ARMED) { rec.settings().source = sg > 0 ? 1 : 0; rec.listen(true); } return true;
        case B::RecRoom: return true;
        default: return false;
    }
}

bool RecordMode::key(Key k) {
    switch (k) {
        case Key::Rec: if (const char* m = ui_.recSess_.key(ui_.lib_.count)) ui_.say(m); return true;   // start, stop, or start over
        case Key::Ok: keepTake(true); return true;
        case Key::Add: case Key::Mute: return true;   // they act on the lane: nothing here should change the project by a slip of the finger
        case Key::Clear:
            if (ui_.shift_) return false;             // (SHIFT + CLEAR is the undo: the same everywhere)
            if (ui_.recSess_.discard()) ui_.say("TAKE DROPPED");
            return true;
        default: return false;
    }
}

void RecordMode::keepTake(bool toLane) {
    int n;
    if (!ui_.recSess_.keep(n)) return;
    Text t;
    if (n < 0) { ui_.say("THE TAKE COULD NOT BE KEPT"); return; }
    t.add(ui_.lib_.items[n].name);
    const int li = ui_.curLaneIndex();
    if (toLane && ui_.isSamplerPart(ui_.pattern().lanes[li].part)) {
        ui_.setLaneSample(li, n, false);
        t.add(" > LANE ").num(li + 1);
    } else {
        t.add(" IS IN FILE, REC");
    }
    ui_.recSess_.saveNote(t);
    ui_.say(t.c_str());
}

void RecordMode::leave() {
    if (ui_.recSess_.leaving()) keepTake(false);   // a take is never lost by walking off
    ui_.recSess_.listen(false);
}

}  // namespace app
