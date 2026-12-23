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
    int32_t slot = kNoSlot;    // where the song came from; below 0: one of the firmware's own (kDemoRow, kNewRow and on)
    uint32_t mark = 0;         // projectMark as last loaded, dealt or saved
    int32_t ground = 0;        // the Ground the song was left on (written at a load: the next one starts on its first)
};

class Undo {
public:
    // Edit: all of it is in the journal. Song: another project came in. Delete: slot `slot`'s file went, and `gone` has it. Spent: a delete that can
    // no longer be taken back; it goes with the gesture before it.
    enum class Kind : uint8_t { Edit, Song, Delete, Spent };
    struct Tag {
        Kind kind = Kind::Edit;
        uint8_t slot = 0;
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
        landsBare_ = false;
        at_ = kDone;
        restDue_ = false;
        run_ = 0;
    }

    // ---- record
    // An input is about to act. `run` (not 0): the same as last time and within `window` ms of it, it is the same gesture going on.
    static constexpr uint32_t kRunMs = 1000, kNoEnd = 0xffffffffu;
    enum Run : uint32_t { kRunNone, kRunClear, kRunTake, kRunPop, kRunMidi, kRunPick, kRunKnob = 1u << 31 };   // (the callers add what else tells two apart above bit 8)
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
            open(run);
        }
        at_ = 0;
    }
    // What the gesture is called, in UNDONE: @. `wide`: it changes more than the sounds, the effects and the Ground on show.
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
    void split(uint32_t run) { if (!away()) { finish(); open(run); at_ = 0; } }
    // The gesture goes on: what it has changed since is looked for (a key let go, a hold that has lasted).
    void more() { if (own_ && !away()) at_ = 0; }
    // A change posted for its line: the name of the gesture it is when it lands.
    void lands(const char* what, bool wide = false) {
        landing_.clear();
        landing_.add(what);
        landingWide_ = landingWide_ || wide;
        posts();
    }
    void posts() { postedAt_ = j_.undos(); postedIn_ = opens_; }   // something waits for its line from this press on (a Ground too: it changes no value when it lands)
    // After ready(): the last gesture is what the press that posted the newest change did besides (a kit's tags, a phrase kept for a card).
    bool besidePost() const { return j_.undos() == postedAt_ + 1 && j_.undoTag().opened == postedIn_; }   // (a take written since is another)
    uint32_t opened() const { return opens_; }   // the last gesture's Tag::opened
    // The main loop is about to change something that follows from what is there already (a cut made again, the locks a kit left): no gesture.
    void follows() {
        if (away()) { restDue_ = true; return; }
        landIf();   // (the landing it follows from is a gesture first)
        wide_ = true;
        at_ = 0;
    }

    // The main loop has written `what` of the project, which it worked out by itself from what is there (a sample's cut, its loop points), after
    // follows(). With something to redo it is in no gesture: joining the last one would end what can be redone, and what it leaves behind when
    // its sample goes is an entry no lane plays, which the next one takes.
    template <class T>
    void workedOut(const T& what) {
        const size_t at = (size_t)((const uint8_t*)&what - (const uint8_t*)&pj_);
        if (!j_.redos()) return;
        j_.absorb(at, at + sizeof(T));
        settled();   // (a song that was as saved still is: its mark moved with the cut)
    }

    // Every pass of the main loop.
    void tick(uint32_t now) {
        if (away()) return;
        if (seenKit_ != tp_.songKit.moved) atHome([this] { songKit(); });
        if (tp_.landed != seenLanded_ && at_ == kDone) land();
        if (tp_.cards.moved != seenMoved_ && at_ == kDone) follow();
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
    void deleted(const char* what, int slot, const Project* copy) {   // `copy` null: it could not be read, and there is no way back
        if (!copy) { settled(); return; }
        spend(-1);   // (one song is kept)
        *gone_ = *copy;
        name(what, false, Kind::Delete, slot);
        j_.mark(tag_);
    }
    const Project& gone() const { return *gone_; }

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
    // `later`: Grounds nothing reads now (a bit each). They are left out, for `rest` to bring back straight after, each under a hold of its own: a
    // hold is then as long as one Ground and not as the song. What a hold need not wait for, the journal's own half, is `rest`'s too.
    void undo() { undo(0); rest([](auto&& back) { back(); }); }
    void redo() { redo(0); rest([](auto&& back) { back(); }); }
    void redone(uint32_t now) { if (j_.undos()) j_.undoTag().at = now; }   // (as young as the REDO that brought it back)
    void undo(uint32_t later) {
        const Ids was(tp_.cards);
        while (j_.undos() && j_.undoTag().kind == Kind::Spent) whole(false);
        const bool card = j_.undos() && j_.undoTag().kind == Kind::Delete;
        if (card) whole(false), j_.dropRedos();   // (the file is not deleted again)
        else step(false, later);
        settle(was);
    }
    void redo(uint32_t later) {
        const Ids was(tp_.cards);
        const bool more = j_.redos() > 1 && j_.undoTagAt(j_.undos() + 1).kind == Kind::Spent;
        if (!more) step(true, later);
        else do whole(true); while (j_.redos() && j_.redoTag().kind == Kind::Spent);   // (as undo passes over it)
        settle(was);
    }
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

    void keep(uint32_t which, bool others) {
        if (!turned_) return;
        j_.aim(which, others);
        while (j_.pick()) j_.keep();
    }
    void level() {   // the journal's half of all that is not left for `rest`: once
        if (!levelled_) keep(~later_, true);
        levelled_ = true;
    }
    void turn(bool back, uint32_t later) {
        later_ = 0;
        turned_ = levelled_ = false;
        if (!j_.turn(back)) return;
        j_.aim(~later, true);
        while (j_.pick()) j_.place();
        later_ = later;
        turned_ = true;
    }
    struct Ids {
        uint16_t id[kTableSlots];
        explicit Ids(const CardTable& c) { for (int s = 0; s < kTableSlots; ++s) id[s] = c.idAt((CardSlot)s); }
    };
    void settle(const Ids& was) {
        for (int s = 0; s < kTableSlots; ++s) if (tp_.cards.idAt((CardSlot)s) != was.id[s]) tp_.cards.cameBack(pj_, (CardSlot)s);
        tp_.cards.changed();
        seen();
        at_ = kDone;
    }
    void seen() {
        seenLanded_ = tp_.landed;
        seenMoved_ = tp_.cards.moved;
        seenSong_ = tp_.song.landed;
    }

    void open(uint32_t run) {
        j_.close();
        tag_ = Tag{};
        tag_.kit = tp_.songKit.epoch();
        tag_.opened = ++opens_;
        tag_.at = lastAt_;
        tag_.from = tag_.landed = seenLanded_;
        with_.clear();
        run_ = run;
        own_ = true;
        wide_ = false;
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
    }
    void landIf() { if (tp_.landed != seenLanded_) land(); }
    void land() {
        finish();
        const uint32_t n = tp_.landed - seenLanded_;
        if (!n) return;   // (a look was under way: it saw the landing, which is the gesture looked at)
        open(0);
        seenLanded_ = seenLanded_ + n;
        if (landsBare_) tag_.kit = kNoKit;   // (it landed with the song's kit: what it did to the sounds is not told from the kit)
        landsBare_ = false;
        tag_.landed = seenLanded_;
        if (n == 1) tag_.name = landing_;   // (count-ok: one)
        else tag_.name.num((int)n).add(" CHANGES ON THE LINE");
        wide_ = landingWide_;
        landingWide_ = false;
        at_ = 0;
        restDue_ = true;
    }
    void follow() {
        landIf();
        if (tp_.cards.moved == seenMoved_) return;
        finish();
        seenMoved_ = tp_.cards.moved;
        if (!j_.open()) own_ = false;
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
        at_ = 0;
        finish();
    }

    // The ranges in the order they are looked at. The first kHot are where a panel edit lands. Left out: what the device works out by itself (idle,
    // ampHeld, the loop fits), and what moves by itself on the card table (each slot's count of steps, the counters).
    static constexpr int kTable = 4, kFar = kTable + kTableSlots + 1, kHot = kFar + 2 * kTableSlots + 1, kRanges = kHot + 2;
    void range(int i, size_t& from, size_t& to) const {
        using P = Project;
        switch (i) {
            case 0: from = 0; to = parts::kOwnFrom; return;
            case 1: from = parts::kSounds; to = parts::kSoundsTo; return;
            case 2: from = parts::groundAt(ground_); to = from + sizeof(Ground); return;
            case 3: from = offsetof(P, row); to = sizeof(P); return;   // (the song row, the kit id, the clock)
            case kHot: from = offsetof(P, grounds); to = offsetof(P, loops); return;   // (the slices are last in it)
            case kHot + 1: from = offsetof(P, phrases); to = offsetof(P, row); return;
            case kHot - 1: from = kBeside; to = kAllBytes; return;
            default: break;
        }
        if (i >= kFar) {   // the Grounds the cards are on, or were at the last look, when that is not the one on show
            uint32_t far = far_;
            for (int k = i - kFar; k > 0; --k) far &= far - 1;
            from = far ? parts::groundAt(__builtin_ctz(far)) : 0;
            to = far ? from + sizeof(Ground) : 0;
            return;
        }
        const int s = i - kTable;   // the card table, between its slots' counts
        from = kCards + (s ? tp_.cards.stepsAt((CardSlot)(s - 1)) + sizeof(uint32_t) : 0);
        to = kCards + (s < kTableSlots ? tp_.cards.stepsAt((CardSlot)s) : tp_.cards.countersAt());
    }
    uint32_t cardGrounds() const {
        uint32_t on = 0;
        for (int s = 0; s < kTableSlots; ++s) if (tp_.cards.idAt((CardSlot)s)) on |= 1u << tp_.cards.slot((CardSlot)s).ground;
        return on;
    }
    // The next `budget` bytes of the look under way (at_: how far it is, through the ranges).
    void look(size_t budget) {
        if (moving() && budget > kSlice) budget = kSlice;   // (the audio is held for it)
        atHome([&] { lookAt(budget); });
    }
    // The interrupt may be setting knobs that are held: their list and their values are read together.
    bool moving() const { return tp_.temp.held || tp_.knobs.n || (tp_.songPlaying && pj_.moves.n); }
    template <class Fn>
    void atHome(Fn&& fn) {   // with what a pedal holds at home (held by the key, nothing is looked at)
        if (!moving()) { fn(); return; }
        const AudioHold hold(engine_);
        const PedalHome home(pj_, tp_.temp, tp_.pat < kGrounds ? tp_.pat : 0);
        fn();
    }
    void lookAt(size_t budget) {
        songKit();
        if (at_ != 0 && stamp() != seenAt_) at_ = 0;   // the interrupt wrote since the last part: from the start, all one gesture
        if (at_ == 0) {   // (what came since the gesture opened is looked at with it, so it is not another)
            if (landsBare_) tag_.kit = kNoKit;   // (as in land)
            landsBare_ = false;
            seen();
            seenAt_ = stamp();
            far_ = (cardsOn_ | cardGrounds()) & ~(1u << ground_);
            if (own_) {
                if (tag_.landed != seenLanded_ && tag_.name.c_str()[0] && strcmp(tag_.name.c_str(), landing_.c_str())) {   // a mute or a card landed inside a turn: UNDO takes both back, so it says both
                    if (!with_.c_str()[0]) tag_.name.add(" + ").add(landing_.c_str());
                    with_ = landing_;
                    if (j_.open()) j_.undoTag().name = tag_.name;
                }
                tag_.landed = seenLanded_;
                if (j_.open()) j_.undoTag().landed = seenLanded_;
            }
        }
        lookOn(budget);
        if (stamp() != seenAt_) {   // (or in the middle of this one)
            seen();
            at_ = 0;
        }
    }
    // The song's kit came, or went: the sounds and the effects as they are, in no gesture.
    DBOY_COLD void songKit() {
        const uint32_t moved = tp_.songKit.moved;
        if (seenKit_ == moved) return;
        seenKit_ = moved;
        const bool song = seenSong_ != tp_.song.landed;   // it went because another song came: that is a gesture, and it takes the player's own
        landsBare_ = tp_.landed != seenLanded_ && !song;
        j_.close();
        for (int i = j_.undos() + j_.redos() - 1; i >= 0; --i) {   // what was done to a song's kit alone went with it
            Tag& t = j_.undoTagAt(i);
            if (t.kit && t.kit != kNoKit && t.kind == Kind::Edit && j_.within(i, [](size_t from, size_t to) { return ofKit(from, to); })) t.kind = Kind::Spent;
        }
        tag_.kit = tp_.songKit.epoch();   // (a turn still going on is another gesture on these sounds)
        if (song) { leftAsOwn(*tp_.song.other); return; }
        absorbKit();
        if (landsBare_) return;
        const bool own = own_;   // what the cards on the table had room for on these sounds follows from the last gesture, whatever is going on
        own_ = false;
        for (int i = kTable; i <= kTable + kTableSlots; ++i) {
            size_t from, to;
            range(i, from, to);
            take(from, to, false);
        }
        own_ = own;
    }
    // The song that left goes back on the player's own sounds and effects, with what the cards on the table add to those.
    void leftAsOwn(Project& left) {
        CardTable& cards = *reinterpret_cast<CardTable*>(shadow_ + kCards);
        cards.rebase(left);
        const uint8_t* at = reinterpret_cast<const uint8_t*>(&left);
        kitBytes([&](size_t from, size_t to) { j_.absorb(from, to, at + from); });
        cards.unbase(left);
    }
    static bool ofKit(size_t from, size_t to) { return parts::ofKit(from, to); }
    void absorbKit(bool home = false) {   // (`home`: the knobs the song holds are home already)
        kitBytes([&](size_t from, size_t to) { if (home) j_.absorb(from, to); else owned(from, to, Look::Absorb); });
    }
    template <class Fn>
    static void kitBytes(Fn&& absorbs) {
        // (not what a kit leaves with the lane: its mute, its MIDI channel and note)
        constexpr size_t kMute = offsetof(Sound, mute), kAfter = offsetof(Sound, midiNote) + sizeof(Sound::midiNote);
        static_assert(kMute < offsetof(Sound, midiCh) && offsetof(Sound, midiCh) < kAfter && kAfter - kMute == 3, "the lane's own three, side by side");   // count-ok: three bytes
        for (int i = 0; i < cap::kLanes; ++i) {
            const size_t at = parts::soundAt(i);
            absorbs(at, at + kMute);
            absorbs(at + kAfter, at + sizeof(Sound));
        }
        absorbs(offsetof(Project, fx), offsetof(Project, fx) + sizeof(Project::fx));
        absorbs(offsetof(Project, kit), offsetof(Project, kit) + sizeof(Project::kit));
    }
    // One gesture back or forth, on the sounds it was made on.
    void whole(bool again) {
        step(again, 0);
        rest([](auto&& back) { back(); });
    }
    void step(bool again, uint32_t later) {
        const auto go = [&] { turn(!again, later); };
        const Tag& t = again ? j_.redoTag() : j_.undoTag();
        const uint32_t kit = t.kit;
        if (kit == tp_.songKit.epoch() || t.kind == Kind::Song) { go(); return; }
        tp_.cards.unbase(pj_);
        takeKitPart(pj_, *aside_);
        const bool own = kit == 0;
        if (own) {
            putKitPart(pj_, *tp_.songKit.home);
            tp_.cards.rebase(pj_);
        }
        absorbKit(true);   // (the journal keeps what the shadow has as the way forward: these sounds, not the ones aside)
        absorbCards();
        go();
        level();
        if (own) {
            tp_.cards.unbase(pj_);
            takeKitPart(pj_, *tp_.songKit.home);
        }
        putKitPart(pj_, *aside_);
        tp_.cards.rebase(pj_);
        absorbKit(true);
        absorbCards();
    }
    void absorbCards() { j_.absorb(kCards, kBeside); }
    uint32_t stamp() const { return tp_.landed * 256u + tp_.cards.moved; }
    void lookOn(size_t budget) {
        size_t skip = at_;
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
        if (stamp() != seenAt_) return;
        wide_ = lateLook_ = false;
        cardsOn_ = cardGrounds();
    }
    // A knob the song holds is taken for what the project has: its home, with what the cards add there. So a card that lands on it is in the card's gesture.
    // It is compared, a late look (`rest`) or not, or absorbed.
    enum class Look : uint8_t { Hot, Rest, Absorb };
    void owned(size_t from, size_t to, Look look) {
        const KnobLog& log = tp_.knobs;
        while (from < to) {
            size_t end = to;   // up to the next held value, or, on one, to its end
            HeldKnob h{};
            for (int i = 0; i < log.n; ++i) {
                const HeldKnob& k = log.k[i];
                if (k.off + k.wide <= from || k.off >= end || valueAt(heldAt(pj_, k), k.wide) != k.last) continue;
                h = k;
                end = k.off > from ? k.off : from;
            }
            alignas(int16_t) uint8_t own[sizeof(int16_t)];
            const uint8_t* as = nullptr;
            if (end == from) {
                putAt(own, h.wide, app::atHome(pj_, h, tp_.cards));
                as = own + (from - h.off);
                end = h.off + h.wide < to ? h.off + h.wide : to;
            }
            if (look == Look::Absorb) j_.absorb(from, end, as);
            else compare(from, end, look == Look::Rest, as);
            from = end;
        }
    }
    void take(size_t from, size_t to, bool rest) { owned(from, to, rest ? Look::Rest : Look::Hot); }
    void compare(size_t from, size_t to, bool rest, const uint8_t* as) {   // `as`: what the bytes are to be taken for (null: what they are)
        if (!own_ && !j_.open()) {   // it follows from the last gesture: it goes back with that one
            if (j_.undos() && j_.undoTag().kit != tp_.songKit.epoch()) absorbKit();   // (what a card's ramp does to other sounds than that one's)
            if (j_.same(from, to, as)) return;
            if (!j_.reopen()) { if (!as) j_.absorb(from, to); return; }
            j_.take(from, to, tag_, as);
            j_.close();
            return;
        }
        if (j_.take(from, to, tag_, as) && rest && lateLook_) ++late_;
    }

    void spend(int slot) {   // the deletes from `slot` (-1: every one) can no longer be taken back
        for (int i = 0; i < j_.undos(); ++i) {
            Tag& t = j_.undoTagAt(i);
            if (t.kind == Kind::Delete && (slot < 0 || t.slot == slot)) t.kind = Kind::Spent;
        }
    }

    Project& pj_;
    Transport& tp_;
    EngineControl& engine_;
    Journal j_;
    Tag tag_;                          // the gesture's, given to the journal when a change of it is found
    Str<cap::kUndoName> landing_, with_;   // (with_: what landed inside the gesture going on, named with it)
    bool landingWide_ = false;
    bool own_ = false;                 // what is found is the open gesture's (false: it follows from the last one)
    bool wide_ = false, restDue_ = false, lateLook_ = false;
    int postedAt_ = -1;   // the gestures there were when a change was last posted
    uint32_t opens_ = 0, postedIn_ = 0;
    uint32_t run_ = 0, lastAt_ = 0, seenLanded_ = 0, seenAt_ = 0;
    uint8_t seenMoved_ = 0, seenSong_ = 0;
    static constexpr uint32_t kNoKit = ~0u;   // Tag::kit: a gesture whose change of the sounds is not in the journal
    uint32_t seenKit_ = 0;
    bool landsBare_ = false;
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
