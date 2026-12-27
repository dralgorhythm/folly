#ifndef __APP_MODES_PROJECTMODE_H
#define __APP_MODES_PROJECTMODE_H

#include "app/modes/ModeController.h"

namespace app {

struct LearnedSpot;
struct TempEdit;

// MEMORY, and INFO's MIDI pages (U01, design 11.3).
// MEMORY (Mode::ProjectM): DEMO, an empty song, a new one from each Starter (pack by pack: PACK goes from one to the next), the card's slots, then EXPORT; OK loads (EXPORT: starts it) and
// goes HOME, SHIFT + OK saves (from one of the firmware's own rows: to the first empty slot), CLEAR deletes.
// It opens on the song in memory; with none, on the first new song. A press that would lose work asks first (Ui::confirmed).
// INFO's two MIDI pages, behind nine dots: CABLES (app/Wires.h; KNOBS held: the rest of them, and the instrument's brightness where it can be dimmed) and LANES, what the selected lane hears and sends (LaneOut); OK, twice, has the demo play by itself (Ui::startShow). The slot on the card (Panel::slot_) is shared with the load, save
// and delete the rest of the panel does, so Ui keeps it.
class ProjectMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { ExportSong = B::Mode, ExportKindB, CardSlot, Cable, NameAt, NameChar, ScreenLight, KeyLights, PackAt, TaughtAt, TaughtKnob };
    static constexpr int kNameLen = (int)sizeof(Project::name) - 1;
    int exportSong() const;   // EXPORT's choice as it stands: kRowSong (the song), or a Ground

    explicit ProjectMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == CardSlot; }
    bool key(Key k) override;

    int taughtRow() const;   // TAUGHT's; -1: nothing is taught
    void setTaughtRow(int i);       // by hand
    void taughtMoved(int i);        // a controller moved: to its row, unless a hand has just picked one
    int sub() const;                           // what is on screen: 0 MEMORY's slots, 1 INFO, 2 MEMORY's EXPORT row
    // MEMORY's slots: the name of the song in memory can be typed on its own row (it goes to the card with the next save)
    bool names() const;
    int nameCursor() const { return cur_; }

   private:
    int taught_ = 0;   // TAUGHT's row
    int ground() const;
    bool spot(LearnedSpot& s) const;           // where the row's knob is in this song; false: nowhere
    TempEdit at(const LearnedSpot& s) const;
    static constexpr uint32_t kHandStaysMs = 2000;   // (a worn knob chatters by itself: the row picked by hand is still there for the next key)
    uint32_t taughtAt_ = 0u - kHandStaysMs;   // when a hand picked it
    int starter() const;                       // the Starter on the row (-1: another kind of row)
    bool info() const;
    bool exportRow() const;
    int firstFree() const;                     // the slot after the last song on the card
    Panel& p_;
    int cur_ = 0;                              // the place in the name CHARACTER turns
};

}  // namespace app

#endif
