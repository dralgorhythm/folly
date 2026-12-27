// Ringing: English change ringing. A row of bells strikes one after another; after each row the method swaps some neighbours, and after the
// plain course the row comes home to rounds.
// TAP on BELLS: a channel is a bell, so its hit wanders through the row, and the value is the place it struck in (0 .. 127). On PLACES: a
// channel is a place, a steady pulse, and the value is the bell that struck there (0 = treble).
// The methods are in Ringing.cpp.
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
    uint8_t  row[kMaxBells];        // the bell (0 = treble) in each place, as it rings now
    uint8_t  leadHead[kMaxBells];   // the row this lead began from
    uint8_t  method, n, w;          // latched at the last row end. n: bells ringing; w: bells changing (n, or n - 1 with a cover)
    uint8_t  place;                 // the place that strikes next
    uint8_t  change;                // change index in the lead
    uint8_t  hand;                  // 1: the row ringing is a handstroke
    uint8_t  call;                  // Call for this lead end
    uint8_t  conducted;             // a heard hit asked for a bob at the next call
    uint8_t  lastCall;              // for the face: the last lead end's Call
    uint8_t  lastBell;              // for the face: the bell that struck last
    uint8_t  age;                   // for the face: ticks since that strike (saturates)
    int8_t   hold;                  // ticks the next interval gives back after a clip
    uint16_t wait;                  // ticks until the next strike (0: this tick)
    uint16_t rowInCourse;           // rows since rounds
    uint16_t course;                // the plain course's length in rows
    uint16_t tension, spread;       // of the row now ringing, 0..65535
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Ringing state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kEvensong, kVillage, kWedding, kTolling, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps and the method, shared with tests and the face
uint8_t  methodOf(uint8_t methodKnob);
uint8_t  bellsOf(uint8_t bellsKnob);           // 4..kMaxBells
uint8_t  working(uint8_t method, uint8_t n);   // bells that change: Grandsire and Stedman need an odd number, so an even n rings a cover
uint32_t strikeTicks(uint8_t rateKnob);        // ticks from one strike to the next
uint32_t gapTicks(uint8_t rateKnob);           // the rest before every handstroke row; 0 unless RATE is OPEN
uint8_t  tapOf(uint8_t tapKnob);
uint8_t  leadLength(uint8_t method, uint8_t w);
uint8_t  callAt(uint8_t method, uint8_t w);    // the change index whose call is drawn (and made) in a lead
// The places made (bit p: place p stays) at change c of a lead, with this lead's call. The others swap with their neighbour.
uint8_t  placesMade(uint8_t method, uint8_t w, uint8_t c, uint8_t call);
void     apply(uint8_t* row, uint8_t w, uint8_t made);
uint16_t courseRows(uint8_t method, uint8_t w);   // rows from rounds to rounds

}   // namespace ringing
}   // namespace worlds
