// What the lights say (design L18, T14; design-audit 04 §2.2 and §4.6): the ten lane-key LEDs and the two 12-segment bars, as pure rules over
// one snapshot, so the board (board/Leds.cpp) and the web page (web_api.cpp wb_layer_leds) light the same bits and the host tests pin them.
//
// Lane keys. An LED says off, on, slow blink, fast blink, or the short flip of a hit; never a dim level (the I2C writes block the main loop).
// It answers only the question the held key (or the page) asks, and the screen holds everything that persists. The questions are rows in
// kLedRows (LedRules.cpp), the first that asks wins:
// The rows ask in the order Ui::layerDown hands the keys out, so the lights always say what a press would do now.
//   - which lanes sound?    left M held: a lane that is not muted is on; one whose mute flips on the bar line blinks slowly until it does
//   - which lanes are solo? SHIFT held on MIX: the lanes picked, none dark
//   - which steps?          STEP's grid: a step that plays is on, the cursor blinks slowly, an open lock blinks fast; keys 9 and 10 say a
//                           page before / after
//   - which step is locked? a lock open on a sound or FX page (keys 1-8 pick the locked step there): steps on, the locked one blinks fast
//   - which cards?          DECK's key held: a lane key with a card in that slot of the hand is on, and blinks slowly while that card is on the
//                           table (the key lifts it), fast while it waits for the bar line; an empty slot is dark. DECK's HAND too
//   - which lanes are thrown? FX held: a lane thrown into a send is on
//   - which chord?          INFO held: the degree the band is on; one that waits for the bar line blinks fast
//   - where is the key?     KEYS: the key note and its octave (1 and 8) are on; a key that sounds is turned over. Lit notes: the lit ones, and a key whose
//                           semitone is lit blinks slowly
//   - what does the World say?  the page of a World that has the lane keys, while it plays (worlds/World.h HANDS): its own lights
//   - which Grounds?        L held: a Ground something plays on is on, the one playing blinks slowly, the next one fast
//   - which note?           STEP, a lane that follows the harmony: the key of the note at the cursor; playing, of the step that sounds
//   - which lanes move?     MOD: a lane with a mover at work is on; the selected one blinks slowly
//   - which lane, and did it play?  everywhere else (and on STEP with SHIFT): the selected lane is on; a lane
//                           still thrown blinks slowly; a lane that plays flips for a moment
// A held key with a question of its own is a row above the page's (DECK's key and MUTE are).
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

#include "app/Cards.h"   // kTableSlots
#include "app/Model.h"   // Ground
#include "app/Staged.h"
#include "app/UiFrameState.h"   // WaitingView
#include "core/Capacity.h"

namespace app {

class Ui;

namespace leds {

constexpr int kBarSegs = 12;          // segments in each bar (board: one MCP23017 each, bits 0..11 bottom to top)
constexpr uint32_t kSlowMs = 250;     // slow blink half period
constexpr uint32_t kFastMs = 90;      // fast blink half period
constexpr uint32_t kHitMs = 80;       // a hit's flip
constexpr uint32_t kLandMs = 200;     // a landing's flash: longer than any blink's half, shorter than a beat
constexpr int kStepKeys = 8;          // lane keys that are steps on the step grid; the next two page it
static_assert(kStepKeys + 2 <= cap::kLanes, "the two paging keys after the step keys");
constexpr int kBeatsPerBar = cap::kStepsPerBar / cap::kStepsPerBeat;
constexpr int kSegsPerBeat = kBarSegs / kBeatsPerBar;
static_assert(kSegsPerBeat * kBeatsPerBar == kBarSegs, "whole segments a beat");

// What the rules read: one snapshot, taken on the main loop (ledView) and pure from there on.
struct LedView {
    uint32_t ms = 0;                         // the clock: blinks, and the hits' age (hitAtMs is stamped on the same clock)
    bool playing = false;
    int sel = 0;                             // the selected lane
    const volatile uint32_t* hitAtMs = nullptr;   // when each lane last played (Transport::hitAtMs), cap::kLanes of them
    // the step keys
    bool stepGrid = false;                   // STEP's grid is on screen
    bool lockOnPage = false;                 // a lock is open on a sound or FX page
    const Ground* ground = nullptr;          // the Ground on screen
    int stepPage = 0, len = 0, cursor = 0;   // the selected lane's page of steps, its length, the cursor step
    int lockIdx = -1;                        // the open lock's step on the selected lane, -1: none
    bool fill = false;                       // FILL held (a Euclid lane shows its doubled hits)
    // the clock bar
    int shownStep = -1;                      // the step sounding now, from the Ground's start (Transport::shownStep), -1: stopped
    int laneStep = -1;                       // the selected lane's own step sounding now (stepSounding), -1: stopped
    uint8_t energy = 1;                      // the Energy level playing (EnergyLevel)
    uint8_t fillHold = 0;                    // FILL's key as the sequencer has it (FillHold)
    bool rec = false;                        // REC on: held or latched
    int bar = 0, bars = 1;                   // the bar of the Ground sounding now, of how many
    uint32_t landedAtMs = 0;                 // when a change of the player's last landed (Transport::landedAtMs), 0: none yet
    WaitingView wait;                        // ... and what still waits
    int nextPat = -1;                        // the Ground queued, -1 none
    // the mutes and the solo
    bool mute = false;                       // M held
    uint16_t muted = 0, flips = 0;           // a bit a lane: muted now; a flip posted and not landed
    bool pickSolo = false;                   // SHIFT held on MIX
    uint16_t solo = 0;                       // the lanes a solo leaves, 0: no solo
    // the hand
    bool hand = false;                       // DECK's key held
#if DBOY_FINDS
    bool findsFace = false;                  // FINDS is on screen
    uint16_t finds = 0;                      // ... and which of its things have been found
#endif
    bool tableFace = false;                  // DECK's HAND is on screen
    bool world = false;                      // a World has the lane keys (Ui::handsOn)
    uint16_t worldKeys = 0;                  // ... and its lights
    const uint16_t* cards = nullptr;         // the hand's card ids (Project::hand), cap::kHandSlots of them, 0 an empty slot
    uint16_t table[kTableSlots] = {};        // the table's When, What and Where cards (Transport::cards), 0 none
    // the other keys that hand the lane keys a job while held
    bool fx = false;                         // FX held
    uint16_t thrown = 0;                     // the lanes thrown into a send, held or latched
    bool harmony = false;                    // INFO held
    bool chordFace = false;                  // HARMONY is on screen
    int chord = 0;                           // the degree the band is on
    bool deck = false;                       // L held
    int pat = 0;                             // the Ground playing
    uint16_t filled = 0;                     // the Grounds something plays on (read only while L is held)
    // the pages whose lane keys are not lanes or steps
    bool pickLane = false;                   // SHIFT on STEP
    bool notes = false;                      // STEP on a lane that follows the harmony
    int note = -1;                           // the note its keys show, in keys; -1 none
    bool keys = false;                       // KEYS: the lane keys play the lane
    bool latch = false;                      // ... or light them
    uint16_t keysLit = 0, keysHalf = 0;      // ... the notes lit, and those lit a semitone over a key
    uint16_t keysDown = 0;                   // ... the ones that sound
    bool movers = false;                     // MOD is on screen
    uint16_t moved = 0;                      // the lanes with a mover at work
};

LedView ledView(const Ui& ui, uint32_t ms);   // LedRules.cpp

uint16_t laneKeys(const LedView& v);   // bit i: lane key i lit
const char* laneQuestion(const LedView& v);   // the row that answered (tests and docs)
uint16_t clockBar(int shownStep, uint8_t energy, uint32_t ms);   // bit s: segment s lit, 0 the bottom
uint16_t rightBar(const LedView& v);   // the bar clock with what waits, lands, FILL and REC over it
uint16_t peakBar(float peak);          // the stock thresholds: -44 dB .. -1 dB, filled from the bottom

}  // namespace leds
}  // namespace app
