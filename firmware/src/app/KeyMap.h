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
inline constexpr const char* kBorrow =
    "borrow its page: use a knob or a key there, let go, and the page before is back, on the same step";

inline constexpr const char* kWholeLane =
    "a step picked: the knobs are the whole lane's again. None: back to the page before";

// In panel order: the left keypad, the right block, the lane keys.
inline constexpr Gesture
    kGestures
        [] =
            {
                {Key::Stop, How::Tap, Where::Any, "stop (and cancel an export)", true},
                {Key::Play, How::Tap, Where::Any, "play, or stop", true},
                {Key::Play, How::Tap, Where::Deck, "play the song from the slot picked, or stop", true},
                {Key::Play, How::Shift, Where::Any,
                 "the whole song, from its first slot. While a Ground plays it comes in on the bar line, and the same again calls it off; while the song plays: stop",
                 true, "THE SONG"},
                {Key::Play, How::WithRec, Where::Any, "keep recording on until REC again (and play)", true},
                {Key::Rec, How::Tap, Where::Any,
                 "record what the lane keys play into the steps, until REC or STOP (stopped: from PLAY on)", true},
                {Key::Rec, How::Tap, Where::Deck,
                 "the song plays (on any page): what lands goes into it where it lands, mutes, FILL, cards, chords and knobs, until REC or STOP; the lane keys sound and are not written. An empty song is made as you play, a slot for each Ground you go to",
                 true},
                {Key::Rec, How::Shift, Where::Any, "open the audio recorder", true, "RECORDER"},
                {Key::Rec, How::Hold, Where::Any, "record for as long as it is held", true},
                {Key::Up, How::Tap, Where::Any, "the lane before (SOUNDS: and its shelf). A step held: an octave up",
                 true},
                {Key::Down, How::Tap, Where::Any, "the lane after. A step held: an octave down", true},
                {Key::Left, How::Tap, Where::Any, "the page before of the key on show, and round", true},
                {Key::Left, How::Tap, Where::Home, "the Ground before (playing: the one before that has music)", true,
                 "GROUND BACK"},
                {Key::Left, How::Tap, Where::Step, "the eight steps before (a step held: it is a step shorter)", true,
                 "EIGHT BACK"},
                {Key::Left, How::Tap, Where::Notes,
                 "the hit before is picked, and the knobs are its own (a note just written, held: it is a step shorter)",
                 true, "HIT BACK"},
                {Key::Left, How::Tap, Where::Table, "the hand slot before", true, "CARD BACK"},
                {Key::Left, How::Tap, Where::Deck, "the song's slot before", true, "SLOT BACK"},
                {Key::Left, How::Tap, Where::World, "the World before it on this Ground, if it has more than one", true,
                 "LAST WORLD"},
                {Key::Left, How::Tap, Where::Fx, "the lane's effect before, in the order the sound goes through them",
                 true, "PLACE BACK"},
                {Key::Left, How::Tap, Where::Sounds, "the sound before on the shelf (KITS: the kit)", true,
                 "SOUND BACK"},
                {Key::Left, How::Tap, Where::Projects, "the row before on the shelf", true, "SONG BACK"},
                {Key::Left, How::Tap, Where::Harmony,
                 "a walk back along the jetty, a chord at a time, and stopped it is heard; it ends at the first", true,
                 "CHORD BACK"},
                {Key::Right, How::Tap, Where::Any, "the page after of the key on show, and round", true},
                {Key::Right, How::Tap, Where::Home,
                 "the Ground after (playing: the next that has music; an empty one is L held and its lane key)", true,
                 "GROUND ON"},
                {Key::Right, How::Tap, Where::Step, "the eight steps after (a step held: it is a step longer)", true,
                 "EIGHT ON"},
                {Key::Right, How::Tap, Where::Notes,
                 "the hit after is picked, and the knobs are its own (a note just written, held: it is a step longer)",
                 true, "HIT ON"},
                {Key::Right, How::Tap, Where::Table, "the hand slot after", true, "CARD ON"},
                {Key::Right, How::Tap, Where::Deck, "the song's slot after", true, "SLOT ON"},
                {Key::Right, How::Tap, Where::World, "the next World on this Ground, if it has more than one", true,
                 "NEXT WORLD"},
                {Key::Right, How::Tap, Where::Fx, "the lane's effect after", true, "PLACE ON"},
                {Key::Right, How::Tap, Where::Sounds, "the sound after on the shelf (KITS: the kit)", true, "SOUND ON"},
                {Key::Right, How::Tap, Where::Projects, "the row after on the shelf", true, "SONG ON"},
                {Key::Right, How::Tap, Where::Harmony,
                 "a walk on along the jetty, to the NEXT berth past the last chord, where it ends", true, "CHORD ON"},
                {Key::Ok, How::Tap, Where::Any, "nothing, where nothing is there to pick: it says so", true},
                {Key::Ok, How::Shift, Where::Any,
                 "save the song: where it lives, or, a new one, in the first empty slot (PROJECTS: in the slot picked). Over a save it asks, and three bars, with nine dots or without, answers",
                 true, "SAVE SONG"},
                {Key::Ok, How::Tap, Where::Step,
                 "the step held or picked on or off. On a phrase from a MIDI file with chords: they become the Ground's chords",
                 true},
                {Key::Ok, How::Tap, Where::Harmony,
                 "BORROW the chord you stand at from the parallel scale, or put it back in key", true},
                {Key::Ok, How::Twice, Where::Any,
                 "CABLES, LANES: the demo plays by itself; the first touch gives the song back as it was, and does nothing else",
                 true},
                {Key::Ok, How::Tap, Where::Projects, "load the song on the row", true},
                {Key::Ok, How::Tap, Where::Setup, "nothing", true},
                {Key::Ok, How::Tap, Where::Taught, "nothing", true},
                {Key::Ok, How::Tap, Where::Sounds,
                 "the lane keeps the sound on show, and the shelf stays. On KITS: the kit on every lane; on its last row, KEEP AS KIT, the song's sounds and effects go to the card as a kit, under the name the second and third knobs type",
                 true, "KEEP"},
                {Key::Ok, How::Tap, Where::Table,
                 "the picked hand slot's card lands on the bar, or lifts when it is down", true},
                {Key::Ok, How::WithTemp, Where::Table,
                 "mints a card of your own: what TEMP holds, kept to play again from the hand", true, "MINT"},
                {Key::Ok, How::Tap, Where::Deck,
                 "what NEXT PART, STARTER or ROUND has drawn is dealt. A next part: a CHORUS, BREAKDOWN, DROP or BRIDGE of the picked slot's Ground, into the next empty Ground and a slot after it. A Starter: onto the picked slot's Ground. A Round: a shuffled song of this project's Grounds and cards, in place of the song; while anything plays it starts on the next bar. With nothing drawn: a copy of the picked slot after it (an empty song: the Ground on show becomes slot 1)",
                 true},
                {Key::Ok, How::Tap, Where::Fx,
                 "the effect on show off while this Ground plays, or on again. While the top knobs choose: done", true},
                {Key::Ok, How::Tap, Where::MixPage,
                 "the effect on show off while this Ground plays, or on again. While the top knobs choose: done", true},
                {Key::Ok, How::Tap, Where::World, "while the top knobs choose: done", true},
                {Key::Add, How::Tap, Where::Any, "PRINT: what the lane just played becomes its steps, on every page",
                 true},
                {Key::Add, How::Tap, Where::Any, "TEMP held: keep the turns made in this hold", true},
                {Key::Add, How::Tap, Where::Any,
                 "KEYS on: lit notes. A lane key lights its note and it plays by itself, one alone every half bar, more in turns; a lit key puts its note out. Again, on any page: all out",
                 true},
                {Key::Add, How::Hold, Where::Any, "+ lane keys: PRINT those lanes", true},
                {Key::Add, How::Hold, Where::Shaping, "+ three bars: keep the lane's sound for later, as a preset",
                 true},
                {Key::Add, How::Hold, Where::Sounds, "+ three bars: keep the lane's sound for later, as a preset",
                 true},
                {Key::Add, How::Hold, Where::Step,
                 "+ three bars: keep the lane's own steps as a phrase of this song (MINE 1 to 8), for any lane's PHRASE knob",
                 true},
                {Key::Add, How::Shift, Where::Any,
                 "KEEP THAT: what every lane just played becomes the next empty Ground, and you go there (the song\'s slots stay)",
                 true, "KEEP ALL"},
                {Key::Copy, How::Tap, Where::Any, "copy the lane's rhythm and steps (never its sound)", true},
                {Key::Copy, How::Hold, Where::Any, "+ a lane key: copy that lane. The lane picked stays", true},
                {Key::Copy, How::Shift, Where::Any, "copy the whole Ground", true, "GROUND"},
                {Key::Copy, How::Hold, Where::Table,
                 "+ three bars: hold the picked card, when it is one you minted, to paste here or in another song",
                 true},
                {Key::Copy, How::Hold, Where::Projects, "+ three bars: hold the saved song on the row", true},
                {Key::Copy, How::Hold, Where::Fx, "+ three bars: hold the effect on show, for any place of any lane",
                 true},
                {Key::Copy, How::Hold, Where::Step,
                 "+ three bars: hold the step picked: its note, its knobs and its locks (a step under your finger: C alone)",
                 true},
                {Key::Copy, How::Hold, Where::Harmony, "+ three bars: hold the chord you stand at", true},
                {Key::Copy, How::Hold, Where::Deck, "+ three bars: hold the picked slot", true},
                {Key::Clear, How::Tap, Where::Any,
                 "ask, by the lane's name, whether to empty the lane in hand (steps under your fingers: those steps, at once)",
                 true},
                {Key::Clear, How::Twice, Where::Any,
                 "empty the lane in hand: its steps, and the phrase or the World that plays it; the sound stays", true},
                {Key::Clear, How::Hold, Where::Any,
                 "+ lane keys: empty those lanes, each at once. The lane picked stays", true},
                {Key::Clear, How::Hold, Where::Any, "+ a knob: back to the value it starts with", true},
                {Key::Clear, How::Shift, Where::Any, "twice: empty the Ground (the sounds stay)", true, "GROUND"},
                {Key::Clear, How::Hold, Where::Step,
                 "+ three bars: the step picked is taken away; with its lock open, only its locks", true},
                {Key::Clear, How::Hold, Where::Harmony,
                 "+ three bars: the chord you stand at is untied, and the ones after it close up (one always stays)",
                 true},
                {Key::Clear, How::Hold, Where::Table,
                 "+ three bars: the picked card leaves the hand (down on the table, it lifts first); the same again throws one you minted away for good",
                 true},
                {Key::Clear, How::Hold, Where::Deck,
                 "+ three bars: the picked slot out of the song (CHANGES: the change picked with CHANGE, and the slot stays)",
                 true},
                {Key::Clear, How::Hold, Where::Sounds,
                 "+ three bars, on KITS: asks, and the same again deletes the kit you kept from the card; UNDO straight after puts it back",
                 true},
                {Key::Clear, How::Hold, Where::Projects,
                 "+ three bars: asks, and the same again deletes the song on the row from the card", true},
                {Key::Clear, How::Hold, Where::Fx,
                 "+ three bars: the effect on show back to the first preset of its model", true},
                {Key::Clear, How::Hold, Where::MixPage,
                 "+ three bars: the effect on show back to its defaults (its model stays, and the lane's send)", true},
                {Key::Clear, How::Hold, Where::Setup,
                 "+ three bars, on CABLES: asks, and the same again has every socket as it was on the first day", true},
                {Key::Clear, How::Hold, Where::Taught,
                 "+ three bars: asks, and the same again forgets the controller on the row: its knob is yours alone again",
                 true},
                {Key::Paste, How::Tap, Where::Any, "paste onto the lane", true},
                {Key::Paste, How::Hold, Where::Any,
                 "+ lane keys: paste onto each of those lanes. The lane picked stays", true},
                {Key::Paste, How::Shift, Where::Any,
                 "paste the Ground into the first empty one, from this one on, and go there; never over a Ground", true,
                 "GROUND"},
                {Key::Paste, How::Hold, Where::Fx, "+ three bars: the held effect into the place on show", true},
                {Key::Paste, How::Hold, Where::Step,
                 "+ three bars: the held step onto the one picked (steps under your fingers: P alone)", true},
                {Key::Paste, How::Hold, Where::Harmony,
                 "+ three bars: the held chord is tied up after the one you stand at, and you stand at it (sixteen at most)",
                 true},
                {Key::Paste, How::Hold, Where::Deck, "+ three bars: the held slot after the picked one", true},
                {Key::Paste, How::Hold, Where::Table,
                 "+ three bars: the held card becomes one of this song's own, in the hand", true},
                {Key::Paste, How::Hold, Where::Projects,
                 "+ three bars: a second one of the held song, with the next number in its name: in this slot, or the first empty one",
                 true},
                {Key::Mute, How::Tap, Where::Any,
                 "mute or unmute the lane (playing: on the bar, or where LANDS on HAND says)", true},
                {Key::Mute, How::Hold, Where::Any,
                 "+ lane keys: mute or unmute those lanes (playing: on the bar, or where LANDS on HAND says); the selected lane stays. Hold the lane key too: that lane alone, and again: the others back",
                 true},
                {Key::Mute, How::Shift, Where::Any,
                 "the break: everybody out on the bar line. M, or right S, brings them back on a bar line; M held + a lane key brings in that lane alone",
                 true, "BREAK"},
                {Key::Fill, How::Hold, Where::Any, "a fill while held; lane keys accent", true},
                {Key::Fill, How::Shift, Where::Any, "drain Energy to the bar line while held", true, "DRAIN"},
                {Key::StepK, How::Hold, Where::Any, "TEMP: knobs turned while held go home when it is let go", true},
                {Key::Spare, How::Hold, Where::Any,
                 "KNOBS: while it is held each knob is the one that lies behind it. HOME and HAND: SWING, ALL RESO, ALL PUMP and WIDTH, on HOME over the lane's REVERB, RESO, PUMP and PAN, on HAND with LANDS last. MIX: the lane's WIDTH, LOW FREQ and HIGH FREQ behind PAN, LOW and HIGH; its EQ: everybody's. MOD: what each mover moves, and what moves it. CABLES: SONG CHANGE and CHORDS ON. PRISM's OSC and FILTER, DRUM's EXCITE and COLOUR: the page behind. EXCITE: the first knob is TYPE, the lane's engine; SAMPLE: the folder beside it. STEPS, where a phrase plays: ROTATE for FILL. FX, WORLD, HARMONY, the song and the gold effects: a level up. A page with nothing behind says so, and its knobs stay",
                 true},
                {Key::Spare, How::Tap, Where::Any,
                 "the knobs behind, and stay, from lane to lane too; again, or another page: the page's own", true,
                 "KNOBS"},
                {Key::Spare, How::Tap, Where::Harmony,
                 "a level up, and stay: KEY, SCALE, WANDER, ADVANCE, TURNAROUND and the whole Ground's STACK, SPREAD and RATE; again: the knobs of the chord you stand at",
                 true, "KEY AND GROUND"},
                {Key::Spare, How::Tap, Where::Fx,
                 "a level up, and stay: the top knobs pick the effect, its model, a preset and its place; again: done",
                 true, "CHOOSE"},
                {Key::Spare, How::Tap, Where::World,
                 "a level up, and stay: the top knobs pick the world, its preset, its seed and the lane it hears; again: done, and a world no lane plays goes to the lane",
                 true, "CHOOSE"},
                {Key::Spare, How::Tap, Where::Deck,
                 "the changes in the slot picked, and stay: CHANGE and WHEN, the last two knobs; again: the slot's own",
                 true, "CHANGES"},
                {Key::Spare, How::Tap, Where::MixPage,
                 "a level up, and stay: the effect's model, its presets and how loud it comes back, on the top knobs; again: down",
                 true, "CHOOSE"},
                {Key::Amp, How::Hold, Where::Any,
                 "MOD: + a turned knob: a mover starts to move what the knob sets, and the turn is how far; the knob itself stays (MIX: the lane whose knob it is)",
                 true},
                {Key::ModK, How::Hold, Where::Any,
                 "THROW: + a lane key, the lane full into the shared DELAY while held, or what MIX has in its place; the lane key again in the hold latches it, once more lets it go",
                 true},
                {Key::Glob, How::Hold, Where::Any,
                 "the table and the hand on screen; + a lane key, that card lands on the bar line (on the table: lifts)",
                 true},
                {Key::Glob, How::Shift, Where::Any, "FINDS, what you have come across, then CREDITS", true, "FINDS"},
                {Key::Info, How::Hold, Where::Any,
                 "+ lane keys 1 to 7: the chords I to VII, 8 the last again. Playing, a chord lands on the bar (or where LANDS on HAND says), and REC writes it into the slot, or into the song while it plays. Stopped, the lanes that play chords sound it while the key is down, and on HARMONY REC writes it where you stand and you step on", true},
                {Key::Info, How::Hold, Where::Any,
                 "MIDI: + a turned knob, then move a controller: it turns that knob from now on (the small ring instead: its controller is forgotten); + TEMP instead of a knob: it is MORPH, a pedal into what the last TEMP hold turned",
                 true},
                {Key::PartK, How::Tap, Where::Sounds, "back to the page before", true},
                {Key::PartK, How::Shift, Where::Any, "KITS: ten sounds at once, the factory's and your own", true,
                 "KITS"},
                {Key::File, How::Shift, Where::Any,
                 "CABLES, how the MIDI and SYNC sockets are used, LANES, what each lane hears and sends, and TAUGHT, which controller turns what",
                 true, "MIDI"},
                {Key::Mixer, How::Hold, Where::Any, kBorrow, true},
                {Key::Osc1, How::Hold, Where::Any,
                 "held, the lane keys send lanes into the World on show, and out of theirs, all on one bar line (again: that lane stays)",
                 true},
                {Key::Osc2, How::Hold, Where::Any,
                 "+ lane keys: the notes of the lane in hand, 1 to 8 the song's scale from the key note, 9 and 10 an octave down and up (NOTES on a sliced lane: its first ten slices). On a page of its sound the page and its knobs stay; from any other, NOTES is there while it is held",
                 true},
                {Key::Osc2, How::Tap, Where::Notes, kWholeLane, true},
                {Key::Osc2, How::Shift, Where::Any,
                 "the lane keys stay notes, along the pages of the lane's sound too (EXCITE, BODY, COLOUR, SOUNDS, MOD, FX), and nine dots held is then a semitone higher; from any other page it opens NOTES. Again, L tapped, or another page: they are the lanes",
                 true, "NOTE KEYS"},
                {Key::Sub, How::Hold, Where::Any,
                 "+ lane keys 1 to 8: those of the eight steps on show, on or off, with REC or without; held on, a step's knobs. Let go, the page before is back",
                 true},
                {Key::Sub, How::Tap, Where::Step, kWholeLane, true},
                {Key::Sub, How::Shift, Where::Any,
                 "STEPS, and the lane keys stay its steps. Again, L tapped, or another page: they are the lanes", true,
                 "STEP KEYS"},
                {Key::Flt1, How::Hold, Where::Any, kBorrow, true},
                {Key::Flt2, How::Hold, Where::Any, kBorrow, true},
                {Key::Grit, How::Hold, Where::Any, kBorrow, true},
                {Key::Grit, How::Shift, Where::Any,
                 "the whole mix's filter, drive, bits and rate, in gold; the key alone: the lane's", true, "WHOLE MIX"},
                {Key::Amp, How::Shift, Where::Any, "four movers for the whole mix, in gold; the key alone: the lane's",
                 true, "WHOLE MIX"},
                {Key::Info, How::Shift, Where::Any,
                 "HARMONY, and the lane keys stay its chords. Again, L tapped, or another page: they are the lanes",
                 true, "CHORD KEYS"},
                {Key::Osc1, How::Shift, Where::Any,
                 "WORLD, and the lane keys stay the things of a World that has some to play (SWITCHYARD's doors). Again, L tapped, or another page: they are the lanes",
                 true, "DOOR KEYS"},
                {Key::ModK, How::Shift, Where::Any,
                 "the two effects every lane shares (EFFECT A, EFFECT B), in gold; the key alone: the lane's", true,
                 "WHOLE MIX"},
                {Key::Mixer, How::Shift, Where::Any,
                 "the whole mix (MIX, EQ, COMP, PUMP), in gold; the key alone: the lane's", true, "WHOLE MIX"},
                {Key::Lane, How::Tap, Where::Any, "HOME", true},
                {Key::Lane, How::Hold, Where::Any,
                 "Grounds: + lane keys 1-10 go to Ground 1-10 after the one playing, and the page you were on stays; on SONG, stopped, write that Ground into the picked slot and move on",
                 true},
                {Key::Lane, How::Shift, Where::Any,
                 "SONG: all the Grounds, in slots; KNOBS held or tapped there: the changes in the slot picked", true,
                 "SONG"},
                {Key::SongK, How::Tap, Where::Any,
                 "undo: what still waits for the bar, then every press and every turn, the last first", true},
                {Key::SongK, How::Shift, Where::Any, "redo what undo took back", true, "REDO"},
                {Key::Shift, How::Hold, Where::Any, "the other half of a key (SHIFT + it)", true},
                {kLaneKeys, How::Tap, Where::Any,
                 "play the lane's sound and select the lane, on every page (REC on: it is recorded), until another key is held or nine dots has turned them",
                 true},
                {kLaneKeys, How::Shift, Where::Any,
                 "select the lane without a sound (while they are notes: a semitone higher)", true, "SELECT"},
                {kLaneKeys, How::Tap, Where::Mix,
                 "select the lane, in silence; so it is on every page of the whole mix, in gold", true},
                {kLaneKeys, How::Hold, Where::Mix,
                 "several at once: the knobs in the lane's colour turn those lanes together, each from where it is",
                 true},
                {kLaneKeys, How::Hold, Where::Step,
                 "as steps, one or several: the knobs are theirs alone, and stay so until the page's key, a tap or an arrow; meanwhile the arrows make them longer or shorter, + and \xE2\x88\x92 go an octave (on a sliced lane four slices), and C, P and the small ring work on them",
                 true},
                {kLaneKeys, How::Tap, Where::Notes,
                 "as notes: play the lane. A hit picked takes the note; REC on writes, playing where it falls, stopped one step after another",
                 true},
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
