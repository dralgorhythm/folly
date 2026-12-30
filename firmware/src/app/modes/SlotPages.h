#ifndef __APP_MODES_SLOTPAGES_H
#define __APP_MODES_SLOTPAGES_H

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/Picker.h"
#include "app/Toast.h"
#include "app/modes/ModeController.h"
#include "core/capacity/LaneFx.h"
#include "fx/lane/LaneFx.h"

namespace app {

// FX: a page for each of the lane's effects (fx/lane/LaneFx.h), WET last. The knob key goes a level up, to choose
// (app/Picker.h). An effect that can't be had is shown dark, with why, and the one before it plays on.
class SlotPages final : public ModeController {
   public:
    // Value: its index added; `arg` is the lane, so a turn reaches every held lane
    static constexpr int kChoosers = 4;
    enum Tag : int16_t { Effect = B::Mode, Model, Preset, Place, Value, kTagEnd = Value + cap::kFxValues };
    using Settings = fx::lane::Settings;
    using Record = fx::lane::Record;
    using EffectDesc = fx::lane::EffectDesc;
    using UnitId = core::UnitId;

    explicit SlotPages(Panel& p) : p_(p) {}

    void entered();
    // before every input and picture: the lane may have changed, and what the hand was turning rests first
    void settle();
    void level(bool on);
    // each main-loop pass
    void tick();
    int place() const { return place_; }
    void setPlace(int place);
    bool choosing() const { return up_ || !desc(); }
    // null: empty, or an effect this build lacks
    const EffectDesc* desc() const { return fx::lane::find(record().effect); }
    const EffectDesc* inPlace(int place) const;
    const Record& record() const;
    bool offHere() const;   // in the Ground on show (Ground::laneFxOff)
    bool rests(int place) const;   // the load control holds it off for now
    uint16_t holders() const;   // a bit a lane that holds the effect on show
    void shown(int16_t* v) const;   // the open step's locks, else the song's
    const char* waitsFor(int knob) const;   // what the knob in this place on the page waits for (EffectDesc::needs)
    int slotIndex(const Bind& b) const;   // as MoveKind::Slot counts them; -1: the knob sets none
    int preset() const { return presetOf(record()); }   // whatever its WET; -1: none
    void title(Text& t) const;
    const EffectDesc* onShow() const { return dark_ ? fx::lane::at(dark_ - 1) : desc(); }
    ToastMsg darkFor() const { return dark_ ? why(dark_) : ToastMsg{}; }
    Choices choices() const;
    const char* choiceName(int i) const;
    bool choosesPlace() const { return choice_ == Place; }

    static void formatValue(Text& out, const EffectDesc& d, const int16_t* v, int k);

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;
    void otherSong() { leave(); }   // an effect still being chosen was for the old song's lane
    int recordAt() const;

   private:
    // What the picker keeps of an effect it passes; offIn: a bit a Ground. Its steps' locks are in Panel::heldLocks().
    struct Held {
        Record r;
        uint16_t offIn = 0;
        Mover movers[cap::kMovers] = {};
    };
    struct Presets {
        int n, at;
        bool own;
    };   // at: -1 none; own: the first is YOUR OWN
    Settings& slots(int lane) const;
    Record& at(int lane, int place) const;
    Record& record();
    int lockKey(int value) const;
    int shown(int value) const;
    const char* needs(int k) const;
    void put(const Record& r);
    Held held() const;
    void keepLocks(int effect);   // before another effect takes the place
    void giveBack(int effect, const Held& h);
    void open();
    void leave() {
        pick_.end();
        dark_ = 0;
    }
    int shownAt() const;
    ToastMsg why(int effect) const;   // why the place can't have that one; None: it can
    Presets presets() const;
    const uint8_t* knobs() const;
    void close();
    void turnEffect(int d);
    Record as(int effect) const;   // as it stands, as it was left, or on its first preset
    Record coming() const { return as(pick_.at(shownAt())); }
    static int presetOf(const Record& r);
    static void fill(Record& r, UnitId effect);
    void movePlace(int to);
    void switchOff();
    uint16_t offIn() const;   // a bit a Ground
    void setOffIn(uint16_t grounds);
    bool resting(uint32_t now);   // true while a knob is still in the hand after the page became another lane's

    Panel& p_;
    bool up_ = false;
    int8_t place_ = 0, lane_ = -1;
    int8_t last_[cap::kLanes] = {};
    bool seen_[cap::kLanes] = {};
    Record copy_;
    int16_t choice_ = Effect;
    static constexpr int kMostEffects = 16;   // the registry's, with room (tests/app/test_slot_pages.cpp holds it)
    Picker<Held, kMostEffects> pick_;
    UnitId picked_ = core::kNoUnit;   // what the visit put there last: something else is UNDO's
    int8_t dark_ = 0;   // its place on EFFECT; 0: none
    mutable Text on_;   // the lanes why() names: its message points here
    uint32_t turnedAt_ = 0, sungAt_ = 0;
    bool wait_ = false;
    uint8_t rested_ = 0;   // at the last tick, a bit a record
};

}   // namespace app

#endif
