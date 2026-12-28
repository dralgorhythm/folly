// Makes equal notes equal bytes. A step stores its pitch over its lane's ROOT and the chord it was written over
// (app/Spelling.h); here its note is the position its lane counts it on, with no marks and no home.
#pragma once
#include "app/Spelling.h"

inline void asPositions(const app::Project& pj, app::Ground& g) {
    for (int l = 0; l < cap::kLanes; ++l) {
        for (int i = 0; i < cap::kMaxSteps; ++i) {
            app::StepCore& s = app::stepAt(g, l, i);
            if (app::stepOn(s) || app::lens::tagged(app::stepMarks(s)))
                app::setPhraseNotch(s, app::stepNotch(pj, g, l, s));
        }
        g.lanes[l].home = 0;
    }
}
