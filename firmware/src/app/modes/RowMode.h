#ifndef __APP_MODES_ROWMODE_H
#define __APP_MODES_ROWMODE_H

#include <memory>

#include "app/NextPart.h"
#include "app/Print.h"
#include "app/RowEdit.h"
#include "app/modes/ModeController.h"

namespace app {

// ROW (design 13.1; release review B1): the song, the page SONG. The project's row (app/Row.h) as a list: ◁ and ▷ pick a slot, the
// knobs GROUND and TIMES act on it and LOOP on the row, OK puts a copy of the slot in after it (the first slot is the Ground on show),
// CLEAR takes it out. Bottom row, on the picked slot's Ground: BARS (its length; while it plays, the wrap
// stays a bar line and no step is erased) and TEMPO, SONG or OWN (OWN: the Ground keeps the tempo and swing heard now as its own, and HOME's
// TEMPO and SWING then turn that Ground only; SONG: it follows the project again). Stopped, L held and a lane key types that Ground into the slot and moves on (Ui::rowKey). PLAY pressed here
// plays the row from the slot under the cursor, or from the first slot typed if no other was picked since (Ui::start). The fourth knob, past its first entries, picks a Starter and OK deals it onto the slot's Ground
// (app/Starters.h dealStarter without the kit: the Ground only; the sounds, the hand, the key and the scale stay).
// The knob's first entries are the next parts of the song (app/NextPart.h): dealt, one is made from the picked slot's Ground into the next empty
// Ground, with a slot of its own after the picked one. While the part made last is picked, untouched, the next one is made from the Ground it came
// from, so a song grows from one Ground; the same part asked for again is another take.
// CHANGES, with the knob key held or tapped, is the same page with BARS and TEMPO given over to one of the slot's changes: CHANGE picks it (first to last; all
// the way left: none), WHEN moves it, a step a click, and CLEAR takes it out and never the slot (app/RowEdit.h). A knob's recorded moves in the
// slot are one of them: LANE 6 WET, WHEN it starts.
// Nine dots + the dot keeps what all ten lanes just played, luck, Worlds and fills with it, as the next empty Ground (keepThat), from any page.
// The last knob picks a Round and OK deals it: the whole song, shuffled (app/Round.h). While anything plays it starts on the next bar line, and UNDO brings
// back what played, on the next one.
// gfx/pages/Row.cpp draws it as a paper roll, a punched sheet a slot.
class RowMode final : public ModeController {
   public:
    enum Tag : int16_t { SlotGround = B::Mode, SlotTimes, RowLoop, StarterPick, RoundPick, GroundBars, GroundPace, ChangePick, ChangeWhen, SlotKit };

    explicit RowMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == StarterPick || b.id == SlotKit; }
    bool key(Key k) override;
    void keepThat();                // what all lanes just played becomes the next empty Ground
    int round() const;              // the Round the song is, as dealt; 0: none, or edited since

    // What NEXT PART, STARTER or ROUND would deal, from a turn of it until it is dealt or another knob or key takes over: the project as it would
    // be, for the page to draw faint. Null: none. `ground`: the Ground a Starter would make, -1 for a Round.
    int roundPick() const { return round_; }
    const Project* wouldBe(int* ground = nullptr) const;

    const char* wouldPart(int* from) const;   // `from`: the Ground it is made from; null: it shows none
    int wouldSlot() const { return cursor() + (shows_ == Shows::Part ? 1 : 0); }
    int cursor() const;             // inside the row (0 for an empty row)
    RowItem picked() const;         // at -1: none
    int playSlot() const;
    int playFrom();                 // the cursor goes to playSlot()
    void songLoaded() { cursor_ = 0; typed_ = -1; pick_ = 0; made_ = from_ = -1; }
    void showChanges(bool on);
    // roomForPart: an empty Ground no slot rests on; -1, and it has said so, when there is none or the song is full. addPart writes it there with a slot after
    // the picked one, and picks that. `name`: what UNDO calls it; one UNDO takes back the Ground and its slot.
    int roomForPart();
    void putGround(int ground, const Ground& made, const char* name);
    void addPart(int ground, const Ground& made, const char* name);
    int writeGround(int ground);    // the slot under the cursor plays `ground` (past the end: a new slot), and the cursor moves on. Returns the slot, -1: the song is full

   private:
    bool insert(int at, const RowSlot& as);
    int ground() const;   // the picked slot's, or the one on show when the song has no slot
    void deal();   // OK: the Starter under the knob makes the picked slot's Ground (an empty row: the Ground on show)
    void dealPart();    // OK, on one of the knob's first entries
    void dealRound();   // OK, once ROUND has turned
    bool onPart() const { return starter_ < kNextParts; }
    int partOf(const Project& pj) const;
    int emptyGround() const;               // -1: none
    int makeNext(Project& pj, int from, int to) const;   // returns the take, another than the last one dealt; -1: nothing plays there
    enum class Shows : uint8_t { Nothing, Starter, Part, Round };
    void show(Shows what);
    Panel& p_;
    const std::unique_ptr<Project> would_{new Project};   // on the SDRAM heap, at start-up
    PrintPlan plan_;   // keepThat's; the panel lives in SDRAM: not on the stack
    Shows shows_ = Shows::Nothing, asked_ = Shows::Nothing;   // what is drawn; what three bars deals
    uint8_t cursor_ = 0;
    int8_t typed_ = -1;       // the first since one was picked by hand or the song was played; -1: none
    bool changes_ = false;
    bool held_ = false;       // C has a slot
    RowSlot heldSlot_{};
    uint16_t pick_ = 0;       // from 1, in slot pickSlot_ only; 0: none
    uint8_t pickSlot_ = 0;
    uint8_t starter_ = 0;            // a NextPart, then the Starters (kStarters)
    int8_t made_ = -1, from_ = -1;   // the part dealt last, and the Ground it was made from
    uint8_t part_ = 0, take_ = 0;    // which part and take
    uint32_t madeMark_ = 0;          // its groundMark then
    uint8_t round_ = 1;
    uint8_t dealt_ = 0;     // and the song it made (app::rowMark)
    uint32_t mark_ = 0;
};

}  // namespace app

#endif
