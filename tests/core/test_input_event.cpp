// core/InputEvent.h: the record every target and every script shares.
#include <stddef.h>

#include "Check.h"
#include "core/InputEvent.h"

using namespace core;

static_assert(offsetof(InputEvent, block) == 0 && offsetof(InputEvent, frame) == 4 && offsetof(InputEvent, kind) == 6 &&
                  offsetof(InputEvent, id) == 7 && offsetof(InputEvent, delta) == 8 && offsetof(InputEvent, pad) == 9,
              "scripts store this layout");
static_assert(static_cast<int>(InputKind::KeyDown) == 0 && static_cast<int>(InputKind::LaneDown) == 2 &&
                  static_cast<int>(InputKind::Turn) == 4,
              "kinds are stored by value");

int main() {
    const InputEvent script[] = {
        {0, 0, InputKind::LaneDown, 3, 0}, {12, 37, InputKind::LaneUp, 3, 0}, {20, 0, InputKind::Turn, 1, -2}};
    ok(script[1].frame == 37 && script[1].kind == InputKind::LaneUp, "a lane key's release, mid-block");
    ok(script[2].delta == -2, "a turn's detents are signed");
    ok(script[0].pad[0] == 0 && script[0].pad[1] == 0 && script[0].pad[2] == 0,
       "padding is zeroed: scripts compare as bytes");
    return done();
}
