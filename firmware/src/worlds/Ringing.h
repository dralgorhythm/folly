// Ringing (world id 19): English change ringing (audit 03 §3.5, absorbs Braid). A row of bells strikes one
// after another; after each row the method swaps some neighbours, so every bell's place wanders while the
// pulse stays even, and after the plain course the row comes home to rounds: the only world whose long-form
// evolution is exact, non-random and audible. TAP picks what a channel is. BELLS: a channel is a bell (lane = one bell,
// its own pitch), so its hit wanders through the row the way a real bell's does, and the place it struck in rides as the
// value. PLACES: a channel is a place, so the lane sounds once a row at a fixed offset (a steady pulse) and the bell
// that struck there rides as the value, for a LISTEN to pitch or colour (the musical mode for tuned percussion).
// Knobs, methods, presets and the reason for each map are in Ringing.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace ringing {

enum Knob : uint8_t { kMethod, kBells, kRate, kTap };
enum Tap : uint8_t { kTapBell, kTapPlace };
enum Method : uint8_t { kHunt, kBob, kGrandsire, kStedman, kMethods };
enum Call : uint8_t { kPlain, kBobCall, kSingle };

constexpr int kMaxBells = cap::kWorldChannels;   // a channel per bell
constexpr int kMinBells = 4;
static_assert(kMaxBells <= 8, "a row's places are one byte of bits");

struct State {
    uint8_t  row[kMaxBells];        // the bell (0 = treble) in each place, as it is ringing now
    uint8_t  leadHead[kMaxBells];   // the row this lead began from (the face draws the lead from it)
    uint8_t  method, n, w;          // as latched at the last row end: bells ringing, bells changing (n, or n - 1 with a cover)
    uint8_t  place;                 // the place that strikes next
    uint8_t  change;                // change index inside the lead
    uint8_t  hand;                  // 1: the row ringing is a handstroke (the gap comes before a handstroke)
    uint8_t  call;                  // Call for this lead end, drawn when the lead reaches its call
    uint8_t  conducted;             // a heard hit asked for a bob at the next call
    uint8_t  lastCall;              // the last lead end's Call, for the face
    uint8_t  lastBell;              // the bell that struck last, for the face
    uint8_t  age;                   // ticks since that strike (saturates), for the face
    int8_t   hold;                  // a ringer's clip (Mischief): ticks the next interval gives back
    uint16_t wait;                  // ticks until the next strike (0: this tick)
    uint16_t rowInCourse;           // rows since rounds
    uint16_t course;                // plain course length in rows
    uint16_t tension, spread;       // of the row now ringing, 0..65535
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Ringing state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kEvensong, kVillage, kWedding, kTolling, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps and the method itself, exposed so tests and the face use the kernel's own numbers.
uint8_t  methodOf(uint8_t methodKnob);        // Method
uint8_t  bellsOf(uint8_t bellsKnob);           // 4..kMaxBells
uint8_t  working(uint8_t method, uint8_t n);   // bells that change: Grandsire and Stedman need an odd number, so an even n rings a cover
uint32_t strikeTicks(uint8_t rateKnob);        // ticks from one strike to the next
uint32_t gapTicks(uint8_t rateKnob);           // the handstroke gap before every handstroke row: a whole strike at the OPEN rates, else 0
uint8_t  tapOf(uint8_t tapKnob);               // Tap
uint8_t  leadLength(uint8_t method, uint8_t w);
uint8_t  callAt(uint8_t method, uint8_t w);    // the change index whose call is drawn (and made) in a lead
// The places made (bit p: place p stays) at change c of a lead, with this lead's call. Every other place swaps with its neighbour.
uint8_t  placesMade(uint8_t method, uint8_t w, uint8_t c, uint8_t call);
void     apply(uint8_t* row, uint8_t w, uint8_t made);
uint16_t courseRows(uint8_t method, uint8_t w);   // the plain course: rows from rounds to rounds

}   // namespace ringing
}   // namespace worlds
