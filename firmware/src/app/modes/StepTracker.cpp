#include "app/Panel.h"
#include "app/Fmt.h"
#include "app/modes/StepMode.h"

// The tracker: STEP's third view. It is a second way into the same steps, so nothing here is new data: the row is a place on screen, the step it stands for is row % lane length,
// and an edit is an edit of the step (StepCore and its locks), as the other two views make it. StepMode::key and Ui only call in here at the few places a key or a knob behaves differently. docs/TRACKER.md says why it is as it is.
namespace app {


constexpr int kNoteLimit = lim::kNote.hi;   // a step's note against the lane's root: what Step and the file hold, as on the NOTE knob (symmetric)
static_assert(lim::kNote.lo == -lim::kNote.hi, "the tracker's note limit is symmetric");

int StepMode::note() const {
    return stepPlays(p_.pattern(), p_.ps.sel, p_.ps.cursor, false) ? p_.step(p_.ps.sel, p_.ps.cursor).note : last_[p_.ps.sel];
}

void StepMode::sample(Text& name, Text& folder, bool& pending) const {
    pending = false;
    if (!p_.samples().count) { name.add("?"); return; }
    const Panel::Pick p = p_.pickAt(p_.ps.sel, p_.ps.cursor);
    // a step with no sample of its own plays the lane's; pending, as on the knob's cell: the folder knob is elsewhere and the next turn takes what is shown
    const int own = p.own, cat = p_.browser().folder(p), ls = p.laneSample;
    pending = own < 0 ? p_.samples().items[ls].cat != cat : p_.browser().moved(p);
    const int s = pending ? p_.browser().shown(p) : own < 0 ? ls : own;
    name.add(p_.samples().items[s].name);
    folder.add(p_.samples().cats[cat]).ch(' ').num(p_.samples().catPlace(s) + 1).ch('/').num(p_.samples().catSize(cat));
}

void StepMode::fix() {
    if (!trackerOn()) {   // left the view, by any way there is
        close();
        if (p_.ps.held.tracker) p_.ps.held.off();   // (elsewhere its key would tap a step on letting go)
        return;
    }
    const LaneHead& l = p_.lane();
    const int rows = p_.trackerRows();
    if (row_ >= rows) row_ = rows > 0 ? rows - 1 : 0;
    p_.ps.cursor = l.len ? row_ % l.len : 0;
    p_.ps.stepPage = p_.ps.cursor / 8;   // (the other two views come back on this step)
    if (pop_ && (popRow_ != row_ || popLane_ != p_.ps.sel || popPat_ != p_.transport().pat)) close();   // it closes when you move on
    if (p_.ps.held.on && (p_.ps.held.idx != p_.ps.cursor || (p_.ps.held.tracker && p_.ps.held.i != p_.ps.sel))) p_.ps.held.off();      // a key held on a cell that has gone (a pattern switched under it)
}

void StepMode::close() {
    if (pop_) p_.dirty();
    pop_ = false;
    run_ = false;
    stop_ = 0;
}

void StepMode::enter() {
    const LaneHead& l = p_.lane();
    if (!l.len || row_ % l.len != p_.ps.cursor) row_ = p_.ps.cursor;
    fix();
}

void StepMode::open() {
    pop_ = true;
    popRow_ = row_;
    popLane_ = p_.ps.sel;
    popPat_ = p_.transport().pat;
    p_.dirty();
}

// One undo for a run of edits: as long as the popover stays open on this step, undo goes back to before the first of them.
void StepMode::snap(const char* label, bool fresh) {
    p_.undoStack().stepSnap(label, p_.transport().pat, p_.ps.sel, p_.ps.cursor, p_.pattern(), fresh);
}

// Every edit starts here: an empty step gets the lane's last note and is switched on, the way a tap switches it (kStepOn), over a rhythm or not.
StepCore& StepMode::begin() {
    StepCore& st = p_.step(p_.ps.sel, p_.ps.cursor);
    Str<40> lab;
    lab.add("EDIT OF STEP ").num(p_.ps.cursor + 1);
    snap(lab.c_str(), !run_);
    run_ = true;
    if (!stepPlays(p_.pattern(), p_.ps.sel, p_.ps.cursor, false)) {
        st.note = last_[p_.ps.sel];     // first: the sequencer may read the step as soon as it is on
        st.flags ^= kStepOn;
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
    StepCore& st = begin();
    const int root = p_.lane().root, dir = signOf(d);
    int n = st.note;
    if (octave) {
        if (n + d * 12 >= -kNoteLimit && n + d * 12 <= kNoteLimit) n += d * 12;
        else stop_ = (int8_t)dir;
    } else if (inScaleNow()) {
        for (int k = d < 0 ? -d : d; k > 0; --k) {
            const int to = nextInScale(p_.project(), root, n, dir);
            if (to == n) { stop_ = (int8_t)dir; break; }
            n = to;
        }
    } else {
        if (n + d < -kNoteLimit || n + d > kNoteLimit) stop_ = (int8_t)dir;
        n = clampi(n + d, -kNoteLimit, kNoteLimit);
    }
    st.note = (int8_t)n;
    last_[p_.ps.sel] = (int8_t)n;
    p_.dirty();
}

// The keys around OK move the cursor, or with OK down the note. OK itself acts when it comes up: only then is it known to be a tap. Any other key or a knob while it is down makes it no tap
// (Panel::keyDown, Panel::turn, layerDown).
bool StepMode::trackerKey(Key k) {
    if (k == Key::Ok) {
        okDown_ = true;
        okUsed_ = false;
        return true;
    }
    const bool rows = k == Key::Up || k == Key::Down, lanes = k == Key::Left || k == Key::Right;
    if (!rows && !(lanes && (okDown_ || p_.ps.shift))) return false;   // (the arrows alone are the faces; SHIFT + an arrow, or a layer key, picks the lane)
    const int dir = k == Key::Down || k == Key::Right ? 1 : -1;
    if (okDown_) {
        move(rows ? -dir : dir, rows);   // up is up an octave
        return true;
    }
    p_.ps.held.off();   // a layer key held belongs to the cell it was pressed on
    if (lanes) p_.selectLane(mod(p_.ps.sel + dir, kLanes));
    else {
        const int n = p_.trackerRows(), pages = (n + kTrackerRows - 1) / kTrackerRows;
        if (p_.ps.shift) row_ = mod(row_ + dir * kTrackerRows, pages * kTrackerRows);
        else row_ = mod(row_ + dir, n);
    }
    fix();
    p_.dirty();
    return true;
}

void StepMode::okUp() {
    const bool tap = okDown_ && !okUsed_;
    okDown_ = false;
    if (!tap) return;
    p_.settle();
    if (!trackerOn()) return;
    if (!stepPlays(p_.pattern(), p_.ps.sel, p_.ps.cursor, false)) { begin(); return; }
    if (pop_) { close(); return; }
    last_[p_.ps.sel] = p_.step(p_.ps.sel, p_.ps.cursor).note;   // a note you have looked at is the next one to enter
    open();
}

// CLEAR takes the step away, all of it: a note put here later starts clean.
void StepMode::clear() {
    const LaneHead& l = p_.lane();
    StepCore& st = p_.step(p_.ps.sel, p_.ps.cursor);
    Text t;
    if (!stepPlays(p_.pattern(), p_.ps.sel, p_.ps.cursor, false)) {
        t.add("STEP ").num(p_.ps.cursor + 1).add(" IS EMPTY");
        p_.say(t.c_str());
        return;
    }
    Str<40> lab;
    lab.add("STEP ").num(p_.ps.cursor + 1).add(" REMOVED");
    snap(lab.c_str(), true);
    {
        const AudioHold hold(p_.engine());   // (its locks, the extras with them: the pool shifts under the sequencer)
        st.flags ^= kStepOn;
        st.note = 0;
        st.vel = 100;
        st.gate = l.gate;
        st.prob = 100;
        clearLocks(p_.pattern(), stepPos(p_.ps.sel, p_.ps.cursor));
    }
    close();
    t.add("STEP ").num(p_.ps.cursor + 1).add(" REMOVED" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    p_.say(t.c_str());
}

// A layer key is a lane here. Held, it is still what it is in the editor: a knob edits the step, and letting go after a while opens its lock (Panel::layerUp).
void StepMode::layerDown(int i) {
    noTap();
    p_.selectLane(i);
    fix();
    p_.ps.held.start(i, p_.ps.cursor, p_.clock().nowMs(), true);
}

void StepMode::touch(const Bind& bd) {
    if (bd.id == B::Table) {   // a field knob that edits the step says so in its row
        if (bindDesc(bd.bd).flags & BF_STEP_EDIT) begin();
        return;
    }
    switch (bd.id) {
        case B::StepSample: case StepSlice:
            begin();
            break;
        case B::Folder:   // the folder knob moves the knob's place, nothing is picked: the popover shows it
            open();
            break;
        default: break;   // (NOTE and OCTAVE begin in move; IN SCALE edits no step)
    }
}

}  // namespace app
