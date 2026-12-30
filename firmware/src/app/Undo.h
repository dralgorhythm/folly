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

// UNDO and REDO. Main loop only; in SDRAM with the Ui. Each press or turn opens a gesture (`begin`); what is then found
// changed in the project is that gesture's. A panel edit is compared kSlice bytes a main-loop pass, so the audio
// interrupt keeps its cache; the rest once the hands have rested, or at once for `wide`.
// The interrupt writes the project too: Transport::landed is a gesture of its own, CardTable::moved goes back with what
// came before.
// A TEMP hold is one gesture, compared once its values are home; a pedal's, with its values at home, under AudioHold. A
// song's kit replacing the sounds is no gesture. No file on the card is touched: a deleted song goes back only to a
// slot still empty.
namespace app {

struct Beside {
    int16_t loaded[kSounds] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // the preset each last loaded in BROWSE
    uint32_t mark = 0;   // projectMark as last loaded, dealt or saved
    uint32_t notes = 0;   // notesMark of the firmware's tape it came from; 0: not looked up
    int32_t ground = 0;
    // Where the song came from; below 0: the firmware's own (kDemoRow, kNewRow and on). Must stay one byte: the journal
    // keeps only changed bytes, so REDO would bring back part of a longer number.
    int8_t slot = kNoSlot;
    uint8_t tape = 0;   // CardSlots::tape of it then
    bool apart = false;   // the tape now has another song: never written over
    static_assert(kNoSlot >= INT8_MIN && kFileRow > kNoSlot && kFileRow < kDemoRow,
                  "the firmware's rows fit, and none of them is kNoSlot");
};

class Undo {
   public:
    // Song: another project came in. Delete: `gone` has slot `slot`'s file. Spent: a delete that can't be taken back.
    enum class Kind : uint8_t { Edit, Song, Delete, Spent };
    struct Tag {
        Kind kind = Kind::Edit;
        uint8_t slot = 0;
        int8_t made = -1, madeFrom = -1;   // it made this Ground, from that one
        uint32_t at = 0;   // last added to, ms
        uint32_t opened = 0;   // a count, not a time
        uint32_t from = 0, landed = 0;   // Transport::landed: its own are after `from`, up to `landed`
        RowNext was = RowNext::None;   // with `song`: what played before; its slot or Ground
        uint8_t wasAt = 0;
        bool song = false;
        uint32_t kit = 0;   // SongKitLog::epoch; 0: the player's own sounds
        Str<cap::kUndoName> name;
    };

    Undo(Project& pj, Transport& tp, EngineControl& engine)
        : pj_(pj), tp_(tp), engine_(engine), gone_(new Project), aside_(new Kit) {
        start();
    }
    Undo(const Undo&) = delete;
    Undo& operator=(const Undo&) = delete;

    Beside beside;

    void start() {
        const Journal::Part parts[] = {
            {&pj_, sizeof(Project)}, {&tp_.cards, sizeof(CardTable)}, {&beside, sizeof(Beside)}};
        j_.init(parts, 3, shadow_, ring_, sizeof(ring_));
        j_.cells(parts::kGroundsAt, sizeof(Ground), kGrounds);
        j_.watch(kCards, kBeside);
        seen();
        seenKit_ = tp_.songKit.moved;
        kitWas_ = tp_.songKit.on != 0;
        landsBare_ = onKit_ = kitIn_ = false;
        at_ = kDone;
        restDue_ = false;
        run_ = 0;
    }

    // ---- record
    // Call before an input acts. The same `run` (not 0) within `window` ms goes on with the same gesture.
    static constexpr uint32_t kRunMs = 1000, kNoEnd = 0xffffffffu;
    // callers may use the bits above 8
    enum Run : uint32_t { kRunNone, kRunClear, kRunTake, kRunMidi, kRunPick, kRunHold, kRunKnob = 1u << 31 };
    void begin(uint32_t now, uint32_t run = 0, uint32_t window = kRunMs) {
        const bool soon = window == kNoEnd || now - lastAt_ < window, off = away();
        lastAt_ = now;
        restDue_ = true;
        tag_.at = now;
        if (!off) kitSeen();   // before the change: it is no part of the kit's coming or going
        const bool goesOn = soon && run && run == run_ && own_ && tag_.kit != kNoKit;
        if (goesOn && j_.open()) j_.undoTag().at = now;
        if (off) return;
        if (!goesOn) {
            follow();
            finish();
            if (!resumes(run)) open(run);
        }
        at_ = 0;
    }
    void madeGround(int to, int from) {
        tag_.made = (int8_t)to;
        tag_.madeFrom = (int8_t)from;
        if (own_ && j_.open()) j_.undoTag() = tag_;
    }
    // The name in UNDONE: @. `wide`: it changes more than the sounds, the effects and the Ground on show.
    // What the gesture is called, in UNDONE: @. `wide`: it changes more than the sounds, the effects and the Ground on
    // show.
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
    // `was`, `at`: what played. Call before name().
    void songFrom(RowNext was, int at) {
        tag_.song = true;
        tag_.was = was;
        tag_.wasAt = (uint8_t)at;
    }
    void wide() { wide_ = true; }
    void more() {
        if (own_ && !away()) at_ = 0;
    }
    // Names a posted change's gesture for when it lands. `many`: the name for several of its kind on one line.
    void lands(const char* what, bool wide = false, const char* many = nullptr) {
        landing_.clear();
        landing_.add(what);
        landingWide_ = landingWide_ || wide;
        if (!tp_.playing) noneWait();   // stopped, it lands at once
        else {
            alike_ = many && (!posted_ || many_ == many) ? (uint8_t)(alike_ + 1) : 0;
            many_ = many;
            ++posted_;
        }
        posts();
    }
    // One was called off or the song stopped: the next landing gets the plain name.
    void noneWait() {
        alike_ = posted_ = 0;
        many_ = nullptr;
    }
    bool alike(uint32_t n) const { return n > 1 && many_ && alike_ == n && posted_ == n; }
    void manyName(uint32_t n) {
        tag_.name.clear();
        tag_.name.num((int)n).ch(' ').add(many_);
    }
    // call when something waits for its line from this press on
    void posts() {
        postedAt_ = j_.undos();
        postedIn_ = opens_;
    }
    // After ready(): is the last gesture the rest of the press that posted the newest change?
    bool besidePost() const { return j_.undos() && j_.undos() == postedAt_ + 1 && j_.undoTag().opened == postedIn_; }
    uint32_t opened() const { return opens_; }
    // Call before the main loop changes what only follows from what is there (a cut made again): no gesture.
    void follows() {
        if (away()) {
            restDue_ = true;
            return;
        }
        landIf();   // the landing it follows from is a gesture first
        wide_ = true;
        if (own_ && j_.redos()) finish();
        wide_ = true;
        at_ = 0;
    }

    // Call after follows(), once the main loop has written `what`. With a redo waiting it joins no gesture, which would
    // end the redo. `over`: it replaced another sample's, which a redo may play: an ordinary change, unless the redo is
    // a song (it brings its own cuts).
    template <class T>
    void workedOut(const T& what, bool over = false) {
        const size_t at = (size_t)((const uint8_t*)&what - (const uint8_t*)&pj_);
        if (!j_.redos() || (over && j_.redoTag().kind != Kind::Song)) return;
        j_.absorb(at, at + sizeof(T));
        settled();
    }

    void tick(uint32_t now);   // call every pass
    void finish();
    // As the last gesture left it (after begin(): before this one).
    const Project& before() const { return *reinterpret_cast<const Project*>(shadow_); }

    // The TEMP key is held, or what it moved is not home yet.
    bool away() const { return songTurns_ || tempByHand(tp_.temp) || tempPending(tp_.temp) || tp_.temp.gliding; }

    // A song change undone or redone on a bar line (app/SongSwap.h), after ready(): nothing is compared until the songs
    // have changed places. The caller must then call swapped(), and undo() or redo() next, with no hold.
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

    // Call after that undo or redo: restores what the journal has where the song that came back holds a late kit or
    // touch.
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

    // No gesture: the name the song got by itself.
    void named() {
        j_.absorb(offsetof(Project, name), offsetof(Project, name) + sizeof(Project::name));
        settled();
    }
    // No gesture: the song's name and loudness survive any undo, and a song deleted from that slot can't come back over
    // it.
    void saved(int slot) {
        spend(slot);
        named();
        j_.absorb(offsetof(Project, loud), offsetof(Project, loud) + sizeof(Project::loud));
        settled();
    }
    // `song` has just left on a bar line: the name it got as it went comes back with it.
    void left(const Project& song) {   // call before `beside` is the next song's
        memcpy(shadow_ + offsetof(Project, name), song.name, sizeof(song.name));
        settled();
    }
    // `copy` null: it could not be read, so there is no way back
    void deleted(const char* what, int slot, const Project* copy) {
        if (!copy) {
            settled();
            return;
        }
        spend(-1);
        *gone_ = *copy;
        name(what, false, Kind::Delete, slot);
        j_.mark(tag_);
    }
    const Project& gone() const { return *gone_; }
    void spend(int slot) {   // -1: all
        for (int i = 0; i < j_.undos(); ++i) {
            Tag& t = j_.undoTagAt(i);
            if (t.kind == Kind::Delete && (slot < 0 || t.slot == slot)) t.kind = Kind::Spent;
        }
    }

    // Call before the song in memory goes for another, with nothing away.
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

    // Call ready() first (may read all of the project), then hold the audio, and call undo or redo only if still().
    bool still() const { return tp_.landed == seenLanded_ && tp_.cards.moved == seenMoved_; }
    void ready();
    const Tag* top() const {   // null: none
        for (int i = j_.undos() - 1; i >= 0; --i)
            if (j_.undoTagAt(i).kind != Kind::Spent) return &j_.undoTagAt(i);
        return nullptr;
    }
    const Tag* next() const { return j_.redos() ? &j_.redoTag() : nullptr; }
    int undos() const { return j_.undos(); }
    uint32_t newest() const { return j_.undos() ? j_.undoTag().opened : 0; }   // names what UNDO takes back next
    int redos() const { return j_.redos(); }
    size_t used() const { return j_.used(); }
    // `later`: Grounds nothing reads now, a bit each, left for `rest`, which the caller must call straight after.
    void undo() {
        undo(0);
        rest([](auto&& back) { back(); });
    }
    void redo() {
        redo(0);
        rest([](auto&& back) { back(); });
    }
    void redone(uint32_t now) {
        if (j_.undos()) j_.undoTag().at = now;
    }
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

    // What the panel writes to `beside` straight after an undo is no gesture.
    void settled() { j_.absorb(kBeside, kAllBytes); }

    // For tests: changes found late; their action must say `wide`.
    int late() const { return late_; }

   private:
    // Not a kit's: what it leaves with the lane (LaneWired), [kMute, kAfter) and from kOut on.
    static constexpr size_t kMute = offsetof(Sound, mute), kAfter = offsetof(Sound, midiNote) + sizeof(Sound::midiNote),
                            kOut = offsetof(Sound, out);
    struct InKit {   // where a kit's bytes of the project are in a Kit
        static size_t at(size_t at, size_t& end) {
            static_assert(offsetof(Kit, mixMovers) - offsetof(Kit, fx) == parts::kMixMovers - parts::kFx,
                          "one piece in both");
            constexpr size_t kKit = offsetof(Project, kit);
            if (at >= parts::kFxTo && end <= kKit) return kNotLent;   // most runs, and the audio waits
            const auto cut = [&](size_t to) { end = end < to ? end : to; };
            if (at - parts::kSounds < sizeof(Project::sounds)) {
                const size_t sound = parts::soundAt((int)parts::laneOf(at)), in = at - sound;
                cut(sound + (in < kMute ? kMute : in < kAfter ? kAfter : in < kOut ? kOut : sizeof(Sound)));
                if (in >= kOut || (in >= kMute && in < kAfter)) return kNotLent;
                return offsetof(Kit, sounds) + (at - parts::kSounds);
            }
            if (at - parts::kFx < parts::kFxTo - parts::kFx) {
                cut(parts::kFxTo);
                return offsetof(Kit, fx) + (at - parts::kFx);
            }
            if (at == kKit) {
                cut(kKit + 1);
                return offsetof(Kit, kit);
            }
            cut(at < parts::kSounds ? parts::kSounds : at < parts::kFx ? parts::kFx : at < kKit ? kKit : end);
            return kNotLent;
        }
    };
    using Journal = UndoJournal<Tag, cap::kUndoGestures, InKit>;
    static_assert(std::is_trivially_copyable<Project>::value && std::is_trivially_copyable<CardTable>::value &&
                      std::is_trivially_copyable<Beside>::value,
                  "an undo is a byte copy");
    static constexpr size_t kCards = sizeof(Project), kBeside = kCards + sizeof(CardTable),
                            kAllBytes = kBeside + sizeof(Beside);
    static_assert(cap::kUndoRing >= kAllBytes + kAllBytes / 4, "a song that replaces another is one gesture");
    static constexpr uint32_t kRestMs = 600;
    static constexpr size_t kSlice = 4096, kAll = ~(size_t)0, kDone = ~(size_t)0;

    void keep(uint32_t which, bool others);
    void level();
    void turn(bool back, uint32_t later);
    struct Ids {
        uint16_t id[kTableSlots];
        explicit Ids(const CardTable& c) {
            for (int s = 0; s < kTableSlots; ++s) id[s] = c.idAt((CardSlot)s);
        }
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
    void landIf() {
        if (tp_.landed != seenLanded_) land();
    }
    void land();
    void follow();

    // In the order they are looked at; a panel edit lands in the first kHot. Left out: what the device works out itself
    // (idle, ampHeld, the loop fits) and the card table's counters.
    static constexpr int kTable = 4, kFar = kTable + kTableSlots + 1, kHot = kFar + 2 * kTableSlots + 1,
                         kRanges = kHot + 2;
    void range(int i, size_t& from, size_t& to) const;
    uint32_t cardGrounds() const;
    void look(size_t budget);
    // The interrupt may be setting held knobs: read their list and values together, under AudioHold.
    bool moving() const { return tp_.temp.held || tp_.knobs.n || (tp_.songPlaying && pj_.moves.n); }
    template <class Fn>
    void atHome(Fn&& fn) {   // with a pedal's values put home
        if (!moving()) {
            fn();
            return;
        }
        const AudioHold hold(engine_);
        const PedalHome home(pj_, tp_.temp, tp_.pat < kGrounds ? tp_.pat : 0);
        fn();
    }
    void lookAt(size_t budget);
    // The song's kit came or went: absorbs the sounds and effects, in no gesture.
    DBOY_COLD void songKit();
    void kitSeen();
    // The song that came plays on its first slot's kit: its own sounds, waiting at home, go in the gesture.
    DBOY_COLD void songOnOwn();
    DBOY_COLD void restOnOwn();
    DBOY_COLD void takeOwn(const Kit* own);   // the player's own sounds; null: they are in the project
    DBOY_COLD void takeCards();
    void leftAsOwn(Project& left);
    CardTable& shadowCards() { return *reinterpret_cast<CardTable*>(shadow_ + kCards); }
    DBOY_COLD void cardsOnOwn();
    template <class Fn>
    void cardTable(Fn&& part) const {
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
        static_assert(kMute < offsetof(Sound, midiCh) && offsetof(Sound, midiCh) < kAfter && kAfter - kMute == 3,
                      "the lane's own three, side by side");
        static_assert(kOut + sizeof(LaneOut) == sizeof(Sound), "and what it sends, last");
        for (int i = 0; i < cap::kLanes; ++i) {
            const size_t at = parts::soundAt(i);
            absorbs(at, at + kMute);
            absorbs(at + kAfter, at + kOut);
        }
        absorbs(parts::kFx, parts::kFxTo);
        absorbs(offsetof(Project, kit), offsetof(Project, kit) + sizeof(Project::kit));
    }
    void whole(bool again);
    void step(bool again, uint32_t later);
    void absorbCards() { j_.absorb(kCards, kBeside); }
    uint32_t stamp() const { return tp_.landed * 256u + tp_.cards.moved; }
    void lookOn(size_t budget);
    // A knob the song holds counts as its home value plus what the cards add.
    enum class Look : uint8_t { Hot, Rest, Absorb };
    void owned(size_t from, size_t to, Look look);
    void take(size_t from, size_t to, bool rest) { owned(from, to, rest ? Look::Rest : Look::Hot); }
    void compare(size_t from, size_t to, bool rest, const uint8_t* as);
    // A sample's cut goes in whole: it may be cut again while the gesture is undone, and equal bytes would come back as
    // the new cut's.
    bool takes(size_t from, size_t to, const uint8_t* as);
    static constexpr size_t kCuts = offsetof(Project, slices), kCutsTo = kCuts + sizeof(Project::slices);
    void joins(size_t from, size_t to, const uint8_t* as);

    Project& pj_;
    Transport& tp_;
    EngineControl& engine_;
    Journal j_;
    Tag tag_;
    Str<cap::kUndoName> landing_, with_;   // with_: what landed inside the open gesture
    bool landingWide_ = false;
    const char* many_ = nullptr;
    uint8_t alike_ = 0, posted_ = 0;
    bool own_ = false;   // what is found is the open gesture's; false: the last one's
    bool wide_ = false, restDue_ = false, lateLook_ = false;
    int postedAt_ = -1;
    uint32_t opens_ = 0, postedIn_ = 0;
    uint32_t pickRun_ = 0, pickIn_ = 0;   // the last kRunPick choice, and its gesture
    uint32_t covered_ = 0;   // the last song whose name and slot are in its gesture
    uint32_t run_ = 0, lastAt_ = 0, seenLanded_ = 0, seenAt_ = 0;
    uint8_t seenMoved_ = 0, seenSong_ = 0;
    static constexpr uint32_t kNoKit = ~0u;   // Tag::kit: the journal lacks the gesture's change of the sounds
    uint32_t seenKit_ = 0;
    bool kitWas_ = false;   // a kit was on at seenKit_
    bool landsBare_ = false;
    bool onKit_ = false;   // a song came on a slot's kit: the look does songOnOwn() first
    bool kitIn_ = false;   // the journal knows the kit's sounds, not the player's own
    int ground_ = 0, late_ = 0;
    // Grounds, a bit each: what this look has besides ground_, and where the cards were at the last one
    uint32_t far_ = 0, cardsOn_ = 0;
    bool levelled_ = false;
    enum class Based : uint8_t { No, Kit, Own } based_ = Based::No;   // `level` has the cards' part to do: see step
    bool turned_ = false;   // a gesture went back and the journal is not levelled yet
    uint32_t later_ = 0;   // still to bring back
    bool songTurns_ = false;
    size_t at_ = kDone;
    const std::unique_ptr<Project> gone_;   // taken at start-up, before the heap is sealed
    const std::unique_ptr<Kit> aside_;   // the shadow of *songKit.home while a gesture on those sounds is undone
    uint32_t asideOf_ = 0;   // the epoch at which *aside_ is *songKit.home; 0: it is not
    alignas(8) uint8_t shadow_[kAllBytes];
    uint8_t ring_[cap::kUndoRing];
};

}   // namespace app

#endif
