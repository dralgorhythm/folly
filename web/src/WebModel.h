#ifndef __WEB_WEBMODEL_H
#define __WEB_WEBMODEL_H

// What the page reads from the project (wb_state in web_api.cpp), lane by lane in the v10 model's words: the sound a lane owns, its head
// in the Ground on show, one step. The one place in web/ that knows the model's field layout: a model change edits this file, and
// wb_state, WebState.def and the pages keep reading the same names.
#include <stdint.h>

#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Panel.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "engines/Colour.h"

namespace web {

// The sound lane `lane` owns (pj.sounds[lane])
struct SoundView {
    int preset, level, voices, cutoff, amp;   // level: COLOUR LEVEL, 0.1 dB
    bool sampler;
    int sample;                               // a sampler's sample, else 0
    int send[app::kSendsUsed];
};
inline SoundView soundView(const app::Project& pj, const app::Panel& ui, int lane) {
    const app::Sound& so = pj.sounds[lane];
    const bool smp = so.engine == core::unit::Sampler;
    SoundView v{so.preset, so.colour[engines::colour::LEVEL], so.voices, ui.soundValue(lane, app::PG_FLT1, 1), pj.fx.amp[lane][0], smp,
                smp ? ui.laneSample(lane) : 0, {}};
    for (int i = 0; i < app::kSendsUsed; ++i) v.send[i] = app::sendOf(pj, lane, i);   // (DELAY and REVERB: the sound's COLOUR)
    return v;
}

// The lane's head in the Ground on show
struct HeadView { int len, euclid, hits, root; uint32_t steps; };   // steps: bit i = step i plays (the first 32)
inline HeadView headView(const app::Ground& g, int lane) {
    const app::LaneHead& ln = g.lanes[lane];
    uint32_t steps = 0;
    for (int i = 0; i < app::kMaxSteps && i < 32; ++i)   // count-ok: the mask is 32 bits
        if (i < ln.len && app::stepPlays(g, lane, i, false)) steps |= 1u << i;
    return {ln.len, ln.under == app::SRC_EUCLID, ln.euK, ln.root, steps};
}

// One step: its core, and the chord and slice from the Ground's lock pool
struct StepView { int note, vel, gate, prob, chord, locks, slice; };
inline StepView stepView(const app::Panel& ui, const app::Ground& g, int lane, int step) {
    const int i = step >= 0 && step < app::kMaxSteps ? step : 0, pos = app::stepPos(lane, i);
    const app::StepCore& st = app::stepAt(g, lane, i);
    const int slice = app::lockValue(g, pos, (uint8_t)app::lockFromRuntime(app::lockKey(app::PG_SLC, app::SLC_SLICE), true), 0);
    return {app::stepNotch(ui.project(), g, lane, st), st.vel, st.gate, st.prob, ui.stepEx(lane, i).chord, app::findLocks(g, pos, nullptr), slice};
}

// SLICE and LOOP on a sampler lane's sample: how many cuts, and whether LOOP's search has landed (with no better points too: the screen says which)
inline int sliceCount(const app::Project& pj, const SoundView& s) {
    const app::SliceMap* cut = s.sampler ? app::findSlices(pj, s.sample) : nullptr;
    return cut ? cut->count : 0;
}
inline bool loopFound(const app::Project& pj, const app::SampleLib& lib, int lane, const SoundView& s) {
    if (!s.sampler || s.sample < 0 || s.sample >= lib.count) return false;
    const int16_t* p = pj.sounds[lane].params;
    const int16_t* sm = p + app::lanePageIndex(app::PG_SMP) * app::kParamsPerPage;
    const int16_t* lp = p + app::lanePageIndex(app::PG_LOOP) * app::kParamsPerPage;
    const app::LoopFit* fit = app::findLoopFit(pj, s.sample, sm[1], sm[2], lp[app::LP_AUTO], lp[app::LP_SEARCH], app::loopFadeKey(lp), app::loopInKey(sm, lp));
    return fit && fit->frames == lib.items[s.sample].length;
}

}  // namespace web

#endif
