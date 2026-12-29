#ifndef __GFX_SCENES_EFFECTSCENES_H
#define __GFX_SCENES_EFFECTSCENES_H

#include "core/PictureId.h"
#include "gfx/Heard.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/scenes/TheatrePlay.h"

// The effects a lane's slot can hold, as places made of the lane's sound: low pitches at the left, as tall as they are
// loud. Give each the effect's real values: the picture glides there by itself. Its still part is a backdrop on the
// card under its own id (core/Id.h).
namespace gfx {
namespace scenes {

// CRUSH, core::unit::Television (tools/art/television.py): a game on an old set. The ground is how loud the lane is.
// BITS: fewer colours, RATE: larger blocks, DRIVE: a hot tube, TONE: dimmer, LOW CUT: lower ground, DRIFT: a tilt,
// COMPAND: snow on a hit, WET: how much of the screen is crushed.
struct Crush {
    float coarse = 0.0f;   // 0..1, BITS' knob
    float held = 1.0f;   // samples, RATE: 1 to 64
    float drive = 0.0f;   // 0..1
    float corner = 20000.0f;   // Hz, TONE, down to 700
    float wet = 1.0f;   // 0..1
    float lowCut = 20.0f;   // Hz, up to 1,200
    float lean = 0.0f;   // -1..1: DRIFT, now
    float grain = 0.0f;   // 0..1, COMPAND
};
void television(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const Crush& to,
                const Moves& moves);

// AMP, core::unit::Forge (tools/art/forge.py): the iron on the anvil is the sound. DRIVE: its heat; BASS, MID, TREBLE:
// how thick each third is; PRESENCE: the sparks; CAB: the room's size; LEVEL: all of its thickness; WET: from cold
// iron.
struct Amp {
    float drive = 0.0f;   // 0..1
    float tone[3] = {};   // BASS, MID, TREBLE, dB
    float presence = 0.0f;   // 0..1
    float cab = 0.0f;   // 0..1, OFF to the largest
    float levelDb = 0.0f;
    float wet = 1.0f;   // 0..1
};
void forge(Canvas& cv, const Backdrop* still, const Backdrop* cast, uint32_t lane, const Heard& heard, const Amp& to,
           const Moves& moves);

// COMP, core::unit::CiderPress (tools/art/cider_press.py): by loudness, not by pitch. The apples stand as high as the
// sound, the plate hangs at THRESH, the jar fills by what is taken away. RATIO: the plate's thickness, ATTACK: its
// spring, RELEASE: the jar's stream, LOW CUT: the big apples go, MAKE-UP: a jack, MIX: the crate. On MIX's stage: its
// backdrop goes through theatre::inColour(bd, kGold).
struct Comp {
    float threshDb = 0.0f, ratio = 1.0f, attackMs = 1.0f, releaseMs = 100.0f, lowCutHz = 20.0f, makeupDb = 0.0f;
    float mix = 1.0f;   // 0..1
    float levelDb = -90.0f;   // what comes in, now
    float takenDb = 0.0f;   // taken away now, over 0
    float mostDb = 1e9f;   // MOST: never more than this
};
void ciderPress(Canvas& cv, const Backdrop* cast, const Comp& to, const Moves& moves, float dtMs, bool opened);

// PUMP, core::unit::SunField (tools/art/sun_field.py): a sunflower a lane; the sun is the lane that pushes them down.
// LENGTH: how long, and their shadows; FOLLOW: the light round the sun. On MIX's stage, as COMP.
struct Pump {
    int by = 0, shown = 1;   // the lane that is the sun, and the one in front, never the sun; -1: none
    float lengthMs = 160.0f;
    float follow = 0.0f;   // 0..1
    float tails = 0.0f;   // 0..1: the small flowers behind
    const float* lane = nullptr;   // 0..1, how much each is pushed, cap::kLanes of them
    const uint32_t* colours = nullptr;
    float dip = 0.0f;   // 0..1 now (fx/Duck.h, level)
    float pushDb = -90.0f;   // how loud the sun's lane is now
};
void sunField(Canvas& cv, const Backdrop* cast, const Pump& to, const Moves& moves, float dtMs, bool opened);

// EQ, core::unit::Fountains (tools/art/fountains.py), on MIX's stage as COMP. A jet is a pitch. The front row is the
// lane on show, the white one behind it everything. TILT leans a row, LOW CUT sinks the jets under it, WIDTH: how wide
// each falls; under MONO LOW they fall straight.
struct Eq {
    const theatre::Player* lanes = nullptr;   // cap::kLanes of them
    int shown = 0;   // whose sound `heard` is
    float all[theatre::kTones] = {}, lane[theatre::kTones] = {};   // dB: LOW, MID, HIGH, with TILT
    theatre::Corners allMeet, laneMeet;   // where those parts meet
    // Hz: LOW CUT and MONO LOW, 0 none; WIDTH, 0..2
    float allCut = 0.0f, laneCut = 0.0f, allMono = 0.0f, laneWide = 1.0f;
    int turned = -1;   // the part being turned: 0..2 the lane's, 3..5 everything's; -1 none
};
// in art pixels, on the nearest screen pixel (CiderPress.cpp)
void block(Canvas& cv, float x, float y, float w, float h, uint32_t c);
void fountains(Canvas& cv, const Heard& heard, const Ensemble& ten, const Eq& to, const Moves& moves);

// PHASER, core::unit::Lavender (tools/art/lavender.py): each notch is a cloud's shadow over the field, STAGES how many.
// The front row is as tall as each pitch sounds. RATE: the wind, DEPTH: how far the clouds go, CENTRE: where they
// gather, FEEDBACK: how hard the shade is, WIDTH: how far it lies from its cloud, TONE: where nothing blooms, WET: how
// much shade.
struct Phaser {
    float rateHz = 0.35f;
    float depth = 0.5f;   // 0..1
    float centreHz = 800.0f;
    float feedback = 0.0f;   // 0..1
    float width = 0.0f;   // 0..1
    float corner = 20000.0f;   // Hz
    float wet = 1.0f;   // 0..1
    float place = 0.5f;   // 0..1: where the sweep is now, low to high
    int notches = 3;   // 1 to 3
};
void lavender(Canvas& cv, const Backdrop& still, const Backdrop* cast, const Heard& heard, const Phaser& to,
              const Moves& moves);

// STUTTER, core::unit::Orchard (tools/art/orchard.py): a gramophone's record is the last bars, a petal a sixteenth,
// longer the louder. A paw comes down where a catch begins, and its petals are bright. SIZE: their width, EVERY: how
// often the paw comes, LENGTH: how long it stays, SPEED: the record's, FADE: each shorter, TONE: their edges, WET: how
// bright, LUCK: how near the paw waits. The lanterns: how much of the catch has gone.
struct Stutter {
    float size = 0.25f, every = 4.0f, length = 1.0f;   // beats
    int speed = 0;   // its list: as it is, HALF, BACK, FALL, RISE
    float fade = 0.0f;   // 0..1
    float corner = 20000.0f;   // Hz, TONE: down to 300
    float wet = 1.0f;   // 0..1
    float share = 0.0f;   // how much of the catch has gone, 0: nothing is caught
    float luck = 1.0f;   // 0..1
    bool fails = false;   // the next catch will not come off
    float peakDb = -90.0f;   // the loudest since the last picture
    float beat = 0.0f, bpm = 120.0f;   // beats since PLAY
    bool playing = false;
    bool turning = false;
};
void orchard(Canvas& cv, const Backdrop* cast, uint32_t key, uint32_t lane, uint32_t nowMs, const Stutter& to);

// RESONATOR, core::unit::Sill (tools/art/window_sill.py): a bottle for each note that rings, tall is low. NOTE: the
// water, RING: how far the light reaches, TONE: the sun, WIDTH: how far apart they stand, LOW CUT: the curtain, DETUNE:
// the waterlines apart, rocking at the strings' beat. STRINGS: bottles, PIPES: tubes.
struct Sill {
    static constexpr int kBottles = 4;
    float level[kBottles] = {};   // 0..1: how strong each sounds now
    int up[kBottles] = {0, 4, 7, 12};   // semitones over the lowest, without NOTE
    float note = 0.33f, ring = 0.5f, tone = 0.8f, width = 0.5f, lowCut = 0.0f, wet = 0.5f;   // each 0..1 on its travel
    float apart = 0.0f, beatHz = 0.0f;   // DETUNE, 0..1, and its beat
    bool pipes = false;
};
void windowSill(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Sill& to,
                const Moves& moves);

// BAD LINE, core::unit::Wharf (tools/art/wharf.py): a house is a band of the sound, the lowest at the left, lit as high
// as it is loud. A lost piece leaves it dark; one that hangs is lit cold, and the telephone rings. LOSS: the cloud,
// WET: the snow, PIECE: the pieces on the wire, REPEAT: the telephone, TOGETHER: the lamps' light runs into one, SWIRL:
// the snow curls, TONE: the windows.
struct BadLine {
    static constexpr int kBands = 8;
    // each 0..1 on its travel
    float loss = 0.3f, repeat = 0.2f, piece = 0.4f, together = 0.0f, swirl = 0.0f, tone = 1.0f, wet = 1.0f;
    float through[kBands] = {1, 1, 1, 1, 1, 1, 1, 1};   // 0..1: how much of a band comes through
    float stuck[kBands] = {};   // 0..1: it hangs
    // which deal it is; a new one below 0 when nothing plays, and every house comes home
    float luck = 0.0f;
};
void wharf(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const BadLine& to, const Moves& moves);

// ICE, core::unit::IceShip (tools/art/ice_ship.py): a hit cracks the ice from a ship to our side, white (the highs)
// first, the lane's colour (the lows) after. DISTANCE: how far off she is, BEND: how sharply the crack turns, WIDTH:
// how far it is two, one an ear, ECHO: how far another gets back and how tall the wall is, SHORE: how far along that
// stands, KEEP LOW: our side's ice, WET: how bright all is, TONE: the light along the crack.
struct Ice {
    // each 0..1 on its travel
    float far = 0.4f, bend = 0.5f, echo = 0.0f, shore = 0.3f, width = 0.5f, keepLow = 0.3f, tone = 1.0f, wet = 1.0f;
    float shoreMs = 200.0f;   // SHORE as a time
};
void iceShip(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Ice& to,
             const Moves& moves);

// SINGER, core::unit::Chapel (tools/art/chapel.py): four singers in a window, and Fern, the lane's own voice; VOICES
// goes from her to them. HARMONY: how high each stands, VOWEL: mouths and halos, SAY: they nod as a hit moves it on,
// OPEN: how wide the mouths are, HOLD: how long they are lit, BREATH rises over them, WET: the light behind the glass.
struct Singer {
    static constexpr int kSingers = 4;
    float high[kSingers] = {0.2f, 0.35f, 0.45f, 0.6f};   // 0..1: how high each one's note is
    float open = 0.3f, breath = 0.15f, wet = 0.7f, voices = 0.5f;   // each 0..1 on its travel
    float say = 0.0f, vowel = 0.0f;   // 0..1; the vowel sung now, 0..1 round A E I O U
    float loud = 0.0f;   // 0..1: how loud they all are now
};
void chapel(Canvas& cv, const Backdrop* cast, bool opened, float dtMs, const Singer& to, const Moves& moves);

// CREASE, core::unit::FoldCliff (tools/art/fold_cliff.py): a headland that folds as the sound does. FOLD: how many
// creases, LEAN: which way, EDGE: how sharp, KEEP LOW: the beds by the water lie still, TONE: shade climbs, WET: how
// high it stands, HALF: every second crease stays low.
struct Crease {
    float folds = 3.0f;   // 1..8
    float lean = 0.0f;   // -1..1
    float edge = 0.0f, keepLow = 0.0f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float half = 0.0f;   // 0: PAPER, 1: HALF
    float now = 0.0f;   // 0..1: how folded the sound is
};
void foldCliff(Canvas& cv, uint32_t lane, bool opened, float dtMs, const Crease& to, const Moves& moves);

// LAMP, core::unit::LampRoom (tools/art/lamp_room.py): a lighthouse's lens that goes round as the sound does. SPEED:
// how fast, WEIGHT: the governor's balls, BEND: the beams' curve, WIDTH: how far they reach, DEPTH: how much brighter a
// bull's eye is that looks at us, DRIVE heats the glass, LOW TURN: the drum goes round by itself, WET: the lamp. Tiny
// is on the smithy's sheet (`smithy`).
struct Lamp {
    // each 0..1 on its travel
    float weight = 0.4f, bend = 0.4f, depth = 0.8f, width = 0.6f, drive = 0.15f, low = 0.5f, wet = 1.0f;
    float sweep = 0.0f;   // 0..1, from the sound: from one bull's eye that faces us to the next
    float speed = 0.0f;   // how many of them SPEED has go by in a second
    bool lit = true;   // false: nothing plays and no knob turns
};
void lampRoom(Canvas& cv, const Backdrop* smithy, bool opened, float dtMs, const Lamp& to, const Moves& moves);

// VOICE TUNE, core::unit::HillTown (tools/art/hill_town.py): the last bar, left to right. The voice is a moth and its
// thread; a note it is sung on is a house, its ridge at that note, its windows as bright as it was loud; Milo runs the
// ridges after the moth. TUNES TO: the ledges there are, and THIS LANE's next notes as bare frames. SPEED, WET: how far
// a ridge bends with the voice. MOUTH: Milo's size. HARMONY: other houses, LEVEL: their lights, WIDTH: how far apart.
struct Tune {
    static constexpr int kSteps = 16;
    float at = -1.0f, barMs = 2000.0f;   // 0..1 through the bar, -1: PLAY is off; and how long one is
    // MIDI notes with their cents, 0: none. What is sung, what comes out, the two others; and the note it goes to
    float heard = 0.0f, lead = 0.0f, other[2] = {};
    int to = 0;
    float loud = 0.0f;   // 0..1
    uint32_t may = 0xfff, own = 0xfff;   // a bit a pitch class: where it may go now, the notes of the song
    uint8_t key = 0, scale = 0;   // the song's, for the notes' names
    uint8_t next[kSteps] = {};   // THIS LANE's notes, a step of the bar each, 0: none
    bool lane = false;
    float mouth = 0.0f, level = 0.5f, width = 0.6f, pull = 1.0f, slowMs = 0.0f;   // -1..1; 0..1; SPEED as a time
    int8_t far[12][2] = {};   // where the two others sing over or under a note of each pitch class, 0: none
    bool runs = true;   // PLAY, or a voice
    bool turned = false;   // no voice now, and a knob turns: the bar as it would be tuned
};
void hillTown(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Tune& to,
              const Moves& moves);

// SHORTWAVE, core::unit::Wireless (tools/art/wireless.py): a valve for each part of the voice, the low ones fat, that
// glows whole while that part is loud. CHORD: the dial's pointers, in the lane's colour when its own notes set them.
// VALVES: one comes out of its socket a click. VOICE: the knob under the hand, and how big the valves are. STATIC: rain
// on the window. AFTERGLOW: how long they stay lit, and how high their embers stand. WET: the dial's lamp.
struct Shortwave {
    static constexpr int kValves = 11, kNotes = 4;
    float loud[kValves] = {};   // each part of the voice now
    bool shown = false;   // `loud` is 0..1 already: what a turned knob would do
    int in = kValves;   // valves in their sockets
    float mouth = 0.0f;   // -2 the biggest .. 2
    float rain = 0.0f, wet = 1.0f, ember = 0.3f;   // 0..1
    bool own = false;
    float note[kNotes] = {48, 55, 64, 67};   // MIDI
};
void wireless(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Shortwave& to,
              const Moves& moves);

}   // namespace scenes
}   // namespace gfx

#endif
