#ifndef __APP_UNDO_H
#define __APP_UNDO_H

#include <stdint.h>
#include <string.h>

#include <memory>
#include <type_traits>

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/Transport.h"
#include "app/UndoJournal.h"

// UNDO and REDO (design L20; control ergonomics: UNDO that covers every change). No action says what it is about to change: each press or turn opens a
// gesture (`begin`), and whatever of the project is then found changed is that gesture's. An action only gives its gesture a name (`name`).
//
// What goes back together (the journal's parts): the project, the cards on the table (they hold what they added, so they must match its values),
// and what the panel keeps beside it (`Beside`: which slot the song came from, the BROWSE tags).
//
// When it compares: after an input, the part a panel edit reaches (the sounds, the effects, the Ground on show), kSlice bytes a main-loop pass so
// the audio interrupt keeps its cache; the rest once the hands have rested, or at once for an action that says it reaches there (`wide`). The next
// gesture, or UNDO itself, finishes what is left first. The audio interrupt writes the project too: Transport::landed (a change the player made, on
// its line: a gesture of its own) and Transport::moved (a card's ramp or LIFE: it follows from what came before, and goes back with it).
// While TEMP is held, and until its values are home, nothing is compared: what is left then (a setup move, a kept tweak) is one gesture.
//
// Main loop only. All of it is part of the object: the Ui lives in SDRAM. A deleted song is kept in a buffer of its own, allocated the first time.
namespace app {

// What the panel keeps beside the project and an undo takes back with it.
struct Beside {
    int16_t loaded[kSounds] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // the preset each sound last loaded in BROWSE (the list's tags)
    int32_t slot = kNoSlot;    // where the song came from; below 0: a factory project (F1 is -kFactoryProjects)
    int32_t starter = 0;       // the Starter it was dealt from (slot kNewSlot)
    uint32_t mark = 0;         // projectMark as last loaded, dealt or saved
};

class Undo {
public:
    // Edit: all of it is in the journal. Song: another project came in. Save, Delete: the card has its half, slot `slot`. Spent: a save the card can no
    // longer take back (it keeps one file behind the newest); it goes with the gesture before it.
    enum class Kind : uint8_t { Edit, Song, Save, Delete, Spent };
    struct Tag {
        Kind kind = Kind::Edit;
        uint8_t slot = 0;
        Str<cap::kUndoName> name;
    };

    Undo(Project& pj, Transport& tp) : pj_(pj), tp_(tp) { start(); }
    Undo(const Undo&) = delete;
    Undo& operator=(const Undo&) = delete;

    Beside beside;

    // The project as it is now is where UNDO ends.
    void start() {
        const Journal::Part parts[] = {{&pj_, sizeof(Project)}, {&tp_.cards, sizeof(CardTable)}, {&beside, sizeof(Beside)}};
        j_.init(parts, 3, shadow_, ring_, sizeof(ring_));   // count-ok: the three parts
        seenLanded_ = tp_.landed;
        seenMoved_ = tp_.moved;
        at_ = kDone;
        restDue_ = false;
        run_ = 0;
    }

    // ---- record
    // An input is about to act. `run` (not 0): the same as last time and within `window` ms of it, it is the same gesture going on.
    static constexpr uint32_t kRunMs = 1000, kNoEnd = 0xffffffffu;
    enum Run : uint32_t { kRunNone, kRunClear, kRunTake, kRunPop, kRunMidi, kRunKnob = 1u << 31 };   // (the callers add what else tells two apart above bit 8)
    void begin(uint32_t now, uint32_t run = 0, uint32_t window = kRunMs) {
        const bool goesOn = run && run == run_ && (window == kNoEnd || now - lastAt_ < window);
        lastAt_ = now;
        restDue_ = true;
        if (away()) return;   // (all of a TEMP hold is one gesture)
        if (!goesOn) {
            follow();
            finish();
            open(run);
        }
        at_ = 0;
    }
    // What the gesture is called, in UNDONE: @. `wide`: it changes more than the sounds, the effects and the Ground on show.
    void name(const char* what, bool wide = false, Kind kind = Kind::Edit, int slot = 0) {
        tag_.name.clear();
        tag_.name.add(what);
        tag_.kind = kind;
        tag_.slot = (uint8_t)slot;
        wide_ = wide_ || wide;
        more();
        if (own_ && j_.open()) j_.undoTag() = tag_;
    }
    void wide() { wide_ = true; }   // (as name's, for what does not name it)
    // The gesture so far is one, and what comes now is another (one input inside a run that is a step of its own).
    void split(uint32_t run) { if (!away()) { finish(); open(run); at_ = 0; } }
    // The gesture goes on: what it has changed since is looked for (a key let go, a hold that has lasted).
    void more() { if (own_ && !away()) at_ = 0; }
    // A change posted for its line: the name of the gesture it is when it lands.
    void lands(const char* what, bool wide = false) {
        landing_.clear();
        landing_.add(what);
        landingWide_ = landingWide_ || wide;
    }
    // The main loop is about to change something that follows from what is there already (a cut made again, the locks a kit left): no gesture.
    void follows() {
        if (away()) { restDue_ = true; return; }
        landIf();   // (the landing it follows from is a gesture first)
        wide_ = true;
        at_ = 0;
    }

    // Every pass of the main loop.
    void tick(uint32_t now) {
        if (away()) return;
        if (tp_.landed != seenLanded_ && at_ == kDone) land();
        if (tp_.moved != seenMoved_ && at_ == kDone) follow();
        if (at_ == kDone && restDue_ && now - lastAt_ >= kRestMs) {
            restDue_ = false;
            lateLook_ = !wide_;
            wide_ = true;
            at_ = 0;
        }
        if (at_ != kDone) look(kSlice);
    }
    // All of it, now.
    void finish() {
        if (away()) return;
        while (at_ != kDone) look(kAll);
    }
    // The project as the last gesture left it (after begin: before this one).
    const Project& before() const { return *reinterpret_cast<const Project*>(shadow_); }

    // TEMP is held, or what it moved is not home yet.
    bool away() const { return tp_.temp.held || tempPending(tp_.temp) || tp_.gliding; }

    // ---- the card's half
    // A song saved to a slot, or deleted from it: an older save to it can no longer be taken back.
    void saved(const char* what, int slot) {
        spend(slot);
        name(what, false, Kind::Save, slot);
        j_.mark(tag_);
    }
    void deleted(const char* what, int slot, const Project* copy) {   // `copy` null: it could not be read, and there is no way back
        spend(slot);
        if (!copy) { j_.absorb(kBeside, kAllBytes); return; }
        for (int i = 0; i < j_.undos(); ++i)
            if (j_.undoTagAt(i).kind == Kind::Delete) j_.undoTagAt(i).kind = Kind::Spent;   // (one song is kept)
        if (!gone_) gone_.reset(new Project);
        *gone_ = *copy;
        name(what, false, Kind::Delete, slot);
        j_.mark(tag_);
    }
    const Project& gone() const { return *gone_; }

    // ---- undo, redo. The caller holds the audio, and has called ready() (outside the hold: it may read all of the project).
    void ready() {
        landIf();
        follow();
        restDue_ = false;
        wide_ = true;
        at_ = 0;
        finish();
        run_ = 0;
        own_ = false;
        j_.close();
    }
    const Tag* top() const {   // what undo would take back (null: nothing)
        for (int i = j_.undos() - 1; i >= 0; --i)
            if (j_.undoTagAt(i).kind != Kind::Spent) return &j_.undoTagAt(i);
        return nullptr;
    }
    const Tag* next() const { return j_.redos() ? &j_.redoTag() : nullptr; }
    int undos() const { return j_.undos(); }
    int redos() const { return j_.redos(); }
    size_t used() const { return j_.used(); }
    void spendTop() { for (int i = j_.undos() - 1; i >= 0; --i) if (j_.undoTagAt(i).kind != Kind::Spent) { j_.undoTagAt(i).kind = Kind::Spent; return; } }
    void undo() {
        const Ids was(tp_.cards);
        while (j_.undos() && j_.undoTag().kind == Kind::Spent) j_.undo();
        const bool card = j_.undos() && (j_.undoTag().kind == Kind::Save || j_.undoTag().kind == Kind::Delete);
        j_.undo();
        if (card) j_.dropRedos();   // (what the card did is not done again)
        settle(was);
    }
    void redo() {
        const Ids was(tp_.cards);
        j_.redo();
        settle(was);
    }

    // What the panel put straight after an undo is not a gesture.
    void settled() { j_.absorb(kBeside, kAllBytes); }

    // (tests) Gestures whose change the look right after them missed: an action that must say `wide`.
    int late() const { return late_; }

private:
    using Journal = UndoJournal<Tag, cap::kUndoGestures>;
    static_assert(std::is_trivially_copyable<Project>::value && std::is_trivially_copyable<CardTable>::value && std::is_trivially_copyable<Beside>::value,
                  "an undo is a byte copy");
    static constexpr size_t kCards = sizeof(Project), kBeside = kCards + sizeof(CardTable), kAllBytes = kBeside + sizeof(Beside);
    static_assert(cap::kUndoRing >= kAllBytes + kAllBytes / 4, "a song that replaces another is one gesture");
    static constexpr uint32_t kRestMs = 600;
    static constexpr size_t kSlice = 4096, kAll = ~(size_t)0, kDone = ~(size_t)0;

    struct Ids {
        uint16_t id[kTableSlots];
        explicit Ids(const CardTable& c) { for (int s = 0; s < kTableSlots; ++s) id[s] = c.idAt((CardSlot)s); }
    };
    // A card that came back starts its ramp and its LIFE again (its count of steps is not in the journal: it moves on every line).
    void settle(const Ids& was) {
        for (int s = 0; s < kTableSlots; ++s) if (tp_.cards.idAt((CardSlot)s) != was.id[s]) tp_.cards.restart((CardSlot)s);
        seenMoved_ = tp_.moved;
        absorbSteps();
        at_ = kDone;
    }
    void absorbSteps() {
        for (int s = 0; s < kTableSlots; ++s) {
            const size_t o = kCards + tp_.cards.stepsAt((CardSlot)s);
            j_.absorb(o, o + sizeof(uint32_t));
        }
    }

    void open(uint32_t run) {
        j_.close();
        tag_ = Tag{};
        run_ = run;
        own_ = true;
        wide_ = false;
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
    }
    void landIf() { if (tp_.landed != seenLanded_) land(); }
    void land() {
        finish();
        const uint32_t n = tp_.landed - seenLanded_;
        seenLanded_ = seenLanded_ + n;
        open(0);
        if (n == 1) tag_.name = landing_;   // (count-ok: one)
        else tag_.name.num((int)n).add(" CHANGES ON THE LINE");
        wide_ = landingWide_;
        landingWide_ = false;
        at_ = 0;
        restDue_ = true;
    }
    void follow() {
        landIf();
        if (tp_.moved == seenMoved_) return;
        finish();
        seenMoved_ = tp_.moved;
        if (!j_.open()) own_ = false;
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
        at_ = 0;
        finish();
    }

    // The ranges in the order they are looked at. The first kHot are where a panel edit lands. Left out: what the device works out by itself (idle,
    // ampHeld, the loop fits).
    static constexpr int kHot = 5, kRanges = 7;
    void range(int i, size_t& from, size_t& to) const {
        using P = Project;
        switch (i) {
            case 0: from = 0; to = offsetof(P, idle); return;
            case 1: from = offsetof(P, sounds); to = offsetof(P, grounds); return;
            case 2: from = offsetof(P, grounds) + (size_t)ground_ * sizeof(Ground); to = from + sizeof(Ground); return;
            case 3: from = offsetof(P, kit); to = sizeof(P); return;
            case 4: from = kCards; to = kAllBytes; return;
            case 5: from = offsetof(P, grounds); to = offsetof(P, loops); return;   // (the slices are last in it)
            default: from = offsetof(P, phrases); to = offsetof(P, kit); return;
        }
    }
    // The next `budget` bytes of the look under way (at_: how far it is, through the ranges).
    void look(size_t budget) {
        size_t skip = at_;
        if (at_ == 0) absorbSteps();
        const int n = wide_ ? kRanges : kHot;
        for (int i = 0; i < n; ++i) {
            size_t from, to;
            range(i, from, to);
            if (skip >= to - from) { skip -= to - from; continue; }
            from += skip;
            skip = 0;
            const size_t part = to - from < budget ? to - from : budget;
            take(from, from + part, i >= kHot);
            at_ += part;
            budget -= part;
            if (!budget) return;
        }
        at_ = kDone;
        wide_ = lateLook_ = false;
    }
    void take(size_t from, size_t to, bool rest) {
        if (!own_ && !j_.open()) {   // it follows from the last gesture: it goes back with that one
            if (j_.same(from, to)) return;
            if (!j_.reopen()) { j_.absorb(from, to); return; }
            j_.take(from, to, tag_);
            j_.close();
            return;
        }
        if (j_.take(from, to, tag_) && rest && lateLook_) ++late_;
    }

    void spend(int slot) {
        for (int i = 0; i < j_.undos(); ++i)
            if (j_.undoTagAt(i).kind == Kind::Save && j_.undoTagAt(i).slot == slot) j_.undoTagAt(i).kind = Kind::Spent;
    }

    Project& pj_;
    Transport& tp_;
    Journal j_;
    Tag tag_;                          // the gesture's, given to the journal when a change of it is found
    Str<cap::kUndoName> landing_;
    bool landingWide_ = false;
    bool own_ = false;                 // what is found is the open gesture's (false: it follows from the last one)
    bool wide_ = false, restDue_ = false, lateLook_ = false;
    uint32_t run_ = 0, lastAt_ = 0, seenLanded_ = 0, seenMoved_ = 0;
    int ground_ = 0, late_ = 0;
    size_t at_ = kDone;
    std::unique_ptr<Project> gone_;
    alignas(8) uint8_t shadow_[kAllBytes];   // count-ok: an alignment
    uint8_t ring_[cap::kUndoRing];
};

}  // namespace app

#endif
