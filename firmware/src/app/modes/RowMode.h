#ifndef __APP_MODES_ROWMODE_H
#define __APP_MODES_ROWMODE_H

#include <memory>

#include "app/NextPart.h"
#include "app/Print.h"
#include "app/RowEdit.h"
#include "app/modes/ModeController.h"

namespace app {

// The song, a face of the DECK key: the project's row (app/Row.h) as a list of slots. BARS and TEMPO are the picked slot's Ground's: BARS while it plays keeps
// the wrap on a bar line and erases no step; OWN keeps the tempo and swing heard now, and HOME's TEMPO and SWING then turn that Ground only.
// The fourth knob: first the next parts of the song (app/NextPart.h), then the Starters; SHIFT + OK deals it. A part is made from the picked slot's Ground
// into the next empty one, with a slot after the picked one. While the part made last is picked, untouched, the next comes from the Ground that one came
// from; the same part again is another take. A Starter replaces the slot's Ground alone; sounds, hand, key and scale stay.
// CHANGES, the next face, has CHANGE and WHEN in place of BARS and TEMPO (app/RowEdit.h); CLEAR there never takes the slot. A knob's recorded moves in the
// slot are one change. SHIFT + PRINT deals the Round under the last knob (app/Round.h): while anything plays it starts on the next bar line.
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

    // What NEXT PART, STARTER or ROUND would deal, for the page to draw faint, from a turn of the knob until it is dealt, another knob or key takes over, or
    // kShowMs. Null: none. `ground`: the Ground a Starter would make, -1 for a Round.
    int roundPick() const { return round_; }
    static constexpr uint32_t kShowMs = 5000;
    const Project* wouldBe(int* ground = nullptr) const;
    bool lapsed();   // asked every pass: true once, when it goes by itself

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
    void deal();
    void dealPart();
    void dealRound();
    bool onPart() const { return starter_ < kNextParts; }
    int partOf(const Project& pj) const;
    int emptyGround() const;               // -1: none
    int makeNext(Project& pj, int from, int to) const;   // returns the take, another than the last one dealt; -1: nothing plays there
    enum class Shows : uint8_t { Nothing, Starter, Part, Round };
    void show(Shows what);
    Panel& p_;
    const std::unique_ptr<Project> would_{new Project};   // on the SDRAM heap, at start-up
    PrintPlan plan_;   // keepThat's; the panel lives in SDRAM: not on the stack
    Shows shows_ = Shows::Nothing;
    uint32_t showAt_ = 0;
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
