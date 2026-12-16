#include "app/Ui.h"
#include "app/modes/StepMode.h"

// The tracker: STEP's third view. It is a second way into the same steps, so nothing here is new data: the row is a place on screen, the step it stands for is row % lane length,
// and an edit is an edit of Step, as the other two views make it. StepMode::key and Ui only call in here at the few places a key or a knob behaves differently. docs/TRACKER.md says why it is as it is.
namespace app {

#define DOT " \xC2\xB7 "      // " · "
#define RING "\xE2\x97\x8B"  // "○", the CLEAR key as it is printed

constexpr int kNoteLimit = 24;   // a step's note against the lane's root: what Step and the file hold, as on the NOTE knob

int StepMode::note() const {
    const Lane& l = ui_.lane();
    return trig(l, ui_.cursor_, false) ? l.st[ui_.cursor_].note : last_[ui_.sel_];
}

void StepMode::sample(Text& name, Text& folder, bool& pending) const {
    pending = false;
    if (!ui_.lib_.count) { name.add("?"); return; }
    const Ui::Pick p = ui_.pickAt(ui_.sel_, ui_.cursor_);
    // a step with no sample of its own plays the lane's; pending, as on the knob's cell: the folder knob is elsewhere and the next turn takes what is shown
    const int own = p.own, cat = ui_.browser_.folder(p), ls = p.laneSample;
    pending = own < 0 ? ui_.lib_.items[ls].cat != cat : ui_.browser_.moved(p);
    const int s = pending ? ui_.browser_.shown(p) : own < 0 ? ls : own;
    name.add(ui_.lib_.items[s].name);
    folder.add(ui_.lib_.cats[cat]).ch(' ').num(ui_.lib_.catPlace(s) + 1).ch('/').num(ui_.lib_.catSize(cat));
}

void StepMode::fix() {
    if (!ui_.tracker()) {   // left the view, by any way there is
        close();
        if (ui_.held_.tracker) ui_.held_.on = false;   // (elsewhere its key would tap a step on letting go)
        return;
    }
    const Lane& l = ui_.lane();
    const int rows = ui_.trackerRows();
    if (row_ >= rows) row_ = rows > 0 ? rows - 1 : 0;
    ui_.cursor_ = l.n ? row_ % l.n : 0;
    ui_.stepPage_ = ui_.cursor_ / 8;   // (the other two views come back on this step)
    if (pop_ && (popRow_ != row_ || popLane_ != ui_.sel_ || popPat_ != ui_.tp_.pat)) close();   // it closes when you move on
    if (ui_.held_.on && (ui_.held_.idx != ui_.cursor_ || (ui_.held_.tracker && ui_.held_.i != ui_.sel_))) ui_.held_.on = false;      // a key held on a cell that has gone (a pattern switched under it)
    if (ui_.lockOn_ && ui_.lockLane_ != ui_.sel_) ui_.lockOn_ = false;                                                               // (PART moves the lane without selectLane)
}

void StepMode::close() {
    if (pop_) ui_.dirty();
    pop_ = false;
    run_ = false;
    stop_ = 0;
}

void StepMode::enter() {
    const Lane& l = ui_.lane();
    if (!l.n || row_ % l.n != ui_.cursor_) row_ = ui_.cursor_;
    fix();
}

void StepMode::open() {
    pop_ = true;
    popRow_ = row_;
    popLane_ = ui_.sel_;
    popPat_ = ui_.tp_.pat;
    ui_.dirty();
}

// One undo for a run of edits: as long as the popover stays open on this step, undo goes back to before the first of them.
void StepMode::snap(const char* label, bool fresh) {
    ui_.undo_.stepSnap(label, ui_.tp_.pat, ui_.sel_, ui_.cursor_, ui_.lane().st[ui_.cursor_], fresh);
}

// Every edit starts here: an empty step gets the lane's last note and is switched on, the way a tap switches it (Step.ov), over a rhythm or not.
Step& StepMode::begin() {
    Lane& l = ui_.lane();
    Step& st = l.st[ui_.cursor_];
    Str<40> lab;
    lab.add("EDIT OF STEP ").num(ui_.cursor_ + 1);
    snap(lab.c_str(), !run_);
    run_ = true;
    if (!trig(l, ui_.cursor_, false)) {
        st.note = last_[ui_.sel_];     // first: the sequencer may read the step as soon as it is on
        st.ov = !st.ov;
    }
    open();
    stop_ = 0;
    return st;
}

// The next note of the scale that is not the one playing now: a note outside the scale plays as its neighbour, so going to that neighbour would change nothing you can hear.
static int nextInScale(const Project& pj, int root, int note, int dir) {
    const int now = scaleNote(root + note, pj.key, pj.scale);
    for (int n = note + dir; n >= -kNoteLimit && n <= kNoteLimit; n += dir)
        if (root + n != now && scaleNote(root + n, pj.key, pj.scale) == root + n) return n;
    return note;
}

// `d`: semitones (with IN SCALE, notes of the scale), or with `octave` octaves. An octave that would leave the limit stays where it is: stopping at the limit would change the note.
void StepMode::move(int d, bool octave) {
    Step& st = begin();
    const int root = ui_.lane().root, dir = signOf(d);
    int n = st.note;
    if (octave) {
        if (n + d * 12 >= -kNoteLimit && n + d * 12 <= kNoteLimit) n += d * 12;
        else stop_ = (int8_t)dir;
    } else if (ui_.inScale()) {
        for (int k = d < 0 ? -d : d; k > 0; --k) {
            const int to = nextInScale(ui_.pj_, root, n, dir);
            if (to == n) { stop_ = (int8_t)dir; break; }
            n = to;
        }
    } else {
        if (n + d < -kNoteLimit || n + d > kNoteLimit) stop_ = (int8_t)dir;
        n = clampi(n + d, -kNoteLimit, kNoteLimit);
    }
    st.note = (int8_t)n;
    last_[ui_.sel_] = (int8_t)n;
    ui_.dirty();
}

// The keys around OK move the cursor, or with OK down the note. OK itself acts when it comes up: only then is it known to be a tap. Any other key or a knob while it is down makes it no tap
// (Ui::keyDown, Ui::turn, layerDown).
bool StepMode::trackerKey(Key k) {
    if (k == Key::Ok) {
        okDown_ = true;
        okUsed_ = false;
        return true;
    }
    const bool rows = k == Key::Up || k == Key::Down, lanes = k == Key::Left || k == Key::Right;
    if (!rows && !lanes) return false;
    const int dir = k == Key::Down || k == Key::Right ? 1 : -1;
    if (okDown_) {
        move(rows ? -dir : dir, rows);   // up is up an octave
        return true;
    }
    ui_.held_.on = false;   // a layer key held belongs to the cell it was pressed on
    if (lanes) ui_.selectLane(mod(ui_.sel_ + dir, kLanes));
    else {
        const int n = ui_.trackerRows(), pages = (n + kTrackerRows - 1) / kTrackerRows;
        if (ui_.shift_) row_ = mod(row_ + dir * kTrackerRows, pages * kTrackerRows);
        else row_ = mod(row_ + dir, n);
    }
    fix();
    ui_.dirty();
    return true;
}

void StepMode::okUp() {
    const bool tap = okDown_ && !okUsed_;
    okDown_ = false;
    if (!tap) return;
    ui_.settle();
    if (!ui_.tracker()) return;
    Lane& l = ui_.lane();
    if (!trig(l, ui_.cursor_, false)) { begin(); return; }
    if (pop_) { close(); return; }
    last_[ui_.sel_] = l.st[ui_.cursor_].note;   // a note you have looked at is the next one to enter
    open();
}

// CLEAR takes the step away, all of it: a note put here later starts clean.
void StepMode::clear() {
    Lane& l = ui_.lane();
    Step& st = l.st[ui_.cursor_];
    Text t;
    if (!trig(l, ui_.cursor_, false)) {
        t.add("STEP ").num(ui_.cursor_ + 1).add(" IS EMPTY");
        ui_.say(t.c_str());
        return;
    }
    Str<40> lab;
    lab.add("STEP ").num(ui_.cursor_ + 1).add(" REMOVED");
    snap(lab.c_str(), true);
    st.ov = !st.ov;
    st.nLocks = 0;
    st.note = 0;
    st.vel = 100;
    st.gate = l.gate;
    st.prob = 100;
    st.chord = st.inv = st.spread = st.strum = 0;
    close();
    t.add("STEP ").num(ui_.cursor_ + 1).add(" REMOVED" DOT "SHIFT + " RING " UNDOES");
    ui_.say(t.c_str());
}

// A layer key is a lane here. Held, it is still what it is in the editor: a knob edits the step, and letting go after a while opens its lock (Ui::layerUp).
void StepMode::layerDown(int i) {
    noTap();
    ui_.selectLane(i);
    fix();
    ui_.held_ = Ui::Held();
    ui_.held_.on = true;
    ui_.held_.i = i;
    ui_.held_.idx = ui_.cursor_;
    ui_.held_.at = ui_.clock_.nowMs();
    ui_.held_.tracker = true;
}

void StepMode::touch(const Bind& bd) {
    if (bd.id == B::Table) {   // a field knob that edits the step says so in its row
        if (bindDesc(bd.bd).flags & BF_STEP_EDIT) begin();
        return;
    }
    switch (bd.id) {
        case B::StepSample: case B::StepSlice:
            begin();
            break;
        case B::Folder:   // the folder knob moves the knob's place, nothing is picked: the popover shows it
            open();
            break;
        default: break;   // (NOTE and OCTAVE begin in move; IN SCALE edits no step)
    }
}

}  // namespace app
