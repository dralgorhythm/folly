// Owls: your turn, then theirs. The slot hears one lane; the first hit opens your turn, and after TURN the owls answer
// for as long. Each is a channel: GREAT GRAY says it backwards, LONG EAR at half speed, BARRED as you did, SAW-WHET
// only your strongest hits, each twice.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace owls {

enum Knob : uint8_t { kTurn, kWait, kManners, kAwake };
enum Channel : uint8_t { kGreatGray, kLongEar, kBarred, kSawWhet, kChannels };   // also the ways to answer
enum Manners : uint8_t { kRowdy, kFair, kPolite, kMannersCount };
enum Phase : uint8_t { kIdle, kCall, kAnswer };

constexpr int kMost = 20;   // hits kept of a turn: its first
constexpr int kTimes = 2;   // ROWDY repeats it once
constexpr int kCallsKept = 2;   // the one being written, the one being answered
constexpr int kSaidBytes = (kMost * kTimes + 7) / 8;   // a bit a hit and time round
constexpr int kVelBits = 7;
constexpr uint8_t kQuiet = 255;   // ticks since: this long or longer

struct State {
    uint16_t hit[kCallsKept][kMost];   // place in its turn, in steps of two ticks, << kVelBits | velocity
    uint8_t todo[kChannels][kSaidBytes];   // of the answered call
    int16_t now;   // into the turn that opened last (under 0: its first hit came early)
    uint16_t since;
    uint16_t end, gap;   // in the call: its last hit; its longest pause so far
    uint16_t grid;   // the ticks an answer can fall on, a bit for every two of a 16th
    uint8_t sung[kChannels];   // ticks since each owl sang (saturates at kQuiet)
    uint8_t heard;   // saturates
    uint8_t n[kCallsKept];
    uint8_t set[kCallsKept];   // when it opened: turn | wait << 2
    uint8_t order;   // two bits each, the one quiet longest lowest
    uint8_t way;   // how each answers this turn, two bits an owl
    // a bit an owl. odd: MISCHIEF gave it another's way; loud: its last note was strong
    uint8_t odd : 4, loud : 4;
    uint8_t top;   // the answered call's strongest hit
    uint8_t twice, twiceIn;   // SAW-WHET's second hit: how strong, and the ticks to it (0: none)
    // at: the call being written; hush: there are gaps to wait for
    uint8_t twiceRank : 2, phase : 2, at : 1, hush : 1;
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Owls state over the world cap");
static_assert(kChannels <= cap::kWorldChannels && kChannels <= 4, "an owl is a channel, and two bits");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kFirstAnswer, kQuickWits, kParliament, kNightWatch, kPresets };
extern const WorldPreset kPreset[kPresets];

// shared with the page and the tests
int stopAt(int knob, uint8_t value);   // which setting `value` is
int stopsOf(int knob);
int turnTicks(int stop);
int waitTicks(int stop);   // the first owl starts this late, each next one as much later again
int startOf(uint8_t set, int owl);   // ticks from the call's opening to that owl's turn (`set`: State::set)

}   // namespace owls
}   // namespace worlds
