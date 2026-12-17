#include "app/Panel.h"

#include "app/Looper.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/WaveLib.h"

// The panel's questions about the Project as the UI points at it now, and the sample-knob picks: the implementations that were Ui's private helpers before
// the boundary was drawn (GitHub issue #33). They read the Project, the Transport, the sample library and the collaborators Panel holds; nothing here needs
// the shell (the active mode or the mode controllers), which is why it can be a mode's whole world.
namespace app {

void Panel::say(const char* msg) {
    toasts_.say(msg, clock_.nowMs());
    dirty();
}

int Panel::curLaneIndex() const {
    const Pattern& p = pattern();
    if (p.lanes[ps.sel].part == ps.part) return ps.sel;
    for (int i = 0; i < kLanes; ++i) if (p.lanes[i].part == ps.part) return i;
    return ps.sel;
}

bool Panel::partHasLane(int part) const {
    for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == part) return true;
    return false;
}

bool Panel::pageExists(int page) const {
    if (isSamplerPart(ps.part)) return page == PG_GLOB || (lanePageIndex(page) >= 0 && partHasLane(ps.part));   // a sampler's pages are its lane's
    return page < kSynthPages;
}

int16_t& Panel::pageValue(int page, int param) {
    if (isSamplerPart(ps.part) && page != PG_GLOB) return pj_.patterns[tp_.pat].lanes[curLaneIndex()].smpParam(page, param);
    return pj_.parts[ps.part].pages[page][param];
}

int Panel::pageValue(int page, int param) const {
    if (isSamplerPart(ps.part) && page != PG_GLOB) return pj_.patterns[tp_.pat].lanes[curLaneIndex()].smpParam(page, param);
    return pj_.parts[ps.part].pages[page][param];
}

int Panel::shownValue(int page, int param) const {
    if (const Step* lk = lockStep()) {
        const uint8_t key = lockKey(page, param);
        if (lk->hasLock(key)) return lk->lockValue(key, 0);
    }
    return pageValue(page, param);
}

int Panel::paramMax(int page, int param) const {
    const ParamDef& p = pageDef(page).p[param];
    if (page == PG_MOD && param == 2 && isSamplerPart(ps.part)) return 2;   // (LFO DEST: a sample has no phase distortion to move)
    return p.unit == Unit::Sample ? (lib_.count > 0 ? lib_.count - 1 : 0) : p.max;
}
int Panel::paramMin(int page, int param) const { return pageDef(page).p[param].min; }

Step* Panel::lockStep() { return ps.lockedHere(tp_.pat) ? &pattern().lanes[ps.lockLane].st[ps.lockIdx] : nullptr; }
const Step* Panel::lockStep() const { return ps.lockedHere(tp_.pat) ? &pattern().lanes[ps.lockLane].st[ps.lockIdx] : nullptr; }

double Panel::songBars(const Song& s) const {
    double b = 0;
    for (int i = 0; i < s.nRows; ++i) b += (double)s.rows[i].rep * patLen(pj_.patterns[s.rows[i].pat]) / 16.0;
    return b;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the sample knobs: a folder, then a sample in it

Panel::Pick Panel::pickAt(int lane, int step) const {
    Pick p;
    p.lane = lane;
    p.step = step;
    p.laneSample = laneSampleNow(lane);
    if (step < 0) p.own = p.laneSample;
    else {
        const int own = pattern().lanes[lane].st[step].lockValue(lockKey(PG_SMP, 0), -1);
        p.own = own < lib_.count ? own : -1;
        p.place = (tp_.pat * kLanes + lane) * kMaxSteps + step;
    }
    return p;
}

Panel::Pick Panel::pickFor(int knob) const {
    if (knob == PickStep) return pickAt(ps.sel, ps.cursor);
    if (knob == PickLane) return pickAt(ps.sel, -1);
    if (lockOpen()) return pickAt(ps.lockLane, ps.lockIdx);   // the SAMPLE page, with a step's lock open
    return pickAt(curLaneIndex(), -1);
}

int Panel::laneSampleNow(int lane) const { return clampi(pattern().lanes[lane].sample(), 0, lib_.count - 1); }

// The sample knob: the browser decides what the turn comes to, the project takes the pick.
void Panel::pickTurn(const Pick& p, int dir) {
    const SampleBrowser::Turn t = browser_.turn(p, dir);
    if (t.kind == SampleBrowser::Turn::Put) pickPut(p, t.sample);
    else if (t.kind == SampleBrowser::Turn::Say) say(t.msg);
}

void Panel::pickFolderTurn(const Pick& p, int dir) {
    if (const char* msg = browser_.folderTurn(p, dir)) say(msg);
}

void Panel::setLaneSample(int li, int sample, bool run) {
    Lane& l = pattern().lanes[li];
    if (!(run && undo_.laneSampleRun(tp_.pat, li))) {
        Str<40> lab;
        lab.add("SAMPLE ON LANE ").num(li + 1);
        undo_.laneSample(lab.c_str(), tp_.pat, li, l.smpParam(PG_SMP, 0));
    }
    l.smpParam(PG_SMP, 0) = (int16_t)sample;
    browser_.lanePicked(li, sample);
    loopKnobAt_ = clock_.nowMs();
}

// `sample` < 0: a step with no lock of its own
void Panel::pickPut(const Pick& p, int sample) {
    const char* note;
    if (p.step < 0) {
        setLaneSample(p.lane, sample, true);
        note = browser_.note(p, sample);
    } else {
        Step& st = pattern().lanes[p.lane].st[p.step];
        const uint8_t key = lockKey(PG_SMP, 0);
        const int was = st.lockValue(key, -1);
        if (sample < 0) st.removeLock(key);
        else if (!st.setLock(key, (int16_t)sample)) { say("A STEP HOLDS 8 LOCKS"); return; }
        if (!undo_.stepRun(tp_.pat, p.lane, p.step)) {   // a run of turns is one undo (a tracker's edit has the whole step already)
            Str<40> lab;
            lab.add("SAMPLE ON STEP ").num(p.step + 1);
            undo_.stepSample(lab.c_str(), tp_.pat, p.lane, p.step, was);
        }
        ps.lockEdited = true;
        note = browser_.stepPicked(p, sample);
    }
    say(note);
    if (sample < 0) return;
    if (const char* why = browser_.auditionSoon(sample)) say(why);
}

const SliceMap* Panel::shownSlices() const {
    if (!isSamplerPart(ps.part) || !partHasLane(ps.part)) return nullptr;
    return findSlices(pj_, pattern().lanes[curLaneIndex()].sample());
}

bool Panel::shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample) const {
    if (!isSamplerPart(ps.part) || !partHasLane(ps.part)) return false;
    const Lane& l = pattern().lanes[curLaneIndex()];
    const int smp = l.sample();
    if (smp < 0 || smp >= lib_.count || smp != sample || !lib_.items[smp].length) return false;
    const SampleItem& it = lib_.items[smp];
    const int16_t* sm = l.smp[lanePageIndex(PG_SMP)];
    int16_t lp[kParamsPerPage];
    memcpy(lp, l.smp[lanePageIndex(PG_LOOP)], sizeof(lp));
    lp[LP_XFADE] = (int16_t)xfade;
    LoopRegion r;
    loopRegion(sm, lp, it.length, it.rate, r);
    if (lp[LP_AUTO] != AUTO_OFF) {
        const LoopFit* f = findLoopFit(pj_, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(l.smp[lanePageIndex(PG_LOOP)]));
        if (f && f->frames == it.length) { r.start = f->start; r.end = f->end; r.fade = loopFadeFrames(lp, r.end - r.start, it.rate); }
    }
    start = (uint32_t)r.start;
    end = (uint32_t)r.end;
    fade = r.fade;
    const bool rev = sm[6] == 1;
    lap = rev ? ((double)it.length - 1.0 - r.fade < r.end ? (double)it.length - 1.0 - r.fade : r.end) - r.start : r.end - (r.start > r.fade ? r.start : r.fade);
    return true;
}

void Panel::rememberSlices(const SliceMap& m, bool fresh) {
    undo_.slices(m, fresh);   // (a run of edits is one undo)
}

}  // namespace app
