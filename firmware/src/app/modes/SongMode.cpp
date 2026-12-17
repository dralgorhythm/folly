#include "app/modes/SongMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"

namespace app {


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
    setBind(b, 0, SongSel); setBind(b, 1, SongRowB); setBind(b, 2, BD::SongPat); setBind(b, 3, BD::SongRep);
    setBind(b, 4, SongEnd); setBind(b, 5, SongLen); setBind(b, 6, SongTime);
}

void SongMode::fix() {
    const int n = p_.song().nRows;
    row_ = clampi(row_, 0, n > 0 ? n - 1 : 0);
}

bool SongMode::describe(const Bind& bd, int, Cell& c) const {
    Song& so = p_.song();
    switch (bd.id) {
        case SongSel: c.label.add("SONG"); c.value.add("SONG ").num(p_.transport().songIdx + 1); return true;
        case SongRowB:
            c.label.add("ROW");
            if (so.nRows) c.value.num(row_ + 1).ch('/').num(so.nRows); else c.value.add(GLYPH_ENDASH);
            c.dis = !so.nRows;
            return true;
        case SongEnd: c.label.add("AT THE END"); c.value.add(so.loop ? "LOOP" : "STOP"); return true;
        case SongLen: c.label.add("LENGTH"); jsNum16(c.value, p_.songBars(so)); c.value.add(p_.songBars(so) == 1 ? " bar" : " bars"); c.ro = true; return true;
        case SongTime: c.label.add("TIME"); fmtClock(c.value, p_.songBars(so) * 16 * p_.stepDur()); c.ro = true; return true;
        default: return false;
    }
}

bool SongMode::apply(const Bind& bd, int d) {
    Song& so = p_.song();
    const int sg = signOf(d);
    switch (bd.id) {
        case SongSel:
            if (p_.transport().songPlaying) { p_.say("STOP THE SONG TO PICK ANOTHER"); return true; }
            p_.transport().songIdx = (uint8_t)clampi(p_.transport().songIdx + sg, 0, kSongs - 1);
            row_ = 0;
            return true;
        case SongRowB: row_ = clampi(row_ + sg, 0, so.nRows > 0 ? so.nRows - 1 : 0); return true;
        case SongEnd: so.loop = d < 0 ? 1 : 0; return true;
        default: return false;
    }
}

bool SongMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Song& so = p_.song();
    switch (bd.id) {
        case SongSel: value = p_.transport().songIdx; lo = 0; hi = kSongs - 1; return true;
        case SongRowB: value = row_; lo = 0; hi = so.nRows > 0 ? so.nRows - 1 : 0; return true;
        case SongEnd: value = so.loop ? 0 : 1; lo = 0; hi = 1; return true;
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
            p_.clipboard().putSong(p_.song());
            Text t;
            t.add("SONG ").num(p_.transport().songIdx + 1).add(" COPIED");
            p_.say(t.c_str());
            return true;
        }
        case Key::Paste: pasteKey(); return true;
        case Key::Clear: if (p_.ps.shift) return false; clearKey(); return true;   // (SHIFT + CLEAR is the undo: the same everywhere)
        case Key::SongK: p_.goBack(); return true;
        default: return false;
    }
}

void SongMode::move(int dir) {
    row_ = clampi(row_ + dir, 0, p_.song().nRows > 0 ? p_.song().nRows - 1 : 0);
    p_.dirty();
}

void SongMode::okKey() {   // play from this row (at the end of the current pattern if a song is playing)
    if (!p_.song().nRows) return;
    if (p_.transport().songPlaying) {
        p_.transport().jumpTo = (int8_t)row_;
        Text t;
        t.add("ROW ").num(row_ + 1).add(" NEXT");
        p_.say(t.c_str());
    } else p_.pressKey(Key::Play);
    p_.dirty();
}

void SongMode::addKey() {   // ADD adds a row after the selected one: the same pattern, or the one on screen
    Song& so = p_.song();
    if (so.nRows >= kSongRows) { p_.say("A SONG HOLDS 64 ROWS"); return; }
    const int at = so.nRows ? row_ + 1 : 0;
    SongRow row = so.nRows ? so.rows[row_] : SongRow{p_.transport().pat, 1};
    for (int i = so.nRows; i > at; --i) so.rows[i] = so.rows[i - 1];
    so.rows[at] = row;
    ++so.nRows;
    row_ = at;
    Text t;
    t.add("ROW ").num(at + 1).add(" ADDED");
    p_.say(t.c_str());
}

void SongMode::pasteKey() {
    if (!p_.clipboard().hasSong()) { p_.say("NO SONG COPIED"); return; }
    const int i = p_.transport().songIdx;
    Str<40> lab;
    lab.add("PASTE ON SONG ").num(i + 1);
    p_.undoStack().songSnap(lab.c_str(), i, p_.project().songs[i]);
    p_.project().songs[i] = p_.clipboard().song();
    row_ = 0;
    Text t;
    t.add("PASTED TO SONG ").num(i + 1).add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    p_.say(t.c_str());
}

void SongMode::clearKey() {   // CLEAR removes the selected row (undoable)
    Song& so = p_.song();
    Transport& tp = p_.transport();
    if (!so.nRows) return;
    const int at = row_;
    const SongRow gone = so.rows[at];
    Str<40> lab;
    lab.add("ROW ").num(at + 1).add(" REMOVED");
    p_.undoStack().songRow(lab.c_str(), tp.songIdx, at, gone);
    // the rows and the playing position change together: the sequencer moves both at a pattern end
    {
        const AudioHold hold(p_.engine());
        for (int i = at; i + 1 < so.nRows; ++i) so.rows[i] = so.rows[i + 1];
        --so.nRows;
        if (tp.songPlaying) {   // the song playing: it goes on where it was
            const int jump = tp.jumpTo;
            if (jump == at) tp.jumpTo = -1;                        // the row it was asked to jump to is gone
            else if (jump > at) tp.jumpTo = (int8_t)(jump - 1);
            if (at < tp.playRow) tp.playRow = (uint8_t)(tp.playRow - 1);
            else if (at == tp.playRow && tp.jumpTo < 0 && at < so.nRows) {   // the row playing: the one after it moved up into its place
                tp.jumpTo = (int8_t)at;
                p_.undoStack().songRowPlayedOn();
            }
            if (so.nRows == 0) tp.songPlaying = 0;
        }
    }
    row_ = clampi(at, 0, so.nRows > 0 ? so.nRows - 1 : 0);
    Text t;
    t.add("ROW ").num(at + 1).add(" REMOVED" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    p_.say(t.c_str());
}

}  // namespace app
