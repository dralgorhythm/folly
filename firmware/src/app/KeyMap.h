#ifndef __APP_KEYMAP_H
#define __APP_KEYMAP_H

#include <stdint.h>

#include "app/PanelState.h"

// The key map (WB02 #343, design section 17, T48): what every key does, as data. The device's toasts say only what happened (four words of
// state); how to do something lives on one page generated from this table and the panel map (app/modes/Views.h): docs/KEYMAP.md and the
// printable docs/keymap.html, written by tests/build/keymap_test and diffed by ctest keymap, so the page cannot go stale against the table.
// A key that opens a page is in kViews; everything else a key does is a row here (a press row replaces its "opens" line). A new key behaviour is a new row, in the same PR.
// Header only: nothing in the firmware reads it yet, so it costs the binary nothing.
namespace app::keymap {

// the caps as printed on the stock panel (audit 04 section 2.1): what a player reads on the key
constexpr const char* capOf(Key k) {
    switch (k) {
        case Key::Stop: return "\xE2\x96\xA0"; case Key::Play: return "\xE2\x96\xB6"; case Key::Rec: return "REC";
        case Key::Up: return "\xE2\x96\xB2"; case Key::Down: return "\xE2\x96\xBC"; case Key::Left: return "\xE2\x97\x81"; case Key::Right: return "\xE2\x96\xB7";
        case Key::Ok: return "OK"; case Key::Add: return "\xE2\x97\x8F"; case Key::Clear: return "\xE2\x97\x8B";
        case Key::Copy: return "C"; case Key::Paste: return "P"; case Key::Mute: return "MUTE"; case Key::Fill: return "FILL"; case Key::StepK: return "STEP";
        case Key::File: return "FILE"; case Key::PartK: return "PART"; case Key::Mixer: return "MIXER";
        case Key::Osc1: return "OSC 1"; case Key::Osc2: return "OSC 2"; case Key::Sub: return "SUB";
        case Key::Flt1: return "FLT 1"; case Key::Flt2: return "FLT 2"; case Key::Grit: return "GRIT";
        case Key::Amp: return "AMP"; case Key::ModK: return "MOD"; case Key::Glob: return "GLOBAL";
        case Key::Lane: return "L"; case Key::Info: return "INFO"; case Key::SongK: return "SONG"; case Key::Shift: return "SHIFT";
        case Key::Spare: return "(unmarked)";
        default: return "?";
    }
}

constexpr bool leftBlock(Key k) { return k <= Key::StepK || k == Key::Spare; }   // the left keypad; the rest is the right block

constexpr Key kLaneKeys = Key::Count;   // a row for the ten lane keys (they are layer keys, not a Key)

enum class How : uint8_t { Tap, Shift, Hold, Twice, WithRec };   // a press; SHIFT + it; held; pressed twice; with REC held
enum class Where : uint8_t { Any, Home, Step, Lists };           // on every page; on HOME; on STEP; on a page with a list

struct Gesture {
    Key key;
    How how;
    Where where;
    const char* does;   // a phrase, lower case, no full stop
    bool built;         // false: the key says so on the device and does nothing yet
};

// In panel order: the left keypad, then the right block, then the lane keys. Taken from app::Ui (keyDown, pressKey, the modes' key()).
inline constexpr Gesture kGestures[] = {
    {Key::Stop, How::Tap, Where::Any, "stop (and cancel an export)", true},
    {Key::Play, How::Tap, Where::Any, "play, or stop", true},
    {Key::Play, How::WithRec, Where::Any, "keep recording on until REC again (and play)", true},
    {Key::Rec, How::Tap, Where::Any, "open the recorder (when nothing was played while held)", true},
    {Key::Rec, How::Hold, Where::Any, "write what the lane keys play into the steps, timing kept", true},
    {Key::Up, How::Tap, Where::Any, "the lane before", true},
    {Key::Up, How::Tap, Where::Lists, "the row above", true},
    {Key::Down, How::Tap, Where::Any, "the lane after", true},
    {Key::Down, How::Tap, Where::Lists, "the row below", true},
    {Key::Left, How::Tap, Where::Any, "the page's face before (a page of one face: the lane before)", true},
    {Key::Left, How::Shift, Where::Home, "the Ground before", true},
    {Key::Left, How::Shift, Where::Step, "the cursor back one step", true},
    {Key::Right, How::Tap, Where::Any, "the page's face after (a page of one face: the lane after)", true},
    {Key::Right, How::Shift, Where::Home, "the Ground after", true},
    {Key::Right, How::Shift, Where::Step, "the cursor on one step", true},
    {Key::Ok, How::Tap, Where::Step, "the step under the cursor on or off", true},
    {Key::Ok, How::Tap, Where::Lists, "pick the row", true},
    {Key::Add, How::Tap, Where::Any, "PRINT: what the lane played becomes its steps", true},
    {Key::Copy, How::Tap, Where::Any, "copy the lane's rhythm and steps (never its sound)", true},
    {Key::Copy, How::Shift, Where::Any, "copy the whole Ground", true},
    {Key::Clear, How::Tap, Where::Any, "clear the lane's edits (a step lock open: its locks)", true},
    {Key::Clear, How::Twice, Where::Any, "empty the lane", true},
    {Key::Clear, How::Hold, Where::Home, "empty the Ground (the sounds stay)", true},
    {Key::Clear, How::Shift, Where::Any, "undo", true},
    {Key::Paste, How::Tap, Where::Any, "paste onto the lane", true},
    {Key::Paste, How::Shift, Where::Any, "paste the whole Ground", true},
    {Key::Mute, How::Tap, Where::Any, "mute or unmute the lane (playing: on the bar)", true},
    {Key::Mute, How::Shift, Where::Any, "mute or unmute on the next step", true},
    {Key::Fill, How::Hold, Where::Any, "a fill while held; lane keys accent", true},
    {Key::StepK, How::Hold, Where::Any, "TEMP", false},
    {Key::Spare, How::Hold, Where::Any, "HAND", false},
    {Key::Lane, How::Tap, Where::Any, "HOME", true},
    {Key::SongK, How::Tap, Where::Any, "undo", true},
    {Key::Shift, How::Hold, Where::Any, "the other half of a key (SHIFT + it)", true},
    {kLaneKeys, How::Tap, Where::Home, "play the lane's sound and select the lane", true},
    {kLaneKeys, How::Shift, Where::Home, "select the lane without playing it", true},
    {kLaneKeys, How::Tap, Where::Step, "steps 1-8 of the page on or off; 9 and 10 page back and on", true},
    {kLaneKeys, How::Tap, Where::Any, "select the lane", true},
};
inline constexpr int kGestureCount = (int)(sizeof(kGestures) / sizeof(kGestures[0]));

constexpr const char* howOf(How h) {
    switch (h) {
        case How::Tap: return "press"; case How::Shift: return "SHIFT +"; case How::Hold: return "hold";
        case How::Twice: return "twice"; case How::WithRec: return "REC held +";
    }
    return "?";
}
constexpr const char* whereOf(Where w) {
    switch (w) {
        case Where::Any: return "anywhere"; case Where::Home: return "HOME"; case Where::Step: return "STEP"; case Where::Lists: return "a list";
    }
    return "?";
}

}  // namespace app::keymap

#endif
