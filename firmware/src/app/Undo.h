#ifndef __APP_UNDO_H
#define __APP_UNDO_H

#include <stdint.h>
#include <string.h>

#include <memory>
#include <type_traits>

#include "core/capacity/Undo.h"
#include "app/Fmt.h"
#include "app/KitSwap.h"
#include "app/Model.h"
#include "app/PanelState.h"
#include "app/ProjectParts.h"
#include "app/Transport.h"
#include "app/UndoJournal.h"
#include "app/roles/EngineControl.h"

// UNDO and REDO (design L20; control ergonomics: UNDO that covers every change). No action says what it is about to change: each press or turn opens a
// gesture (`begin`), and whatever of the project is then found changed is that gesture's. An action only gives its gesture a name (`name`).
//
// What goes back together (the journal's parts): the project, the cards on the table (they hold what they added, so they must match its values),
// and what the panel keeps beside it (`Beside`: which slot the song came from, the BROWSE tags).
//
// When it compares: after an input, the part a panel edit reaches (the sounds, the effects, the Ground on show), kSlice bytes a main-loop pass so
// the audio interrupt keeps its cache; the rest once the hands have rested, or at once for an action that says it reaches there (`wide`). The next
// gesture, or UNDO itself, finishes what is left first. The audio interrupt writes the project too: Transport::landed (a change the player made, on
// its line: a gesture of its own) and CardTable::moved (a card's ramp or LIFE: it follows from what came before, and goes back with it). One that
// comes in the middle of a look joins the gesture looked at, whole: a card and the values it moved are never in two gestures.
// While the TEMP key is held, and until its values are home, nothing is compared: what is left then (a setup move, a kept tweak) is one gesture.
// Held by a pedal, the song is compared with the pedal's values at home, kSlice bytes at a time with the audio held: its moves are nobody's gesture.
//
// The song's kit (app/KitSwap.h) replaces the sounds and the effects for a while, and that is nobody's gesture. A gesture remembers whose they were
// when it was made (Tag::kit). One made on the player's own, undone under the song's, is undone on the player's own, which wait at home; what one
// did to the song's sounds went with them, so only the rest of it goes back, and one that did nothing else is spent.
//
// UNDO never touches a file on the card: a save is no gesture, and a deleted song goes back only to a slot that is still empty.
//
// Main loop only. The object lives in SDRAM with the Ui; the deleted song's buffer is taken at start-up (the heap is sealed after it).
namespace app {

// What the panel keeps beside the project and an undo takes back with it.
struct Beside {
    int16_t loaded[kSounds] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // the preset each sound last loaded in BROWSE (the list's tags)
    uint32_t mark = 0;         // projectMark as last loaded, dealt or saved
    uint32_t notes = 0;        // notesMark of the firmware's own tape it came from; 0: not looked up yet (SongLoads::wrote)
    int32_t ground = 0;        // the Ground the song was left on (written at a load: the next one starts on its first)
    // Where the song came from; below 0: one of the firmware's own (kDemoRow, kNewRow and on). One byte: the panel writes kNoSlot over it when the slot has
    // gone, and the journal keeps only the bytes a gesture changed, so of a longer number REDO would bring back a part (#1844).
    int8_t slot = kNoSlot;
    uint8_t tape = 0;          // CardSlots::tape of it then
    bool apart = false;        // it is the song as saved, or came of that, and the tape has another it was left as: this one is not written over that
    static_assert(kNoSlot >= INT8_MIN && kNoSlot < kDemoRow, "the firmware's rows fit, and none of them is kNoSlot");
};

class Undo {
public:
    // Edit: all of it is in the journal. Song: another project came in. Delete: slot `slot`'s file went, and `gone` has it. Spent: a delete that can
    // no longer be taken back; it goes with the gesture before it.
    enum class Kind : uint8_t { Edit, Song, Delete, Spent };
    struct Tag {
        Kind kind = Kind::Edit;
        uint8_t slot = 0;
        int8_t made = -1, madeFrom = -1;   // it made this Ground and took the hand there from that one
        uint32_t at = 0;                 // when it was last added to, ms
        uint32_t opened = 0;             // which gesture it is, counted since the start
        uint32_t from = 0, landed = 0;   // the changes that landed in it: after number `from` and up to `landed` (Transport::landed)
        RowNext was = RowNext::None;   // the whole song was changed: what played before (None with `song`: nothing did)
        uint8_t wasAt = 0;             // ... its slot, or its Ground
        bool song = false;
        uint32_t kit = 0;   // whose sounds and effects it was made on (SongKitLog::epoch): 0 the player's own
        Str<cap::kUndoName> name;
    };

    Undo(Project& pj, Transport& tp, EngineControl& engine) : pj_(pj), tp_(tp), engine_(engine), gone_(new Project), aside_(new Kit) { start(); }
    Undo(const Undo&) = delete;
    Undo& operator=(const Undo&) = delete;

    Beside beside;

    // The project as it is now is where UNDO ends.
    void start() {
        const Journal::Part parts[] = {{&pj_, sizeof(Project)}, {&tp_.cards, sizeof(CardTable)}, {&beside, sizeof(Beside)}};
        j_.init(parts, 3, shadow_, ring_, sizeof(ring_));   // count-ok: the three parts
        j_.cells(parts::kGroundsAt, sizeof(Ground), kGrounds);
        seen();
        seenKit_ = tp_.songKit.moved;
        landsBare_ = onKit_ = kitIn_ = false;
        at_ = kDone;
        restDue_ = false;
        run_ = 0;
    }

    // ---- record
    // An input is about to act. `run` (not 0): the same as last time and within `window` ms of it, it is the same gesture going on.
    static constexpr uint32_t kRunMs = 1000, kNoEnd = 0xffffffffu;
    enum Run : uint32_t { kRunNone, kRunClear, kRunTake, kRunMidi, kRunPick, kRunHold, kRunKnob = 1u << 31 };   // (the callers add what else tells two apart above bit 8)
    void begin(uint32_t now, uint32_t run = 0, uint32_t window = kRunMs) {
        const bool goesOn = run && run == run_ && (window == kNoEnd || now - lastAt_ < window);
        lastAt_ = now;
        restDue_ = true;
        tag_.at = now;   // (a gesture that goes on is as young as its last input)
        if (goesOn && own_ && j_.open()) j_.undoTag().at = now;
        if (away()) return;   // (all of a TEMP hold is one gesture)
        if (!goesOn) {
            follow();
            finish();
            if (!resumes(run)) open(run);
        }
        at_ = 0;
    }
    // What the gesture is called, in UNDONE: @. `wide`: it changes more than the sounds, the effects and the Ground on show.
    void madeGround(int to, int from) {
        tag_.made = (int8_t)to;
        tag_.madeFrom = (int8_t)from;
        if (own_ && j_.open()) j_.undoTag() = tag_;
    }
    void name(const char* what, bool wide = false, Kind kind = Kind::Edit, int slot = 0) {
        tag_.name.clear();
        tag_.name.add(what);
        if (with_.c_str()[0]) tag_.name.add(" + ").add(with_.c_str());
        tag_.kind = kind;
        tag_.slot = (uint8_t)slot;
        wide_ = wide_ || wide;
        more();
        if (own_ && j_.open()) j_.undoTag() = tag_;
    }
    // The gesture changes the whole song, from this on what the transport plays. Before name().
    void songFrom(RowNext was, int at) { tag_.song = true; tag_.was = was; tag_.wasAt = (uint8_t)at; }
    void wide() { wide_ = true; }   // (as name's, for what does not name it)
    // The gesture so far is one, and what comes now is another (one input inside a run that is a step of its own).
    // The gesture goes on: what it has changed since is looked for (a key let go, a hold that has lasted).
    void more() { if (own_ && !away()) at_ = 0; }
    // A change posted for its line: the name of the gesture it is when it lands.
    // `many`: what several of its kind on one line are called (MUTES), where they are all there is on it.
    void lands(const char* what, bool wide = false, const char* many = nullptr) {
        landing_.clear();
        landing_.add(what);
        landingWide_ = landingWide_ || wide;
        if (!tp_.playing) noneWait();   // (stopped, it is done at once: nothing waits for a line)
        else {
            alike_ = many && (!posted_ || many_ == many) ? (uint8_t)(alike_ + 1) : 0;
            many_ = many;
            ++posted_;
        }
        posts();
    }
    // The count of what waits is no longer sure (one was called off, the song stopped): the next landing is named the plain way.
    void noneWait() { alike_ = posted_ = 0; many_ = nullptr; }
    // n landed on one line: were they all that was posted, and all of one kind? Then they are named as that (3 MUTES).
    bool alike(uint32_t n) const { return n > 1 && many_ && alike_ == n && posted_ == n; }
    void manyName(uint32_t n) { tag_.name.clear(); tag_.name.num((int)n).ch(' ').add(many_); }
    void posts() { postedAt_ = j_.undos(); postedIn_ = opens_; }   // something waits for its line from this press on (a Ground too: it changes no value when it lands)
    // After ready(): the last gesture is what the press that posted the newest change did besides (a kit's tags, a phrase kept for a card).
    bool besidePost() const { return j_.undos() && j_.undos() == postedAt_ + 1 && j_.undoTag().opened == postedIn_; }   // (a take written since is another)
    uint32_t opened() const { return opens_; }   // the last gesture's Tag::opened
    // The main loop is about to change something that follows from what is there already (a cut made again, the locks a kit left): no gesture.
    void follows() {
        if (away()) { restDue_ = true; return; }
        landIf();   // (the landing it follows from is a gesture first)
        wide_ = true;
        if (own_ && j_.redos()) finish();   // (and so is what was just done: until a change of it is found, there still is something to redo, which workedOut goes by, #2193)
        wide_ = true;
        at_ = 0;
    }

    // The main loop has written `what` of the project, which it worked out by itself from what is there (a sample's cut, its loop points), after
    // follows(). With something to redo it is in no gesture: joining the last one would end what can be redone, and what it leaves behind when
    // its sample goes is an entry no lane plays, which the next one takes. `over`: it took the place of another sample's. What is redone next may play that
    // one, so then it is a change like any other, but for a song, which brings every cut of its own.
    template <class T>
    void workedOut(const T& what, bool over = false) {
        const size_t at = (size_t)((const uint8_t*)&what - (const uint8_t*)&pj_);
        if (!j_.redos() || (over && j_.redoTag().kind != Kind::Song)) return;
        j_.absorb(at, at + sizeof(T));
        settled();   // (a song that was as saved still is: its mark moved with the cut)
    }

    // Every pass of the main loop.
    void tick(uint32_t now);
    // All of it, now.
    void finish();
    // The project as the last gesture left it (after begin: before this one).
    const Project& before() const { return *reinterpret_cast<const Project*>(shadow_); }

    // The TEMP key is held, or what it moved is not home yet.
    bool away() const { return songTurns_ || tempByHand(tp_.temp) || tempPending(tp_.temp) || tp_.temp.gliding; }

    // A change of song is going back or coming again on a bar line (app/SongSwap.h): the two songs change places there by themselves, so until
    // they have nothing is compared (after ready()). Then swapped(): the project already is what the next undo or redo writes, and the landing
    // that made it so is no gesture. The caller calls undo() or redo() next, with no hold: nothing a step reads changes under it.
    void songTurns(bool on) { songTurns_ = on; }
    void swapped() {
        songTurns_ = false;
        seen();
        landing_.clear();
        landingWide_ = false;
        at_ = kDone;
        own_ = false;
        j_.close();
    }

    // After that undo or redo. The second project had the song as it left: with a kit that landed on that very line, or a last touch nobody had looked
    // at. The journal has it as its gestures left it, and what goes back next is told from that. held(fn): as rest's.
    template <class Held>
    DBOY_COLD void asKept(Held&& held) {
        for (int i = 0; i < kRanges; ++i) {
            size_t from, to;
            range(i, from, to);
            for (size_t part; from < to; from += part) {
                part = to - from < kSlice ? to - from : kSlice;
                if (!j_.same(from, from + part)) held([&] { j_.restore(from, from + part); });
            }
        }
        seen();
    }

    // ---- the card's half
    // The song was saved to a slot. No gesture: the name it got, how loud it plays and what the panel keeps of the save stay whatever is undone, and a song deleted
    // from that slot before can no longer come back over it.
    void saved(int slot) {
        spend(slot);
        j_.absorb(offsetof(Project, name), offsetof(Project, name) + sizeof(Project::name));
        j_.absorb(offsetof(Project, loud), offsetof(Project, loud) + sizeof(Project::loud));
        settled();
    }
    // `song` has just gone for another on a bar line, and nothing has been compared since: it got this name as it went, and comes back with it.
    void left(const Project& song) {   // (and its slot, before `beside` is the next one's)
        memcpy(shadow_ + offsetof(Project, name), song.name, sizeof(song.name));
        settled();
    }
    void deleted(const char* what, int slot, const Project* copy) {   // `copy` null: it could not be read, and there is no way back
        if (!copy) { settled(); return; }
        spend(-1);   // (one song is kept)
        *gone_ = *copy;
        name(what, false, Kind::Delete, slot);
        j_.mark(tag_);
    }
    const Project& gone() const { return *gone_; }
    void spend(int slot) {   // the deletes from `slot` (-1: every one) can no longer be taken back
        for (int i = 0; i < j_.undos(); ++i) {
            Tag& t = j_.undoTagAt(i);
            if (t.kind == Kind::Delete && (slot < 0 || t.slot == slot)) t.kind = Kind::Spent;
        }
    }

    // The song in memory is about to go for another (nothing is away any more): what a TEMP hold left is a gesture of its own, before the one
    // that takes the song, and the Ground it is left on goes back with it.
    void leaves(int ground) {
        landIf();
        wide_ = true;
        at_ = 0;
        finish();
        beside.ground = ground;
        settled();
        open(0);
        at_ = 0;
    }

    // ---- undo, redo. ready() first (it may read all of the project), then the caller holds the audio, and if nothing came in between (still)
    // calls undo or redo.
    bool still() const { return tp_.landed == seenLanded_ && tp_.cards.moved == seenMoved_; }
    void ready();
    const Tag* top() const {   // what undo would take back (null: nothing)
        for (int i = j_.undos() - 1; i >= 0; --i)
            if (j_.undoTagAt(i).kind != Kind::Spent) return &j_.undoTagAt(i);
        return nullptr;
    }
    const Tag* next() const { return j_.redos() ? &j_.redoTag() : nullptr; }
    int undos() const { return j_.undos(); }
    int redos() const { return j_.redos(); }
    size_t used() const { return j_.used(); }
    // `later`: Grounds nothing reads now (a bit each). They are left out, for `rest` to bring back straight after, each under a hold of its own: a
    // hold is then as long as one Ground and not as the song. What a hold need not wait for, the journal's own half, is `rest`'s too.
    void undo() { undo(0); rest([](auto&& back) { back(); }); }
    void redo() { redo(0); rest([](auto&& back) { back(); }); }
    void redone(uint32_t now) { if (j_.undos()) j_.undoTag().at = now; }   // (as young as the REDO that brought it back)
    void undo(uint32_t later);
    void redo(uint32_t later);
    template <class Held>
    void rest(Held&& held) {   // held(fn): runs fn with the audio held
        level();
        for (; later_; later_ &= later_ - 1) {
            const uint32_t one = later_ & (0u - later_);
            j_.aim(one, false);
            while (j_.pick()) held([this] { j_.place(); });
            keep(one, false);
        }
        turned_ = false;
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

    void keep(uint32_t which, bool others);
    void level();
    void turn(bool back, uint32_t later);
    struct Ids {
        uint16_t id[kTableSlots];
        explicit Ids(const CardTable& c) { for (int s = 0; s < kTableSlots; ++s) id[s] = c.idAt((CardSlot)s); }
    };
    void settle(const Ids& was);
    void seen() {
        seenLanded_ = tp_.landed;
        seenMoved_ = tp_.cards.moved;
        seenSong_ = tp_.song.landed;
    }

    void open(uint32_t run);
    void ends();
    bool resumes(uint32_t run);
    void landIf() { if (tp_.landed != seenLanded_) land(); }
    void land();
    void follow();

    // The ranges in the order they are looked at. The first kHot are where a panel edit lands. Left out: what the device works out by itself (idle,
    // ampHeld, the loop fits), and what moves by itself on the card table (each slot's count of steps, the counters).
    static constexpr int kTable = 4, kFar = kTable + kTableSlots + 1, kHot = kFar + 2 * kTableSlots + 1, kRanges = kHot + 2;
    void range(int i, size_t& from, size_t& to) const;
    uint32_t cardGrounds() const;
    // The next `budget` bytes of the look under way (at_: how far it is, through the ranges).
    void look(size_t budget);
    // The interrupt may be setting knobs that are held: their list and their values are read together.
    bool moving() const { return tp_.temp.held || tp_.knobs.n || (tp_.songPlaying && pj_.moves.n); }
    template <class Fn>
    void atHome(Fn&& fn) {   // with what a pedal holds at home (held by the key, nothing is looked at)
        if (!moving()) { fn(); return; }
        const AudioHold hold(engine_);
        const PedalHome home(pj_, tp_.temp, tp_.pat < kGrounds ? tp_.pat : 0);
        fn();
    }
    void lookAt(size_t budget);
    // The song's kit came, or went: the sounds and the effects as they are, in no gesture.
    DBOY_COLD void songKit();
    // The song that came plays on a kit of its first slot (#1992, #1997, #2003): its own sounds and effects, which wait at home, go in the gesture.
    DBOY_COLD void songOnOwn();
    // The song that left goes back on the player's own sounds and effects, with what the cards on the table add to those.
    void leftAsOwn(Project& left);
    // What the cards on the table do under a song's kit, for a gesture made on the player's own sounds.
    DBOY_COLD void cardsOnOwn();
    template <class Fn>
    void cardTable(Fn&& part) const {   // the table's ranges
        for (int i = kTable; i <= kTable + kTableSlots; ++i) {
            size_t from, to;
            range(i, from, to);
            part(from, to);
        }
    }
    static bool ofKit(size_t from, size_t to) { return parts::ofKit(from, to); }
    void absorbKit(bool home = false);
    template <class Fn>
    static void kitBytes(Fn&& absorbs) {
        // (not what a kit leaves with the lane: its mute, how it is wired: LaneWired)
        constexpr size_t kMute = offsetof(Sound, mute), kAfter = offsetof(Sound, midiNote) + sizeof(Sound::midiNote), kOut = offsetof(Sound, out);
        static_assert(kMute < offsetof(Sound, midiCh) && offsetof(Sound, midiCh) < kAfter && kAfter - kMute == 3, "the lane's own three, side by side");   // count-ok: three bytes
        static_assert(kOut + sizeof(LaneOut) == sizeof(Sound), "and what it sends, last");
        for (int i = 0; i < cap::kLanes; ++i) {
            const size_t at = parts::soundAt(i);
            absorbs(at, at + kMute);
            absorbs(at + kAfter, at + kOut);
        }
        absorbs(parts::kFx, parts::kFxTo);
        absorbs(offsetof(Project, kit), offsetof(Project, kit) + sizeof(Project::kit));
    }
    // One gesture back or forth, on the sounds it was made on.
    void whole(bool again);
    void step(bool again, uint32_t later);
    void absorbCards() { j_.absorb(kCards, kBeside); }
    uint32_t stamp() const { return tp_.landed * 256u + tp_.cards.moved; }
    void lookOn(size_t budget);
    // A knob the song holds is taken for what the project has: its home, with what the cards add there. So a card that lands on it is in the card's gesture.
    // It is compared, a late look (`rest`) or not, or absorbed.
    enum class Look : uint8_t { Hot, Rest, Absorb };
    void owned(size_t from, size_t to, Look look);
    void take(size_t from, size_t to, bool rest) { owned(from, to, rest ? Look::Rest : Look::Hot); }
    void compare(size_t from, size_t to, bool rest, const uint8_t* as);
    // Into the gesture. A sample's cut goes in whole: the device may cut a sample where it lies while the gesture is undone (workedOut), and what was equal
    // on both sides of it would then come back as that one's (#2181).
    bool takes(size_t from, size_t to, const uint8_t* as);
    static constexpr size_t kCuts = offsetof(Project, slices), kCutsTo = kCuts + sizeof(Project::slices);
    void joins(size_t from, size_t to, const uint8_t* as);   // the last gesture, which it follows from

    Project& pj_;
    Transport& tp_;
    EngineControl& engine_;
    Journal j_;
    Tag tag_;                          // the gesture's, given to the journal when a change of it is found
    Str<cap::kUndoName> landing_, with_;   // (with_: what landed inside the gesture going on, named with it)
    bool landingWide_ = false;
    const char* many_ = nullptr;         // the word for several of the kind posted last, and how many of that kind in a row wait for the line
    uint8_t alike_ = 0, posted_ = 0;
    bool own_ = false;                 // what is found is the open gesture's (false: it follows from the last one)
    bool wide_ = false, restDue_ = false, lateLook_ = false;
    int postedAt_ = -1;   // the gestures there were when a change was last posted
    uint32_t opens_ = 0, postedIn_ = 0;
    uint32_t pickRun_ = 0, pickIn_ = 0;   // the last choice that went on (kRunPick), and the gesture it is
    uint32_t covered_ = 0;   // the last song brought in whose name and slot are in its gesture
    uint32_t run_ = 0, lastAt_ = 0, seenLanded_ = 0, seenAt_ = 0;
    uint8_t seenMoved_ = 0, seenSong_ = 0;
    static constexpr uint32_t kNoKit = ~0u;   // Tag::kit: a gesture whose change of the sounds is not in the journal
    uint32_t seenKit_ = 0;
    bool landsBare_ = false;
    bool onKit_ = false;               // a song came and is on a slot's kit: the look at it does songOnOwn() first
    bool kitIn_ = false;               // ... and has done it once: the journal knows the kit's sounds, not the player's own
    int ground_ = 0, late_ = 0;
    uint32_t far_ = 0, cardsOn_ = 0;   // Grounds, a bit each: what this look has besides ground_, and where the cards were at the end of the last one
    bool levelled_ = false;            // (that much of it is done)
    bool turned_ = false;              // a gesture went back and the journal is not level with it yet: `rest` does that
    uint32_t later_ = 0;               // the Grounds `rest` has still to bring back
    bool songTurns_ = false;           // songTurns()
    size_t at_ = kDone;
    const std::unique_ptr<Project> gone_;
    const std::unique_ptr<Kit> aside_;   // what sounds, while a gesture made on other sounds is undone
    alignas(8) uint8_t shadow_[kAllBytes];   // count-ok: an alignment
    uint8_t ring_[cap::kUndoRing];
};

}  // namespace app

#endif
