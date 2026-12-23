// Owls (world id 57): your turn, then theirs. The slot hears one lane; the first hit of a turn opens it, TURN later the owls answer for as long, and
// then they wait for the next hit. Four of them, a channel each in the order they wake, and each has a way of its own: BARN says it backwards,
// LONG EAR at half speed, TAWNY as you said it, LITTLE only your strongest hits, each twice. Aftershock echoes a hit by itself and at once; these
// stay silent through the whole of your turn and then give you a phrase. A World hears rhythm and strength, never the tune.
// The rules and what each knob must change are held by tests/worlds/test_owls.cpp (OwlsBounds.h).
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace owls {

enum Knob : uint8_t { kTurn, kWait, kManners, kAwake };
enum Channel : uint8_t { kBarn, kLongEar, kTawny, kLittle, kChannels };   // also the four ways to answer
enum Manners : uint8_t { kRowdy, kFair, kPolite, kMannersCount };
enum Phase : uint8_t { kIdle, kCall, kAnswer };

constexpr int kMost = 20;                                    // the hits of a turn that are kept: its first
constexpr int kTimes = 2;                                    // ROWDY says it all once more, over your next turn
constexpr int kCallsKept = 2;                                // the one being written, the one being answered
constexpr int kSaidBytes = (kMost * kTimes + 7) / 8;         // a bit a hit and time round
constexpr int kVelBits = 7;
constexpr uint8_t kQuiet = 255;                              // ticks since: this long or longer

// Two calls: held answers still come out of the last one while the next is written.
struct State {
    uint16_t hit[kCallsKept][kMost];        // where in its turn, in steps of two ticks, << kVelBits | how strong
    uint8_t  todo[kChannels][kSaidBytes];   // what each owl still has to say of the answered call
    int16_t  now;                           // ticks into the turn that opened last (under 0: its first hit came a little early)
    uint16_t since;                         // ticks since the answered call opened
    uint16_t end, gap;                      // where in the call its last hit was; its longest pause so far
    uint16_t grid;                          // the ticks an answer can fall on, a bit for every two of a 16th
    uint8_t  sung[kChannels];               // ticks since each owl sang (kQuiet: long ago)
    uint8_t  heard;                         // ... and since the lane did
    uint8_t  n[kCallsKept];
    uint8_t  set[kCallsKept];               // each call's TURN and WAIT, as they stood when it opened: turn | wait << 2
    uint8_t  order;                         // the owls, two bits each, the one quiet longest lowest
    uint8_t  way;                           // how each answers this turn, two bits an owl
    uint8_t  odd : 4, loud : 4;             // a bit an owl. MISCHIEF: its way is another's. And: it last sang out loud
    uint8_t  top;                           // the answered call's strongest hit
    uint8_t  twice, twiceIn;                // LITTLE's second time: how strong, and the ticks to it (0: none)
    uint8_t  twiceRank : 2, phase : 2, at : 1, hush : 1;   // at: the call being written; hush: there are gaps to wait for
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Owls state over the world cap");
static_assert(kChannels <= cap::kWorldChannels && kChannels <= 4, "an owl is a channel, and two bits");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kFirstAnswer, kQuickWits, kParliament, kNightWatch, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, for the kernel, the page and the tests alike.
int stopAt(int knob, uint8_t value);   // which setting `value` is
int stopsOf(int knob);
int turnTicks(int stop);
int waitTicks(int stop);               // the first owl starts this late, each next one as much later again
int startOf(uint8_t set, int owl);     // where that owl's turn begins, in ticks from where the call opened (`set`: State::set)

}   // namespace owls
}   // namespace worlds
