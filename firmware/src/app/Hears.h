#pragma once
#include <stdint.h>

#include "app/Fmt.h"
#include "app/Model.h"

// What Folly hears, for LIVE and REC: Project::hears, 0 LINE IN, or a lane from 1. It stands there and nowhere else.
namespace app {

bool playsHeard(const Project& pj, int lane);   // its engine plays what Folly hears, so Folly can't hear it
// The lane that HEARS names is such a one: silence
bool hearsNothing(const Project& pj);
int hearsTurned(const Project& pj, int at, int by, int top);   // `by` detents on, over the lanes it can't hear
void sayHears(Text& t, const Project& pj);

}   // namespace app
