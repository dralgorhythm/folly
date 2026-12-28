// FILL's Energy: a world hit sounds when its rank is at most the level, a step when the level is inside its window. A
// Ground rests at its ENERGY knob. FILL lifts to Peak on the last beat before the next bar line, and the line is the
// drop; still held a step after it, Peak again until let go, then a drop on the next line. Nine dots + FILL drains to
// Break by the line and stays while held. Let go before the line: back at rest from the next step. Run once a step line
// in the audio interrupt, from the hold the landing queue delivered (LandKind::Fill), so a tap shorter than a step
// counts.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"

namespace app {

enum EnergyLevel : uint8_t { EN_BREAK, EN_GROUND, EN_LIFT, EN_PEAK };
static_assert(EN_PEAK == cap::kRanks - 1, "a level for each rank");
enum FillHold : uint8_t { FH_NONE, FH_FILL, FH_DRAIN };   // nothing, FILL, nine dots + FILL
// Under FILL each hit is accented, and the bar's last is a ratchet of this many.
constexpr int kFillRatchets = 3;
static_assert(kFillRatchets <= cap::kRatchets, "a ratchet a step can hold");

class EnergyRamp {
   public:
    void reset() { phase_ = Rest; }
    // `place` steps into the Ground. Returns this step's level.
    uint8_t step(uint32_t place, uint8_t hold, uint8_t rest) {
        if (rest > EN_PEAK) rest = EN_PEAK;
        if (left_) --left_;
        const bool line = left_ == 0;   // the line they aim at
        const bool onBar = place % cap::kStepsPerBar == 0;
        switch (phase_) {
            case Rest: break;
            case Rise:
                if (hold != FH_FILL) phase_ = Rest;
                else if (line) phase_ = Dropped;
                break;
            case Dropped: phase_ = hold == FH_FILL ? Plateau : Rest; break;
            case Plateau:
                if (hold != FH_FILL) phase_ = Finish;
                break;
            case Finish:
                if (hold == FH_FILL) phase_ = Plateau;
                break;
            case Sink:
                if (hold != FH_DRAIN) phase_ = Rest;
                else if (line) phase_ = Floor;
                break;
            case Floor:
                if (hold != FH_DRAIN) phase_ = Return;
                break;
            case Return:
                if (hold == FH_DRAIN) phase_ = Floor;
                break;
        }
        if ((phase_ == Finish || phase_ == Return) && onBar) phase_ = Rest;   // the drop, or the way back
        if (phase_ == Rest && hold != FH_NONE) {   // aim at the next line after this step, even one step away
            phase_ = hold == FH_FILL ? Rise : Sink;
            span_ = left_ = (uint8_t)(cap::kStepsPerBar - place % cap::kStepsPerBar);
        }
        return level(rest);
    }
    bool lifted() const {
        return phase_ == Plateau || phase_ == Finish || (phase_ == Rise && left_ <= cap::kStepsPerBeat);
    }
    bool rising() const { return phase_ == Rise; }
    int toLine() const { return left_; }   // to the bar line it aims at

   private:
    enum Phase : uint8_t { Rest, Rise, Dropped, Plateau, Finish, Sink, Floor, Return };
    uint8_t level(uint8_t rest) const {
        const int k = span_ - left_;   // since the press (0 on its step)
        switch (phase_) {
            case Rise: {   // even steps up to the last beat
                if (rest >= EN_PEAK || left_ <= cap::kStepsPerBeat) return EN_PEAK;
                const int m = span_ - cap::kStepsPerBeat;   // k < m here
                return (uint8_t)(rest + (EN_PEAK - rest) * (k + 1) / (m + 1));
            }
            case Plateau:
            case Finish: return EN_PEAK;
            case Sink: return (uint8_t)(rest - rest * (k + 1) / (span_ + 1));   // Break on the line itself
            case Floor:
            case Return: return EN_BREAK;
            default: return rest;
        }
    }
    uint8_t phase_ = Rest;
    uint8_t span_ = 0, left_ = 0;   // from the press to its bar line; from this step to it
};

}   // namespace app
