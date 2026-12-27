#ifndef __APP_KEYMAP_H
#define __APP_KEYMAP_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Knock.h"
#include "app/PanelState.h"
#include "app/modes/Views.h"

// The key map (WB02 #343, design section 17, T48): what every key does, as data. The device's toasts say only what happened (four words of
// state); how to do something lives on one page generated from this table and the panel map (app/modes/Views.h): docs/KEYMAP.md and the
// printable docs/keymap.html, written by tests/build/keymap_test and diffed by ctest keymap, so the page cannot go stale against the table.
// A key that opens a page is in kViews; everything else a key does is a row here (a press row replaces its "opens" line). A new key behaviour is a new row, in the same PR.
// The panel map on screen (SHIFT held) reads its SHIFT rows, and ctest key_answers presses every key on every page to hold the table to what they do.
namespace app::keymap {

// What is printed on a key: `print` as the screen draws it (a letter, or the symbol's glyph), `panel` its name in web/www/panel.js, whose drawings were
// measured from photographs of the panel (ctest keymap holds the two tables together; the top right key is M on the unit we test on, R on the
// two units in Randomwaves' photographs), `words` for a page without the glyphs.
struct Cap {
    Key key;
    const char* print;
    const char* panel;
    const char* words;
    const char* at = nullptr;   // which one, where two keys print the same (M, F, S, the curve, the ring with a dot)
};
inline constexpr Cap kCaps[] = {
    {Key::Stop, "\xE2\x96\xA0", "stop", "square"}, {Key::Play, "\xE2\x96\xB6", "play", "triangle"}, {Key::Rec, GLYPH_REC, "ring", "large ring"},
    {Key::Up, "+", "plus", "+"}, {Key::Add, "\xE2\x97\x8F", "rec", "dot"}, {Key::Down, "\xE2\x88\x92", "minus", "\xE2\x88\x92"},
    {Key::Left, "\xE2\x97\x81", "left", "\xE2\x97\x81"}, {Key::Ok, GLYPH_OK, "bars", "three bars"}, {Key::Right, "\xE2\x96\xB7", "right", "\xE2\x96\xB7"},
    {Key::Copy, "C", "C", "C"}, {Key::Clear, GLYPH_RING, "ringS", "small ring"}, {Key::Paste, "P", "P", "P"},
    {Key::Mute, "M", "M", "M (left)", "LEFT"}, {Key::Fill, "F", "F", "F (left)", "LEFT"}, {Key::StepK, "S", "S", "S (left)", "LEFT"},
    {Key::File, "F", "F", "F (top right row)", "TOP"}, {Key::PartK, "D", "D", "D"}, {Key::Glob, "M", "M", "M (top right row)", "TOP"},
    {Key::Osc1, "\xEE\x80\x81", "sine", "sine wave"}, {Key::Osc2, "\xEE\x80\x82", "fork", "tuning fork"}, {Key::Sub, "\xEE\x80\x83", "sub", "ring between dots"},
    {Key::Flt1, "\xEE\x80\x84", "lp", "curve (left)", "LEFT"}, {Key::Flt2, "\xEE\x80\x84", "lp", "curve (middle)", "MIDDLE"}, {Key::Grit, "\xEE\x80\x85", "sliders", "two sliders"},
    {Key::Amp, "\xEE\x80\x86", "tgt1", "ring with a dot (left)", "LEFT"}, {Key::ModK, "\xEE\x80\x86", "tgt1", "ring with a dot (middle)", "MIDDLE"}, {Key::Mixer, "\xEE\x80\x87", "tgt2", "double ring"},
    {Key::Lane, "L", "L", "L"}, {Key::Info, "I", "I", "I"}, {Key::SongK, "S", "S", "S (right)", "RIGHT"}, {Key::Shift, GLYPH_SHIFT, "grid", "nine dots"},
    {Key::Spare, "\xEE\x80\x89", "power", "ring with a line"},
};
static_assert(sizeof(kCaps) / sizeof(kCaps[0]) == (int)Key::Count, "one cap per key");

constexpr const Cap* capRow(Key k) {
    for (const Cap& c : kCaps) if (c.key == k) return &c;
    return nullptr;
}
constexpr const char* capOf(Key k) { const Cap* c = capRow(k); return c ? c->print : "?"; }

constexpr bool leftBlock(Key k) { return k <= Key::StepK || k == Key::Spare; }   // the left keypad; the rest is the right block

constexpr Key kLaneKeys = Key::Count;   // a row for the ten lane keys (they are layer keys, not a Key)

enum class How : uint8_t { Tap, Shift, Hold, Twice, WithRec, WithTemp };   // a press; SHIFT + it; held; pressed twice; with REC held; with TEMP held
enum class Where : uint8_t { Any, Home, Step, Lists, Fx, Harmony, Setup, Evening, Projects, Sounds, Sounding, Shaping, Mix, MixPage, World, Deck, Table, Notes, Taught };   // on every page; on HOME; on STEP; on a page with a list; on FX; on INFO's HARMONY; on INFO's SETUP; on INFO's evening shore (staged: app/Knock.h); on PROJECTS; on SOUNDS; on the pages that shape a sound or hear it; on EXCITE, BODY and COLOUR; on MIX; on a page beside MIX; on WORLD; on DECK (the song); on DECK's TABLE face; on NOTES

struct Gesture {
    Key key;
    How how;
    Where where;
    const char* does;   // a phrase, lower case, no full stop
    bool built;         // false: the key says so on the device and does nothing yet
    const char* brief = nullptr;   // the few words the panel map (SHIFT held: gfx drawShiftMap) has for a SHIFT row, or for what a key is on that page, at most 11 characters
};

// The keys of the three upper rows on the right, held (not PROJECTS and SOUNDS: a song or a sound taken there belongs to no page that was before)
inline constexpr const char* kBorrow = "borrow its page: use a knob or a key there, let go, and the page before is back, on the same step";

// ... and of the two pages of a lane's steps
inline constexpr const char* kPageLanes = "held on: a lane key is that lane, and the page stays";
inline constexpr const char* kWholeLane = "a step picked: the knobs are the whole lane's again. None: back to the page before";

// In panel order: the left keypad, then the right block, then the lane keys. Taken from app::Ui (keyDown, pressKey, the modes' key()).
inline constexpr Gesture kGestures[] = {
    {Key::Stop, How::Tap, Where::Any, "stop (and cancel an export)", true},
    {Key::Play, How::Tap, Where::Any, "play, or stop", true},
    {Key::Play, How::Tap, Where::Projects, "stopped: load the song on the row, and play it (the song that is in: play)", true},
    {Key::Play, How::WithRec, Where::Any, "keep recording on until REC again (and play)", true},
    {Key::Rec, How::Tap, Where::Any, "record what the lane keys play into the steps, until REC or STOP (stopped: from PLAY on)", true},
    {Key::Rec, How::Tap, Where::Deck, "the song plays (on any page): what lands goes into it where it lands, mutes, FILL, cards, chords and knobs, until REC or STOP; the lane keys sound and are not written. An empty song is made as you play, a slot for each Ground you go to", true},
    {Key::Rec, How::Shift, Where::Any, "open the audio recorder", true, "RECORDER"},
    {Key::Rec, How::Hold, Where::Any, "record for as long as it is held", true},
    {Key::Up, How::Tap, Where::Any, "the lane before (SOUNDS: and its shelf). A step held: an octave up", true},
    {Key::Up, How::Tap, Where::Lists, "the row above", true, "ROW UP"},
    {Key::Down, How::Tap, Where::Any, "the lane after. A step held: an octave down", true},
    {Key::Down, How::Tap, Where::Lists, "the row below", true, "ROW DOWN"},
    {Key::Up, How::Shift, Where::Step, "the bar after", true, "BAR ON"},
    {Key::Down, How::Shift, Where::Step, "the bar before", true, "BAR BACK"},
    {Key::Left, How::Tap, Where::Any, "the page before of the key on show, and round", true},
    {Key::Left, How::Tap, Where::Home, "the Ground before (playing: the one before that has music)", true, "GROUND BACK"},
    {Key::Left, How::Tap, Where::Step, "the eight steps before (a step held: it is a step shorter)", true, "EIGHT BACK"},
    {Key::Left, How::Tap, Where::Notes, "the hit before is picked, and the knobs are its own (a note just written, held: it is a step shorter)", true, "HIT BACK"},
    {Key::Left, How::Shift, Where::Step, "the step before is picked, on or off", true, "STEP BACK"},
    {Key::Left, How::Tap, Where::World, "the World before it on this Ground, if it has more than one", true, "LAST WORLD"},
    {Key::Left, How::Tap, Where::Fx, "the lane's effect before, in the order the sound goes through them", true, "PLACE BACK"},
    {Key::Left, How::Tap, Where::Sounds, "the sound before on the shelf (KITS: the kit)", true, "SOUND BACK"},
    {Key::Left, How::Tap, Where::Projects, "the row before on the shelf", true, "SONG BACK"},
    {Key::Left, How::Shift, Where::Harmony, "INFO's page before, and round", true, "PAGE BACK"},
    {Key::Left, How::Shift, Where::Evening, "INFO's page before, and round", true, "PAGE BACK"},
    {Key::Left, How::Tap, Where::Evening, "nothing: it says that the other pages are nine dots with it", true},
    {Key::Left, How::Tap, Where::Harmony, "a walk back along the jetty, a chord at a time, and stopped it is heard; it ends at the first (nine dots: the page before)", true, "CHORD BACK"},
    {Key::Right, How::Tap, Where::Any, "the page after of the key on show, and round", true},
    {Key::Right, How::Tap, Where::Home, "the Ground after (playing: the next that has music; an empty one is L held and its lane key)", true, "GROUND ON"},
    {Key::Right, How::Shift, Where::Home, "a copy of this Ground in the next empty one, and go there", true, "COPY ON"},
    {Key::Right, How::Tap, Where::Step, "the eight steps after (a step held: it is a step longer)", true, "EIGHT ON"},
    {Key::Right, How::Tap, Where::Notes, "the hit after is picked, and the knobs are its own (a note just written, held: it is a step longer)", true, "HIT ON"},
    {Key::Right, How::Shift, Where::Step, "the step after is picked, on or off", true, "STEP ON"},
    {Key::Right, How::Tap, Where::World, "the next World on this Ground, if it has more than one", true, "NEXT WORLD"},
    {Key::Right, How::Tap, Where::Fx, "the lane's effect after", true, "PLACE ON"},
    {Key::Right, How::Tap, Where::Sounds, "the sound after on the shelf (KITS: the kit)", true, "SOUND ON"},
    {Key::Right, How::Tap, Where::Projects, "the row after on the shelf", true, "SONG ON"},
    {Key::Right, How::Shift, Where::Harmony, "INFO's page after, and round", true, "PAGE ON"},
    {Key::Right, How::Shift, Where::Evening, "INFO's page after, and round", true, "PAGE ON"},
    {Key::Right, How::Tap, Where::Evening, "nothing: it says that the other pages are nine dots with it", true},
    {Key::Right, How::Tap, Where::Harmony, "a walk on along the jetty, to the NEXT berth past the last chord, where it ends (nine dots: the page after)", true, "CHORD ON"},
    {Key::Ok, How::Tap, Where::Any, "nothing, where nothing is there to pick: it says so", true},
    {Key::Ok, How::Shift, Where::Shaping, "save the lane's sound as a preset", true, "SAVE"},
    {Key::Ok, How::Shift, Where::Step, "keep the lane's own steps as a phrase of this song (MINE 1 to 8), for any lane's PHRASE knob", true, "SAVE"},
    {Key::Ok, How::Tap, Where::Step, "the step held or picked on or off. On a phrase from a MIDI file with chords: they become the Ground's chords", true},
    {Key::Ok, How::Tap, Where::Harmony, "BORROW the chord you stand at from the parallel scale, or put it back in key", true},
    {Key::Ok, How::Shift, Where::Harmony, "TURNAROUND on or off: the last bar of a held FILL plays the V, and the bar line it drops on the I", true, "TURNAROUND"},
    {Key::Ok, How::Twice, Where::Any, "CABLES, LANES: the demo plays by itself; the first touch gives the song back as it was, and does nothing else", true},
    {Key::Ok, How::Tap, Where::Projects, "load the song on the row", true},
    {Key::Ok, How::Tap, Where::Setup, "nothing", true},
    {Key::Ok, How::Tap, Where::Taught, "nothing", true},
    {Key::Ok, How::Shift, Where::Projects, "save the song on the row (NEW or a factory song: into the first empty slot)", true, "SAVE"},
    {Key::Ok, How::Tap, Where::Sounds, "the lane keeps the sound on show, and the shelf stays. On KITS: the kit on every lane; on its last row, KEEP AS KIT, the song's sounds and effects go to the card as a kit, under the name the second and third knobs type", true, "KEEP"},
    {Key::Ok, How::Shift, Where::Sounds, "save the lane's sound as a preset; on a kit or an alternate, swap now instead of on the bar", true, "SAVE"},
    {Key::Ok, How::Tap, Where::Table, "the picked hand slot's card lands on the bar, or lifts when it is down", true},
    {Key::Ok, How::Shift, Where::Table, "the picked hand slot's card lands or lifts now", true, "NOW"},
    {Key::Ok, How::WithTemp, Where::Table, "mints a card of your own: what TEMP holds, kept to play again from the hand", true, "MINT"},
    {Key::Ok, How::Tap, Where::Deck, "a copy of the picked slot after it (an empty song: the Ground on show becomes slot 1)", true},
    {Key::Ok, How::Shift, Where::Deck, "deal what the last top knob shows. NEXT PART: a CHORUS, BREAKDOWN, DROP or BRIDGE of the picked slot's Ground, into the next empty Ground and a slot after it. STARTER: that Starter onto the picked slot's Ground (not the Ground that is playing)", true, "DEAL"},
    {Key::Ok, How::Tap, Where::Fx, "while the top knobs choose: done", true},
    {Key::Ok, How::Tap, Where::MixPage, "while the top knobs choose: done", true},
    {Key::Ok, How::Shift, Where::MixPage, "the effect on show off while this Ground plays, or on again", true, "OFF HERE"},
    {Key::Ok, How::Tap, Where::World, "while the top knobs choose: done", true},
    {Key::Ok, How::Shift, Where::Fx, "the effect on show off while this Ground plays, or on again", true, "OFF HERE"},
    {Key::Add, How::Tap, Where::Any, "PRINT: what the lane played becomes its steps", true},
    {Key::Add, How::Tap, Where::Any, "TEMP held: keep the turns made in this hold", true},
    {Key::Add, How::Tap, Where::Any, "KEYS on: lit notes. A lane key lights its note and it plays by itself, one alone every half bar, more in turns; a lit key puts its note out. Again, on any page: all out", true},
    {Key::Add, How::Tap, Where::Deck, "KEEP THAT: what every lane just played becomes the next empty Ground, with a slot after the picked one", true, "KEEP"},
    {Key::Add, How::Hold, Where::Any, "+ lane keys: PRINT those lanes", true},
    {Key::Add, How::Shift, Where::Deck, "deal the Round under the ROUND knob: a shuffled song of this project's Grounds and cards, in place of the song; while anything plays it starts on the next bar", true, "DEAL ROUND"},
    {Key::Copy, How::Tap, Where::Any, "copy the lane's rhythm and steps (never its sound)", true},
    {Key::Copy, How::Hold, Where::Any, "+ a lane key: copy that lane. The lane picked stays", true},
    {Key::Copy, How::Shift, Where::Any, "copy the whole Ground", true, "GROUND"},
    {Key::Copy, How::Hold, Where::Table, "+ three bars: hold the picked card, when it is one you minted, to paste here or in another song", true},
    {Key::Copy, How::Hold, Where::Projects, "+ three bars: hold the saved song on the row", true},
    {Key::Copy, How::Hold, Where::Fx, "+ three bars: hold the effect on show, for any place of any lane", true},
    {Key::Copy, How::Hold, Where::Step, "+ three bars: hold the step picked: its note, its knobs and its locks (a step under your finger: C alone)", true},
    {Key::Copy, How::Hold, Where::Harmony, "+ three bars: hold the chord you stand at", true},
    {Key::Copy, How::Hold, Where::Deck, "+ three bars: hold the picked slot", true},
    {Key::Clear, How::Tap, Where::Any, "clear the lane's edits: written steps all go, a rhythm or a world plays on (a step lock open: its locks)", true},
    {Key::Clear, How::Twice, Where::Any, "empty the lane", true},
    {Key::Clear, How::Hold, Where::Any, "+ a lane key: clear that lane's edits (the same lane twice: empty it); + a knob: back to the value it starts with. The lane picked stays", true},
    {Key::Clear, How::Shift, Where::Any, "twice: empty the Ground (the sounds stay)", true, "GROUND"},
    {Key::Clear, How::Hold, Where::Harmony, "+ three bars: the chord you stand at is untied, and the ones after it close up (one always stays)", true},
    {Key::Clear, How::Tap, Where::Table, "the picked card leaves the hand (down on the table, it lifts first)", true},
    {Key::Clear, How::Twice, Where::Table, "a card you minted is thrown away for good", true},
    {Key::Clear, How::Tap, Where::Sounds, "on KITS: asks before a kit you kept is deleted, and says why any other row stays (the lane is left alone)", true},
    {Key::Clear, How::Twice, Where::Sounds, "on KITS: the kit you kept is deleted from the card; UNDO straight after puts it back", true, "DELETE"},
    {Key::Clear, How::Tap, Where::Fx, "the effect on show back to the first preset of its model", true, "RESET"},
    {Key::Clear, How::Tap, Where::Step, "take away the steps held, or the one framed; never the lane", true, "REMOVE"},
    {Key::Clear, How::Tap, Where::Mix, "nothing: it works on the pages after it", true},
    {Key::Clear, How::Tap, Where::MixPage, "the effect on show back to its defaults (its model stays, and the lane's send)", true, "RESET"},
    {Key::Clear, How::Tap, Where::Setup, "nothing", true},
    {Key::Clear, How::Tap, Where::Taught, "the controller on the row is forgotten: its knob is yours alone again", true, "FORGET"},
    {Key::Clear, How::Tap, Where::Deck, "take the picked slot out of the song (CHANGES: the change picked with CHANGE, and the slot stays)", true},
    {Key::Clear, How::Shift, Where::Deck, "take the picked slot's changes out, and keep the slot", true, "CLEAR SLOT"},
    {Key::Clear, How::Twice, Where::Projects, "delete the song on the row from the card", true, "DELETE"},
    {Key::Paste, How::Tap, Where::Any, "paste onto the lane", true},
    {Key::Paste, How::Hold, Where::Any, "+ lane keys: paste onto each of those lanes. The lane picked stays", true},
    {Key::Paste, How::Shift, Where::Any, "paste the whole Ground", true, "GROUND"},
    {Key::Paste, How::Hold, Where::Fx, "+ three bars: the held effect into the place on show", true},
    {Key::Paste, How::Hold, Where::Step, "+ three bars: the held step onto the one picked (steps under your fingers: P alone)", true},
    {Key::Paste, How::Hold, Where::Harmony, "+ three bars: the held chord is tied up after the one you stand at, and you stand at it (sixteen at most)", true},
    {Key::Paste, How::Hold, Where::Deck, "+ three bars: the held slot after the picked one", true},
    {Key::Paste, How::Hold, Where::Table, "+ three bars: the held card becomes one of this song's own, in the hand", true},
    {Key::Paste, How::Hold, Where::Projects, "+ three bars: a second one of the held song, with the next number in its name: in this slot, or the first empty one", true},
    {Key::Mute, How::Tap, Where::Any, "mute or unmute the lane (playing: on the bar)", true},
    {Key::Mute, How::Hold, Where::Any, "+ lane keys: mute or unmute those lanes (playing: on the bar; SHIFT: on the next step); the selected lane stays. Hold the lane key too: that lane alone, and again: the others back", true},
    {Key::Mute, How::Shift, Where::Any, "mute or unmute on the next step", true, "MUTE NOW"},
    {Key::Fill, How::Hold, Where::Any, "a fill while held; lane keys accent", true},
    {Key::Fill, How::Shift, Where::Any, "drain Energy to the bar line while held", true, "DRAIN"},
    {Key::StepK, How::Hold, Where::Any, "TEMP: knobs turned while held go home when it is let go", true},
    {Key::Spare, How::Hold, Where::Any, "KNOBS: the knobs a level up while it is held (FX and WORLD: which one; MIX: the whole mix; HARMONY: the key and the whole Ground), or the one that lies behind each of them (HOME: SWING, ALL RESO, ALL PUMP and WIDTH over the lane's REVERB, RESO, PUMP and PAN; CABLES: SONG CHANGE and CHORDS ON; MOD: what each mover moves, and what moves it; PRISM's OSC and FILTER, DRUM's EXCITE, COLOUR and MIX's EQ: the page behind). On EXCITE the first knob is TYPE, the lane's engine; on SAMPLE the folder is beside it. On STEPS, where a phrase plays, FILL's knob is ROTATE. Any other knob: a click is a twentieth of the knob, and on a sample knob the next folder", true},
    {Key::Spare, How::Tap, Where::Harmony, "a level up, and stay: KEY, SCALE, WANDER, ADVANCE, TURNAROUND and the whole Ground's STACK, SPREAD and RATE; again: the knobs of the chord you stand at", true, "KEY AND GROUND"},
    {Key::Spare, How::Tap, Where::Fx, "a level up, and stay: the top knobs pick the effect, its model, a preset and its place; again: done", true, "CHOOSE"},
    {Key::Spare, How::Tap, Where::World, "a level up, and stay: the top knobs pick the world, its preset, its seed and the lane it hears; again: done, and a world no lane plays goes to the lane", true, "CHOOSE"},
    {Key::Spare, How::Tap, Where::MixPage, "a level up, and stay: the effect's model, its presets and how loud it comes back, on the top knobs; again: down", true, "CHOOSE"},
    {Key::Amp, How::Hold, Where::Any, "MOD: + a turned knob: a mover starts to move what the knob sets, and the turn is how far; the knob itself stays (MIX: the lane whose knob it is)", true},
    {Key::ModK, How::Hold, Where::Any, "THROW: + a lane key, the lane full into the shared DELAY while held (SHIFT: REVERB), or what MIX has in their places; the lane key again in the hold latches it, once more lets it go", true},
    {Key::Glob, How::Hold, Where::Any, "the table and the hand on screen; + a lane key, that card lands on the bar line (on the table: lifts)", true},
    {Key::Glob, How::Shift, Where::Any, "+ a lane key: the card lands or lifts on the next step", true, "CARD NOW"},
    {Key::Info, How::Hold, Where::Any, "HARMONY: + lane keys 1-7 play chords I-VII on the bar (SHIFT: now; REC: written into the slot, or into the song while it plays), 8 the last again, 9 and 10 the key a fifth down and up; stopped, they write the chord where you stand on HARMONY, and the lanes that play chords sound it while the key is down", true},
    {Key::Info, How::Hold, Where::Any, "MIDI: + a turned knob, then move a controller: it turns that knob from now on (the small ring instead: its controller is forgotten); + TEMP instead of a knob: it is MORPH, a pedal into what the last TEMP hold turned", true},
    {Key::PartK, How::Tap, Where::Sounds, "back to the page before", true},
    {Key::Mixer, How::Hold, Where::Any, kBorrow, true},
    {Key::Osc1, How::Hold, Where::Any, "held, the lane keys send lanes into the World on show, and out of theirs, all on one bar line (again: that lane stays)", true},
    {Key::Osc2, How::Hold, Where::Any, kBorrow, true},
    {Key::Osc2, How::Hold, Where::Notes, kPageLanes, true},
    {Key::Osc2, How::Tap, Where::Notes, kWholeLane, true},
    {Key::Osc2, How::Shift, Where::Any, "KEYS: on the pages of one lane's sound (EXCITE, BODY, COLOUR, SOUNDS, MOD, FX) the lane keys play it, as they always do on NOTES: 1 to 8 the song's scale from the key note, nine dots held a semitone higher, 9 and 10 an octave down and up. From any other page it opens NOTES. Again, or L: the lane keys are the lanes", true, "KEYS"},
    {Key::Sub, How::Hold, Where::Any, kBorrow, true},
    {Key::Sub, How::Hold, Where::Step, kPageLanes, true},
    {Key::Sub, How::Tap, Where::Step, kWholeLane, true},
    {Key::Sub, How::Shift, Where::Step, "back to the music: the page goes with the song again", true, "FOLLOW"},
    {Key::Flt1, How::Hold, Where::Any, kBorrow, true},
    {Key::Flt2, How::Hold, Where::Any, kBorrow, true},
    {Key::Grit, How::Hold, Where::Any, kBorrow, true},
    {Key::Grit, How::Shift, Where::Any, "the whole mix's filter, drive, bits and rate, in gold; the key alone: the lane's", true, "WHOLE MIX"},
    {Key::Amp, How::Shift, Where::Any, "four movers for the whole mix, in gold; the key alone: the lane's", true, "WHOLE MIX"},
    {Key::Info, How::Shift, Where::Any, "CABLES, how the MIDI and SYNC sockets are used, LANES, what each lane hears and sends, and TAUGHT, which controller turns what", true, "CABLES"},
    {Key::ModK, How::Shift, Where::Any, "the two effects every lane shares (EFFECT A, EFFECT B), in gold; the key alone: the lane's", true, "WHOLE MIX"},
    {Key::Mixer, How::Shift, Where::Any, "the whole mix (MIX, EQ, COMP, PUMP), in gold; the key alone: the lane's", true, "WHOLE MIX"},
    {Key::Lane, How::Tap, Where::Any, "HOME", true},
    {Key::Lane, How::Hold, Where::Any, "Grounds: + lane keys 1-10 go to Ground 1-10 after the one playing, and the page you were on stays; on DECK SONG, stopped, write that Ground into the picked slot and move on", true},
    {Key::SongK, How::Tap, Where::Any, "undo: what still waits for the bar, then every press and every turn, the last first", true},
    {Key::SongK, How::Shift, Where::Any, "redo what undo took back", true, "REDO"},
    {Key::Shift, How::Hold, Where::Any, "the other half of a key (SHIFT + it)", true},
    {kLaneKeys, How::Tap, Where::Home, "play the lane's sound and select the lane", true},
    {kLaneKeys, How::Shift, Where::Home, "select the lane without playing it", true, "SELECT"},
    {kLaneKeys, How::Tap, Where::Sounding, "play the lane's sound and select the lane (nine dots held: select it in silence)", true},
    {kLaneKeys, How::Tap, Where::Table, "the hand's cards: key n lands card n on the bar, or lifts it when it is down", true},
    {kLaneKeys, How::Shift, Where::Table, "the hand's card lands or lifts now", true, "NOW"},
    {kLaneKeys, How::Tap, Where::Harmony, "keys 1-7 play chords I-VII on the bar, 8 the last again, 9 and 10 move the key, as with I held; stopped, they write the chord where you stand and you step on (at the NEXT berth one more is tied up), and the lanes that play chords sound it while the key is down", true},
    {kLaneKeys, How::Shift, Where::Harmony, "playing, the chord plays now; stopped, you go to that chord of the jetty", true, "NOW / GO TO"},
    {kLaneKeys, How::Tap, Where::Step, "1 to 8 are the eight steps on show, on or off", true},
    {kLaneKeys, How::Tap, Where::Notes, "play the lane: 1 to 8 the song's scale from the key note, nine dots held a semitone higher, 9 and 10 an octave down and up (a sliced lane: its first ten slices). A hit picked takes the note; REC on writes, playing where it falls, stopped one step after another", true},
    {kLaneKeys, How::Hold, Where::Step, "a step, or several: the knobs are theirs alone, and stay so until the page's key, a tap or an arrow; meanwhile the arrows make them longer or shorter, + and \xE2\x88\x92 go an octave (on a sliced lane four slices), and C, P and the small ring work on them", true},
    {kLaneKeys, How::Shift, Where::Step, "select the lane", true},
    {kLaneKeys, How::Tap, Where::Any, "select the lane, in silence", true},
    {kLaneKeys, How::Tap, Where::Mix, "select the lane; while nothing plays, hear its sound too", true},
    {kLaneKeys, How::Hold, Where::Mix, "several at once: the knobs in the lane's colour turn those lanes together, each from where it is", true},
    {kLaneKeys, How::Shift, Where::Mix, "solo: hear that lane alone, with any others picked so; again: no more. It stays on other pages until it is let go", true, "SOLO"},
    {kLaneKeys, How::Tap, Where::Evening, "knock back: the lane plays, and while the song is stopped it is answered", true},
    {kLaneKeys, How::Shift, Where::Evening, "select the lane without playing it", true, "SELECT"},
};
inline constexpr int kGestureCount = (int)(sizeof(kGestures) / sizeof(kGestures[0]));

// What the device itself reads: the rows with a `brief`, without the sentences (they are for the manual and the tests, and would be 4 KB of flash).
struct Brief { Key key; How how; Where where; const char* brief; };
constexpr int briefCount() {
    int n = 0;
    for (const Gesture& g : kGestures) n += g.brief != nullptr;
    return n;
}
struct Briefs { Brief row[briefCount()]; };
constexpr Briefs briefs() {
    Briefs b{};
    int n = 0;
    for (const Gesture& g : kGestures) if (g.brief) b.row[n++] = {g.key, g.how, g.where, g.brief};
    return b;
}
inline constexpr Briefs kBriefs = briefs();

// What a key that opens no page is called on the panel map (SHIFT held), at most 10 characters; a page key shows its page's name (Views.h kViews).
constexpr const char* nameOf(Key k) {
    switch (k) {
        case Key::Stop: return "STOP"; case Key::Play: return "PLAY"; case Key::Rec: return "REC";
        case Key::Up: return "LANE UP"; case Key::Down: return "LANE DOWN"; case Key::Left: return "FACE BACK"; case Key::Right: return "FACE ON";
        case Key::Ok: return "OK"; case Key::Add: return "PRINT"; case Key::Clear: return "CLEAR"; case Key::Copy: return "COPY"; case Key::Paste: return "PASTE";
        case Key::Mute: return "MUTE"; case Key::Fill: return "FILL"; case Key::StepK: return "TEMP"; case Key::Spare: return "KNOBS";
        case Key::Lane: return "HOME"; case Key::SongK: return "UNDO"; case Key::Shift: return "SHIFT";
        default: return nullptr;
    }
}

// Where a page's rows stop, the wider set it belongs to goes on: two pages are lists
constexpr Where wider(Where w) {
    switch (w) {
        case Where::Deck: case Where::Table: return Where::Lists;
        case Where::MixPage: return Where::Mix;
        case Where::Notes: return Where::Step;
        default: return Where::Any;
    }
}

// The row for a press (or SHIFT + it) on a page: that page's first, then the wider set's, then anywhere's; null when none has a brief
inline const Brief* briefAt(Key k, bool shift, Where here) {
    for (Where w = here;; w = wider(w)) {
        for (const Brief& g : kBriefs.row)
            if (g.key == k && g.where == w && (shift ? g.how == How::Shift : g.how == How::Tap || g.how == How::Twice)) return &g;
        if (w == Where::Any) return nullptr;
    }
}
inline const char* nameOn(Key k, Where here) {   // the key's name, as that page has it
    const Brief* g = briefAt(k, false, here);
    return g ? g->brief : nameOf(k);
}
// The SHIFT + key row for a page; null when SHIFT + the key does nothing there (Ui::pressKey asks it before three bars' bigger action)
inline const Brief* shiftRow(Key k, Where here) { return briefAt(k, true, here); }

// The page as the rows name it
inline Where whereAt(Place p, int face) {
    switch (p) {
        case Place::Home: return Where::Home;
        case Place::World: return Where::World;
        case Place::Step: return Where::Step;
        case Place::Fx: return Where::Fx;
        case Place::Info: return face == 0 ? Where::Harmony : face == 1 ? Where::Evening : face == 2 || face == 3 ? Where::Any : face == 6 ? Where::Taught : Where::Setup;
        case Place::Mix: return face ? Where::MixPage : Where::Mix;
        case Place::Notes: return Where::Notes;
        case Place::Deck: return face == 0 ? Where::Table : Where::Deck;
        case Place::Memory: return Where::Projects;
        case Place::File: return Where::Sounds;
        case Place::Excite: case Place::Body: case Place::Colour: return Where::Shaping;
        default: return Where::Any;
    }
}

constexpr const char* howOf(How h) {
    switch (h) {
        case How::Tap: return "press"; case How::Shift: return "SHIFT +"; case How::Hold: return "hold";
        case How::Twice: return "twice"; case How::WithRec: return "REC held +"; case How::WithTemp: return "TEMP held +";
    }
    return "?";
}
constexpr const char* whereOf(Where w) {
    switch (w) {
        case Where::Any: return "anywhere"; case Where::Home: return "HOME"; case Where::Step: return "STEPS"; case Where::Lists: return "a list";
        case Where::Fx: return "FX"; case Where::Harmony: return "HARMONY"; case Where::Setup: return "CABLES, LANES"; case Where::Taught: return "TAUGHT"; case Where::Evening: return "INFO EVENING"; case Where::Projects: return "PROJECTS"; case Where::Sounds: return "SOUNDS"; case Where::Sounding: return "the sound pages, MOD, FX, SOUNDS"; case Where::Shaping: return "EXCITE, BODY, COLOUR"; case Where::Mix: return "MIX"; case Where::MixPage: return "MIX'S PAGES"; case Where::Notes: return "NOTES";
        case Where::World: return "WORLD";
        case Where::Deck: return "DECK SONG"; case Where::Table: return "DECK HAND";
    }
    return "?";
}

}  // namespace app::keymap

#endif
