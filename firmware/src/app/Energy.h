// FILL's Energy (design §6, L13, L21; design-audit 05 C8 and §4.2). Energy is one of four levels that every hit is cut against: a world hit
// sounds when its rank is at most the level, a step when the level is inside its window. A Ground rests at a level (its ENERGY knob). FILL lifts
// it so it reaches Peak on the last beat before the next bar line, and the bar line is the drop, whenever the hand lets go. Still held one step
// after the line, it goes back to Peak and stays there (a plateau); let go then, it stays at Peak to the next bar line and drops on it.
// Let go before the first line, the fill is abandoned and Energy is back at rest from the next step. SHIFT + FILL is the mirror: Energy drains
// to Break by the bar line and stays there while held; let go, it comes back at the next bar line.
// Evaluated by the sequencer once a step line, in the audio interrupt, from the hold the landing queue has delivered (LandKind::Fill), so a
// tap shorter than a step still counts and the level at each step is exact in the hit list. Pure integer state: host-tested.
// Seams for harmony (design §14, T32): a melodic REACH reads lifted(); a Ground's TURNAROUND reads rising() with toLine() <= one bar.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"

namespace app {

enum EnergyLevel : uint8_t { EN_BREAK, EN_GROUND, EN_LIFT, EN_PEAK };   // design-audit 05 §4.1: Break, Ground, Lift, Peak
static_assert(EN_PEAK == cap::kRanks - 1, "a level for each rank");
enum FillHold : uint8_t { FH_NONE, FH_FILL, FH_DRAIN };   // what the FILL key holds: nothing, FILL, SHIFT + FILL
// L13, a lifted step lane (EnergyResponse): each hit accented, and its last hit of the bar a ratchet of this many (a roll into the one)
constexpr int kFillRatchets = 3;
static_assert(kFillRatchets <= cap::kRatchets, "a ratchet a step can hold");

class EnergyRamp {
   public:
    void reset() { phase_ = Rest; }
    // One step line, `place` steps into the Ground (a Ground is whole bars, so its place gives the bar line). Returns the level for this step.
    uint8_t step(uint32_t place, uint8_t hold, uint8_t rest) {
        if (rest > EN_PEAK) rest = EN_PEAK;
        if (left_) --left_;
        const bool line = left_ == 0;   // (meaningful while rising or draining: the line they aim at)
        const bool onBar = place % cap::kStepsPerBar == 0;
        switch (phase_) {
            case Rest: break;
            case Rise: if (hold != FH_FILL) phase_ = Rest; else if (line) phase_ = Dropped; break;
            case Dropped: phase_ = hold == FH_FILL ? Plateau : Rest; break;
            case Plateau: if (hold != FH_FILL) phase_ = Finish; break;
            case Finish: if (hold == FH_FILL) phase_ = Plateau; break;
            case Sink: if (hold != FH_DRAIN) phase_ = Rest; else if (line) phase_ = Floor; break;
            case Floor: if (hold != FH_DRAIN) phase_ = Return; break;
            case Return: if (hold == FH_DRAIN) phase_ = Floor; break;
        }
        if ((phase_ == Finish || phase_ == Return) && onBar) phase_ = Rest;   // the drop (or the way back) is the bar line
        if (phase_ == Rest && hold != FH_NONE) {   // a press: aim at the next bar line after this step, even one step away (pressed late)
            phase_ = hold == FH_FILL ? Rise : Sink;
            span_ = left_ = (uint8_t)(cap::kStepsPerBar - place % cap::kStepsPerBar);
        }
        return level(rest);
    }
    bool lifted() const { return phase_ == Plateau || phase_ == Finish || (phase_ == Rise && left_ <= cap::kStepsPerBeat); }
    bool rising() const { return phase_ == Rise; }
    int toLine() const { return left_; }   // rising or draining: steps to the bar line it aims at

   private:
    enum Phase : uint8_t { Rest, Rise, Dropped, Plateau, Finish, Sink, Floor, Return };
    uint8_t level(uint8_t rest) const {
        const int k = span_ - left_;   // steps since the press (0 on its step)
        switch (phase_) {
            case Rise: {   // Peak on the last beat before the line (all of it, or what is left); from rest to it in even steps before that
                if (rest >= EN_PEAK || left_ <= cap::kStepsPerBeat) return EN_PEAK;
                const int m = span_ - cap::kStepsPerBeat;   // steps before the last beat (k < m here)
                return (uint8_t)(rest + (EN_PEAK - rest) * (k + 1) / (m + 1));
            }
            case Plateau:
            case Finish: return EN_PEAK;
            case Sink: return (uint8_t)(rest - rest * (k + 1) / (span_ + 1));   // Break on the line itself (Floor)
            case Floor:
            case Return: return EN_BREAK;
            default: return rest;   // Rest, and Dropped: the bar line is the drop
        }
    }
    uint8_t phase_ = Rest;
    uint8_t span_ = 0, left_ = 0;   // steps from the press to its bar line, and from this step to it
};

}  // namespace app
