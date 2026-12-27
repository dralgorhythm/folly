#ifndef __GFX_SCENES_EFFECTSCENES_H
#define __GFX_SCENES_EFFECTSCENES_H

#include "core/PictureId.h"
#include "gfx/Heard.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/scenes/TheatrePlay.h"

// The effects a lane's slot can hold, as places that are made of the lane's sound: low pitches at the left, high ones at the right, as tall as they are
// loud. Each takes the effect's real values as they are and lets the picture glide there, so a click is a move and not a cut. The still part of a place
// is a backdrop on the card under its own id (core/Id.h).
namespace gfx {
namespace scenes {

// CRUSH, core::unit::Television and its cast (tools/art/television.py): an old wooden set in the cabin, and the game on it is the sound. The ground is how loud the lane is, and goes
// by; Fern runs on it and jumps on the hits. BITS takes colours away until a green hand-held's two are left, RATE makes the picture's blocks larger, DRIVE runs the tube hot and
// TONE dims it, LOW CUT sinks the ground, DRIFT has the picture tip over and come back, and COMPAND is the snow a hit brings into its dark parts. WET is how much of the screen has the crushed picture, from the left. The set's own two knobs are BITS and RATE.
struct Crush {
    float coarse = 0.0f;       // 0..1, BITS' knob
    float held = 1.0f;         // samples, RATE: 1 to 64
    float drive = 0.0f;        // 0..1
    float corner = 20000.0f;   // Hz, TONE: down to 700
    float wet = 1.0f;          // 0..1
    float lowCut = 20.0f;      // Hz, LOW CUT: up to 1,200
    float lean = 0.0f;         // -1..1: DRIFT, where the clock is now
    float grain = 0.0f;        // 0..1, COMPAND
};
void television(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const Crush& to, const Moves& moves);

// AMP, core::unit::Forge and its cast (tools/art/forge.py): a smithy at night, and the iron on the anvil is the sound. DRIVE is how hot fire and iron are, and it
// stays hot between the hits; BASS, MID and TREBLE how thick each third of the iron is; PRESENCE how far the sparks fly; CAB the size of the room, LEVEL how thick all of it is; WET
// takes it from cold iron to iron out of the fire. The smith strikes on the hits, his hat in the lane's colour.
struct Amp {
    float drive = 0.0f;        // 0..1
    float tone[3] = {};        // count-ok: BASS, MID, TREBLE, dB
    float presence = 0.0f;     // 0..1
    float cab = 0.0f;          // 0..1, from OFF to the largest
    float levelDb = 0.0f;
    float wet = 1.0f;          // 0..1
};
void forge(Canvas& cv, const Backdrop* still, const Backdrop* cast, uint32_t lane, const Heard& heard, const Amp& to, const Moves& moves);

// COMP, core::unit::CiderPress and its cast (tools/art/cider_press.py): a cider press, and it goes by loudness, not by pitch. The apples stand as high as
// the sound; the plate hangs at THRESH and stops them; the jar fills by what was squeezed out. RATIO is how thick the plate is, ATTACK the spring over it,
// RELEASE how thick a stream the jar runs off in, LOW CUT takes the big apples, which are the lows, out of the basket, MAKE-UP jacks it all up, and what MIX leaves alone lies in the crate.
// It stands on MIX's stage: its backdrop goes through theatre::inColour(bd, kGold).
struct Comp {
    float threshDb = 0.0f, ratio = 1.0f, attackMs = 1.0f, releaseMs = 100.0f, lowCutHz = 20.0f, makeupDb = 0.0f;
    float mix = 1.0f;          // 0..1
    float levelDb = -90.0f;    // how loud what comes in is now
    float takenDb = 0.0f;      // how much is taken away now, over 0
    float mostDb = 1e9f;       // MOST: and never more than this. The plate has a rail it stops at
};
void ciderPress(Canvas& cv, const Backdrop* cast, const Comp& to, const Moves& moves, float dtMs, bool opened);

// PUMP, core::unit::SunField and its cast (tools/art/sun_field.py): a field of sunflowers, one a lane, and the sun is the lane that pushes them. Its rays
// shoot out as it sounds, and the flowers bow, each as deep as its lane is set, the nearest to the sun first. LENGTH is how long they stay down, and how
// long their shadows are; FOLLOW is the rings round the sun, how much they mind its loudness. On MIX's stage, as COMP.
struct Pump {
    int by = 0, shown = 1;         // the lane that is the sun (-1: none), the one whose flower stands in front: never the sun (-1: none)
    float lengthMs = 160.0f;
    float follow = 0.0f;           // 0..1
    float tails = 0.0f;            // 0..1: how far the small yellow flowers behind bow too
    const float* lane = nullptr;   // 0..1, how much each of them is pushed, cap::kLanes
    const uint32_t* colours = nullptr;
    float dip = 0.0f;              // 0..1 now (fx/Duck.h, level)
    float pushDb = -90.0f;         // how loud the sun's lane is now
};
void sunField(Canvas& cv, const Backdrop* cast, const Pump& to, const Moves& moves, float dtMs, bool opened);

// EQ, core::unit::Fountains (tools/art/fountains.py): the long pool, on MIX's stage as COMP. A jet is a pitch and stands as high as it is loud. The great
// row in front, in the lane's colour, is the lane on show; the white one behind it is everything. A knob lifts its part of a row, and lights its valves. TILT leans a
// row, LOW CUT sinks the jets under it to a wet pipe, WIDTH is how wide each jet falls, and under MONO LOW they fall as straight pillars.
struct Eq {
    const theatre::Player* lanes = nullptr;    // cap::kLanes of them
    int shown = 0;                             // whose row stands in front, as `heard`
    float all[theatre::kTones] = {}, lane[theatre::kTones] = {};   // dB: LOW, MID, HIGH, with TILT
    theatre::Corners allMeet, laneMeet;        // where those parts meet
    float allCut = 0.0f, laneCut = 0.0f, allMono = 0.0f, laneWide = 1.0f;   // Hz: LOW CUT and MONO LOW, 0 none; WIDTH, 0..2
    int turned = -1;                           // the part whose level or corner is being turned: 0..2 the lane's, 3..5 everything's
};
// `ten`, null: no lane is shown, `heard` is everything, and its row stands in front alone.
void block(Canvas& cv, float x, float y, float w, float h, uint32_t c);   // ... in art pixels, on the nearest of the screen's (CiderPress.cpp)
void fountains(Canvas& cv, const Heard& heard, const Ensemble& ten, const Eq& to, const Moves& moves);

// PHASER, core::unit::Lavender and its cast (tools/art/lavender.py): cloud shadows over a field of lavender. What a phaser takes out are notches, and each is a cloud's
// shadow: low pitches left, high ones right, and the front row stands as tall as each pitch sounds and lower in the shade. RATE is the wind, seen in the
// smoke; DEPTH how far the clouds go and how big they are, CENTRE where they gather, FEEDBACK how hard the shade is and how bright the sun between,
// WIDTH how far the shade lies from its cloud: the other ear, TONE where the field is not in bloom, WET how much shade there is. STAGES is how many clouds: a notch is a cloud.
struct Phaser {
    float rateHz = 0.35f;
    float depth = 0.5f;        // 0..1
    float centreHz = 800.0f;
    float feedback = 0.0f;     // 0..1
    float width = 0.0f;        // 0..1
    float corner = 20000.0f;   // Hz
    float wet = 1.0f;          // 0..1
    float place = 0.5f;        // 0..1: where the sweep has it now, low to high
    int notches = 3;           // 1 to 3
};
void lavender(Canvas& cv, const Backdrop& still, const Backdrop* cast, const Heard& heard, const Phaser& to, const Moves& moves);

// STUTTER, core::unit::Orchard and its cast (tools/art/orchard.py): a gramophone in an orchard at night, and its record is the last bars as they were heard, a petal a
// sixteenth, the louder the longer. Tiny's paw comes down on the rim where a catch begins, and what comes again is the same petal again, bright, in the lane's
// colour. SIZE is how wide those petals are, EVERY how often the paw comes, LENGTH how long it stays; SPEED how the record turns under it, FADE takes each petal
// shorter, TONE is the light on their edges, amber to white, and WET how bright they are. LUCK is how near the paw waits, and one that will not come off it thinks better of. The lanterns go on by how much of the catch has gone.
struct Stutter {
    float size = 0.25f, every = 4.0f, length = 1.0f;   // beats
    int speed = 0;             // as its list has them: as it is, HALF, BACK, FALL, RISE
    float fade = 0.0f;         // 0..1
    float corner = 20000.0f;   // Hz, TONE: down to 300
    float wet = 1.0f;          // 0..1
    float share = 0.0f;        // how much of the catch has gone, 0: nothing is caught
    float luck = 1.0f;         // 0..1
    bool fails = false;        // the next catch will not come off
    float peakDb = -90.0f;     // the loudest since the last picture
    float beat = 0.0f, bpm = 120.0f;   // where the song is, in beats since PLAY
    bool playing = false;
    bool turning = false;      // a knob is being turned: what it changes is lit
};
void orchard(Canvas& cv, const Backdrop* cast, uint32_t key, uint32_t lane, uint32_t nowMs, const Stutter& to);

// RESONATOR, core::unit::Sill and its cast (tools/art/window_sill.py): four old bottles on a window sill in the evening, one for each note that rings. A bottle fills with
// the lane's colour as its note sounds, and throws that light over the table. CHORD is how tall each is, tall is low; NOTE is the water in all of them, more is higher.
// RING is how far the light reaches, TONE the sun, WIDTH how far they stand apart, LOW CUT takes the curtain up, DETUNE sets the waterlines apart and rocks them, as fast as the strings beat, and STRINGS are bottles, PIPES tubes.
struct Sill {
    static constexpr int kBottles = 4;
    float level[kBottles] = {};       // 0..1: how strong each sounds now
    int up[kBottles] = {0, 4, 7, 12}; // semitones over the lowest, NOTE left out
    float note = 0.33f, ring = 0.5f, tone = 0.8f, width = 0.5f, lowCut = 0.0f, wet = 0.5f;   // each 0..1 on its travel
    float apart = 0.0f, beatHz = 0.0f;   // DETUNE, 0..1, and how often what it moves apart comes together
    bool pipes = false;
};
void windowSill(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Sill& to, const Moves& moves);

// BAD LINE, core::unit::Wharf and its cast (tools/art/wharf.py): a wharf across the water in driving snow, and a telephone box on our side. A house is a band
// of the sound, the lowest at the left, lit from the ground up as it is loud. A lost piece leaves its house dark behind driving snow; one that hangs is lit cold and stays as it was, and the
// telephone rings. LOSS is how low the cloud hangs, WET how much it snows and how deep that lies, PIECE how long the pieces are that go along the wire, REPEAT how bright the telephone, TOGETHER how far the lamps' light on the
// quay runs into one, SWIRL how the snow curls, TONE the windows, amber to cream; LUCK deals the houses again, behind a gust.
struct BadLine {
    static constexpr int kBands = 8;
    float loss = 0.3f, repeat = 0.2f, piece = 0.4f, together = 0.0f, swirl = 0.0f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float through[kBands] = {1, 1, 1, 1, 1, 1, 1, 1};   // 0..1: how much of a band comes through
    float stuck[kBands] = {};                           // 0..1: it hangs
    float luck = 0.0f;                                  // whatever says which deal it is; another one below 0 when nothing plays, and every house comes home
};
void wharf(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const BadLine& to, const Moves& moves);

// ICE, core::unit::IceShip and its cast (tools/art/ice_ship.py): an old ship frozen into the sea. A hit cracks the ice at her hull and the crack runs to our side, a white
// point first, which is the highs, and the lane's colour after it, the lows. DISTANCE is how far off she is, BEND how sharply the crack turns, WIDTH how far it is two,
// one for each ear, ECHO how far another crack gets back to her and how tall the wall of ice is that sends it, SHORE how far along our side that stands, KEEP LOW how high the ice on our side stands, WET how bright all of it is, TONE the light that runs along it, deep blue to white.
struct Ice {
    float far = 0.4f, bend = 0.5f, echo = 0.0f, shore = 0.3f, width = 0.5f, keepLow = 0.3f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float shoreMs = 200.0f;   // SHORE as a time
};
void iceShip(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Ice& to, const Moves& moves);

// SINGER, core::unit::Chapel and its cast (tools/art/chapel.py): the chapel by the circle of stones at night, four singers in the glass of its window, and Fern on a bench. VOICES goes from her, the lane's own voice, who sits
// up and howls, to the four, a voice each, and she lies down. HARMONY is how high each of them stands. Their mouths and the colour of their halos are the VOWEL, and SAY has them nod as a hit moves it on; OPEN is how wide the
// mouths are and their books. They are lit as long as the sound goes on, which is HOLD. BREATH rises over them, and WET is how much light there is behind the glass.
struct Singer {
    static constexpr int kSingers = 4;
    float high[kSingers] = {0.2f, 0.35f, 0.45f, 0.6f};         // 0..1: how high each one's note is
    float open = 0.3f, breath = 0.15f, wet = 0.7f, voices = 0.5f;   // each 0..1 on its travel
    float say = 0.0f, vowel = 0.0f;                            // 0..1; the vowel sung now, 0..1 round A E I O U
    float loud = 0.0f;                                         // 0..1: how loud they all are now
};
void chapel(Canvas& cv, const Backdrop* cast, bool opened, float dtMs, const Singer& to, const Moves& moves);

// CREASE, core::unit::FoldCliff (tools/art/fold_cliff.py): a headland in the last light, and it folds as the sound does. FOLD is how many creases it has, LEAN which way they go over, EDGE
// how sharp they are, KEEP LOW lays the beds by the water still, TONE lets shade climb out of the water and WET is how high it all stands; HALF keeps every second crease low. UNFOLD and TIME are
// how it comes and goes: `now`. A goat stands on one of the crests, and leaps to another when FOLD moves them.
struct Crease {
    float folds = 3.0f;        // 1..8
    float lean = 0.0f;         // -1..1
    float edge = 0.0f, keepLow = 0.0f, tone = 1.0f, wet = 1.0f;   // each 0..1 on its travel
    float half = 0.0f;         // 0: PAPER, 1: HALF
    float now = 0.0f;          // 0..1: how folded the sound is
};
void foldCliff(Canvas& cv, uint32_t lane, bool opened, float dtMs, const Crease& to, const Moves& moves);

// LAMP, core::unit::LampRoom (tools/art/lamp_room.py): a lighthouse's lamp room at dusk, and its lens goes round as the sound does. SPEED is how fast it does, and the governor beside it throws its balls out by it;
// WEIGHT is how heavy those are. BEND curves the beams and WIDTH is how far they reach to the sides, DEPTH how much brighter a bull's eye is when it looks at us, DRIVE heats the glass, LOW TURN lets the drum
// under it go round by itself, WET is how bright the lamp is. Tiny is on the smithy's sheet.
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
