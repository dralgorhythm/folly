#include "app/Hears.h"

#include "engines/Registry.h"

namespace app {

bool playsHeard(const Project& pj, int lane) {
    const engines::EngineDesc* const d = engines::find(pj.sounds[lane].engine);
    return d && d->flags & engines::kReadsStrip;
}

bool hearsNothing(const Project& pj) { return pj.hears && playsHeard(pj, pj.hears - 1); }

int hearsTurned(const Project& pj, int at, int by, int top) {
    const int dir = by < 0 ? -1 : 1;
    for (int n = by * dir; n > 0; --n) {
        int to = at + dir;
        while (to > 0 && to <= cap::kLanes && playsHeard(pj, to - 1)) to += dir;
        if (to < 0 || to > top) break;
        at = to;
    }
    return at;
}

void sayHears(Text& t, const Project& pj) {
    if (pj.hears) t.add("LANE ").num(pj.hears);
    else t.add("LINE IN");
}

}   // namespace app
