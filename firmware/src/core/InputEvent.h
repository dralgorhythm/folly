// The only way a key or knob reaches the instrument, on every target (contract §4b). The board's key interrupt (S07)
// stamps block and frame; a scripted play-through supplies the same record; nothing downstream can tell them apart.
#pragma once
#include <stdint.h>

namespace core {

// Append-only: scripts store these values. Lane keys are their own kinds, so a script stays valid when app::Key grows.
enum class InputKind : uint8_t {
    KeyDown, KeyUp,     // id = app::Key (append-only too: tests/core/check_ids.py)
    LaneDown, LaneUp,   // id = lane number
    Turn,               // id = knob number, delta = detents
};

struct InputEvent {
    uint32_t  block;   // audio block count since boot; the event applies at that block's start (0 on the board until S12)
    uint16_t  frame;   // sample inside the block, for lane keys that play (0 where it does not matter)
    InputKind kind;
    uint8_t   id;      // by kind, above
    int8_t    delta;   // detents, for Turn
    uint8_t   pad[3] = {};   // explicit and zeroed: scripts are compared and hashed as bytes
};
static_assert(sizeof(InputEvent) == 12, "a script is an array of these: keep the record small");

}  // namespace core
