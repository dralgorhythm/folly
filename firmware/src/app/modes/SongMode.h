#ifndef __APP_MODES_SONGMODE_H
#define __APP_MODES_SONGMODE_H

#include "app/modes/ModeController.h"

namespace app {

// SONG: the rows of the song on show, one row selected. The selected row is its view-state; the song itself (Project::songs, Transport::songIdx) is the
// project's. Its keys edit the rows: ADD adds one after the selected, CLEAR removes it, OK plays from it, UP/DOWN move through them, C and P copy and paste the song.
class SongMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { SongSel = B::Mode, SongRowB, SongEnd, SongLen, SongTime };

    explicit SongMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int row() const { return row_; }
    void reset() { row_ = 0; }   // a song that has arrived (a project loaded, an undo, another song picked)
    void fix();                  // the row inside the song as it is now: a song may have lost rows

   private:
    void move(int dir);
    void okKey();
    void addKey();
    void clearKey();
    void pasteKey();

    Panel& p_;
    int row_ = 0;
};

}  // namespace app

#endif
