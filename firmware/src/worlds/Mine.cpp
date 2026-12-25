#include "worlds/Mine.h"

#include "core/Cold.h"

namespace worlds {
DBOY_COLD void settle(void* state, const FaceIn& in, const WorldDesc& d) {
    constexpr int kBeats = 4;
    const int rest = in.rest < kRestTicks ? in.rest : kRestTicks;
    WorldIn w{};
    WorldOut out{};
    w.knobs = in.knobs;
    w.tick = 1;   // (on no line, so nothing turns)
    for (int i = rest + (kBeats - 1) * rest * rest / kRestTicks; i > 0; --i) {
        out.n = 0;
        d.tick(state, w, out);
    }
}
}   // namespace worlds
