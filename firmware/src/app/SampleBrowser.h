#ifndef __APP_SAMPLEBROWSER_H
#define __APP_SAMPLEBROWSER_H

#include <stdint.h>
#include <string.h>

#include "app/Cell.h"
#include "app/Fmt.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/roles/Clock.h"
#include "app/roles/SamplePreview.h"

// The sample knobs' folder -> sample 'pick' subsystem, split out of Ui (docs/SAMPLE_BROWSER.md): where each knob's folder is, the sample last
// picked in each folder, the step lock whose folder knob has moved, the knob's cell, and the audition debounce (the first detent is heard at
// once, a fast turn only where it stops) over the SamplePreview audition hooks. It decides what each turn does and what is to be said; the project
// (the lane's sample, a step's lock, undo) and the toast stay with Ui, which describes the knob in a Pick, carries out a Turn::Put and says
// each message. Main loop only. Header only.
namespace app {

#define SB_DOT " \xC2\xB7 "      // " · "

class SampleBrowser {
public:
    static constexpr uint32_t kPreviewDelayMs = 140;   // a knob must rest this long before what it stopped on is heard

    // What a knob picks for: a lane's own sample, or (step >= 0) a step's sample lock. Ui fills in what the project says.
    struct Pick {
        int lane = 0, step = -1;
        int own = 0;          // the sample it has, in range; -1: a step with no lock of its own, it plays the lane's
        int laneSample = 0;   // the sample the lane plays, in range
        int place = 0;        // where the step is, across patterns, lanes and steps: one number for the locked step the folder knob has left
    };

    // What a turn of the sample knob comes to.
    struct Turn {
        enum Kind : uint8_t { None, Put, Say } kind = None;
        int sample = -1;            // Put: the sample to pick (-1: a step goes back to the lane's)
        const char* msg = nullptr;  // Say: what to say (valid until the next call)
    };

    SampleBrowser(const SampleLib& lib, Clock& clock, SamplePreview& preview) : lib_(lib), clock_(clock), preview_(preview) { for (int16_t& s : catLast_) s = -1; }

    // ---- where the knob is
    int folder(const Pick& p) const {   // the folder the knob is in
        if (p.step < 0) return laneFolder_[p.lane] ? laneFolder_[p.lane] : lib_.items[p.own].cat;
        if (p.own >= 0 && stepMoved_ != p.place) return lib_.items[p.own].cat;
        return stepFolder_[p.lane] ? stepFolder_[p.lane] : lib_.items[p.laneSample].cat;
    }
    bool moved(const Pick& p) const {   // the folder knob has left the sample's folder: nothing is picked there yet
        return p.own >= 0 && lib_.items[p.own].cat != folder(p);
    }
    int shown(const Pick& p) const {    // what the sample knob takes next if it has nothing to step from
        const int own = p.own;
        if (own >= 0 && !moved(p)) return own;
        const int cat = folder(p);
        int s = catLast_[cat] >= 0 && catLast_[cat] < lib_.count && lib_.items[catLast_[cat]].cat == cat ? catLast_[cat] : -1;   // where it was last, in this folder
        if (own < 0) {   // a step with no lock of its own starts near the lane's sample, and a lock of the very same sample would change nothing
            const int ls = p.laneSample;
            if (s < 0 && lib_.items[ls].cat == cat) s = ls;
            if (s == ls) {
                const int after = lib_.catNext(ls, 1), before = lib_.catNext(ls, -1);
                s = after >= 0 ? after : before >= 0 ? before : ls;
            }
        }
        return s >= 0 ? s : lib_.catFirst(cat);
    }

    // ---- the knobs
    // The sample knob. What the screen shows is picked: after the folder knob has moved the first detent, either way, takes the sample on show; then
    // each detent moves one sample, inside the folder. Until then the lane plays what it played.
    Turn turn(const Pick& p, int dir) {
        Turn t;
        if (!lib_.count) return t;
        const int now = p.own;
        if (now < 0 && dir < 0) return t;                                  // LANE is the step knob's left stop
        if (now < 0 || moved(p)) return put(shown(p));
        const int to = lib_.catNext(now, dir);
        if (to >= 0) return put(to);
        if (p.step >= 0 && dir < 0) return put(-1);                        // past the folder's first: the step goes back to the lane's sample
        msg_.clear();
        msg_.add(dir > 0 ? "LAST IN " : "FIRST IN ").add(lib_.cats[lib_.items[now].cat]).add(SB_DOT "SHIFT + TURN: ANOTHER FOLDER");
        t.kind = Turn::Say;
        t.msg = msg_.c_str();
        return t;
    }

    // The folder knob moves the knob's place only: nothing is picked, the lane and the step play on. The sample on show is heard when the knob
    // stops. Returns what to say, null: the knob is at the end of the folders, nothing changed.
    const char* folderTurn(const Pick& p, int dir) {
        if (!lib_.count) return nullptr;
        const int was = folder(p), cat = lib_.catStep(was, dir, false);
        if (cat == was) return nullptr;
        const int own = p.own;
        if (p.step < 0) laneFolder_[p.lane] = lib_.items[own].cat == cat ? 0 : (uint8_t)cat;
        else {
            stepFolder_[p.lane] = (uint8_t)cat;
            stepMoved_ = own >= 0 && lib_.items[own].cat != cat ? p.place : -1;
        }
        auditionWait_ = shown(p);
        auditionAt_ = clock_.nowMs() + kPreviewDelayMs;
        msg_.clear();
        const int n = lib_.catSize(cat);
        msg_.add(lib_.cats[cat]).add(SB_DOT).num(n).add(n == 1 ? " SAMPLE" SB_DOT : " SAMPLES" SB_DOT).add("LET GO OF SHIFT AND TURN TO PICK");
        return msg_.c_str();
    }

    // ---- what a pick leaves behind (Ui has put the sample on the lane or the step, and calls these)
    // A lane's own sample has been set (a knob, FILE, a preset): the folder knob is back in its folder, and the folder remembers it.
    void lanePicked(int lane, int sample) {
        laneFolder_[lane] = 0;
        remember(sample);
    }
    // A step's lock has been set to `sample`, or taken off (< 0). Returns what to say.
    const char* stepPicked(const Pick& p, int sample) {
        stepMoved_ = -1;
        if (sample >= 0) stepFolder_[p.lane] = lib_.items[sample].cat;
        return note(p, sample);
    }
    // What to say about a pick that has been made (the lane's or the step's).
    const char* note(const Pick& p, int sample) {
        msg_.clear();
        if (sample < 0) { msg_.add("STEP ").num(p.step + 1).add(" PLAYS THE LANE'S SAMPLE"); return msg_.c_str(); }
        const SampleItem& it = lib_.items[sample];
        remember(sample);
        msg_.add(lib_.cats[it.cat]).ch(' ').num(lib_.catPlace(sample) + 1).ch('/').num(lib_.catSize(it.cat)).add(SB_DOT).add(it.name);
        return msg_.c_str();
    }
    void remember(int sample) { if (sample >= 0 && sample < lib_.count) catLast_[lib_.items[sample].cat] = (int16_t)sample; }

    // The folder knob of a lane's own sample is put in folder `cat` (FILE's CATEGORY is the same memory); `own`: the lane's sample.
    void setLaneFolder(int lane, int cat, int own) { laneFolder_[lane] = lib_.items[own].cat == cat ? 0 : (uint8_t)cat; }
    void clearLaneFolder(int lane) { laneFolder_[lane] = 0; }   // an undone sample: back in its own folder
    void clearStepMoved() { stepMoved_ = -1; }
    void forget() {                  // a new project: every knob starts in the folder of its sample again
        memset(laneFolder_, 0, sizeof(laneFolder_));
        memset(stepFolder_, 0, sizeof(stepFolder_));
        stepMoved_ = -1;
    }

    // A sample knob's cell: the folder over the name, the place in the folder in the corner, and the bar and the panel's knob at that place. An
    // amber name is not picked yet.
    void cell(const Pick& p, Cell& c) const {
        c.label.clear();
        c.value.clear();
        if (!lib_.count) { c.label.add(p.step >= 0 ? "STEP SAMPLE" : "SAMPLE"); c.value.add(p.step >= 0 ? "LANE" : "?"); return; }
        const int cat = folder(p), s = shown(p);
        if (p.own < 0) {   // a step that plays the lane's sample: the knob's left stop, in this folder
            c.label.add("STEP SAMPLE");
            c.value.add("LANE");
            c.tag.add(lib_.cats[cat]);
            c.bar = 0.0f;
            return;
        }
        const int n = lib_.catSize(cat), at = lib_.catPlace(s);
        if (c.lock) c.label.add(lib_.cats[cat]).ch(' ').num(at + 1).ch('/').num(n);   // (the corner says LOCK)
        else {
            c.label.add(p.step >= 0 ? "STEP " : "").add(lib_.cats[cat]);
            c.tag.num(at + 1).ch('/').num(n);
        }
        c.value.add(lib_.items[s].name);
        c.pend = moved(p);
        if (p.step < 0) c.bar = n > 1 ? (float)at / (float)(n - 1) : 0.0f;
        else c.bar = (float)(at + 1) / (float)n;                          // (LANE is the place before the first)
    }

    // The bar a sample knob's cell carries, without building the whole cell (Ui::knobPlace, hit on every web knob-drag). Mirrors cell()'s bar. < 0: no samples.
    float bar(const Pick& p) const {
        if (!lib_.count) return -1.0f;
        if (p.own < 0) return 0.0f;   // a step that plays the lane's sample: the knob's left stop
        const int n = lib_.catSize(folder(p)), at = lib_.catPlace(shown(p));
        return p.step < 0 ? (n > 1 ? (float)at / (float)(n - 1) : 0.0f) : (float)(at + 1) / (float)n;   // (LANE is the place before the first)
    }

    // ---- the audition debounce. A knob on the samples: the first detent is heard at once, a fast turn only where it stops. Each audition can
    // read the card, and the main loop waits for that. Both return why the audition stayed silent, null: nothing to say.
    const char* auditionSoon(int sample) {
        const uint32_t now = clock_.nowMs();
        if (auditionWait_ < 0 && (int32_t)(now - auditionLast_) >= (int32_t)kPreviewDelayMs) return auditionGo(sample);
        auditionWait_ = sample;
        auditionAt_ = now + kPreviewDelayMs;
        return nullptr;
    }
    // From the main loop: a waiting audition whose time has come is heard.
    const char* pump(uint32_t now) {
        if (auditionWait_ >= 0 && (int32_t)(now - auditionAt_) >= 0) return auditionGo(auditionWait_);
        return nullptr;
    }
    int auditionWaiting() const { return auditionWait_; }   // the sample waiting to be heard, -1: none

private:
    Turn put(int sample) {
        Turn t;
        t.kind = Turn::Put;
        t.sample = sample;
        return t;
    }
    const char* auditionGo(int sample) {
        auditionWait_ = -1;
        auditionLast_ = clock_.nowMs();
        preview_.auditionSample(sample);
        return preview_.auditionProblem();
    }

    const SampleLib& lib_;
    Clock& clock_;
    SamplePreview& preview_;
    int auditionWait_ = -1;                    // the sample to audition when the knob has stopped (each audition reads the card: tens of ms)
    uint32_t auditionAt_ = 0, auditionLast_ = 0;
    uint8_t laneFolder_[kLanes] = {};          // where the folder knob of a lane's own sample has gone, 0: the sample's own folder
    uint8_t stepFolder_[kLanes] = {};          // the folder the lane's steps were last picked in, 0: none yet, they start in the lane's
    int stepMoved_ = -1;                       // the locked step the folder knob has taken out of its lock's folder (Pick::place), -1: none
    int16_t catLast_[kMaxSampleCats];          // the sample last picked in each folder, -1: none yet
    Text msg_;
};

#undef SB_DOT

}  // namespace app

#endif
