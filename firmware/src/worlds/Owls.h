// Owls: your turn, then theirs. The slot hears one lane; the first hit opens your turn, and after TURN the owls answer for as long. Each is
// a channel: BARN says it backwards, LONG EAR at half speed, TAWNY as you did, LITTLE only your strongest hits, each twice.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace owls {

enum Knob : uint8_t { kTurn, kWait, kManners, kAwake };
enum Channel : uint8_t { kBarn, kLongEar, kTawny, kLittle, kChannels };   // also the ways to answer
enum Manners : uint8_t { kRowdy, kFair, kPolite, kMannersCount };
enum Phase : uint8_t { kIdle, kCall, kAnswer };

constexpr int kMost = 20;                                    // the hits of a turn that are kept: its first
constexpr int kTimes = 2;                                    // ROWDY repeats it once
constexpr int kCallsKept = 2;                                // the one being written, the one being answered
constexpr int kSaidBytes = (kMost * kTimes + 7) / 8;         // a bit a hit and time round
constexpr int kVelBits = 7;
constexpr uint8_t kQuiet = 255;                              // ticks since: this long or longer

struct State {
    uint16_t hit[kCallsKept][kMost];        // place in its turn, in steps of two ticks, << kVelBits | velocity
    uint8_t  todo[kChannels][kSaidBytes];   // what each owl still has to say of the answered call
    int16_t  now;                           // ticks into the turn that opened last (under 0: its first hit came early)
    uint16_t since;                         // ticks since the answered call opened
    uint16_t end, gap;                      // in the call: its last hit; its longest pause so far
    uint16_t grid;                          // the ticks an answer can fall on, a bit for every two of a 16th
    uint8_t  sung[kChannels];               // ticks since each owl sang (saturates at kQuiet)
    uint8_t  heard;                         // ticks since the lane was heard (saturates)
    uint8_t  n[kCallsKept];
    uint8_t  set[kCallsKept];               // each call's TURN and WAIT when it opened: turn | wait << 2
    uint8_t  order;                         // the owls, two bits each, the one quiet longest lowest
    uint8_t  way;                           // how each answers this turn, two bits an owl
    uint8_t  odd : 4, loud : 4;             // a bit an owl. odd: MISCHIEF gave it another's way; loud: its last note was strong
    uint8_t  top;                           // the answered call's strongest hit
    uint8_t  twice, twiceIn;                // LITTLE's second hit: how strong, and the ticks to it (0: none)
    uint8_t  twiceRank : 2, phase : 2, at : 1, hush : 1;   // at: the call being written; hush: there are gaps to wait for
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Owls state over the world cap");
static_assert(kChannels <= cap::kWorldChannels && kChannels <= 4, "an owl is a channel, and two bits");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kFirstAnswer, kQuickWits, kParliament, kNightWatch, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, shared with the page and the tests
int stopAt(int knob, uint8_t value);   // which setting `value` is
int stopsOf(int knob);
int turnTicks(int stop);
int waitTicks(int stop);               // the first owl starts this late, each next one as much later again
int startOf(uint8_t set, int owl);     // ticks from the call's opening to that owl's turn (`set`: State::set)

}   // namespace owls
}   // namespace worlds
