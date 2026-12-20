#ifndef __WEB_WEBMODEL_H
#define __WEB_WEBMODEL_H

// What the page reads from the project (wb_state in web_api.cpp), said in the v10 model's words: the sound a lane plays, the lane's head,
// a step. Cutover phase 1 (X07): today's types sit behind these, so the type flip re-points this file and nothing else in web/. Phase 2
// drops what v10 has no home for (parts, patterns, songs) together with the lessons that teach them.
#include "app/FxParams.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"

namespace web {

// The sound lane `lane` plays (v10: pj.sounds[lane]; today: its part's)
struct SoundView {
    int preset, level, voices, cutoff, amp;
    bool sampler;
    int send[app::kSendsUsed];
};
inline SoundView soundView(const app::Project& pj, const app::Lane& ln) {
    const int s = app::soundOf(ln);
    const app::Part& p = pj.parts[s];
    SoundView v{p.preset, p.level, p.voices, p.pages[app::PG_FLT1][1], pj.fx.amp[s][0], app::isSampler(pj, s), {}};
    for (int i = 0; i < app::kSendsUsed; ++i) v.send[i] = pj.fx.send[s][i];
    return v;
}

// The lane's head (v10: Ground::lanes[lane]; its level moves to COLOUR)
struct HeadView { int len, euclid, hits, root, level, sample; };
inline HeadView headView(const app::Lane& ln) { return {ln.n, ln.eu, ln.k, ln.root, ln.level, ln.sample()}; }
inline bool stepPlays(const app::Lane& ln, int i) { return i < ln.n && app::trig(ln, i, false); }

// One step (v10: StepCore, with chord and the slice as locks in the Ground's pool)
struct StepView { int note, vel, gate, prob, chord, locks, slice; };
inline StepView stepView(const app::Lane& ln, int i) {
    const app::Step& st = ln.st[i >= 0 && i < app::kMaxSteps ? i : 0];
    return {st.note, st.vel, st.gate, st.prob, st.chord, st.nLocks, st.lockValue(app::lockKey(app::PG_SLC, app::SLC_SLICE), 0)};
}

// SAMPLE LOOP's search has landed on the lane's sample (with no better points, too: the screen says which)
inline bool loopFound(const app::Project& pj, const app::SampleLib& lib, const app::Lane& ln) {
    const int16_t* sm = ln.smp[app::lanePageIndex(app::PG_SMP)];
    const int16_t* lp = ln.smp[app::lanePageIndex(app::PG_LOOP)];
    const app::LoopFit* fit = app::findLoopFit(pj, ln.sample(), sm[1], sm[2], lp[app::LP_AUTO], lp[app::LP_SEARCH], app::loopFadeKey(lp));
    return fit && fit->frames == lib.items[ln.sample()].length;
}
inline int sliceCount(const app::Project& pj, const app::Lane& ln) {
    const app::SliceMap* cut = app::findSlices(pj, ln.sample());
    return cut ? cut->count : 0;
}

// SONG (L11 cuts it; v10 has no songs): the song row on screen
struct SongView { int rows, pattern, repeat; };
inline SongView songView(const app::Project& pj, int song, int row) {
    const app::Song& so = pj.songs[song];
    const int r = row < so.nRows ? row : 0;
    return {so.nRows, so.rows[r].pat, so.rows[r].rep};
}

}  // namespace web

#endif
