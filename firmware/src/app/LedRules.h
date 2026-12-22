// What the lights say (design L18, T14; design-audit 04 §2.2 and §4.6): the ten lane-key LEDs and the two 12-segment bars, as pure rules over
// one snapshot, so the board (board/Leds.cpp) and the web page (web_api.cpp wb_layer_leds) light the same bits and the host tests pin them.
//
// Lane keys. An LED says off, on, slow blink, fast blink, or the short flip of a hit; never a dim level (the I2C writes block the main loop).
// It answers only the question the held key (or the page) asks, and the screen holds everything that persists. The questions are rows in
// kLedRows (LedRules.cpp), the first that asks wins:
//   - which lanes sound?    left M held: a lane that is not muted is on; one whose mute flips on the bar line blinks slowly until it does
//   - which lanes are solo? SHIFT held on MIX: the lanes picked, none dark
//   - which steps?          STEP's grid: a step that plays is on, the cursor blinks slowly, an open lock blinks fast; keys 9 and 10 say a
//                           page before / after
//   - which step is locked? a lock open on a sound or FX page (keys 1-8 pick the locked step there): steps on, the locked one blinks fast
//   - which cards?          HAND held: a lane key with a card in that slot of the hand is on, and blinks slowly while that card is on the
//                           table (the key lifts it); an empty slot is dark
//   - which lane, and did it play?  everywhere else (the tracker's keys are lanes): the selected lane is on; a lane that plays flips for a moment
// A held key with a question of its own is a row above the page's (HAND and MUTE are).
//
// Bars. Left is the master peak (the louder side), for gain and clipping. Right is the bar clock: it fills across the bar, three segments a
// beat, so you see the one coming; Energy is how solid the fill is, the "brightness" one-colour segments can show:
//   Break  only the first segment of each beat (and the moving head)
//   Ground two of each beat's three
//   Lift   solid
//   Peak   solid, and the first segment of each beat still to come is lit already
// On the phrase line (the Ground's first beat) the whole bar blinks fast. Stopped, it is dark.
#pragma once
#include <stdint.h>

#include "app/Cards.h"   // kTableSlots
#include "app/Model.h"   // Ground
#include "core/Capacity.h"

namespace app {

class Ui;

namespace leds {

constexpr int kBarSegs = 12;          // segments in each bar (board: one MCP23017 each, bits 0..11 bottom to top)
constexpr uint32_t kSlowMs = 250;     // slow blink half period
constexpr uint32_t kFastMs = 90;      // fast blink half period
constexpr uint32_t kHitMs = 80;       // a hit's flip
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
    bool stepGrid = false;                   // STEP's grid is on screen (not the tracker)
    bool lockOnPage = false;                 // a lock is open on a sound or FX page
    const Ground* ground = nullptr;          // the Ground on screen
    int stepPage = 0, len = 0, cursor = 0;   // the selected lane's page of steps, its length, the cursor step
    int lockIdx = -1;                        // the open lock's step on the selected lane, -1: none
    bool fill = false;                       // FILL held (a Euclid lane shows its doubled hits)
    // the clock bar
    int shownStep = -1;                      // the step sounding now, from the Ground's start (Transport::shownStep), -1: stopped
    uint8_t energy = 1;                      // the Energy level playing (EnergyLevel)
    // the mutes and the solo
    bool mute = false;                       // M held
    uint16_t muted = 0, flips = 0;           // a bit a lane: muted now; a flip posted and not landed
    bool pickSolo = false;                   // SHIFT held on MIX
    uint16_t solo = 0;                       // the lanes a solo leaves, 0: no solo
    // the hand
    bool hand = false;                       // HAND held
    const uint16_t* cards = nullptr;         // the hand's card ids (Project::hand), cap::kHandSlots of them, 0 an empty slot
    uint16_t table[kTableSlots] = {};        // the table's When, What and Where cards (Transport::cards), 0 none
};

LedView ledView(const Ui& ui, uint32_t ms);   // LedRules.cpp

uint16_t laneKeys(const LedView& v);   // bit i: lane key i lit
const char* laneQuestion(const LedView& v);   // the row that answered (tests and docs)
uint16_t clockBar(int shownStep, uint8_t energy, uint32_t ms);   // bit s: segment s lit, 0 the bottom
uint16_t peakBar(float peak);          // the stock thresholds: -44 dB .. -1 dB, filled from the bottom

}  // namespace leds
}  // namespace app
