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

// The panel's undo (UNDO, or SHIFT + CLEAR), split out of Ui: what the actions that throw work away took with them, and the way back, eight
// deep (design L20, cap::kUndoLevels). Each action records through the typed calls below (a snapshot of just what it is about to change, plus
// the label undo reports) onto the top of the stack, and `undo` takes the top one off and puts it back into the Project; a ninth record lets
// the oldest go. A run of edits on one thing is one record: the run queries look at the top only. What the panel itself has to put straight after an undo (the BROWSE tags, the folder knobs, the slot that is
// loaded, the pages on show) stays with Ui, which reads it from the Result. Header only: it needs Model.cpp (the lock pool, sliceMapFor) and
// FxParams.cpp (fxValues), and the EngineControl (the audio hold) and the CardStore (the card) roles only. Main loop only.
// Memory: the levels are part of the object (~13 KB each: the Ui lives in SDRAM); a whole project (~141 KB) is allocated for a level the
// first time that level holds one, and kept, so the most it ever takes is kUndoLevels projects.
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
    enum class Kind : uint8_t { None, LaneClear, LaneSnap, GroundSnap, SoundPages, LaneSample, StepSample, SoundEngine, ProjectSnap, SlotDelete, CardSave, FxSnap, Slices, StepSnap, KitSnap };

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
        uint32_t mark = 0, saved = 0;   // projectMark: the project as the action left it (note), and as last saved before it (ProjectSnap, CardSave)
        bool marked = false;
        int8_t starter = 0;             // ProjectSnap: the Starter on NEW's row
    };

    // What an undo did, for the panel to put its own state straight.
    struct Result {
        Entry entry;                          // what was undone (kind None: there was nothing to undo)
        bool done = false;                    // false: the card refused (CardSave, SlotDelete); the slot delete stays to be tried again
        const SliceMap* sliced = nullptr;     // Slices: the map that was put back
        int lostLocks = 0;                    // LaneSnap, StepSnap: locks that no longer fit the Ground's pool (other lanes took the room since)
    };

    ~UndoStack() {
        for (Level& l : levels_) delete l.project;
    }
    UndoStack() {
        for (int i = 0; i < cap::kUndoLevels; ++i) order_[i] = (uint8_t)i;
        for (Level& l : levels_) l.project = new Project;   // now, not at the first load: the board's heap is sealed after start-up
    }
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;

    // ---- ask
    // (`entry`, `kind` and the run queries are about the top record: what the next undo takes back)
    bool armed() const { return n_ > 0; }
    int depth() const { return n_; }   // records waiting
    Kind kind() const { return entry().kind; }
    const Entry& entry() const {
        static const Entry none;
        return n_ ? cur().e : none;
    }
    // An undo that puts back more than one small thing takes everything done to it since along. `needsMark`: the top record is one of those and
    // has not seen how its action left the project (`note` tells it); `changedSince`: the project is no longer as that action left it.
    bool needsMark() const { return n_ && !entry().marked && takesMore(kind()); }
    void note(uint32_t mark) {
        cur().e.mark = mark;
        cur().e.marked = true;
    }
    bool changedSince(uint32_t mark) const { return n_ && entry().marked && entry().mark != mark; }
    void clear() { if (n_) --n_; }   // drops the top record (a save whose file has gone)
    // A run of edits on one thing is one undo: is the top record the run for this?
    bool laneClearOf(int ground, int lane) const { const Entry& e = entry(); return e.kind == Kind::LaneClear && e.ground == ground && e.lane == lane; }
    bool laneSampleRun(int lane) const { const Entry& e = entry(); return e.kind == Kind::LaneSample && e.lane == lane; }   // (a sound is the project's, not a Ground's)
    bool stepSnapRun(int ground, int lane, int step) const { return kind() == Kind::StepSnap && onStep(ground, lane, step); }
    bool stepRun(int ground, int lane, int step) const { return (kind() == Kind::StepSample || kind() == Kind::StepSnap) && onStep(ground, lane, step); }
    bool cardSaveOf(int slot) const { return kind() == Kind::CardSave && entry().idx == slot; }
    // The lane's locks the top laneSnap took, sorted (PRINT copies a printed step's locks from its source step as it was).
    const v10::StepLock* laneSnapLocks(int* n) const {
        if (kind() != Kind::LaneSnap) { *n = 0; return nullptr; }
        *n = cur().nLocks;
        return cur().locks;
    }

    // ---- record: each goes on top (a ninth lets the oldest go)
    // CLEAR on a lane (its rhythm and its steps' on flags only): `g` is the Ground as it was. (A second press on the same lane keeps the first's
    // snapshot, so the panel asks laneClearOf and does not call this again: one undo goes back to before the first press.)
    void laneClear(int ground, int lane, const Ground& g) {
        Entry& e = push().e;
        e.kind = Kind::LaneClear;
        e.ground = (uint8_t)ground;
        e.lane = (uint8_t)lane;
        takeRhythm(e, g, lane);
    }
    void relabel(const char* label) {   // the label of the top record, as the next press words it
        if (!n_) return;
        cur().e.label.clear();
        cur().e.label.add(label);
        cur().e.marked = false;   // (the press changed the project again)
    }
    // A lane replaced (a paste): its sound, and in Ground `ground` its head, its steps and its locks.
    void laneSnap(const char* label, int ground, int lane, const Sound& sound, const Ground& g) {
        Level& l = remember(Kind::LaneSnap, label);
        l.e.ground = (uint8_t)ground;
        l.e.lane = (uint8_t)lane;
        l.sound = sound;
        l.head = g.lanes[lane];
        memcpy(l.steps, &g.steps[v10::stepPos(lane, 0)], sizeof(l.steps));
        l.nLocks = takeLocks(g, v10::stepPos(lane, 0), v10::stepPos(lane + 1, 0), l.locks, cap::kGroundLocks);
    }
    // `pressed`: the press that began a hold took this lane's rhythm and steps already: the snapshot has them as they were before that press,
    // and takes that press's record's place if it is still on top (one gesture, one undo).
    void groundSnap(const char* label, int ground, const Ground& before, const Entry* pressed = nullptr) {
        const bool clearing = pressed && pressed->kind == Kind::LaneClear;
        if (clearing && laneClearOf(pressed->ground, pressed->lane)) --n_;
        Level& l = remember(Kind::GroundSnap, label);
        l.e.ground = (uint8_t)ground;
        l.ground = before;
        if (clearing) putRhythm(l.ground, *pressed);
    }
    // A preset loaded on lane `lane`'s sound: the sound and the BROWSE tag as they were, and the effects before and after the load.
    void soundPages(const char* label, int lane, const Sound& before, int loaded, const FxSettings& fxBefore, const FxSettings& fxAfter) {
        Level& l = remember(Kind::SoundPages, label);
        l.e.lane = (uint8_t)lane;
        l.sound = before;
        l.e.i16b = (int16_t)loaded;
        l.fxAll = fxBefore;
        l.postFx = fxAfter;
    }
    // A sound parameter turned in a run (the sampler's sample): parameter `param` of lane `lane`'s sound was `was`.
    void laneSample(const char* label, int lane, int param, int16_t was) {
        Entry& e = remember(Kind::LaneSample, label).e;
        e.lane = (uint8_t)lane;
        e.key = (uint8_t)param;
        e.i16a = was;
    }
    // A lock turned in a run (the sample a step plays): lock `key` on the step. `was` < 0: the step had no such lock
    void stepSample(const char* label, int ground, int lane, int step, uint8_t key, int was) {
        Entry& e = remember(Kind::StepSample, label).e;
        e.ground = (uint8_t)ground;
        e.lane = (uint8_t)lane;
        e.idx = (uint8_t)step;
        e.key = key;
        e.i16a = (int16_t)was;
    }
    // A sound given another engine: the sound as it was and its BROWSE tag. (The engine-range locks setEngine cleared stay cleared: an
    // action that must bring those back snapshots the project.)
    void soundEngine(const char* label, int lane, const Sound& before, int loaded) {
        Level& l = remember(Kind::SoundEngine, label);
        l.e.lane = (uint8_t)lane;
        l.sound = before;
        l.e.i16b = (int16_t)loaded;
    }
    // The whole project: `projectBuffer()` is where the project as it was goes (before the action that replaces it; nullptr: no memory for it),
    // and `projectSnap`, called next, says it is there. `loadedSlot`: the slot the project had come from. (The buffer is the next level's: with
    // eight waiting, asking for it lets the oldest go, as the record would.)
    Project* projectBuffer() {
        if (n_ == cap::kUndoLevels) dropAt(0);
        return levels_[order_[n_]].project;
    }
    // A kit swap (app/KitSwap.h): every sound, the effects and the kit id as they were, in the level's project buffer (only those are copied). Undo puts
    // them back at once, as a kit (lanes keep their MIDI and mute; a lane whose engine comes back loses the swapped engine's locks). False:
    // no memory for it (nothing is recorded). The caller refuses the undo while the swap has not landed (Ui::undo).
    bool kitSnap(const char* label, const Project& pj) {
        Project* keep = projectBuffer();
        if (!keep) return false;
        memcpy(keep->sounds, pj.sounds, sizeof(pj.sounds));
        keep->fx = pj.fx;
        keep->kit = pj.kit;
        remember(Kind::KitSnap, label);
        return true;
    }
    void projectSnap(const char* label, int loadedSlot, int starter = 0, uint32_t saved = 0) {
        Entry& e = remember(Kind::ProjectSnap, label).e;
        e.i8a = (int8_t)loadedSlot;
        e.starter = (int8_t)starter;
        e.saved = saved;
    }
    // The undo of a ProjectSnap when the song it leaves has been worked on: the two change places, so the next undo comes back to it (nothing
    // else holds that song). `label`, `loadedSlot`, `starter`, `saved`: the song being left's, as projectSnap has them.
    Result swapProject(Project& pj, EngineControl& engine, const char* label, int loadedSlot, int starter, uint32_t saved) {
        Result r;
        r.entry = entry();
        r.done = true;
        Level& l = cur();
        {
            const AudioHold hold(engine);
            uint8_t *a = (uint8_t*)&pj, *b = (uint8_t*)l.project, t[256];   // count-ok: a stack chunk
            for (size_t at = 0; at < sizeof(Project); at += sizeof(t)) {
                const size_t n = sizeof(Project) - at < sizeof(t) ? sizeof(Project) - at : sizeof(t);
                memcpy(t, a + at, n);
                memcpy(a + at, b + at, n);
                memcpy(b + at, t, n);
            }
        }
        --n_;
        projectSnap(label, loadedSlot, starter, saved);   // (the same level: it is the first free one)
        return r;
    }
    // A slot deleted: its project, kept for the undo, and the slot loaded at the time. A save to that slot waiting below can no longer be
    // taken back (the file before it went with the delete): it goes.
    void slotDelete(const char* label, int slot, const Project& copy, int wasLoaded) {
        dropSaves(slot);
        *projectBuffer() = copy;
        Entry& e = remember(Kind::SlotDelete, label).e;
        e.idx = (uint8_t)slot;
        e.i8a = (int8_t)wasLoaded;
    }
    // A save to a slot. An older save to it waiting below goes: the card keeps one file before the newest, so only the last save can be taken back.
    void cardSave(const char* label, int slot, uint32_t saved = 0) {   // `saved`: as last saved before this
        dropSaves(slot);
        Entry& e = remember(Kind::CardSave, label).e;
        e.idx = (uint8_t)slot;
        e.saved = saved;
    }
    // The values of the effects view `view` (of row `part`: AMP and SENDS) a reset replaced: `n` of them.
    void fxSnap(const char* label, int view, int part, const int16_t* values, int n) {
        Level& l = remember(Kind::FxSnap, label);
        l.e.idx = (uint8_t)view;
        l.e.part = (uint8_t)part;
        for (int i = 0; i < n; ++i) l.fxVals[i] = values[i];
    }
    // Slices edited: one undo for a run of edits on a sample, unless `fresh`.
    void slices(const SliceMap& before, bool fresh) {
        if (!fresh && kind() == Kind::Slices && cur().slices.sample == before.sample) return;
        remember(Kind::Slices, "SLICES").slices = before;
    }
    // A step edited in the tracker: its core and its locks, one undo for a run of edits on a step, unless `fresh`.
    void stepSnap(const char* label, int ground, int lane, int step, const Ground& g, bool fresh) {
        if (!fresh && stepSnapRun(ground, lane, step)) return;
        Level& l = remember(Kind::StepSnap, label);
        l.e.ground = (uint8_t)ground;
        l.e.lane = (uint8_t)lane;
        l.e.idx = (uint8_t)step;
        const int pos = v10::stepPos(lane, step);
        l.step = g.steps[pos];
        l.nStepLocks = takeLocks(g, pos, pos + 1, l.stepLocks, cap::kLocksPerStep);
    }

    // ---- undo
    // Takes the top record off and puts back what it took (nothing waiting: Result.entry.kind None). A card that refuses leaves a slot delete
    // on top, to be tried again.
    Result undo(Project& pj, EngineControl& engine, CardStore& card) {
        Result r;
        if (!n_) return r;
        const Level& l = cur();   // (its level is not written again until the next record)
        const Entry u = l.e;
        --n_;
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
                pj.sounds[u.lane] = l.sound;
                g.lanes[u.lane] = l.head;
                memcpy(&g.steps[v10::stepPos(u.lane, 0)], l.steps, sizeof(l.steps));
                v10::clearLaneLocks(g, u.lane);
                r.lostLocks = putLocks(g, l.locks, l.nLocks);
                break;
            }
            case Kind::GroundSnap: {
                const AudioHold hold(engine);
                pj.grounds[u.ground] = l.ground;
                break;
            }
            case Kind::Slices: {
                SliceMap* to = sliceMapFor(pj, l.slices.sample);
                if (!to) break;
                {
                    const AudioHold hold(engine);
                    *to = l.slices;
                }
                r.sliced = to;
                break;
            }
            case Kind::FxSnap: {
                {
                    const AudioHold hold(engine);
                    if (u.idx == FX_SENDS) for (int i = 0; i < kSendsUsed; ++i) setSend(pj, u.part, i, l.fxVals[i]);   // (DELAY and REVERB: the sound's COLOUR)
                    else for (int i = 0, n = fxCount(u.idx); i < n; ++i) fxValues(pj.fx, u.idx, u.part)[i] = l.fxVals[i];   // (PUNCH: three)
                }
                break;
            }
            case Kind::SoundPages: {
                // the sound goes back (what the panel set since that is not the preset's, mute and MIDI, stays); the lane's sends and amp go back;
                // a shared effect goes back only if it is still as the load left it (an edit made since stays); the compressor and the other
                // lanes' sends were not touched by the load and are not touched now
                FxSettings nf = pj.fx;
                if (u.lane < kFxParts) {   // (DELAY and REVERB come back with the sound's COLOUR; the chorus is its own column)
                    for (int k = 0; k < kSends; ++k) nf.send[u.lane][k] = l.fxAll.send[u.lane][k];
                    for (int k = 0; k < kFxParams; ++k) nf.amp[u.lane][k] = l.fxAll.amp[u.lane][k];
                }
                if (memcmp(pj.fx.delay, l.postFx.delay, sizeof(nf.delay)) == 0) memcpy(nf.delay, l.fxAll.delay, sizeof(nf.delay));
                if (memcmp(pj.fx.reverb, l.postFx.reverb, sizeof(nf.reverb)) == 0) memcpy(nf.reverb, l.fxAll.reverb, sizeof(nf.reverb));
                if (memcmp(pj.fx.chorus, l.postFx.chorus, sizeof(nf.chorus)) == 0) memcpy(nf.chorus, l.fxAll.chorus, sizeof(nf.chorus));
                {
                    const AudioHold hold(engine);
                    putSound(pj.sounds[u.lane], l.sound);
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
                g.steps[pos] = l.step;
                v10::clearLocks(g, pos);
                r.lostLocks = putLocks(g, l.stepLocks, l.nStepLocks);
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
                putSound(pj.sounds[u.lane], l.sound);
                break;
            }
            case Kind::ProjectSnap:
                if (l.project) {
                    const AudioHold hold(engine);
                    pj = *l.project;
                }
                break;
            case Kind::KitSnap:
                if (l.project) {
                    const AudioHold hold(engine);
                    for (int i = 0; i < cap::kLanes; ++i) applyKitSound(pj, i, l.project->sounds[i]);
                    pj.fx = l.project->fx;
                    pj.kit = l.project->kit;
                }
                engine.wavesChanged();
                break;
            case Kind::CardSave: r.done = card.undoSave(u.idx); break;
            case Kind::SlotDelete:
                r.done = card.saveSlot(u.idx, *l.project);
                if (!r.done) ++n_;   // the only copy there is: it can be tried again
                break;
            case Kind::None: break;
        }
        return r;
    }

private:
    static constexpr bool takesMore(Kind k) {
        return k == Kind::LaneClear || k == Kind::LaneSnap || k == Kind::GroundSnap || k == Kind::SoundPages || k == Kind::SoundEngine ||
               k == Kind::ProjectSnap || k == Kind::CardSave || k == Kind::KitSnap;
    }
    // One record: its entry and the snapshot its kind keeps (each kind writes only its own fields).
    struct Level {
        Entry e;
        Sound sound = {};                        // LaneSnap, SoundPages, SoundEngine
        LaneHead head = {};                      // LaneSnap
        v10::StepCore steps[cap::kMaxSteps] = {};
        v10::StepLock locks[cap::kGroundLocks] = {};
        int nLocks = 0;
        Ground ground = {};                      // GroundSnap
        FxSettings fxAll = {};                   // SoundPages: the effects as they were before a preset was loaded
        FxSettings postFx = {};                  // ... and as the load left them (undo gives back only what has not been edited since)
        SliceMap slices = {};
        v10::StepCore step = {};                 // StepSnap: the step's core and its locks
        v10::StepLock stepLocks[cap::kLocksPerStep] = {};
        int nStepLocks = 0;
        int16_t fxVals[kFxParams] = {};          // FxSnap: the values a reset replaced (e.idx: the view, e.part: the row)
        Project* project = nullptr;              // ProjectSnap, SlotDelete: allocated the first time this level holds one, then kept
    };

    Level& cur() { return levels_[order_[n_ - 1]]; }
    const Level& cur() const { return levels_[order_[n_ - 1]]; }
    // A new top level (with eight waiting, the oldest's level is reused).
    Level& push() {
        if (n_ == cap::kUndoLevels) dropAt(0);
        ++n_;
        cur().e = Entry();
        return cur();
    }
    // The record at stack position i (0: the oldest) goes; its level moves to the free end.
    void dropAt(int i) {
        const uint8_t freed = order_[i];
        for (int k = i; k + 1 < cap::kUndoLevels; ++k) order_[k] = order_[k + 1];
        order_[cap::kUndoLevels - 1] = freed;
        --n_;
    }
    void dropSaves(int slot) {
        for (int i = n_ - 1; i >= 0; --i) {
            const Entry& e = levels_[order_[i]].e;
            if (e.kind == Kind::CardSave && e.idx == slot) dropAt(i);
        }
    }
    Level& remember(Kind kind, const char* label) {
        Level& l = push();
        l.e.kind = kind;
        l.e.label.clear();
        l.e.label.add(label);
        return l;
    }
    bool onStep(int ground, int lane, int step) const { const Entry& e = entry(); return e.ground == ground && e.lane == lane && e.idx == step; }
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

    Level levels_[cap::kUndoLevels];
    uint8_t order_[cap::kUndoLevels];        // stack position -> level: [0, n_) are the records, oldest first; the rest are free
    int n_ = 0;
};

}  // namespace app

#endif
