#ifndef __APP_MODES_FINDSMODE_H
#define __APP_MODES_FINDSMODE_H

#include "app/Finds.h"

#if DBOY_FINDS
#include "app/modes/ModeController.h"

namespace app {

// FINDS (app/Finds.h) on the panel: which place is on show, which of its things is picked, and the clocks its picture goes by (gfx/pages/Finds.cpp).
// How a player gets here is not its business: it is INFO's third face for now, and whatever leads here later calls entered().
class FindsMode final : public ModeController {
   public:
    enum Tag : int16_t { Where = B::Mode, Which };

    explicit FindsMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;

    void entered(uint32_t now);
    int picked() const { return row_; }          // of kFindRows
    bool onShore() const { return shore_; }      // the way in: all the finds as lights on one shore, FIND going through every one of them
    void pick(int row) { row_ = (uint8_t)row; }
    void open(FindPlace place, uint32_t now);    // from the shore
    void play(int row, uint32_t now);            // its lane key: it moves at once
    void turnedUp(int row, uint32_t now, bool seen);   // just told: it is the one picked, and comes up on the page (not `seen`: the next time it is opened)

    // A thing's own time in seconds. Two or three things move at a time: each for kMoves in every kRound, easing in and out, one after another; and at
    // once when it turned up or its lane key was pressed. It never runs back.
    float clockOf(int row, uint32_t now) const;
    float shown(int row, uint32_t now) const;    // 0..1: coming up, since it was told
    float fresh(int row, uint32_t now) const;    // 1..0: its light on the shore, new
    bool moving(int row, uint32_t now) const;    // its picture may be another one now

   private:
    static constexpr float kRound = 20.0f, kMoves = 5.0f;   // seconds
    static constexpr uint32_t kComesMs = 600, kNewMs = 1500, kPlaysMs = 3000;
    float turns(int row, uint32_t now) const;    // seconds into its place in the round
    Panel& p_;
    uint32_t openedAt_ = 0;
    uint32_t playedAt_[kFinds] = {}, toldAt_[kFinds] = {};
    float played_[kFinds] = {};                  // what its earlier plays added to its time
    uint32_t live_ = 0, fresh_ = 0;              // a bit per row: playedAt_ and toldAt_ are set; told and its place not opened yet
    uint8_t row_ = 0;
    bool shore_ = true;
};

}  // namespace app
#endif

#endif
