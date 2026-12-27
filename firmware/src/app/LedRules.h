// What the lights say (design L18, T14; design-audit 04 §2.2 and §4.6): the ten lane-key LEDs and the two 12-segment bars, as pure rules over
// one snapshot, so the board (board/Leds.cpp) and the web page (web_api.cpp wb_layer_leds) light the same bits and the host tests pin them.
//
// Lane keys. An LED says off, on, slow blink, fast blink, or the short flip of a hit; never a dim level (the I2C writes block the main loop).
// It answers only the question the held key (or the page) asks, and the screen holds everything that persists. The questions are rows in
// kLedRows (LedRules.cpp), the first that asks wins:
// The rows ask in the order Ui::layerDown hands the keys out, so the lights always say what a press would do now.
//   - which lanes sound?    left M held: a lane that is not muted is on; one whose mute flips on the bar line blinks slowly until it does
//   - which steps?          STEPS held, or the keys turned to steps: a step that plays is on, the cursor blinks slowly, an open lock blinks fast
//   - which step is locked? a lock open on a sound or FX page (keys 1-8 pick the locked step there): steps on, the locked one blinks fast
//   - which cards?          HAND's key held: a lane key with a card in that slot of the hand is on, and blinks slowly while that card is on the
//                           table (the key lifts it), fast while it waits for the bar line; an empty slot is dark
//   - which lanes are thrown? FX held: a lane thrown into a send is on
//   - which chord?          HARMONY held, or the keys turned to chords: the degree the band is on; one that waits for the bar line blinks fast
//   - where is the key?     the keys are notes: the key note and its octave (1 and 8) are on; a key that sounds is turned over. Lit notes: the lit ones, and a key whose
//                           semitone is lit blinks slowly
//   - what does the World say?  the keys turned to a World's own things (worlds/World.h HANDS): its own lights
//   - which Grounds?        L held: a Ground something plays on is on, the one playing blinks slowly, the next one fast
//   - which note?           NOTES with the keys turned: the key of the note at the cursor; playing, of the step that sounds
//   - which lanes move?     MOD: a lane with a mover at work is on; the selected one blinks slowly
//   - which lane, and did it play?  everywhere else, and wherever SHIFT is held: the selected lane is on; a lane
//                           still thrown blinks slowly; a lane that plays flips for a moment
// A held key with a question of its own is a row above the page's (HAND's key and MUTE are).
//
// Bars. Left is the master peak (the louder side), for gain and clipping. Right is the bar clock: it fills across the bar, three segments a
// beat, so you see the one coming; Energy is how solid the fill is, the "brightness" one-colour segments can show:
//   Break  only the first segment of each beat (and the moving head)
//   Ground two of each beat's three
//   Lift   solid
//   Peak   solid, and the first segment of each beat still to come is lit already
// On the phrase line (the Ground's first beat) the whole bar blinks fast. Stopped, it is dark. Over that (rightBar):
//   something waits   the top segment, the line it lands on, blinks fast; slowly while a queued Ground has more than this bar to wait
//   it lands          the whole bar is solid for a moment
//   FILL held         the bar takes Peak's look from the press (SHIFT + FILL: Break's), while Energy itself climbs to the line
//   REC on            the bar is turned inside out: it empties as the bar goes. Stopped, it blinks slowly: REC waits for PLAY
#pragma once
#include <stdint.h>

#include "app/Cards.h"
#include "app/Model.h"
#include "app/UiFrameState.h"
#include "core/Capacity.h"

namespace app {

class Ui;

namespace leds {

constexpr int kBarSegs = 12;          // one MCP23017 each, bits 0..11 bottom to top
constexpr uint32_t kSlowMs = 250;     // half period
constexpr uint32_t kFastMs = 90;      // half period
constexpr uint32_t kHitMs = 80;
constexpr uint32_t kLandMs = 200;     // longer than any blink's half, shorter than a beat
constexpr int kStepKeys = 8;          // the next two lane keys page the step grid
static_assert(kStepKeys + 2 <= cap::kLanes, "the two paging keys after the step keys");
constexpr int kBeatsPerBar = cap::kStepsPerBar / cap::kStepsPerBeat;
constexpr int kSegsPerBeat = kBarSegs / kBeatsPerBar;
static_assert(kSegsPerBeat * kBeatsPerBar == kBarSegs, "whole segments a beat");

// One snapshot, taken on the main loop (ledView).
struct LedView {
    uint32_t ms = 0;                         // also hitAtMs's
    bool playing = false;
    int sel = 0;
    const volatile uint32_t* hitAtMs = nullptr;   // Transport::hitAtMs, cap::kLanes of them
    bool stepGrid = false;
    bool lockOnPage = false;
    const Ground* ground = nullptr;
    int stepPage = 0, len = 0, cursor = 0;   // of the selected lane
    int lockIdx = -1;                        // the open lock's step on the selected lane, -1: none
    bool all = false;                        // nine dots held: the next key is for all ten lanes
    uint16_t out = 0;                        // the lanes the break has sent out, a bit each
    bool fill = false;                       // held: a Euclid lane shows its doubled hits
    int shownStep = -1;                      // sounding now, from the Ground's start (Transport::shownStep), -1: stopped
    int laneStep = -1;                       // the selected lane's own (stepSounding), -1: stopped
    uint8_t energy = 1;                      // EnergyLevel
    uint8_t fillHold = 0;                    // FillHold
    bool rec = false;
    uint32_t landedAtMs = 0;                 // Transport::landedAtMs, 0: none yet
    WaitingView wait;
    int nextPat = -1;                        // the Ground queued, -1: none
    bool mute = false;                       // M's key, as hand (DECK), fx, harmony (INFO) and deck (L) below
    uint16_t muted = 0, flips = 0;           // a bit a lane: muted now; a flip posted and not landed
    bool hand = false;                       // HAND's key held
    bool world = false;
    uint16_t worldKeys = 0;
    const uint16_t* cards = nullptr;         // Project::hand, cap::kHandSlots card ids, 0: an empty slot
    uint16_t table[kTableSlots] = {};        // When, What, Where; 0: none
    bool fx = false;
    uint16_t thrown = 0;                     // a bit a lane, held or latched
    bool harmony = false;                    // HARMONY held
    bool chordFace = false;
    int chord = 0;                           // the degree the band is on
    bool deck = false;
    int pat = 0;
    uint16_t filled = 0;                     // read only while L is held
    bool notes = false;
    int note = -1;                           // in keys; -1: none
    bool keys = false;                       // the lane keys play the lane
    bool latch = false;                      // or light them
    uint16_t keysLit = 0, keysHalf = 0;      // lit, and lit a semitone over a key
    uint16_t keysDown = 0;                   // sounding
    bool movers = false;
    uint16_t moved = 0;                      // a bit a lane with a mover at work
};

LedView ledView(const Ui& ui, uint32_t ms);

uint16_t laneKeys(const LedView& v);   // bit i: lane key i lit
const char* laneQuestion(const LedView& v);   // the row that answered (tests and docs)
uint16_t clockBar(int shownStep, uint8_t energy, uint32_t ms);   // bit s: segment s lit, 0 the bottom
uint16_t rightBar(const LedView& v);
uint16_t peakBar(float peak);          // -44 dB .. -1 dB, filled from the bottom

}  // namespace leds
}  // namespace app
