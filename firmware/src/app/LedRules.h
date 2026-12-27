// What the ten lane-key LEDs and the two 12-segment bars say, as pure rules over one snapshot, so the board (board/Leds.cpp) and the web page
// (web_api.cpp wb_layer_leds) light the same bits.
//
// Lane keys: off, on, slow or fast blink, or the short flip of a hit; never a dim level (the I2C writes block the main loop). The rows of kLedRows
// (LedRules.cpp) ask in the order Ui::layerDown hands the keys out, so the lights say what a press would do now; the first that asks wins:
//   - which lanes sound?    M held: on, not muted; slow, its mute flips on the bar line
//   - which steps?          on, it plays; slow, the cursor; fast, an open lock
//   - which step is locked? a lock open on a sound or FX page (keys 1-8 pick its step): steps on, the locked one fast
//   - which cards?          HAND's key held: on, a card in that hand slot; slow, on the table; fast, waits for its line
//   - which lanes are thrown? FX held: on, thrown into a send
//   - which chord?          on, the degree the band is on; fast, one that waits for the bar line
//   - where is the key?     the key note and its octave (1 and 8) on; a key that sounds is turned over. Lit notes: on; slow, a semitone over it is lit
//   - what does the World say?  its own lights (worlds/World.h HANDS)
//   - which Grounds?        L held: on, something plays on it; slow, the one playing; fast, the next
//   - which note?           NOTES: the note at the cursor; playing, of the step that sounds
//   - which lanes move?     MOD: on, a mover at work; slow, the selected lane
//   - which lane, and did it play?  everywhere else, and with nine dots: on, the selected lane; slow, still thrown; a lane that plays flips
//
// Bars. Left: the master peak (the louder side). Right: the bar clock, three segments a beat; Energy is how solid its fill is:
//   Break  only the first segment of each beat (and the moving head)
//   Ground two of each beat's three
//   Lift   solid
//   Peak   solid, and the first segment of each beat still to come is lit already
// On the phrase line (the Ground's first beat) it blinks fast. Stopped, it is dark. Over that (rightBar):
//   something waits   the top segment blinks fast; slowly while a queued Ground has more than this bar to wait
//   it lands          solid for a moment
//   FILL held         Peak's look from the press (nine dots + FILL: Break's), while Energy itself climbs to the line
//   REC on            turned inside out: it empties as the bar goes. Stopped, it blinks slowly: REC waits for PLAY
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
    bool mute = false;                       // M's key, as hand, fx, harmony and deck (L) below
    uint16_t muted = 0, flips = 0;           // a bit a lane: muted now; a flip posted and not landed
    bool hand = false;
    bool world = false;
    uint16_t worldKeys = 0;
    const uint16_t* cards = nullptr;         // Project::hand, cap::kHandSlots card ids, 0: an empty slot
    uint16_t table[kTableSlots] = {};        // When, What, Where; 0: none
    bool fx = false;
    uint16_t thrown = 0;                     // a bit a lane, held or latched
    bool harmony = false;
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
