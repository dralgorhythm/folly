#ifndef __GFX_SCENES_EFFECTSCENES_H
#define __GFX_SCENES_EFFECTSCENES_H

#include "core/PictureId.h"
#include "gfx/Heard.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/scenes/TheatrePlay.h"

// The effects a lane's slot can hold, as places made of the lane's sound: low pitches at the left, as tall as they are loud. Give each the effect's real
// values: the picture glides there by itself. Its still part is a backdrop on the card under its own id (core/Id.h).
namespace gfx {
namespace scenes {

// CRUSH, core::unit::Television (tools/art/television.py): a game on an old set. The ground is how loud the lane is; Fern jumps on the hits. BITS: fewer
// colours, RATE: larger blocks, DRIVE: a hot tube, TONE: dimmer, LOW CUT: lower ground, DRIFT: the picture tips, COMPAND: snow on a hit, WET: how much of the
// screen is crushed, from the left.
struct Crush {
    float coarse = 0.0f;       // 0..1, BITS' knob
    float held = 1.0f;         // samples, RATE: 1 to 64
    float drive = 0.0f;        // 0..1
    float corner = 20000.0f;   // Hz, TONE, down to 700
    float wet = 1.0f;          // 0..1
    float lowCut = 20.0f;      // Hz, up to 1,200
    float lean = 0.0f;         // -1..1: DRIFT, now
    float grain = 0.0f;        // 0..1, COMPAND
};
void television(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const Crush& to, const Moves& moves);

// AMP, core::unit::Forge (tools/art/forge.py): the iron on the anvil is the sound. DRIVE: how hot it and the fire are. BASS, MID, TREBLE: how thick each third
// is. PRESENCE: the sparks, CAB: the room's size, LEVEL: all of its thickness, WET: from cold iron. The smith strikes on the hits.
struct Amp {
    float drive = 0.0f;        // 0..1
    float tone[3] = {};        // BASS, MID, TREBLE, dB
    float presence = 0.0f;     // 0..1
    float cab = 0.0f;          // 0..1, OFF to the largest
    float levelDb = 0.0f;
    float wet = 1.0f;          // 0..1
};
void forge(Canvas& cv, const Backdrop* still, const Backdrop* cast, uint32_t lane, const Heard& heard, const Amp& to, const Moves& moves);

// COMP, core::unit::CiderPress (tools/art/cider_press.py): by loudness, not by pitch. The apples stand as high as the sound, the plate hangs at THRESH, the jar
// fills by what is taken away. RATIO: the plate's thickness, ATTACK: its spring, RELEASE: the jar's stream, LOW CUT: the big apples go, MAKE-UP: a jack under
// it all, MIX: what is left alone lies in the crate. On MIX's stage: its backdrop goes through theatre::inColour(bd, kGold).
struct Comp {
    float threshDb = 0.0f, ratio = 1.0f, attackMs = 1.0f, releaseMs = 100.0f, lowCutHz = 20.0f, makeupDb = 0.0f;
    float mix = 1.0f;          // 0..1
    float levelDb = -90.0f;    // what comes in, now
    float takenDb = 0.0f;      // taken away now, over 0
    float mostDb = 1e9f;       // MOST: never more than this, the rail the plate stops at
};
void ciderPress(Canvas& cv, const Backdrop* cast, const Comp& to, const Moves& moves, float dtMs, bool opened);

// PUMP, core::unit::SunField (tools/art/sun_field.py): a sunflower a lane, and the sun is the lane that pushes them down, the nearest first. LENGTH: how long,
// and their shadows; FOLLOW: the light round the sun. On MIX's stage, as COMP.
struct Pump {
    int by = 0, shown = 1;         // the lane that is the sun, and the one in front, never the sun; -1: none
    float lengthMs = 160.0f;
    float follow = 0.0f;           // 0..1
    float tails = 0.0f;            // 0..1: the small flowers behind
    const float* lane = nullptr;   // 0..1, how much each is pushed, cap::kLanes
    const uint32_t* colours = nullptr;
    float dip = 0.0f;              // 0..1 now (fx/Duck.h, level)
    float pushDb = -90.0f;         // how loud the sun's lane is now
};
void sunField(Canvas& cv, const Backdrop* cast, const Pump& to, const Moves& moves, float dtMs, bool opened);

// EQ, core::unit::Fountains (tools/art/fountains.py), on MIX's stage as COMP. A jet is a pitch. The front row is the lane on show, the white one behind it
// everything. TILT leans a row, LOW CUT sinks the jets under it, WIDTH: how wide each falls; under MONO LOW they fall straight.
struct Eq {
    const theatre::Player* lanes = nullptr;    // cap::kLanes of them
    int shown = 0;                             // the front row's lane, as `heard`
    float all[theatre::kTones] = {}, lane[theatre::kTones] = {};   // dB: LOW, MID, HIGH, with TILT
    theatre::Corners allMeet, laneMeet;        // where those parts meet
    float allCut = 0.0f, laneCut = 0.0f, allMono = 0.0f, laneWide = 1.0f;   // Hz: LOW CUT and MONO LOW, 0 none; WIDTH, 0..2
    int turned = -1;                           // the part being turned: 0..2 the lane's, 3..5 everything's
};
// `ten` null: no lane is shown; `heard` is everything, alone in front.
void block(Canvas& cv, float x, float y, float w, float h, uint32_t c);   // in art pixels, on the nearest of the screen's (CiderPress.cpp)
void fountains(Canvas& cv, const Heard& heard, const Ensemble& ten, const Eq& to, const Moves& moves);

// PHASER, core::unit::Lavender (tools/art/lavender.py): each notch is a cloud's shadow over the field, STAGES how many. The front row is as tall as each pitch
// sounds, lower in the shade. RATE: the wind, DEPTH: how far the clouds go, CENTRE: where they gather, FEEDBACK: how hard the shade is, WIDTH: how far it lies
// from its cloud (the other ear), TONE: where nothing blooms, WET: how much shade.
struct Phaser {
    float rateHz = 0.35f;
    float depth = 0.5f;        // 0..1
    float centreHz = 800.0f;
    float feedback = 0.0f;     // 0..1
    float width = 0.0f;        // 0..1
    float corner = 20000.0f;   // Hz
    float wet = 1.0f;          // 0..1
    float place = 0.5f;        // 0..1: where the sweep is now, low to high
    int notches = 3;           // 1 to 3
};
void lavender(Canvas& cv, const Backdrop& still, const Backdrop* cast, const Heard& heard, const Phaser& to, const Moves& moves);

// STUTTER, core::unit::Orchard (tools/art/orchard.py): a gramophone's record is the last bars, a petal a sixteenth, the louder the longer. A paw comes down
// where a catch begins, and its petals are bright. SIZE: their width, EVERY: how often the paw comes, LENGTH: how long it stays, SPEED: the record's, FADE: each
// shorter, TONE: their edges, WET: how bright, LUCK: how near the paw waits. The lanterns: how much of the catch has gone.
struct Stutter {
    float size = 0.25f, every = 4.0f, length = 1.0f;   // beats
    int speed = 0;             // its list: as it is, HALF, BACK, FALL, RISE
    float fade = 0.0f;         // 0..1
    float corner = 20000.0f;   // Hz, TONE: down to 300
    float wet = 1.0f;          // 0..1
    float share = 0.0f;        // how much of the catch has gone, 0: nothing is caught
    float luck = 1.0f;         // 0..1
    bool fails = false;        // the next catch will not come off
    float peakDb = -90.0f;     // the loudest since the last picture
    float beat = 0.0f, bpm = 120.0f;   // beats since PLAY
    bool playing = false;
    bool turning = false;      // a knob is being turned: what it changes is lit
};
void orchard(Canvas& cv, const Backdrop* cast, uint32_t key, uint32_t lane, uint32_t nowMs, const Stutter& to);

// RESONATOR, core::unit::Sill (tools/art/window_sill.py): a bottle for each note that rings, in the lane's colour. CHORD: how tall each is, tall is low. NOTE: the
// water, RING: how far the light reaches, TONE: the sun, WIDTH: how far apart they stand, LOW CUT: the curtain, DETUNE: the waterlines apart, rocking at the
// strings' beat. STRINGS: bottles, PIPES: tubes.
struct Sill {
    static constexpr int kBottles = 4;
    float level[kBottles] = {};       // 0..1: how strong each sounds now
    int up[kBottles] = {0, 4, 7, 12}; // semitones over the lowest, without NOTE
    float note = 0.33f, ring = 0.5f, tone = 0.8f, width = 0.5f, lowCut = 0.0f, wet = 0.5f;   // each 0..1 on its travel
    float apart = 0.0f, beatHz = 0.0f;   // DETUNE, 0..1, and its beat
    bool pipes = false;
};
void windowSill(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Sill& to, const Moves& moves);

// BAD LINE, core::unit::Wharf (tools/art/wharf.py): a house is a band of the sound, the lowest at the left, lit as high as it is loud. A lost piece leaves it dark;
// one that hangs is lit cold and stays, and the telephone rings. LOSS: the cloud, WET: the snow, PIECE: the pieces on the wire, REPEAT: the telephone, TOGETHER: the
// lamps' light runs into one, SWIRL: the snow curls, TONE: the windows, LUCK deals the houses again.
struct BadLine {
    static constexpr int kBands = 8;
    float loss = 0.3f, repeat = 0.2f, piece = 0.4f, together = 0.0f, swirl = 0.0f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float through[kBands] = {1, 1, 1, 1, 1, 1, 1, 1};   // 0..1: how much of a band comes through
    float stuck[kBands] = {};                           // 0..1: it hangs
    float luck = 0.0f;                                  // which deal it is; a new one below 0 when nothing plays, and every house comes home
};
void wharf(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const BadLine& to, const Moves& moves);

// ICE, core::unit::IceShip (tools/art/ice_ship.py): a hit cracks the ice from a ship to our side, white (the highs) first, the lane's colour (the lows) after.
// DISTANCE: how far off she is, BEND: how sharply the crack turns, WIDTH: how far it is two, one an ear, ECHO: how far another gets back and how tall the wall is that
// sends it, SHORE: how far along that stands, KEEP LOW: our side's ice, WET: how bright all is, TONE: the light along the crack.
struct Ice {
    float far = 0.4f, bend = 0.5f, echo = 0.0f, shore = 0.3f, width = 0.5f, keepLow = 0.3f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float shoreMs = 200.0f;   // SHORE as a time
};
void iceShip(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Ice& to, const Moves& moves);

// SINGER, core::unit::Chapel (tools/art/chapel.py): four singers in a window, and Fern, the lane's own voice. VOICES goes from her to them, a voice each.
// HARMONY: how high each stands, VOWEL: mouths and halos, SAY: they nod as a hit moves it on, OPEN: how wide the mouths are, HOLD: how long they are lit,
// BREATH rises over them, WET: the light behind the glass.
struct Singer {
    static constexpr int kSingers = 4;
    float high[kSingers] = {0.2f, 0.35f, 0.45f, 0.6f};         // 0..1: how high each one's note is
    float open = 0.3f, breath = 0.15f, wet = 0.7f, voices = 0.5f;   // each 0..1 on its travel
    float say = 0.0f, vowel = 0.0f;                            // 0..1; the vowel sung now, 0..1 round A E I O U
    float loud = 0.0f;                                         // 0..1: how loud they all are now
};
void chapel(Canvas& cv, const Backdrop* cast, bool opened, float dtMs, const Singer& to, const Moves& moves);

// CREASE, core::unit::FoldCliff (tools/art/fold_cliff.py): a headland that folds as the sound does (`now`: UNFOLD and TIME). FOLD: how many creases, LEAN: which
// way, EDGE: how sharp, KEEP LOW: the beds by the water lie still, TONE: shade climbs, WET: how high it stands, HALF: every second crease stays low.
struct Crease {
    float folds = 3.0f;        // 1..8
    float lean = 0.0f;         // -1..1
    float edge = 0.0f, keepLow = 0.0f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float half = 0.0f;         // 0: PAPER, 1: HALF
    float now = 0.0f;          // 0..1: how folded the sound is
};
void foldCliff(Canvas& cv, uint32_t lane, bool opened, float dtMs, const Crease& to, const Moves& moves);

// LAMP, core::unit::LampRoom (tools/art/lamp_room.py): a lighthouse's lens that goes round as the sound does. SPEED: how fast, WEIGHT: the governor's balls,
// BEND: the beams' curve, WIDTH: how far they reach, DEPTH: how much brighter a bull's eye is that looks at us, DRIVE heats the glass, LOW TURN: the drum goes
// round by itself, WET: the lamp. Tiny is on the smithy's sheet (`smithy`).
struct Lamp {
    float weight = 0.4f, bend = 0.4f, depth = 0.8f, width = 0.6f, drive = 0.15f, low = 0.5f, wet = 1.0f;   // each 0..1 on its travel
    float sweep = 0.0f;   // 0..1, from the sound: from one bull's eye that faces us to the next
    float speed = 0.0f;   // how many of them SPEED has go by in a second
    bool lit = true;      // else it burns low: nothing plays and no knob turns
};
void lampRoom(Canvas& cv, const Backdrop* smithy, bool opened, float dtMs, const Lamp& to, const Moves& moves);

}  // namespace scenes
}  // namespace gfx

#endif
