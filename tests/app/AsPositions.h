// A Ground as its positions, for a test that asks whether two Grounds hold the same notes. A step stores its pitch over its lane's ROOT and the
// chord it was written over (issue 1935, app/Spelling.h), so the same notes laid in another key or scale, or on a lane whose sound is a sampler, are
// other bytes. Here each written step's note is the position its lane counts it on, with no marks, and no lane has a home: equal notes, equal bytes.
#pragma once
#include "app/Spelling.h"

inline void asPositions(const app::Project& pj, app::Ground& g) {
    for (int l = 0; l < cap::kLanes; ++l) {
        for (int i = 0; i < cap::kMaxSteps; ++i) {
            app::StepCore& s = app::stepAt(g, l, i);
            if (app::stepOn(s) || app::lens::tagged(app::stepMarks(s))) app::setPhraseNotch(s, app::stepNotch(pj, g, l, s));
        }
        g.lanes[l].homeOver = g.lanes[l].homeScale = 0;
    }
}
