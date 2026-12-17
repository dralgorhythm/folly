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
#include "app/Theory.h"

// The panel's one level of undo (SHIFT + CLEAR), split out of Ui: what the actions that throw work away took with them, and the way back.
// Each action records through the typed calls below (a snapshot of just what it is about to change, plus the label undo reports) and `undo`
// puts it back into the Project. What the panel itself has to put straight after an undo (the BROWSE tags, the folder knobs, the slot that is
// loaded, the pages on show) stays with Ui, which reads it from the Result. Header only: it needs Model.cpp (sliceMapFor) and FxParams.cpp
// (fxValues), and the EngineControl (the audio hold) and the CardStore (the card) roles only. Main loop only.
namespace app {

class UndoStack {
public:
    enum class Kind : uint8_t { None, LaneClear, LaneSnap, PatternSnap, SongSnap, SongRow, PartPages, LaneSample, StepSample, PartType, ProjectSnap, SlotDelete, CardSave, FxSnap, Slices, StepSnap };

    // What is waiting: the kind, the label, and the few numbers each kind keeps beside its snapshot.
    struct Entry {
        Kind kind = Kind::None;
        Str<40> label;
        uint8_t pat = 0, lane = 0, part = 0, idx = 0;
        uint8_t eu = 0, ov[kMaxSteps] = {};
        int16_t i16a = 0;
        int8_t i8a = 0, i8b = 0;
        int16_t i16b = 0;
        SongRow row = {};
    };

    // What an undo did, for the panel to put its own state straight.
    struct Result {
        Entry entry;                          // what was undone (kind None: there was nothing to undo)
        bool done = false;                    // false: the card refused (CardSave, SlotDelete); the slot delete stays to be tried again
        const SliceMap* sliced = nullptr;     // Slices: the map that was put back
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
    bool laneClearOf(int pat, int lane) const { return e_.kind == Kind::LaneClear && e_.pat == pat && e_.lane == lane; }
    bool laneSampleRun(int pat, int lane) const { return e_.kind == Kind::LaneSample && e_.pat == pat && e_.lane == lane; }
    bool stepSnapRun(int pat, int lane, int step) const { return e_.kind == Kind::StepSnap && onStep(pat, lane, step); }
    bool stepRun(int pat, int lane, int step) const { return (e_.kind == Kind::StepSample || e_.kind == Kind::StepSnap) && onStep(pat, lane, step); }
    bool cardSaveOf(int slot) const { return e_.kind == Kind::CardSave && e_.idx == slot; }

    // ---- record: each replaces whatever was waiting
    // CLEAR on a lane (the rhythm and the tapped steps only): `before` is the lane as it was. (A second press on the same lane keeps the first's
    // snapshot, so the panel asks laneClearOf and does not call this again: one undo goes back to before the first press.)
    void laneClear(int pat, int lane, const Lane& before) {
        e_.kind = Kind::LaneClear;
        e_.pat = (uint8_t)pat;
        e_.lane = (uint8_t)lane;
        e_.eu = before.eu;
        for (int i = 0; i < kMaxSteps; ++i) e_.ov[i] = before.st[i].ov;
    }
    void relabel(const char* label) {   // the label of what waits, as the next press words it
        e_.label.clear();
        e_.label.add(label);
    }
    void laneSnap(const char* label, int pat, int lane, const Lane& before) {
        remember(Kind::LaneSnap, label);
        e_.pat = (uint8_t)pat;
        e_.lane = (uint8_t)lane;
        lane_ = before;
    }
    // `pressed`: the press that began a hold took this lane's rhythm and steps already: the snapshot has them as they were before that press.
    void patternSnap(const char* label, int pat, const Pattern& before, const Entry* pressed = nullptr) {
        remember(Kind::PatternSnap, label);
        e_.pat = (uint8_t)pat;
        pattern_ = before;
        if (pressed && pressed->kind == Kind::LaneClear) {
            Lane& l = pattern_.lanes[pressed->lane];
            l.eu = pressed->eu;
            for (int i = 0; i < kMaxSteps; ++i) l.st[i].ov = pressed->ov[i];
        }
    }
    void songSnap(const char* label, int song, const Song& before) {
        remember(Kind::SongSnap, label);
        e_.idx = (uint8_t)song;
        song_ = before;
    }
    // A row removed from `song` at `at`. songRowPlayedOn: it was the row playing and the one after it was made the jump (undo takes that jump back).
    void songRow(const char* label, int song, int at, const SongRow& gone) {
        remember(Kind::SongRow, label);
        e_.idx = (uint8_t)song;
        e_.lane = (uint8_t)at;
        e_.row = gone;
        e_.i8a = 0;
    }
    void songRowPlayedOn() { e_.i8a = 1; }
    // A preset loaded on `part`: its pages, preset, voices and the BROWSE tag as they were, and the effects before and after the load.
    void partPages(const char* label, int part, const Part& before, int loaded, const FxSettings& fxBefore, const FxSettings& fxAfter) {
        remember(Kind::PartPages, label);
        e_.part = (uint8_t)part;
        memcpy(pages_, before.pages, sizeof(pages_));
        e_.i16a = before.preset;
        e_.i16b = (int16_t)loaded;
        e_.idx = before.voices;
        fxAll_ = fxBefore;
        postFx_ = fxAfter;
    }
    void laneSample(const char* label, int pat, int lane, int16_t was) {
        remember(Kind::LaneSample, label);
        e_.pat = (uint8_t)pat;
        e_.lane = (uint8_t)lane;
        e_.i16a = was;
    }
    // `was` < 0: the step had no lock for the sample
    void stepSample(const char* label, int pat, int lane, int step, int was) {
        remember(Kind::StepSample, label);
        e_.pat = (uint8_t)pat;
        e_.lane = (uint8_t)lane;
        e_.idx = (uint8_t)step;
        e_.i16a = (int16_t)was;
    }
    // A part made another type: the type it was, its voices and its BROWSE tag.
    void partType(const char* label, int part, int from, int voices, int loaded) {
        remember(Kind::PartType, label);
        e_.part = (uint8_t)part;
        e_.i8a = (int8_t)from;
        e_.i16b = (int16_t)loaded;
        e_.i16a = (int16_t)voices;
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
    // The values of the effects view `view` (of part `part`: AMP and SENDS) a reset replaced: `n` of them.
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
    // A step edited in the tracker: one undo for a run of edits on a step, unless `fresh`.
    void stepSnap(const char* label, int pat, int lane, int step, const Step& before, bool fresh) {
        if (!fresh && stepSnapRun(pat, lane, step)) return;
        remember(Kind::StepSnap, label);
        e_.pat = (uint8_t)pat;
        e_.lane = (uint8_t)lane;
        e_.idx = (uint8_t)step;
        step_ = before;
    }

    // ---- undo
    // Puts back what waits (nothing: Result.entry.kind None) and empties the stack. `songRowBack(entry, song)` is called with the audio held, once
    // a removed song row is back in its song: the panel moves the playing position along. A card that refuses leaves a slot delete waiting.
    template <class SongRowBack>
    Result undo(Project& pj, EngineControl& engine, CardStore& card, SongRowBack&& songRowBack) {
        Result r;
        if (e_.kind == Kind::None) return r;
        const int16_t clock = pj.parts[0].pages[PG_GLOB][4];   // (the project's, whatever an undo of a part's pages brings back)
        const Entry u = e_;
        e_.kind = Kind::None;
        r.entry = u;
        r.done = true;
        switch (u.kind) {
            case Kind::LaneClear: {
                Lane& l = pj.patterns[u.pat].lanes[u.lane];
                l.eu = u.eu;
                for (int i = 0; i < kMaxSteps; ++i) l.st[i].ov = u.ov[i];
                break;
            }
            case Kind::LaneSnap: {   // (the sequencer reads the lane's steps and locks: it sees all of it, or none)
                const AudioHold hold(engine);
                pj.patterns[u.pat].lanes[u.lane] = lane_;
                break;
            }
            case Kind::PatternSnap: {
                const AudioHold hold(engine);
                pj.patterns[u.pat] = pattern_;
                break;
            }
            case Kind::SongSnap: pj.songs[u.idx] = song_; break;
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
                int16_t* v = fxValues(pj.fx, u.idx, u.part);
                {
                    const AudioHold hold(engine);
                    for (int i = 0; i < (u.idx == FX_SENDS ? kSendsUsed : kFxParams); ++i) v[i] = fxVals_[i];
                }
                break;
            }
            case Kind::SongRow: {
                Song& so = pj.songs[u.idx];
                if (so.nRows < kSongRows) {
                    {
                        const AudioHold hold(engine);
                        for (int i = so.nRows; i > u.lane; --i) so.rows[i] = so.rows[i - 1];
                        so.rows[u.lane] = u.row;
                        ++so.nRows;
                        songRowBack(u, so);
                    }
                }
                break;
            }
            case Kind::PartPages: {
                memcpy(pj.parts[u.part].pages, pages_, sizeof(pages_));
                pj.parts[u.part].preset = u.i16a;
                if (u.idx >= 1) pj.parts[u.part].voices = u.idx;
                // the part's sends and amp go back; a shared effect goes back only if it is still as the load left it (an edit made since stays),
                // the compressor and the other parts' sends were not touched by the load and are not touched now
                FxSettings nf = pj.fx;
                for (int k = 0; k < kSends; ++k) nf.send[u.part][k] = fxAll_.send[u.part][k];
                for (int k = 0; k < kFxParams; ++k) nf.amp[u.part][k] = fxAll_.amp[u.part][k];
                if (memcmp(pj.fx.delay, postFx_.delay, sizeof(nf.delay)) == 0) memcpy(nf.delay, fxAll_.delay, sizeof(nf.delay));
                if (memcmp(pj.fx.reverb, postFx_.reverb, sizeof(nf.reverb)) == 0) memcpy(nf.reverb, fxAll_.reverb, sizeof(nf.reverb));
                if (memcmp(pj.fx.chorus, postFx_.chorus, sizeof(nf.chorus)) == 0) memcpy(nf.chorus, fxAll_.chorus, sizeof(nf.chorus));
                {
                    const AudioHold hold(engine);
                    pj.fx = nf;
                }
                engine.wavesChanged();
                break;
            }
            case Kind::LaneSample: pj.patterns[u.pat].lanes[u.lane].smpParam(PG_SMP, 0) = u.i16a; break;
            case Kind::StepSnap:
                {   // (the sequencer reads a step's locks: it sees all of it, or none)
                    const AudioHold hold(engine);
                    pj.patterns[u.pat].lanes[u.lane].st[u.idx] = step_;
                }
                break;
            case Kind::StepSample: {
                Step& st = pj.patterns[u.pat].lanes[u.lane].st[u.idx];
                if (u.i16a < 0) st.removeLock(lockKey(PG_SMP, 0));
                else st.setLock(lockKey(PG_SMP, 0), u.i16a);   // (it had this lock: the place is there)
                break;
            }
            case Kind::PartType:
                pj.parts[u.part].type = (uint8_t)u.i8a;
                pj.parts[u.part].voices = (uint8_t)u.i16a;
                break;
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
        if (u.kind != Kind::ProjectSnap) for (Part& p : pj.parts) p.pages[PG_GLOB][4] = clock;   // (the clock is the project's: see above)
        return r;
    }

private:
    void remember(Kind kind, const char* label) {
        e_.kind = kind;
        e_.label.clear();
        e_.label.add(label);
    }
    bool onStep(int pat, int lane, int step) const { return e_.pat == pat && e_.lane == lane && e_.idx == step; }

    Entry e_;
    Lane lane_;
    Pattern pattern_;
    Song song_;
    FxSettings fxAll_;                       // the effects as they were before a preset was loaded
    FxSettings postFx_;                      // ... and as the load left them (undo gives back only what has not been edited since)
    SliceMap slices_ = {};
    Step step_ = {};
    int16_t fxVals_[kFxParams] = {};         // the values a reset replaced (e_.idx: the view, e_.part: the part)
    int16_t pages_[kSynthPages][kParamsPerPage] = {};
    Project* project_ = nullptr;             // a whole project (load, a deleted slot): allocated on first use
};

}  // namespace app

#endif
