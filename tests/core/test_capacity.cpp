// core/Capacity.h: the counts are positive and agree with the contracts that lean on them.
#include "core/capacity/Hand.h"
#include "core/capacity/Screen.h"
#include "core/capacity/Voices.h"
#include "Check.h"
#include "core/Capacity.h"

static_assert(cap::kTicksPerStep == 24, "C1: 24 ticks per step (design decision 9); the print offset ring is -12..+11");
static_assert(cap::kSounds > 0 && cap::kVoices > 0 && cap::kWorldSlots > 0 && cap::kWorldChannels > 0 &&
                  cap::kReadings > 0 && cap::kListenPoints > 0 && cap::kMaxSteps > 0 &&
                  cap::kHitsPerChannelPerStep > 0 && cap::kPageKnobs > 0 && cap::kRanks > 0,
              "slots exist");
static_assert(cap::kEventQueue > 0 && cap::kHitRing > 0 && cap::kInputEvents > 0, "queues hold something");
static_assert(cap::kVoiceBytes % 8 == 0 && cap::kPatchBytes % 8 == 0 && cap::kWorldBytes % 8 == 0 &&
                  cap::kViewStateBytes % 8 == 0,
              "state blocks stay 8-byte aligned");

int main() {
    ok(cap::kTicksPerStep % 2 == 0 && cap::kTicksPerStep % 3 == 0, "halves (swing) and triplets land on whole ticks");
    return done();
}
