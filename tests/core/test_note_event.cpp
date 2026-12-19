// core/NoteEvent.h: the layout C1 pins, and the fields' ranges against the capacities.
#include <stddef.h>

#include "Check.h"
#include "core/Capacity.h"
#include "core/NoteEvent.h"

using namespace core;

static_assert(offsetof(NoteEvent, tick) == 0 && offsetof(NoteEvent, gate) == 4 && offsetof(NoteEvent, lane) == 6, "C1 layout");
static_assert(offsetof(NoteEvent, origin) == 12 && offsetof(NoteEvent, ratchet) == 13, "C1 layout");
static_assert(sizeof(Origin) == 1 && static_cast<int>(Origin::Live) == 5, "origins are stored by value");
static_assert(cap::kSounds <= 255 && cap::kMaxSteps < kNoStep, "lane and step fit their bytes");
static_assert(cap::kEventQueue * sizeof(NoteEvent) <= 4096, "the queue stays small now that events carry no locks");

int main() {
    NoteEvent e{};
    e.step = kNoStep;
    e.origin = Origin::WorldB;
    e.rank = kRanks - 1;
    ok(e.step == 0xFF && e.origin == Origin::WorldB && e.rank == 3, "fields hold their values");
    return done();
}
