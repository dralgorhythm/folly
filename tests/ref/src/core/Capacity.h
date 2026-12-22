#ifndef __REF_CORE_CAPACITY_H
#define __REF_CORE_CAPACITY_H

// The firmware's capacities for the CATHODE reference, with the voice slot as it stood at the removal: CATHODE's voice filled its 1.5 KB, and
// the board's slot has since shrunk to its largest engine's. ref.cmake puts this directory first, so the whole translator is built with it.
#define kVoiceBytes kBoardVoiceBytes
#include "../../../../firmware/src/core/Capacity.h"
#undef kVoiceBytes
namespace cap { constexpr int kVoiceBytes = 1536; }

#endif
