#ifndef __ENGINES_LISTENLAW_H
#define __ENGINES_LISTENLAW_H

// Where a listen point puts the knobs it moves (engines/Engine.h ListenPoint), so a page can mark the knob where it
// sounds now. The engines do their own arithmetic; tests/engines/test_listen_law.cpp holds the two together.
#include <math.h>

#include "engines/Engine.h"

namespace engines {

// Knob `param` at `v`, moved by point `p` at `x` (-1..1): in the knob's units and range; `v` when it isn't the point's
// knob.
inline float listenMoves(const ListenPoint& p, const ParamDef& d, uint8_t param, float v, float x) {
    const bool second = p.knob[1] == param;
    if (!p.name || x == 0.0f || (p.knob[0] != param && !second)) return v;
    switch (p.law) {
        case ListenLaw::Add: v += x * p.by; break;
        case ListenLaw::Steps: v += floorf(x * p.by + 0.5f); break;
        case ListenLaw::Octaves: v *= powf(2.0f, x * p.by); break;
        case ListenLaw::Scale: v *= 1.0f + x; break;
        case ListenLaw::Square: {
            const float n = v / p.by, s = n * n + x;
            v = s > 0.0f ? sqrtf(s) * p.by : 0.0f;
            break;
        }
        case ListenLaw::Balance: {
            const float away = second ? -x : x;
            if (away > 0.0f) v *= 1.0f - away;
            break;
        }
    }
    return v < d.lo ? d.lo : v > d.hi ? d.hi : v;
}

}   // namespace engines

#endif
