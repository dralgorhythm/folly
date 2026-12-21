#ifndef __APP_UNDOSTACK_H
#define __APP_UNDOSTACK_H

#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/roles/CardStore.h"
#include "app/roles/EngineControl.h"

// The panel's one level of undo (SHIFT + CLEAR), split out of Ui: what the actions that throw work away took with them, and the way back.
// Each action records through the typed calls below (a snapshot of just what it is about to change, plus the label undo reports) and `undo`
// puts it back into the Project. What the panel itself has to put straight after an undo (the BROWSE tags, the folder knobs, the slot that is
// loaded, the pages on show) stays with Ui, which reads it from the Result. Header only: it needs Model.cpp (the lock pool, sliceMapFor) and
// FxParams.cpp (fxValues), and the EngineControl (the audio hold) and the CardStore (the card) roles only. Main loop only.
//
// On the v10 model (X03, for X04's type flip): a lane is its Sound (per project) plus, in each Ground, its LaneHead, its StepCore slice and its
// locks in the Ground's pool. Snapshots follow that split. Songs are gone from the model (design L11: the ROW face of DECK later), and with them
// the song kinds; the project clock left with the GLOBAL page.
namespace app {

class UndoStack {
    // (The flip: these four lines go once the v10 types take the app names.)
    using Project = v10::Project;
    using Ground = v10::Ground;
    using Sound = v10::Sound;
    using LaneHead = v10::LaneHead;

public:
    enum class Kind : uint8_t { None, LaneClear, LaneSnap, GroundSnap, SoundPages, LaneSample, StepSample, SoundEngine, ProjectSnap, SlotDelete, CardSave, FxSnap, Slices, StepSnap };

    // What is waiting: the kind, the label, and the few numbers each kind keeps beside its snapshot.
    struct Entry {
        Kind kind = Kind::None;
        Str<40> label;
        uint8_t ground = 0, lane = 0, part = 0, idx = 0;   // part: FxSnap's AMP and SENDS row (the effects keep per-part rows until X04 re-keys them)
        uint8_t key = 0;                                   // StepSample: the lock's key; LaneSample: the sound's parameter index
        uint8_t source = 0, euK = 0, flags[cap::kMaxSteps] = {};   // LaneClear: the lane's rhythm and its steps' on flags
        int16_t i16a = 0;
        int8_t i8a = 0;
        int16_t i16b = 0;
    };

    // What an undo did, for the panel to put its own state straight.
    struct Result {
        Entry entry;                          // what was undone (kind None: there was nothing to undo)
        bool done = false;                    // false: the card refused (CardSave, SlotDelete); the slot delete stays to be tried again
        const SliceMap* sliced = nullptr;     // Slices: the map that was put back
        int lostLocks = 0;                    // LaneSnap, StepSnap: locks that no longer fit the Ground's pool (other lanes took the room since)
    };

    ~UndoStack() { delete project_; }
    UndoStack() = default;
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;

    // ---- ask
    bool armed() const { return e_.kind != Kind::None; }
    Kind kind() const { return e_.kind; }
    const Entry& entry() const { return e_; }
    void clear() { e_.kind = Kind::None; }
    // A run of edits on one thing is one undo: is what waits the run for this?
    bool laneClearOf(int ground, int lane) const { return e_.kind == Kind::LaneClear && e_.ground == ground && e_.lane == lane; }
    bool laneSampleRun(int lane) const { return e_.kind == Kind::LaneSample && e_.lane == lane; }   // (a sound is the project's, not a Ground's)
    bool stepSnapRun(int ground, int lane, int step) const { return e_.kind == Kind::StepSnap && onStep(ground, lane, step); }
    bool stepRun(int ground, int lane, int step) const { return (e_.kind == Kind::StepSample || e_.kind == Kind::StepSnap) && onStep(ground, lane, step); }
    bool cardSaveOf(int slot) const { return e_.kind == Kind::CardSave && e_.idx == slot; }
    // The lane's locks a laneSnap took, sorted (PRINT copies a printed step's locks from its source step as it was).
    const v10::StepLock* laneSnapLocks(int* n) const {
        *n = e_.kind == Kind::LaneSnap ? nLocks_ : 0;
        return locks_;
    }

    // ---- record: each replaces whatever was waiting
    // CLEAR on a lane (its rhythm and its steps' on flags only): `g` is the Ground as it was. (A second press on the same lane keeps the first's
    // snapshot, so the panel asks laneClearOf and does not call this again: one undo goes back to before the first press.)
    void laneClear(int ground, int lane, const Ground& g) {
        e_.kind = Kind::LaneClear;
        e_.ground = (uint8_t)ground;
        e_.lane = (uint8_t)lane;
        takeRhythm(e_, g, lane);
    }
    void relabel(const char* label) {   // the label of what waits, as the next press words it
        e_.label.clear();
        e_.label.add(label);
    }
    // A lane replaced (a paste): its sound, and in Ground `ground` its head, its steps and its locks.
    void laneSnap(const char* label, int ground, int lane, const Sound& sound, const Ground& g) {
        remember(Kind::LaneSnap, label);
        e_.ground = (uint8_t)ground;
        e_.lane = (uint8_t)lane;
        sound_ = sound;
        head_ = g.lanes[lane];
        memcpy(steps_, &g.steps[v10::stepPos(lane, 0)], sizeof(steps_));
        nLocks_ = takeLocks(g, v10::stepPos(lane, 0), v10::stepPos(lane + 1, 0), locks_, cap::kGroundLocks);
    }
    // `pressed`: the press that began a hold took this lane's rhythm and steps already: the snapshot has them as they were before that press.
    void groundSnap(const char* label, int ground, const Ground& before, const Entry* pressed = nullptr) {
        remember(Kind::GroundSnap, label);
        e_.ground = (uint8_t)ground;
        ground_ = before;
        if (pressed && pressed->kind == Kind::LaneClear) putRhythm(ground_, *pressed);
    }
    // A preset loaded on lane `lane`'s sound: the sound and the BROWSE tag as they were, and the effects before and after the load.
    void soundPages(const char* label, int lane, const Sound& before, int loaded, const FxSettings& fxBefore, const FxSettings& fxAfter) {
        remember(Kind::SoundPages, label);
        e_.lane = (uint8_t)lane;
        sound_ = before;
        e_.i16b = (int16_t)loaded;
        fxAll_ = fxBefore;
        postFx_ = fxAfter;
    }
    // A sound parameter turned in a run (the sampler's sample): parameter `param` of lane `lane`'s sound was `was`.
    void laneSample(const char* label, int lane, int param, int16_t was) {
        remember(Kind::LaneSample, label);
        e_.lane = (uint8_t)lane;
        e_.key = (uint8_t)param;
        e_.i16a = was;
    }
    // A lock turned in a run (the sample a step plays): lock `key` on the step. `was` < 0: the step had no such lock
    void stepSample(const char* label, int ground, int lane, int step, uint8_t key, int was) {
        remember(Kind::StepSample, label);
        e_.ground = (uint8_t)ground;
        e_.lane = (uint8_t)lane;
        e_.idx = (uint8_t)step;
        e_.key = key;
        e_.i16a = (int16_t)was;
    }
    // A sound given another engine: the sound as it was and its BROWSE tag. (The engine-range locks setEngine cleared stay cleared: an
    // action that must bring those back snapshots the project.)
    void soundEngine(const char* label, int lane, const Sound& before, int loaded) {
        remember(Kind::SoundEngine, label);
        e_.lane = (uint8_t)lane;
        sound_ = before;
        e_.i16b = (int16_t)loaded;
    }
    // The whole project: `projectBuffer()` is where the project as it was goes (before the action that replaces it; nullptr: no memory for it),
    // and `projectSnap` says it is there. `loadedSlot`: the slot the project had come from.
    Project* projectBuffer() {
        if (!project_) project_ = new Project;
        return project_;
    }
    void projectSnap(const char* label, int loadedSlot) {
        remember(Kind::ProjectSnap, label);
        e_.i8a = (int8_t)loadedSlot;
    }
    // A slot deleted: its project, kept for the undo, and the slot loaded at the time.
    void slotDelete(const char* label, int slot, const Project& copy, int wasLoaded) {
        *projectBuffer() = copy;
        remember(Kind::SlotDelete, label);
        e_.idx = (uint8_t)slot;
        e_.i8a = (int8_t)wasLoaded;
    }
    void cardSave(const char* label, int slot) {
        remember(Kind::CardSave, label);
        e_.idx = (uint8_t)slot;
    }
    // The values of the effects view `view` (of row `part`: AMP and SENDS) a reset replaced: `n` of them.
    void fxSnap(const char* label, int view, int part, const int16_t* values, int n) {
        remember(Kind::FxSnap, label);
        e_.idx = (uint8_t)view;
        e_.part = (uint8_t)part;
        for (int i = 0; i < n; ++i) fxVals_[i] = values[i];
    }
    // Slices edited: one undo for a run of edits on a sample, unless `fresh`.
    void slices(const SliceMap& before, bool fresh) {
        if (!fresh && e_.kind == Kind::Slices && slices_.sample == before.sample) return;
        remember(Kind::Slices, "SLICES");
        slices_ = before;
    }
    // A step edited in the tracker: its core and its locks, one undo for a run of edits on a step, unless `fresh`.
    void stepSnap(const char* label, int ground, int lane, int step, const Ground& g, bool fresh) {
        if (!fresh && stepSnapRun(ground, lane, step)) return;
        remember(Kind::StepSnap, label);
        e_.ground = (uint8_t)ground;
        e_.lane = (uint8_t)lane;
        e_.idx = (uint8_t)step;
        const int pos = v10::stepPos(lane, step);
        step_ = g.steps[pos];
        nStepLocks_ = takeLocks(g, pos, pos + 1, stepLocks_, cap::kLocksPerStep);
    }

    // ---- undo
    // Puts back what waits (nothing: Result.entry.kind None) and empties the stack. A card that refuses leaves a slot delete waiting.
    Result undo(Project& pj, EngineControl& engine, CardStore& card) {
        Result r;
        if (e_.kind == Kind::None) return r;
        const Entry u = e_;
        e_.kind = Kind::None;
        r.entry = u;
        r.done = true;
        switch (u.kind) {
            case Kind::LaneClear: {   // (flags and the lane head are single bytes: the sequencer sees each as it was or as it is)
                putRhythm(pj.grounds[u.ground], u);
                break;
            }
            case Kind::LaneSnap: {   // (the sequencer reads the lane's steps and locks: it sees all of it, or none)
                const AudioHold hold(engine);
                Ground& g = pj.grounds[u.ground];
                pj.sounds[u.lane] = sound_;
                g.lanes[u.lane] = head_;
                memcpy(&g.steps[v10::stepPos(u.lane, 0)], steps_, sizeof(steps_));
                v10::clearLaneLocks(g, u.lane);
                r.lostLocks = putLocks(g, locks_, nLocks_);
                break;
            }
            case Kind::GroundSnap: {
                const AudioHold hold(engine);
                pj.grounds[u.ground] = ground_;
                break;
            }
            case Kind::Slices: {
                SliceMap* to = sliceMapFor(pj, slices_.sample);
                if (!to) break;
                {
                    const AudioHold hold(engine);
                    *to = slices_;
                }
                r.sliced = to;
                break;
            }
            case Kind::FxSnap: {
                {
                    const AudioHold hold(engine);
                    if (u.idx == FX_SENDS) for (int i = 0; i < kSendsUsed; ++i) setSend(pj, u.part, i, fxVals_[i]);   // (DELAY and REVERB: the sound's COLOUR)
                    else for (int i = 0, n = fxCount(u.idx); i < n; ++i) fxValues(pj.fx, u.idx, u.part)[i] = fxVals_[i];   // (PUNCH: three)
                }
                break;
            }
            case Kind::SoundPages: {
                // the sound goes back (what the panel set since that is not the preset's, mute and MIDI, stays); the lane's sends and amp go back;
                // a shared effect goes back only if it is still as the load left it (an edit made since stays); the compressor and the other
                // lanes' sends were not touched by the load and are not touched now
                FxSettings nf = pj.fx;
                if (u.lane < kFxParts) {   // (DELAY and REVERB come back with the sound's COLOUR; the chorus is its own column)
                    for (int k = 0; k < kSends; ++k) nf.send[u.lane][k] = fxAll_.send[u.lane][k];
                    for (int k = 0; k < kFxParams; ++k) nf.amp[u.lane][k] = fxAll_.amp[u.lane][k];
                }
                if (memcmp(pj.fx.delay, postFx_.delay, sizeof(nf.delay)) == 0) memcpy(nf.delay, fxAll_.delay, sizeof(nf.delay));
                if (memcmp(pj.fx.reverb, postFx_.reverb, sizeof(nf.reverb)) == 0) memcpy(nf.reverb, fxAll_.reverb, sizeof(nf.reverb));
                if (memcmp(pj.fx.chorus, postFx_.chorus, sizeof(nf.chorus)) == 0) memcpy(nf.chorus, fxAll_.chorus, sizeof(nf.chorus));
                {
                    const AudioHold hold(engine);
                    putSound(pj.sounds[u.lane], sound_);
                    pj.fx = nf;
                }
                engine.wavesChanged();
                break;
            }
            case Kind::LaneSample: pj.sounds[u.lane].params[u.key] = u.i16a; break;
            case Kind::StepSnap: {   // (the sequencer reads a step's locks: it sees all of it, or none)
                const AudioHold hold(engine);
                Ground& g = pj.grounds[u.ground];
                const int pos = v10::stepPos(u.lane, u.idx);
                g.steps[pos] = step_;
                v10::clearLocks(g, pos);
                r.lostLocks = putLocks(g, stepLocks_, nStepLocks_);
                break;
            }
            case Kind::StepSample: {
                const AudioHold hold(engine);   // (an insert into the pool moves the locks after it)
                Ground& g = pj.grounds[u.ground];
                const int pos = v10::stepPos(u.lane, u.idx);
                if (u.i16a < 0) v10::removeLock(g, pos, u.key);
                else v10::setLock(g, pos, u.key, u.i16a);   // (it had this lock: the place is there)
                break;
            }
            case Kind::SoundEngine: {
                const AudioHold hold(engine);
                putSound(pj.sounds[u.lane], sound_);
                break;
            }
            case Kind::ProjectSnap:
                if (project_) pj = *project_;
                break;
            case Kind::CardSave: r.done = card.undoSave(u.idx); break;
            case Kind::SlotDelete:
                r.done = card.saveSlot(u.idx, *project_);
                if (!r.done) e_ = u;   // the only copy there is: it can be tried again
                break;
            case Kind::None: break;
        }
        return r;
    }

private:
    void remember(Kind kind, const char* label) {
        e_.kind = kind;
        e_.label.clear();
        e_.label.add(label);
    }
    bool onStep(int ground, int lane, int step) const { return e_.ground == ground && e_.lane == lane && e_.idx == step; }
    // A lane's rhythm, as CLEAR takes it: its source and Euclid hits, and every step's on flag.
    static void takeRhythm(Entry& e, const Ground& g, int lane) {
        e.source = g.lanes[lane].source;
        e.euK = g.lanes[lane].euK;
        for (int i = 0; i < cap::kMaxSteps; ++i) e.flags[i] = g.steps[v10::stepPos(lane, i)].flags;
    }
    static void putRhythm(Ground& g, const Entry& e) {
        g.lanes[e.lane].source = e.source;
        g.lanes[e.lane].euK = e.euK;
        for (int i = 0; i < cap::kMaxSteps; ++i) g.steps[v10::stepPos(e.lane, i)].flags = e.flags[i];
    }
    // The locks at pool positions [from, to): they are one run of the sorted pool.
    static int takeLocks(const Ground& g, int from, int to, v10::StepLock* out, int room) {
        int n = 0;
        for (int i = 0; i < g.nLocks && n < room; ++i)
            if (g.locks[i].pos >= from && g.locks[i].pos < to) out[n++] = g.locks[i];
        return n;
    }
    static int putLocks(Ground& g, const v10::StepLock* in, int n) {   // how many did not fit
        int lost = 0;
        for (int i = 0; i < n; ++i) lost += v10::setLock(g, in[i].pos, in[i].key, in[i].value) ? 0 : 1;
        return lost;
    }
    // A sound back from its snapshot, all but what the panel sets outside a preset (mute, MIDI channel and note).
    static void putSound(Sound& to, const Sound& from) {
        const uint8_t mute = to.mute, ch = to.midiCh, note = to.midiNote;
        to = from;
        to.mute = mute;
        to.midiCh = ch;
        to.midiNote = note;
    }

    Entry e_;
    Sound sound_ = {};                       // LaneSnap, SoundPages, SoundEngine
    LaneHead head_ = {};                     // LaneSnap
    v10::StepCore steps_[cap::kMaxSteps] = {};
    v10::StepLock locks_[cap::kGroundLocks] = {};
    int nLocks_ = 0;
    Ground ground_ = {};                     // GroundSnap
    FxSettings fxAll_ = {};                  // the effects as they were before a preset was loaded
    FxSettings postFx_ = {};                 // ... and as the load left them (undo gives back only what has not been edited since)
    SliceMap slices_ = {};
    v10::StepCore step_ = {};                // StepSnap: the step's core and its locks
    v10::StepLock stepLocks_[cap::kLocksPerStep] = {};
    int nStepLocks_ = 0;
    int16_t fxVals_[kFxParams] = {};         // the values a reset replaced (e_.idx: the view, e_.part: the row)
    Project* project_ = nullptr;             // a whole project (load, a deleted slot): allocated on first use
};

}  // namespace app

#endif
