#ifndef __APP_MODES_PROJECTMODE_H
#define __APP_MODES_PROJECTMODE_H

#include "app/modes/ModeController.h"
#include "app/roles/CardStore.h"

namespace app {

struct LearnedSpot;
struct TempEdit;

// PROJECTS, and MIDI's pages CABLES, LANES and TAUGHT. PROJECTS' rows: DEMO, an empty song, the Starters, the card's
// slots, EXPORT. It opens on the song in memory, else on the first new song. Saving from a firmware row goes to the
// first empty slot. A press that would lose work asks first (Ui::confirmed). The slot (Panel::slot_) is Ui's: other
// pages load, save and delete too.
class ProjectMode final : public ModeController {
   public:
    // past the shared tags (Binding.h)
    enum Tag : int16_t {
        ExportSong = B::Mode,
        ExportKindB,
        CardSlot,
        Cable,
        NameAt,
        NameChar,
        ScreenLight,
        KeyLights,
        PhonesLevel,
        PackAt,
        TaughtAt,
        TaughtKnob,
        VersionAt,
        NameMade
    };
    static constexpr int kNameLen = (int)sizeof(Project::name) - 1;
    int exportSong() const;   // kRowSong, or a Ground

    explicit ProjectMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == CardSlot; }
    bool key(Key k) override;

    int taughtRow() const;   // -1: nothing is taught
    void setTaughtRow(int i);
    void taughtMoved(int i);   // a controller moved: show its row, unless one was just picked by hand
    int sub() const;   // 0 PROJECTS' slots, 1 MIDI, 2 EXPORT
    // the row is the song in memory, so its name can be typed
    bool names() const;
    const SlotInfo* before() const;   // the save before, while VERSION has it
    int nameCursor() const { return cur_; }

   private:
    int taught_ = 0;
    int ground() const;
    bool spot(LearnedSpot& s) const;   // false: this song lacks the knob
    TempEdit at(const LearnedSpot& s) const;
    // a worn controller chatters by itself, so a row picked by hand stays this long
    static constexpr uint32_t kHandStaysMs = 2000;
    uint32_t taughtAt_ = 0u - kHandStaysMs;   // when it was picked
    int starter() const;
    bool info() const;
    bool exportRow() const;
    int firstFree() const;   // after the last song on the card
    Panel& p_;
    int cur_ = 0;
    char nameOwn_[16] = {}, nameLast_[16] = {};   // before NAME's first turn; as its last turn left it
    uint32_t nameFrom_ = 0;
    int nameAt_ = 0;   // from nameFrom_; 0: the song's own
    SlotInfo before_;   // of Panel::before_
};

}   // namespace app

#endif
