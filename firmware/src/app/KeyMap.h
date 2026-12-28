#ifndef __APP_KEYMAP_H
#define __APP_KEYMAP_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Knock.h"
#include "app/PanelState.h"
#include "app/modes/Views.h"

// What every key does, as data. tests/build/keymap_test generates docs/KEYMAP.md and docs/keymap.html from this table
// and the panel map (app/modes/Views.h); ctest key_answers holds the table to what the keys do. A key that opens a page
// is in kViews; everything else is a row here (a press row replaces its "opens" line).
namespace app::keymap {

// `print` as the screen draws it, `panel` its name in web/www/panel.js (ctest keymap holds the two together), `words`
// for a page without the glyphs. The top right key reads M on some units, R on others.
struct Cap {
    Key key;
    const char* print;
    const char* panel;
    const char* words;
    const char* at = nullptr;   // which one, where two keys print the same
};
inline constexpr Cap kCaps[] = {
    {Key::Stop, "\xE2\x96\xA0", "stop", "square"},
    {Key::Play, "\xE2\x96\xB6", "play", "triangle"},
    {Key::Rec, GLYPH_REC, "ring", "large ring"},
    {Key::Up, "+", "plus", "+"},
    {Key::Add, "\xE2\x97\x8F", "rec", "dot"},
    {Key::Down, "\xE2\x88\x92", "minus", "\xE2\x88\x92"},
    {Key::Left, "\xE2\x97\x81", "left", "\xE2\x97\x81"},
    {Key::Ok, GLYPH_OK, "bars", "three bars"},
    {Key::Right, "\xE2\x96\xB7", "right", "\xE2\x96\xB7"},
    {Key::Copy, "C", "C", "C"},
    {Key::Clear, GLYPH_RING, "ringS", "small ring"},
    {Key::Paste, "P", "P", "P"},
    {Key::Mute, "M", "M", "M (left)", "LEFT"},
    {Key::Fill, "F", "F", "F (left)", "LEFT"},
    {Key::StepK, "S", "S", "S (left)", "LEFT"},
    {Key::File, "F", "F", "F (top right row)", "TOP"},
    {Key::PartK, "D", "D", "D"},
    {Key::Glob, "M", "M", "M (top right row)", "TOP"},
    {Key::Osc1, "\xEE\x80\x81", "sine", "sine wave"},
    {Key::Osc2, "\xEE\x80\x82", "fork", "tuning fork"},
    {Key::Sub, "\xEE\x80\x83", "sub", "ring between dots"},
    {Key::Flt1, "\xEE\x80\x84", "lp", "curve (left)", "LEFT"},
    {Key::Flt2, "\xEE\x80\x84", "lp", "curve (middle)", "MIDDLE"},
    {Key::Grit, "\xEE\x80\x85", "sliders", "two sliders"},
    {Key::Amp, "\xEE\x80\x86", "tgt1", "ring with a dot (left)", "LEFT"},
    {Key::ModK, "\xEE\x80\x86", "tgt1", "ring with a dot (middle)", "MIDDLE"},
    {Key::Mixer, "\xEE\x80\x87", "tgt2", "double ring"},
    {Key::Lane, "L", "L", "L"},
    {Key::Info, "I", "I", "I"},
    {Key::SongK, "S", "S", "S (right)", "RIGHT"},
    {Key::Shift, GLYPH_SHIFT, "grid", "nine dots"},
    {Key::Spare, "\xEE\x80\x89", "power", "ring with a line"},
};
static_assert(sizeof(kCaps) / sizeof(kCaps[0]) == (int)Key::Count, "one cap per key");

constexpr const Cap* capRow(Key k) {
    for (const Cap& c : kCaps)
        if (c.key == k) return &c;
    return nullptr;
}
constexpr const char* capOf(Key k) {
    const Cap* c = capRow(k);
    return c ? c->print : "?";
}

constexpr bool leftBlock(Key k) { return k <= Key::StepK || k == Key::Spare; }

constexpr Key kLaneKeys = Key::Count;   // a row for the ten lane keys

enum class How : uint8_t { Tap, Shift, Hold, Twice, WithRec, WithTemp };
// on every page; on HOME; on STEP; on FX; on HARMONY; on MIDI's pages; on the evening shore (staged: app/Knock.h); on
// PROJECTS; on SOUNDS; on the pages that shape a sound or hear it; on EXCITE, BODY and COLOUR; on MIX; on a page beside
// MIX; on WORLD; on DECK (the song); on DECK's TABLE face; on NOTES
enum class Where : uint8_t {
    Any,
    Home,
    Step,
    Fx,
    Harmony,
    Setup,
    Projects,
    Sounds,
    Sounding,
    Shaping,
    Mix,
    MixPage,
    World,
    Deck,
    Table,
    Notes,
    Taught
};

struct Gesture {
    Key key;
    How how;
    Where where;
    const char* does;   // a phrase, lower case, no full stop
    bool built;   // false: the key says so on the device and does nothing yet
    // at most 11 characters: a nine dots row on the panel map (gfx drawShiftMap), or what a key is on that page
    const char* brief = nullptr;
};

// Not PROJECTS and SOUNDS: what is taken there stays
inline constexpr const char* kBorrow = "+ a knob or a key: its page, until you let go";

inline constexpr const char* kWholeLane = "the whole lane's knobs again. With nothing picked, back to the page before";

// In panel order: the left keypad, the right block, the lane keys.
inline constexpr Gesture kGestures[] = {
    {Key::Stop, How::Tap, Where::Any, "stop, or give up an export", true},
    {Key::Play, How::Tap, Where::Any, "play the Ground, or stop", true},
    {Key::Play, How::Tap, Where::Deck, "play the song from the picked slot, or stop", true},
    {Key::Play, How::Shift, Where::Any,
     "play the whole song from its first slot. While a Ground plays it comes in on the bar line, and the same again calls it off",
     true, "THE SONG"},
    {Key::Play, How::WithRec, Where::Any, "play, and keep recording on until REC again", true},
    {Key::Rec, How::Tap, Where::Any,
     "record the lane keys into the steps, until REC or STOP. Stopped, it waits for PLAY", true},
    {Key::Rec, How::Tap, Where::Deck,
     "record what you do into the song as it plays, on any page: mutes, FILL, cards, chords and knobs, but not the lane keys. An empty song is made as you play",
     true},
    {Key::Rec, How::Shift, Where::Any, "open the recorder for sound", true, "RECORDER"},
    {Key::Rec, How::Hold, Where::Any, "record for as long as you hold it", true},
    {Key::Up, How::Tap, Where::Any, "the lane before. With a step held, an octave up", true},
    {Key::Down, How::Tap, Where::Any, "the lane after. With a step held, an octave down", true},
    {Key::Left, How::Tap, Where::Any, "the page before, of this key's pages", true},
    {Key::Left, How::Tap, Where::Home, "the Ground before; while playing, the one before that has music", true,
     "GROUND BACK"},
    {Key::Left, How::Tap, Where::Step, "eight steps back. With a step held, a step shorter", true, "EIGHT BACK"},
    {Key::Left, How::Tap, Where::Notes, "pick the hit before. With a note just written held, a step shorter", true,
     "HIT BACK"},
    {Key::Left, How::Tap, Where::Table, "the place before in the hand", true, "CARD BACK"},
    {Key::Left, How::Tap, Where::Deck, "the slot before", true, "SLOT BACK"},
    {Key::Left, How::Tap, Where::World, "the World before, if this Ground has more than one", true, "LAST WORLD"},
    {Key::Left, How::Tap, Where::Fx, "the effect before, in the order the sound goes through them", true, "PLACE BACK"},
    {Key::Left, How::Tap, Where::Sounds, "the sound before, or the kit", true, "SOUND BACK"},
    {Key::Left, How::Tap, Where::Projects, "the row before", true, "SONG BACK"},
    {Key::Left, How::Tap, Where::Harmony, "the chord before. Stopped, you hear it", true, "CHORD BACK"},
    {Key::Right, How::Tap, Where::Any, "the page after, of this key's pages", true},
    {Key::Right, How::Tap, Where::Home, "the Ground after; while playing, the next that has music", true, "GROUND ON"},
    {Key::Right, How::Tap, Where::Step, "eight steps on. With a step held, a step longer", true, "EIGHT ON"},
    {Key::Right, How::Tap, Where::Notes, "pick the hit after. With a note just written held, a step longer", true,
     "HIT ON"},
    {Key::Right, How::Tap, Where::Table, "the place after in the hand", true, "CARD ON"},
    {Key::Right, How::Tap, Where::Deck, "the slot after", true, "SLOT ON"},
    {Key::Right, How::Tap, Where::World, "the World after, if this Ground has more than one", true, "NEXT WORLD"},
    {Key::Right, How::Tap, Where::Fx, "the effect after", true, "PLACE ON"},
    {Key::Right, How::Tap, Where::Sounds, "the sound after, or the kit", true, "SOUND ON"},
    {Key::Right, How::Tap, Where::Projects, "the row after", true, "SONG ON"},
    {Key::Right, How::Tap, Where::Harmony, "the chord after, and past the last the NEXT berth", true, "CHORD ON"},
    {Key::Ok, How::Tap, Where::Any, "nothing, where nothing is there to pick: it says so", true},
    {Key::Ok, How::Shift, Where::Any,
     "save the song where it lives, a new one in the first empty slot, or on PROJECTS in the slot picked. Over a save it asks",
     true, "SAVE SONG"},
    {Key::Ok, How::Tap, Where::Step,
     "turn the step held or picked on or off. On a phrase from a MIDI file with chords, take its chords for the Ground",
     true},
    {Key::Ok, How::Tap, Where::Harmony, "borrow this chord from the parallel key, or put it back", true},
    {Key::Ok, How::Twice, Where::Any, "on CABLES or LANES, let the demo play by itself until you touch something",
     true},
    {Key::Ok, How::Tap, Where::Projects, "load the song on the row", true},
    {Key::Ok, How::Tap, Where::Setup, "nothing", true},
    {Key::Ok, How::Tap, Where::Taught, "nothing", true},
    {Key::Ok, How::Tap, Where::Sounds,
     "keep the sound on show for the lane, or put the kit on all ten. On KEEP AS KIT, write your ten sounds and effects to the card as a kit",
     true, "KEEP"},
    {Key::Ok, How::Tap, Where::Table, "play the picked card on the bar, or lift it", true},
    {Key::Ok, How::WithTemp, Where::Table, "make a card of what TEMP holds", true, "MINT"},
    {Key::Ok, How::Tap, Where::Deck,
     "make what NEXT PART, STARTER or ROUND shows. With none turned, add a copy of the picked slot after it", true},
    {Key::Ok, How::Tap, Where::Fx,
     "switch this effect off while this Ground plays, or on again. While you choose, done", true},
    {Key::Ok, How::Tap, Where::MixPage,
     "switch this effect off while this Ground plays, or on again. While you choose, done", true},
    {Key::Ok, How::Tap, Where::World, "while you choose, done", true},
    {Key::Add, How::Tap, Where::Any, "make what the lane just played its steps", true},
    {Key::Add, How::Tap, Where::Any, "with TEMP held, keep the turns you made", true},
    {Key::Add, How::Tap, Where::Any,
     "with the lane keys as notes on a sound page, light notes that play by themselves; again on any page puts them out",
     true},
    {Key::Add, How::Hold, Where::Any, "+ lane keys: print those lanes", true},
    {Key::Add, How::Hold, Where::Shaping, "+ OK: save the lane's sound", true},
    {Key::Add, How::Hold, Where::Sounds, "+ OK: save the lane's sound", true},
    {Key::Add, How::Hold, Where::Step, "+ OK: keep the lane's steps as a phrase of this song, MINE 1 to 8", true},
    {Key::Add, How::Shift, Where::Any, "make what all ten lanes just played the next empty Ground, and go there", true,
     "KEEP ALL"},
    {Key::Copy, How::Tap, Where::Any, "copy the lane's rhythm, not its sound", true},
    {Key::Copy, How::Hold, Where::Any, "+ a lane key: copy that lane", true},
    {Key::Copy, How::Shift, Where::Any, "copy the whole Ground", true, "GROUND"},
    {Key::Copy, How::Hold, Where::Table, "+ OK: copy the picked card, if you made it, for here or another song", true},
    {Key::Copy, How::Hold, Where::Projects, "+ OK: copy the saved song on the row", true},
    {Key::Copy, How::Hold, Where::Fx, "+ OK: copy this effect, for any place of any lane", true},
    {Key::Copy, How::Hold, Where::Step,
     "+ OK: copy the picked step with its knobs and locks. With a step held, COPY alone", true},
    {Key::Copy, How::Hold, Where::Harmony, "+ OK: copy this chord", true},
    {Key::Copy, How::Hold, Where::Deck, "+ OK: copy the picked slot", true},
    {Key::Clear, How::Tap, Where::Any, "ask whether to empty the lane. With steps held, remove those at once", true},
    {Key::Clear, How::Twice, Where::Any,
     "empty the lane: its steps, and the phrase or World that plays it. The sound stays", true},
    {Key::Clear, How::Hold, Where::Any, "+ lane keys: empty those lanes at once", true},
    {Key::Clear, How::Hold, Where::Any, "+ a knob: back to its plain setting", true},
    {Key::Clear, How::Shift, Where::Any, "twice, empty the Ground. The sounds stay", true, "GROUND"},
    {Key::Clear, How::Hold, Where::Step, "+ OK: remove the picked step, or with its lock open only its locks", true},
    {Key::Clear, How::Hold, Where::Harmony, "+ OK: remove this chord. One always stays", true},
    {Key::Clear, How::Hold, Where::Table,
     "+ OK: take the picked card out of the hand. The same again throws away one you made", true},
    {Key::Clear, How::Hold, Where::Deck, "+ OK: take the picked slot out of the song, or on CHANGES the picked change",
     true},
    {Key::Clear, How::Hold, Where::Sounds,
     "+ OK, twice, on KITS: delete a kit you kept. UNDO straight after brings it back", true},
    {Key::Clear, How::Hold, Where::Projects, "+ OK, twice: delete the song on the row from the card", true},
    {Key::Clear, How::Hold, Where::Fx, "+ OK: put this effect back on its first preset", true},
    {Key::Clear, How::Hold, Where::MixPage,
     "+ OK: put this page back to its plain settings. The model stays, and so does what the lanes send", true},
    {Key::Clear, How::Hold, Where::Setup, "+ OK, twice, on CABLES: set every socket as on the first day", true},
    {Key::Clear, How::Hold, Where::Taught, "+ OK, twice: forget the controller on the row", true},
    {Key::Paste, How::Tap, Where::Any, "paste onto the lane", true},
    {Key::Paste, How::Hold, Where::Any, "+ lane keys: paste onto those lanes", true},
    {Key::Paste, How::Shift, Where::Any,
     "paste the Ground here if this one is empty, or else into the next empty one, never over another, and go there",
     true, "GROUND"},
    {Key::Paste, How::Hold, Where::Fx, "+ OK: paste the effect into this place", true},
    {Key::Paste, How::Hold, Where::Step, "+ OK: paste onto the picked step. With steps held, PASTE alone", true},
    {Key::Paste, How::Hold, Where::Harmony, "+ OK: paste the chord after this one, up to sixteen", true},
    {Key::Paste, How::Hold, Where::Deck, "+ OK: paste the slot after the picked one", true},
    {Key::Paste, How::Hold, Where::Table, "+ OK: paste the card into the hand, as this song's own", true},
    {Key::Paste, How::Hold, Where::Projects,
     "+ OK: paste the song into this slot, or the first empty one, with the next number in its name", true},
    {Key::Mute, How::Tap, Where::Any, "mute or unmute the lane; while playing, on the bar or where LANDS says", true},
    {Key::Mute, How::Hold, Where::Any,
     "+ lane keys: mute or unmute those lanes. Hold the lane key too to hear that lane alone, and again for the others",
     true},
    {Key::Mute, How::Shift, Where::Any,
     "the break: all ten lanes out on the bar line. MUTE or UNDO brings them back, MUTE held + a lane key that lane alone",
     true, "BREAK"},
    {Key::Fill, How::Hold, Where::Any, "a fill for as long as you hold it. Lane keys accent", true},
    {Key::Fill, How::Shift, Where::Any, "drain Energy to the bar line, for as long as you hold it", true, "DRAIN"},
    {Key::StepK, How::Hold, Where::Any, "knobs you turn meanwhile go home when you let go", true},
    {Key::Spare, How::Hold, Where::Any, "the knobs behind this page's, for as long as you hold it", true},
    {Key::Spare, How::Tap, Where::Any,
     "the knobs behind, and they stay from lane to lane. Again, or another page: the first ones", true, "KNOBS"},
    {Key::Spare, How::Tap, Where::Harmony, "the key, the scale and the whole Ground's knobs. Again: this chord's own",
     true, "KEY AND GROUND"},
    {Key::Spare, How::Tap, Where::Fx, "choose the effect, its model, a preset and its place. Again: done", true,
     "CHOOSE"},
    {Key::Spare, How::Tap, Where::World,
     "choose the world, its preset, its seed and the lane it hears. Again: done, and a world no lane plays goes to the lane",
     true, "CHOOSE"},
    {Key::Spare, How::Tap, Where::Deck, "the changes in the picked slot. Again: the slot's own knobs", true, "CHANGES"},
    {Key::Spare, How::Tap, Where::MixPage,
     "choose the effect's model, its preset and how loud it comes back. Again: done", true, "CHOOSE"},
    {Key::Amp, How::Hold, Where::Any, "+ a knob: a mover starts to move it, as far as you turn. The knob itself stays",
     true},
    {Key::ModK, How::Hold, Where::Any,
     "+ a lane key: throw that lane into the shared DELAY, or what stands in its place, while you hold it. Tap again in the same hold and it stays; once more lets it go",
     true},
    {Key::Glob, How::Hold, Where::Any, "+ a lane key: play that card on the bar line, or lift it", true},
    {Key::Glob, How::Shift, Where::Any, "FINDS, what you have come across, then CREDITS", true, "FINDS"},
    {Key::Info, How::Hold, Where::Any,
     "+ lane keys 1 to 7: the chords of the key, and 8 the last again. Playing, a chord lands on the bar or where LANDS says; REC on writes it",
     true},
    {Key::Info, How::Hold, Where::Any,
     "+ a knob, then a MIDI controller: the two go together. + a knob, then CLEAR: forgotten. + TEMP, then a pedal: it morphs",
     true},
    {Key::PartK, How::Tap, Where::Sounds, "back to the page before", true},
    {Key::PartK, How::Shift, Where::Any, "KITS, ten sounds at once", true, "KITS"},
    {Key::File, How::Shift, Where::Any,
     "CABLES, how the sockets are used, LANES, what each lane hears and sends, and TAUGHT, which controller turns what",
     true, "MIDI"},
    {Key::Mixer, How::Hold, Where::Any, kBorrow, true},
    {Key::Osc1, How::Hold, Where::Any, "+ lane keys: send those lanes into the World on show, or out of theirs", true},
    {Key::Osc2, How::Hold, Where::Any,
     "+ lane keys: the lane's notes, 1 to 8 in the song's scale, 9 and 10 an octave down and up. On a sliced lane, on NOTES, its first ten slices",
     true},
    {Key::Osc2, How::Tap, Where::Notes, kWholeLane, true},
    {Key::Osc2, How::Shift, Where::Any,
     "the lane keys stay notes, on the pages of the lane's sound too. Again, or HOME: lanes", true, "NOTE KEYS"},
    {Key::Sub, How::Hold, Where::Any, "+ lane keys 1 to 8: turn those steps on or off. Hold one longer for its knobs",
     true},
    {Key::Sub, How::Tap, Where::Step, kWholeLane, true},
    {Key::Sub, How::Shift, Where::Any, "the lane keys stay steps. Again, or HOME: lanes", true, "STEP KEYS"},
    {Key::Flt1, How::Hold, Where::Any, kBorrow, true},
    {Key::Flt2, How::Hold, Where::Any, kBorrow, true},
    {Key::Grit, How::Hold, Where::Any, kBorrow, true},
    {Key::Grit, How::Shift, Where::Any, "the whole mix's filter, drive, bits and rate, in gold", true, "WHOLE MIX"},
    {Key::Amp, How::Shift, Where::Any, "four movers for the whole mix, in gold", true, "WHOLE MIX"},
    {Key::Info, How::Shift, Where::Any, "the lane keys stay chords. Again, or HOME: lanes", true, "CHORD KEYS"},
    {Key::Osc1, How::Shift, Where::Any,
     "the lane keys stay what the World gives them, such as SWITCHYARD's doors. Again, or HOME: lanes", true,
     "DOOR KEYS"},
    {Key::ModK, How::Shift, Where::Any, "the two effects all lanes share, in gold", true, "WHOLE MIX"},
    {Key::Mixer, How::Shift, Where::Any, "the whole mix, in gold: MIX, EQ, COMP and PUMP", true, "WHOLE MIX"},
    {Key::Lane, How::Tap, Where::Any, "HOME", true},
    {Key::Lane, How::Hold, Where::Any,
     "+ lane keys 1 to 10: go to that Ground after the one playing. On SONG, stopped, write it into the picked slot and step on",
     true},
    {Key::Lane, How::Shift, Where::Any, "SONG, the Grounds in order", true, "SONG"},
    {Key::SongK, How::Tap, Where::Any,
     "take back what still waits for the bar, then each press and turn, the last first", true},
    {Key::SongK, How::Shift, Where::Any, "bring back what UNDO took", true, "REDO"},
    {Key::Shift, How::Hold, Where::Any, "+ a key: that key's other job", true},
    {kLaneKeys, How::Tap, Where::Any, "play the lane and pick it. With REC on, it is recorded", true},
    {kLaneKeys, How::Shift, Where::Any, "pick the lane without a sound. While they are notes, a semitone higher", true,
     "SELECT"},
    {kLaneKeys, How::Tap, Where::Mix, "pick the lane without a sound, here and on the gold pages", true},
    {kLaneKeys, How::Hold, Where::Mix, "+ more lane keys, + a knob: turn those lanes together", true},
    {kLaneKeys, How::Hold, Where::Step,
     "as steps, one or several: the knobs are theirs, FACE BACK and FACE ON make them shorter or longer, LANE UP and LANE DOWN go an octave (on a sliced lane, four slices), and COPY, PASTE and CLEAR work on them",
     true},
    {kLaneKeys, How::Tap, Where::Notes,
     "as notes: play the lane. A picked hit takes the note; with REC on it is written", true},
};
inline constexpr int kGestureCount = (int)(sizeof(kGestures) / sizeof(kGestures[0]));

// What the device itself reads: without the sentences, which would be 4 KB of flash.
struct Brief {
    Key key;
    How how;
    Where where;
    const char* brief;
};
constexpr int briefCount() {
    int n = 0;
    for (const Gesture& g : kGestures) n += g.brief != nullptr;
    return n;
}
struct Briefs {
    Brief row[briefCount()];
};
constexpr Briefs briefs() {
    Briefs b{};
    int n = 0;
    for (const Gesture& g : kGestures)
        if (g.brief) b.row[n++] = {g.key, g.how, g.where, g.brief};
    return b;
}
inline constexpr Briefs kBriefs = briefs();

// At most 10 characters. A key that opens a page shows its page's name (kViews).
constexpr const char* nameOf(Key k) {
    switch (k) {
        case Key::Stop: return "STOP";
        case Key::Play: return "PLAY";
        case Key::Rec: return "REC";
        case Key::Up: return "LANE UP";
        case Key::Down: return "LANE DOWN";
        case Key::Left: return "FACE BACK";
        case Key::Right: return "FACE ON";
        case Key::Ok: return "OK";
        case Key::Add: return "PRINT";
        case Key::Clear: return "CLEAR";
        case Key::Copy: return "COPY";
        case Key::Paste: return "PASTE";
        case Key::Mute: return "MUTE";
        case Key::Fill: return "FILL";
        case Key::StepK: return "TEMP";
        case Key::Spare: return "KNOBS";
        case Key::Lane: return "HOME";
        case Key::SongK: return "UNDO";
        case Key::Shift: return "SHIFT";
        default: return nullptr;
    }
}

// The wider set a page belongs to: MIX's, and STEPS and NOTES
constexpr Where wider(Where w) {
    switch (w) {
        case Where::MixPage: return Where::Mix;
        case Where::Notes: return Where::Step;
        default: return Where::Any;
    }
}

// The page's row first, then the wider sets'; null when none has a brief
inline const Brief* briefAt(Key k, bool shift, Where here) {
    for (Where w = here;; w = wider(w)) {
        for (const Brief& g : kBriefs.row)
            if (g.key == k && g.where == w && (shift ? g.how == How::Shift : g.how == How::Tap || g.how == How::Twice))
                return &g;
        if (w == Where::Any) return nullptr;
    }
}
inline const char* nameOn(Key k, Where here) {
    const Brief* g = briefAt(k, false, here);
    return g ? g->brief : nameOf(k);
}
// Null: nine dots change nothing about the key there
inline const Brief* shiftRow(Key k, Where here) { return briefAt(k, true, here); }

inline Where whereAt(Place p, int face) {
    switch (p) {
        case Place::Home: return Where::Home;
        case Place::World: return Where::World;
        case Place::Step: return Where::Step;
        case Place::Fx: return Where::Fx;
        case Place::Info: return Where::Harmony;
        case Place::Wires: return face == 2 ? Where::Taught : Where::Setup;
        case Place::Mix: return face ? Where::MixPage : Where::Mix;
        case Place::Notes: return Where::Notes;
        case Place::Deck: return Where::Table;
        case Place::Song: return Where::Deck;
        case Place::Memory: return Where::Projects;
        case Place::File:
        case Place::Kits: return Where::Sounds;
        case Place::Excite:
        case Place::Body:
        case Place::Colour: return Where::Shaping;
        default: return Where::Any;
    }
}

constexpr const char* howOf(How h) {
    switch (h) {
        case How::Tap: return "press";
        case How::Shift: return "SHIFT +";
        case How::Hold: return "hold";
        case How::Twice: return "twice";
        case How::WithRec: return "REC held +";
        case How::WithTemp: return "TEMP held +";
    }
    return "?";
}
constexpr const char* whereOf(Where w) {
    switch (w) {
        case Where::Any: return "anywhere";
        case Where::Home: return "HOME";
        case Where::Step: return "STEPS";
        case Where::Fx: return "FX";
        case Where::Harmony: return "HARMONY";
        case Where::Setup: return "CABLES, LANES";
        case Where::Taught: return "TAUGHT";
        case Where::Projects: return "PROJECTS";
        case Where::Sounds: return "SOUNDS";
        case Where::Sounding: return "the sound pages, MOD, FX, SOUNDS";
        case Where::Shaping: return "EXCITE, BODY, COLOUR";
        case Where::Mix: return "MIX";
        case Where::MixPage: return "MIX'S PAGES";
        case Where::Notes: return "NOTES";
        case Where::World: return "WORLD";
        case Where::Deck: return "SONG";
        case Where::Table: return "HAND";
    }
    return "?";
}

}   // namespace app::keymap

#endif
