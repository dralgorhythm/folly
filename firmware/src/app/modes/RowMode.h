#ifndef __APP_MODES_ROWMODE_H
#define __APP_MODES_ROWMODE_H

#include <memory>

#include "app/NextPart.h"
#include "app/Print.h"
#include "app/RowEdit.h"
#include "app/modes/ModeController.h"

namespace app {

// ROW (design 13.1; release review B1): the song, a face of the DECK key. The project's row (app/Row.h) as a list: + and − pick a slot, the
// knobs GROUND and TIMES act on it and LOOP on the row, OK puts a copy of the slot in after it (the first slot is the Ground on show),
// CLEAR takes it out. Bottom row, on the picked slot's Ground: BARS (its length; while it plays, the wrap
// stays a bar line and no step is erased) and TEMPO, SONG or OWN (OWN: the Ground keeps the tempo and swing heard now as its own, and HOME's
// TEMPO and SWING then turn that Ground only; SONG: it follows the project again). Stopped, L held and a lane key types that Ground into the slot and moves on (Ui::rowKey). PLAY pressed here
// plays the row from the slot under the cursor, or from the first slot typed if no other was picked since (Ui::start). The fourth knob, past its first entries, picks a Starter and SHIFT + OK deals it onto the slot's Ground
// (app/Starters.h dealStarter without the kit: the Ground only; the sounds, the hand, the key and the scale stay).
// The knob's first entries are the next parts of the song (app/NextPart.h): dealt, one is made from the picked slot's Ground into the next empty
// Ground, with a slot of its own after the picked one. While the part made last is picked, untouched, the next one is made from the Ground it came
// from, so a song grows from one Ground; the same part asked for again is another take.
// CHANGES, the face after it, is the same page with BARS and TEMPO given over to one of the slot's changes: CHANGE picks it (first to last; all
// the way left: none), WHEN moves it, a step a click, and CLEAR takes it out and never the slot (app/RowEdit.h). A knob's recorded moves in the
// slot are one of them: LANE 6 WET, WHEN it starts.
// Nine dots + the dot keeps what all ten lanes just played, luck, Worlds and fills with it, as the next empty Ground (keepThat), from any page.
// The last knob picks a Round and here SHIFT + PRINT deals it: the whole song, shuffled (app/Round.h). While anything plays it starts on the next bar line, and UNDO brings
// back what played, on the next one.
// gfx/pages/Row.cpp draws it as a paper roll, a punched sheet a slot.
class RowMode final : public ModeController {
   public:
    enum Tag : int16_t { SlotGround = B::Mode, SlotTimes, RowLoop, StarterPick, RoundPick, GroundBars, GroundPace, ChangePick, ChangeWhen, SlotKit };

    explicit RowMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == StarterPick || b.id == SlotKit; }
    bool key(Key k) override;
    void keepThat();                // nine dots + the dot, on every page: what every lane just played, as the next empty Ground (the song is left alone)
    int round() const;              // the Round the song is, as it was dealt; 0: it is none, or has been edited since

    // What NEXT PART, STARTER or ROUND would deal, from a turn of it until it is dealt, another knob or key takes over, or kShowMs: the project as it would
    // be, for the page to draw faint. Null: none. `ground`: the Ground a Starter would make, -1 for a Round.
    int roundPick() const { return round_; }
    static constexpr uint32_t kShowMs = 5000;
    const Project* wouldBe(int* ground = nullptr) const;
    bool lapsed();   // (every pass) true once, when it goes by itself

    const char* wouldPart(int* from) const;   // the part it shows, and the Ground that part is made from; null: it shows none
    int wouldSlot() const { return cursor() + (shows_ == Shows::Part ? 1 : 0); }   // the slot wouldBe() picks
    int cursor() const;             // the slot picked, inside the row (0 for an empty row)
    RowItem picked() const;         // the change picked in it (app/RowEdit.h); at -1: none
    int playSlot() const;           // the slot PLAY starts the song on
    int playFrom();                 // PLAY: that slot, and the cursor goes there
    void songLoaded() { cursor_ = 0; typed_ = -1; pick_ = 0; made_ = from_ = -1; }   // another song: from its first slot
    void showChanges(bool on);      // the face: CHANGES, or SONG
    // A new part of the song. roomForPart: the Ground it can go in, one that plays nothing and no slot rests on; -1 when there is none or the song is full,
    // and then it has said so. addPart writes it there and gives it a slot after the picked one, which is then the slot picked (an empty song starts with
    // the Ground on show). `name`: what UNDO calls it. One gesture: one UNDO takes back the Ground and its slot.
    int roomForPart();
    void putGround(int ground, const Ground& made, const char* name);
    void addPart(int ground, const Ground& made, const char* name);
    int writeGround(int ground);    // which slot it wrote, -1 none (the song is full): the slot under the cursor plays `ground` (an empty row, or the cursor past its end: a new slot), and the cursor moves on

   private:
    bool insert(int at, const RowSlot& as);
    int ground() const;   // the Ground the bottom knobs act on: the picked slot's, or the one on show when the song has no slot
    void deal();   // SHIFT + OK: the Starter under the knob makes the picked slot's Ground (an empty row: the Ground on show)
    void dealPart();    // SHIFT + OK, on one of the knob's first entries
    void dealRound();   // SHIFT + PRINT
    bool onPart() const { return starter_ < kNextParts; }
    int partOf(const Project& pj) const;   // the Ground the next part is made from
    int emptyGround() const;               // the one it can go in, -1 none
    int makeNext(Project& pj, int from, int to) const;   // the part under the knob, and which take of it: another than the last one dealt. -1: nothing plays there
    enum class Shows : uint8_t { Nothing, Starter, Part, Round };
    void show(Shows what);
    Panel& p_;
    const std::unique_ptr<Project> would_{new Project};   // (on the SDRAM heap, at start-up)
    PrintPlan plan_;    // keepThat's (the panel lives in SDRAM: not on the stack)
    Shows shows_ = Shows::Nothing;
    uint32_t showAt_ = 0;
    uint8_t cursor_ = 0;
    int8_t typed_ = -1;       // the first slot typed since a slot was picked by hand or the song was played; -1 none
    bool changes_ = false;
    bool held_ = false;       // C has a slot
    RowSlot heldSlot_{};
    uint16_t pick_ = 0;       // which of the slot's changes, from 1; 0 none. Counted in slot pickSlot_: on another slot there is none
    uint8_t pickSlot_ = 0;
    uint8_t starter_ = 0;            // what the fourth knob is on: a next part (NextPart), which it rests on, then the Starters (app/Starters.h kStarters)
    int8_t made_ = -1, from_ = -1;   // the part dealt last: its Ground, the one it was made from,
    uint8_t part_ = 0, take_ = 0;    // which part and which take of it,
    uint32_t madeMark_ = 0;          // and what it was then
    uint8_t round_ = 1;     // the Round under the ROUND knob
    uint8_t dealt_ = 0;     // the last one dealt, and the song it made (app::rowMark)
    uint32_t mark_ = 0;
};

}  // namespace app

#endif
