#include "app/modes/SongMode.h"

#include "app/Ui.h"

namespace app {

#define DOT " \xC2\xB7 "      // " · "
#define RING "\xE2\x97\x8B"  // "○", the CLEAR key as it is printed
#define DISC "\xE2\x97\x8F"  // "●", the ADD key
#define ENDASH "\xE2\x80\x93" // "–"

// a JavaScript number that is a multiple of 1/16, the way String() prints it ("2", "1.5", "0.0625")
static void jsNum16(Text& out, double v) {
    long n = (long)(v * 16.0 + (v < 0 ? -0.5 : 0.5));
    if (n < 0) { out.ch('-'); n = -n; }
    out.num(n / 16);
    long f = (n % 16) * 625;   // tenths of a thousandth: 1/16 = 0.0625
    if (f) {
        out.ch('.');
        Str<8> d;
        d.pad(f, 4);
        int len = 4;
        while (len > 0 && d.s[len - 1] == '0') --len;
        d.s[len] = 0;
        out.add(d.s);
    }
}

static void fmtClock(Text& out, double sec) {
    out.num((long)(sec / 60.0));
    out.ch(':');
    double m = sec - 60.0 * (double)(long)(sec / 60.0);
    out.pad(jsRound(m), 2);
}

void SongMode::bindings(Bind b[8]) const {
    auto set = [&](int i, B id) { b[i].id = id; };
    set(0, B::SongSel); set(1, B::SongRowB); set(2, B::SongPat); set(3, B::SongRep);
    set(4, B::SongEnd); set(5, B::SongLen); set(6, B::SongTime);
}

void SongMode::fix() {
    const int n = ui_.song().nRows;
    row_ = clampi(row_, 0, n > 0 ? n - 1 : 0);
}

bool SongMode::describe(const Bind& bd, int, Cell& c) {
    Song& so = ui_.song();
    SongRow* r = so.nRows ? &so.rows[clampi(row_, 0, so.nRows - 1)] : nullptr;
    switch (bd.id) {
        case B::SongSel: c.label.add("SONG"); c.value.add("SONG ").num(ui_.tp_.songIdx + 1); return true;
        case B::SongRowB:
            c.label.add("ROW");
            if (so.nRows) c.value.num(row_ + 1).ch('/').num(so.nRows); else c.value.add(ENDASH);
            c.dis = !so.nRows;
            return true;
        case B::SongPat:
            c.label.add("PATTERN");
            if (r) c.value.ch('P').num(r->pat + 1); else c.value.add(ENDASH);
            c.dis = !r;
            return true;
        case B::SongRep:
            c.label.add("REPEATS");
            if (r) c.value.ch('x').num(r->rep); else c.value.add(ENDASH);
            c.dis = !r;
            return true;
        case B::SongEnd: c.label.add("AT THE END"); c.value.add(so.loop ? "LOOP" : "STOP"); return true;
        case B::SongLen: c.label.add("LENGTH"); jsNum16(c.value, ui_.songBars(so)); c.value.add(ui_.songBars(so) == 1 ? " bar" : " bars"); c.ro = true; return true;
        case B::SongTime: c.label.add("TIME"); fmtClock(c.value, ui_.songBars(so) * 16 * ui_.stepDur()); c.ro = true; return true;
        default: return false;
    }
}

bool SongMode::apply(const Bind& bd, int d) {
    Song& so = ui_.song();
    const int sg = signOf(d);
    switch (bd.id) {
        case B::SongSel:
            if (ui_.tp_.songPlaying) { ui_.say("STOP THE SONG TO PICK ANOTHER"); return true; }
            ui_.tp_.songIdx = (uint8_t)clampi(ui_.tp_.songIdx + sg, 0, kSongs - 1);
            row_ = 0;
            return true;
        case B::SongRowB: row_ = clampi(row_ + sg, 0, so.nRows > 0 ? so.nRows - 1 : 0); return true;
        case B::SongPat: if (so.nRows) { SongRow& r = so.rows[row_]; r.pat = (uint8_t)clampi(r.pat + sg, 0, kPatterns - 1); } return true;
        case B::SongRep: if (so.nRows) { SongRow& r = so.rows[row_]; r.rep = (uint8_t)clampi(r.rep + sg, 1, 16); } return true;
        case B::SongEnd: so.loop = d < 0 ? 1 : 0; return true;
        default: return false;
    }
}

bool SongMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Song& so = ui_.song();
    switch (bd.id) {
        case B::SongSel: value = ui_.tp_.songIdx; lo = 0; hi = kSongs - 1; return true;
        case B::SongRowB: value = row_; lo = 0; hi = so.nRows > 0 ? so.nRows - 1 : 0; return true;
        case B::SongPat: if (!so.nRows) return false; value = so.rows[row_].pat; lo = 0; hi = kPatterns - 1; return true;
        case B::SongRep: if (!so.nRows) return false; value = so.rows[row_].rep; lo = 1; hi = 16; return true;
        case B::SongEnd: value = so.loop ? 0 : 1; lo = 0; hi = 1; return true;
        default: return false;
    }
}

bool SongMode::key(Key k) {
    switch (k) {
        case Key::Up: move(-1); return true;
        case Key::Down: move(1); return true;
        case Key::Ok: okKey(); return true;
        case Key::Add: addKey(); return true;
        case Key::Copy: {
            ui_.clip_.putSong(ui_.song());
            Text t;
            t.add("SONG ").num(ui_.tp_.songIdx + 1).add(" COPIED");
            ui_.say(t.c_str());
            return true;
        }
        case Key::Paste: pasteKey(); return true;
        case Key::Clear: if (ui_.shift_) return false; clearKey(); return true;   // (SHIFT + CLEAR is the undo: the same everywhere)
        case Key::SongK: ui_.goBack(); return true;
        default: return false;
    }
}

void SongMode::move(int dir) {
    row_ = clampi(row_ + dir, 0, ui_.song().nRows > 0 ? ui_.song().nRows - 1 : 0);
    ui_.dirty();
}

void SongMode::okKey() {   // play from this row (at the end of the current pattern if a song is playing)
    if (!ui_.song().nRows) return;
    if (ui_.tp_.songPlaying) {
        ui_.tp_.jumpTo = (int8_t)row_;
        Text t;
        t.add("ROW ").num(row_ + 1).add(" NEXT");
        ui_.say(t.c_str());
    } else ui_.pressKey(Key::Play);
    ui_.dirty();
}

void SongMode::addKey() {   // ADD adds a row after the selected one: the same pattern, or the one on screen
    Song& so = ui_.song();
    if (so.nRows >= kSongRows) { ui_.say("A SONG HOLDS 64 ROWS"); return; }
    const int at = so.nRows ? row_ + 1 : 0;
    SongRow row = so.nRows ? so.rows[row_] : SongRow{ui_.tp_.pat, 1};
    for (int i = so.nRows; i > at; --i) so.rows[i] = so.rows[i - 1];
    so.rows[at] = row;
    ++so.nRows;
    row_ = at;
    Text t;
    t.add("ROW ").num(at + 1).add(" ADDED");
    ui_.say(t.c_str());
}

void SongMode::pasteKey() {
    if (!ui_.clip_.hasSong()) { ui_.say("NO SONG COPIED"); return; }
    const int i = ui_.tp_.songIdx;
    Str<40> lab;
    lab.add("PASTE ON SONG ").num(i + 1);
    ui_.undo_.songSnap(lab.c_str(), i, ui_.pj_.songs[i]);
    ui_.pj_.songs[i] = ui_.clip_.song();
    row_ = 0;
    Text t;
    t.add("PASTED TO SONG ").num(i + 1).add(DOT "SHIFT + " RING " UNDOES");
    ui_.say(t.c_str());
}

void SongMode::clearKey() {   // CLEAR removes the selected row (undoable)
    Song& so = ui_.song();
    Transport& tp = ui_.tp_;
    if (!so.nRows) return;
    const int at = row_;
    const SongRow gone = so.rows[at];
    Str<40> lab;
    lab.add("ROW ").num(at + 1).add(" REMOVED");
    ui_.undo_.songRow(lab.c_str(), tp.songIdx, at, gone);
    // the rows and the playing position change together: the sequencer moves both at a pattern end
    ui_.engine_.holdAudio(true);
    for (int i = at; i + 1 < so.nRows; ++i) so.rows[i] = so.rows[i + 1];
    --so.nRows;
    if (tp.songPlaying) {   // the song playing: it goes on where it was
        const int jump = tp.jumpTo;
        if (jump == at) tp.jumpTo = -1;                        // the row it was asked to jump to is gone
        else if (jump > at) tp.jumpTo = (int8_t)(jump - 1);
        if (at < tp.playRow) tp.playRow = (uint8_t)(tp.playRow - 1);
        else if (at == tp.playRow && tp.jumpTo < 0 && at < so.nRows) {   // the row playing: the one after it moved up into its place
            tp.jumpTo = (int8_t)at;
            ui_.undo_.songRowPlayedOn();
        }
        if (so.nRows == 0) tp.songPlaying = 0;
    }
    ui_.engine_.holdAudio(false);
    row_ = clampi(at, 0, so.nRows > 0 ? so.nRows - 1 : 0);
    Text t;
    t.add("ROW ").num(at + 1).add(" REMOVED" DOT "SHIFT + " RING " UNDOES");
    ui_.say(t.c_str());
}

}  // namespace app
