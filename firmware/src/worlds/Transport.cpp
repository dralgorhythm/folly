#include "worlds/Transport.h"

#include "core/Id.h"

#pragma GCC poison float double

namespace worlds {
namespace transport {
namespace {

struct State {
    uint8_t unused;
};

void reset(void*, uint32_t, const uint8_t*) {}

void tick(void*, const WorldIn& in, WorldOut& out) {
    out.readings[0] = (uint16_t)(((uint64_t)(in.tick % kTicksPerBar) << 16) / kTicksPerBar);
    out.readings[1] = (uint16_t)(65535 - (((uint64_t)(in.tick % kTicksPerBeat) << 16) / kTicksPerBeat));
    out.readings[2] = (uint16_t)(in.knobs[kEnergyKnob] * 65535u / 127u);
}

}   // namespace

const WorldDesc kDesc = {
    core::unit::Transport,
    "Transport",
    {{"ENERGY", 0}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0}},
    0,
    {},
    {"BAR", "BEAT", "ENERGY"},
    sizeof(State),
    reset,
    tick,
    nullptr,
    nullptr,
};

}   // namespace transport
}   // namespace worlds
