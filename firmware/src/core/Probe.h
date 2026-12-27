// The probe trace that tests, scripts and the home screen's "why is this lane silent" line read. Written on the audio side where a decision is made,
// so it gives the cause. Every candidate hit ends as exactly one Hit or one Silenced. On the board the sink is null unless the diagnostics file asks.
#pragma once
#include <stdint.h>

#include "core/Tick.h"

namespace core {

// Append-only, both: tests and scripts store them by value (tests/core/check_ids.py).
enum class ProbeKind : uint8_t {
    Hit,            // a = lane, b = origin, c = vel
    Silenced,       // a = lane, b = origin, c = Why
    Energy,         // a = level 0..3, bc = value 0..65535 (b the high byte); on change only
    CardLand,       // a = table slot, bc = card id
    CardLift,       // a = table slot, bc = card id
    Mischief,       // a = world slot
    VoiceSteal,     // a = lane that lost the voice
    GovernorRung,   // a = new rung
    InputOverflow,  // a = events dropped
    Landing,        // a = core::LandKind, b = its target (a lane), c = the low byte of its value
    Stray,          // a = lane, b = semitones it moved (int8_t), c = the note the harmony allowed
};
enum class Why : uint8_t { Muted, CardMask, BelowEnergy, Probability, Condition, Combine, VoiceCap, QueueFull, AboveEnergy, Thinned };   // AboveEnergy: a step's window ends below the level (not in a fill)

struct ProbeEvent {
    Tick tick;
    ProbeKind kind;
    uint8_t a, b, c;
};
static_assert(sizeof(ProbeEvent) == 8, "a probe record is 8 bytes");

using ProbeSink = void (*)(void* ctx, const ProbeEvent&);   // ctx: the sink's own state

}  // namespace core
