// The only way a key or knob reaches the instrument, on every target: from the board's key interrupt or from a script.
#pragma once
#include <stdint.h>

namespace core {

// Append-only: scripts store these. Lanes are their own kinds, so a script stays valid when app::Key grows.
enum class InputKind : uint8_t {
    KeyDown, KeyUp,     // id = app::Key (append-only too)
    LaneDown, LaneUp,   // id = lane number
    Turn,               // id = knob number, delta = detents
};

struct InputEvent {
    uint32_t  block;   // audio block count; the event applies at that block's start
    uint16_t  frame;   // sample inside the block, for lane keys that play
    InputKind kind;
    uint8_t   id;
    int8_t    delta;
    uint8_t   pad[3] = {};   // explicit and zeroed: scripts are compared and hashed as bytes
};
static_assert(sizeof(InputEvent) == 12, "a script is an array of these: keep the record small");

}  // namespace core
