// The typed probe trace (contract §4b "Probes"): what a test, the demo script and the home screen's "why is this lane
// silent" line read, instead of reaching into internals. It is written on the audio side at the point a decision is
// made, so it reports the cause, not what a view inferred. Every candidate hit of a rhythm source ends as exactly one
// Hit or one Silenced with its reason. One `if (sink)` per decision point, in shared code: the same build runs on every
// target, and the sink is null on the board unless the diagnostics file asks for it.
#pragma once
#include <stdint.h>

#include "core/Tick.h"

namespace core {

// Append-only, both: tests and scripts store them by value (tests/core/check_ids.py holds them to main's).
enum class ProbeKind : uint8_t {
    Hit,            // a = lane, b = origin, c = vel        (the hit list)
    Silenced,       // a = lane, b = origin, c = Why        (a candidate hit that did not sound)
    Energy,         // a = level 0..3, bc = value 0..65535  (on change only; b the high byte)
    CardLand,       // a = table slot, bc = card id
    CardLift,       // a = table slot, bc = card id
    Mischief,       // a = world slot
    VoiceSteal,     // a = lane that lost the voice
    GovernorRung,   // a = new rung
    InputOverflow,  // a = events dropped
    Landing,        // a = core::LandKind, b = its target (a lane), c = the low byte of its value (core/Landing.h)
    Stray,          // a = lane, b = semitones it moved (int8_t), c = the note the harmony allowed: a note STRAY moved one notch off (design 14.2)
};
enum class Why : uint8_t { Muted, CardMask, BelowEnergy, Probability, Condition, Combine, VoiceCap, QueueFull, AboveEnergy, Thinned };   // AboveEnergy: a step's window ends below the level (not in a fill)

struct ProbeEvent {
    Tick tick;
    ProbeKind kind;
    uint8_t a, b, c;
};
static_assert(sizeof(ProbeEvent) == 8, "a probe record is 8 bytes");

using ProbeSink = void (*)(void* ctx, const ProbeEvent&);   // ctx: the sink's own state (a test's recorder), so no globals

}  // namespace core
