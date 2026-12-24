#ifndef __APP_MODES_PROJECTMODE_H
#define __APP_MODES_PROJECTMODE_H

#include "app/modes/ModeController.h"

namespace app {

// MEMORY and INFO, two pages and two keys (U01, design 11.3), each one list: + and - pick the row and the knobs belong to it.
// MEMORY (Mode::ProjectM): DEMO, an empty song, a new one from each Starter (pack by pack: PACK goes from one to the next), the card's slots, then EXPORT; OK loads (EXPORT: starts it) and
// goes HOME, SHIFT + OK saves (from one of the firmware's own rows: to the first empty slot), CLEAR deletes.
// It opens on the song in memory; with none, on the first new song. A press that would lose work asks first (Ui::confirmed).
// INFO's SETUP face (Mode::Info; HARMONY, face one, has the key and scale): PROJECT (clock, TEMP, and the instrument's own brightness where it can be dimmed), then a MIDI row per lane; OK, twice, has the demo play by itself (Ui::startShow). The slot on the card (Panel::slot_) is shared with the load, save
// and delete the rest of the panel does, so Ui keeps it.
class ProjectMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { ExportSong = B::Mode, ExportKindB, CardSlot, MidiShared, ClockSrc, NameAt, NameChar, ScreenLight, KeyLights, PackAt };
    static constexpr int kNameLen = (int)sizeof(Project::name) - 1;
    int exportSong() const;   // EXPORT's choice as it stands: kRowSong (the song), or a Ground
    static constexpr int kGlobClock = 4;   // CLOCK's place on the GLOBAL page (Params.cpp)

    explicit ProjectMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == CardSlot; }
    bool key(Key k) override;

    int sub() const;                           // what is on screen: 0 MEMORY's slots, 1 INFO, 2 MEMORY's EXPORT row
    int infoRow() const { return row_; }       // INFO: 0 PROJECT, 1.. a lane's MIDI
    // MEMORY's slots: the name of the song in memory can be typed on its own row (it goes to the card with the next save)
    bool names() const;
    int nameCursor() const { return cur_; }
    int midiLane() const { return row_ > 0 ? row_ - 1 : 0; }

   private:
    int starter() const;                       // the Starter on the row (-1: another kind of row)
    bool info() const;
    bool exportRow() const;
    int firstFree() const;                     // the slot after the last song on the card
    Panel& p_;
    int row_ = 0;
    int cur_ = 0;                              // the place in the name CHARACTER turns
};

}  // namespace app

#endif
