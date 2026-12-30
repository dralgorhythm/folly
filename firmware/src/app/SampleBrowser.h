#ifndef __APP_SAMPLEBROWSER_H
#define __APP_SAMPLEBROWSER_H

#include <stdint.h>
#include <string.h>

#include "app/Cell.h"
#include "app/Fmt.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Toast.h"
#include "app/roles/Clock.h"
#include "app/roles/SamplePreview.h"

// The sample knobs' folder and sample pick (docs/SAMPLE_BROWSER.md). Ui owns the project and the toast: it must fill in
// a Pick, carry out a Turn::Put and say each message. Main loop only.
namespace app {

class SampleBrowser {
   public:
    static constexpr uint32_t kPreviewDelayMs = 140;   // a knob must rest this long before what it stopped on is heard

    // A lane's own sample, or (step >= 0) a step's sample lock.
    struct Pick {
        int lane = 0, step = -1;
        int own = 0;   // in range; -1: a step with no lock of its own
        int laneSample = 0;   // in range
        int place = 0;   // one number for the step across patterns, lanes and steps
    };

    struct Turn {
        enum Kind : uint8_t { None, Put, Say } kind = None;
        int sample = -1;   // Put: -1: a step goes back to the lane's
        ToastMsg msg;
    };

    SampleBrowser(const SampleLib& lib, Clock& clock, SamplePreview& preview)
        : lib_(lib), clock_(clock), preview_(preview) {
        for (int16_t& s : catLast_) s = -1;
    }

    int folder(const Pick& p) const {
        if (p.step < 0) return laneFolder_[p.lane] ? laneFolder_[p.lane] : lib_.items[p.own].cat;
        if (p.own >= 0 && stepMoved_ != p.place) return lib_.items[p.own].cat;
        return stepFolder_[p.lane] ? stepFolder_[p.lane] : lib_.items[p.laneSample].cat;
    }
    bool moved(const Pick& p) const {   // the folder knob has left the sample's folder
        return p.own >= 0 && lib_.items[p.own].cat != folder(p);
    }
    int shown(const Pick& p) const {   // the next turn picks it when moved()
        const int own = p.own;
        if (own >= 0 && !moved(p)) return own;
        const int cat = folder(p);
        int s = catLast_[cat] >= 0 && catLast_[cat] < lib_.count && lib_.items[catLast_[cat]].cat == cat ? catLast_[cat]
                                                                                                         : -1;
        if (own < 0) {   // starts near the lane's sample, not on it: a lock of the same sample changes nothing
            const int ls = p.laneSample;
            if (s < 0 && lib_.items[ls].cat == cat) s = ls;
            if (s == ls) {
                const int after = lib_.catNext(ls, 1), before = lib_.catNext(ls, -1);
                s = after >= 0 ? after : before >= 0 ? before : ls;
            }
        }
        return s >= 0 ? s : lib_.catFirst(cat);
    }

    // After the folder knob has moved, the first detent, either way, takes the sample on show.
    Turn turn(const Pick& p, int dir);

    // Picks nothing; the sample on show is heard when the knob stops. None: the end of the folders.
    ToastMsg folderTurn(const Pick& p, int dir);

    // ---- Ui must call these once it has put the sample on the lane or the step
    void lanePicked(int lane, int sample) {
        laneFolder_[lane] = soundsFolder_[lane] = 0;
        remember(sample);
    }
    // `sample` < 0: taken off.
    ToastMsg stepPicked(const Pick& p, int sample) {
        stepMoved_ = -1;
        if (sample >= 0) stepFolder_[p.lane] = lib_.items[sample].cat;
        return note(p, sample);
    }
    ToastMsg note(const Pick& p, int sample);
    void remember(int sample) {
        if (sample >= 0 && sample < lib_.count) catLast_[lib_.items[sample].cat] = (int16_t)sample;
    }

    void clearLaneFolder(int lane) { laneFolder_[lane] = soundsFolder_[lane] = 0; }   // an undone sample
    // SOUNDS' CATEGORY has its own memory: a look there that loads nothing leaves the sound page alone. `own`: the
    // lane's sample.
    int soundsFolder(int lane, int own) const {
        return soundsFolder_[lane] ? soundsFolder_[lane] : lib_.items[own].cat;
    }
    void setSoundsFolder(int lane, int cat, int own) {
        soundsFolder_[lane] = !cat || lib_.items[own].cat == cat ? 0 : (uint8_t)cat;
    }
    int lastIn(int cat) const {
        return catLast_[cat] >= 0 && catLast_[cat] < lib_.count && lib_.items[catLast_[cat]].cat == cat
            ? catLast_[cat]
            : lib_.catFirst(cat);
    }
    void clearStepMoved() { stepMoved_ = -1; }
    void forget() {   // a new project
        memset(laneFolder_, 0, sizeof(laneFolder_));
        memset(soundsFolder_, 0, sizeof(soundsFolder_));
        memset(stepFolder_, 0, sizeof(stepFolder_));
        stepMoved_ = -1;
    }

    // An amber name is not picked yet.
    void cell(const Pick& p, Cell& c) const {
        c.label.clear();
        c.value.clear();
        if (!lib_.count) {
            c.label.add(p.step >= 0 ? "STEP SAMPLE" : "SAMPLE");
            c.value.add(p.step >= 0 ? "LANE" : "?");
            return;
        }
        const int cat = folder(p), s = shown(p);
        if (p.own < 0) {
            c.label.add("STEP SAMPLE");
            c.value.add("LANE");
            c.tag.add(lib_.cats[cat]);
            c.bar = 0.0f;
            return;
        }
        const int n = lib_.catSize(cat), at = lib_.catPlace(s);
        if (c.lock) c.label.add(lib_.cats[cat]).ch(' ').num(at + 1).ch('/').num(n);
        else {
            c.label.add(p.step >= 0 ? "STEP " : "").add(lib_.cats[cat]);
            c.tag.num(at + 1).ch('/').num(n);
        }
        c.value.add(lib_.items[s].name);
        c.pend = moved(p);
        if (p.step < 0) c.bar = n > 1 ? (float)at / (float)(n - 1) : 0.0f;
        else c.bar = (float)(at + 1) / (float)n;   // LANE is the place before the first
    }

    // cell()'s bar alone: keep the two the same. < 0: no samples.
    float bar(const Pick& p) const {
        if (!lib_.count) return -1.0f;
        if (p.own < 0) return 0.0f;
        const int n = lib_.catSize(folder(p)), at = lib_.catPlace(shown(p));
        return p.step < 0 ? (n > 1 ? (float)at / (float)(n - 1) : 0.0f) : (float)(at + 1) / (float)n;
    }

    // ---- the audition: the first detent is heard at once, a fast turn only where it stops, as each can read the card
    // (tens of ms) while the main loop waits. Both return why it stayed silent.
    // `lane` >= 0: it plays there in place of its own sample, until tryOver (SamplePreview::trySample).
    ToastMsg auditionSoon(int sample, int lane = -1, int preset = -1) {
        const uint32_t now = clock_.nowMs();
        if (lane != tryLane_) tryOver();
        tryLane_ = (int8_t)lane;
        tryPreset_ = (int16_t)preset;
        if (auditionWait_ < 0 && (int32_t)(now - auditionLast_) >= (int32_t)kPreviewDelayMs) return auditionGo(sample);
        auditionWait_ = sample;
        auditionAt_ = now + kPreviewDelayMs;
        return ToastMsg{};
    }
    // Main loop, every pass.
    ToastMsg pump(uint32_t now) {
        if (auditionWait_ >= 0 && (int32_t)(now - auditionAt_) >= 0) return auditionGo(auditionWait_);
        return ToastMsg{};
    }
    int auditionWaiting() const { return auditionWait_; }
    int tries() const { return tryLane_; }   // the lane that tries a sample, or waits for one; -1: none
    void tryOver() {
        if (tryLane_ < 0) return;
        tryLane_ = -1;
        auditionWait_ = -1;
        preview_.previewOver();
    }

   private:
    Turn put(int sample) {
        Turn t;
        t.kind = Turn::Put;
        t.sample = sample;
        return t;
    }
    ToastMsg auditionGo(int sample) {
        auditionWait_ = -1;
        auditionLast_ = clock_.nowMs();
        if (tryLane_ >= 0) preview_.trySample(tryLane_, sample, tryPreset_);
        else preview_.auditionSample(sample);
        return ToastMsg{preview_.auditionProblem()};
    }

    const SampleLib& lib_;
    Clock& clock_;
    SamplePreview& preview_;
    int auditionWait_ = -1;
    int8_t tryLane_ = -1;
    int16_t tryPreset_ = -1;
    uint32_t auditionAt_ = 0, auditionLast_ = 0;
    uint8_t laneFolder_[kLanes] = {};   // 0: the sample's own folder
    uint8_t soundsFolder_[kLanes] = {};   // 0: its sample's own folder
    uint8_t stepFolder_[kLanes] = {};   // where the lane's steps were last picked; 0: the lane's
    // the locked step whose folder knob has left its lock's folder (Pick::place), -1: none
    int stepMoved_ = -1;
    int16_t catLast_[kMaxSampleCats];   // -1: none yet
};

}   // namespace app

#endif
