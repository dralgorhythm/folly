#ifndef __APP_MODES_ROWMODE_H
#define __APP_MODES_ROWMODE_H

#include <memory>

#include "app/NextPart.h"
#include "app/Print.h"
#include "app/RowEdit.h"
#include "app/modes/ModeController.h"

namespace app {

// SONG, the project's row (app/Row.h) as a list of slots. BARS and TEMPO are the picked slot's Ground's; OWN keeps the
// tempo and swing heard now.
// The fourth knob picks a next part (app/NextPart.h) or a Starter; OK deals it. A part is made from the picked slot's
// Ground into the next empty one, with a slot after the picked one. While the part made last is picked, untouched, the
// next comes from the Ground that one came from. A Starter replaces the slot's Ground only.
// With the knob key, MOVE stands in for GROUND (RowSlot::move), CHANGE and WHEN for BARS and TEMPO (app/RowEdit.h);
// CLEAR there never takes the slot. The last knob picks a Round (app/Round.h) and OK deals it: while anything plays it
// starts on the next bar line.
class RowMode final : public ModeController {
   public:
    enum Tag : int16_t {
        SlotGround = B::Mode,
        SlotMove,
        SlotTimes,
        RowLoop,
        StarterPick,
        RoundPick,
        GroundBars,
        GroundPace,
        ChangePick,
        ChangeWhen,
        SlotKit
    };

    explicit RowMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == StarterPick || b.id == SlotKit; }
    bool key(Key k) override;
    void keepThat();   // what all lanes just played becomes the next empty Ground
    int round() const;   // the Round the song is, as dealt; 0: none, or edited since

    // What a deal would make, drawn faint for kShowMs. Null: none. `ground`: the Ground a Starter would make, -1 for a
    // Round.
    int roundPick() const { return round_; }
    const Project* wouldBe(int* ground = nullptr) const;

    const char* wouldPart(int* from) const;   // `from`: the Ground it is made from; null: it shows none
    int wouldSlot() const { return cursor() + (shows_ == Shows::Part ? 1 : 0); }
    int cursor() const;
    RowItem picked() const;   // at -1: none
    int playSlot() const;
    int playFrom();
    void songLoaded() {
        cursor_ = 0;
        typed_ = -1;
        pick_ = 0;
        made_ = from_ = -1;
    }
    void showChanges(bool on);
    // roomForPart: an empty Ground no slot uses, or -1, and it has said why. addPart writes it there with a slot after
    // the picked one. `name`: what UNDO calls it; one UNDO takes back both.
    int roomForPart();
    void putGround(int ground, const Ground& made, const char* name);
    void addPart(int ground, const Ground& made, const char* name);
    // the slot under the cursor plays `ground` (past the end: a new slot), and the cursor moves on. -1: the song is
    // full
    int writeGround(int ground);

   private:
    bool insert(int at, const RowSlot& as);
    int ground() const;   // the picked slot's, or the one on show
    void deal();
    void dealPart();
    void dealRound();
    bool onPart() const { return starter_ < kNextParts; }
    int partOf(const Project& pj) const;
    int emptyGround() const;   // -1: none
    // the take, another than the last one dealt; -1: nothing plays there
    int makeNext(Project& pj, int from, int to) const;
    enum class Shows : uint8_t { Nothing, Starter, Part, Round };
    void show(Shows what);
    Panel& p_;
    const std::unique_ptr<Project> would_{new Project};   // on the SDRAM heap, at start-up
    PrintPlan plan_;   // keepThat's; the panel lives in SDRAM: not on the stack
    Shows shows_ = Shows::Nothing, asked_ = Shows::Nothing;   // what is drawn; what three bars deals
    uint8_t cursor_ = 0;
    int8_t typed_ = -1;   // the first typed since one was picked by hand; -1: none
    bool changes_ = false;
    bool held_ = false;   // C has a slot
    RowSlot heldSlot_{};
    uint16_t pick_ = 0;   // from 1, in slot pickSlot_ only; 0: none
    uint8_t pickSlot_ = 0;
    uint8_t starter_ = 0;   // a NextPart, then the Starters (kStarters)
    int8_t made_ = -1, from_ = -1;   // the part dealt last, and the Ground it was made from
    uint8_t part_ = 0, take_ = 0;
    uint32_t madeMark_ = 0;   // its groundMark then
    uint8_t round_ = 1;
    uint8_t dealt_ = 0;   // the Round dealt; mark_: the song it made (app::rowMark)
    uint32_t mark_ = 0;
};

}   // namespace app

#endif
