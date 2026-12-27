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

// FX: the lane's effects (fx/lane/LaneFx.h), each place a full page, as WORLD is. The arrows go to the next place, a lane key to that lane's own.
// The knobs are the effect's row for its model, WET last. Three bars goes up: EFFECT, MODEL, PRESET and PLACE on the top knobs, and three bars again
// goes back. An empty place is always choosing. Choosing is WORLD's picker (app/Picker.h). An effect that can't be had is shown dark, with why, and the one
// before it plays on.
class SlotPages final : public ModeController {
   public:
    // Value: a value of the effect, its index added; `arg` is the lane, so that a turn with several lane keys held reaches each of them
    static constexpr int kChoosers = 4;   // count-ok: the upper row, which chooses while the knobs are a level up; the lower one is the effect's own always
    enum Tag : int16_t { Effect = B::Mode, Model, Preset, Place, Value, kTagEnd = Value + cap::kFxValues };
    using Settings = fx::lane::Settings;
    using Record = fx::lane::Record;
    using EffectDesc = fx::lane::EffectDesc;
    using UnitId = core::UnitId;

    explicit SlotPages(Panel& p) : p_(p) {}

    void entered();                 // on opening the page: the lane's place
    void settle();                  // before every input and picture: the lane may be another one now, with its own place, and what the hand was turning rests first
    void level(bool on);            // the choosing knobs shown, or put away (app/KeyFeel.h)
    void tick();                    // each pass of the main loop: what was picked lands once the hand rests, and a visit ends where its place is left
    int place() const { return place_; }
    void setPlace(int place);
    bool choosing() const { return up_ || !desc(); }
    const EffectDesc* desc() const { return fx::lane::find(record().effect); }   // null: empty, or an effect this build lacks
    const EffectDesc* inPlace(int place) const;                                  // for the signs of the chain
    const Record& record() const;
    bool offHere() const;           // switched off while the Ground on show plays (Ground::laneFxOff)
    bool rests(int place) const;    // the load control holds off what is in that place: it is not heard, and comes back by itself
    uint16_t holders() const;       // the lanes that hold the effect on show, a bit each: those that several held lane keys turn together
    void shown(int16_t* v) const;   // its values: the open step's locks, else the song's
    int slotIndex(const Bind& b) const;   // the value a knob sets, as MoveKind::Slot counts them; -1: the knob chooses, or sets none
    int preset() const { return presetOf(record()); }   // the preset its values are, whatever its WET, or -1
    void title(Text& t) const;      // "CRUSH · ARCADE"
    // What the page shows: the effect in the place, or the dark one that can't be had, and why it can't
    const EffectDesc* onShow() const { return dark_ ? fx::lane::at(dark_ - 1) : desc(); }
    ToastMsg darkFor() const { return dark_ ? why(dark_) : ToastMsg{}; }
    // The names to choose from while choosing: those of the knob turned last
    Choices choices() const;
    const char* choiceName(int i) const;
    bool choosesPlace() const { return choice_ == Place; }

    static void formatValue(Text& out, const EffectDesc& d, const int16_t* v, int k);   // value `k` of `v` as its knob reads: in Hz or seconds where it is one

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;
    void otherSong() { leave(); }              // (an effect still being chosen was for the old one's lane)
    int recordAt() const;                      // which of the lane's records is in the place on show

   private:
    // What the picker keeps of an effect it passes: its values, the Grounds it is off in, a bit each, and the lane's movers on it, each in its own slot.
    // Its steps' locks are in Panel::heldLocks().
    struct Held { Record r; uint16_t offIn = 0; Mover movers[cap::kMovers] = {}; };
    struct Presets { int n, at; bool own; };   // the choices PRESET goes through, which of them is on (-1: none), and whether the first is YOUR OWN
    Settings& slots(int lane) const;           // the song's
    Record& at(int lane, int place) const;
    Record& record();
    int lockKey(int value) const;
    int shown(int value) const;
    void put(const Record& r);                 // into the place on show
    Held held() const;
    void keepLocks(int effect);                // what the steps hold of the effect in the place, before another takes it
    void giveBack(int effect, const Held& h);  // the effect is in the place again: what its record does not hold
    void open();                               // a visit begins, unless one is on
    void leave() { pick_.end(); dark_ = 0; }
    int shownAt() const;                       // where on EFFECT's way the page is
    ToastMsg why(int effect) const;            // why the place can't have that one, and which lanes hold what it needs; None: it can
    Presets presets() const;
    const uint8_t* knobs() const;   // which value sits on each knob
    void close();
    void turnEffect(int d);
    Record as(int effect) const;    // the place with that one in it: what is there, as it was left, or on its first preset
    Record coming() const { return as(pick_.at(shownAt())); }   // what EFFECT's name is at, as it will be when the hand rests
    static int presetOf(const Record& r);
    static void fill(Record& r, UnitId effect);
    void movePlace(int to);
    void switchOff();
    uint16_t offIn() const;         // the Grounds the effect in the place is off in, a bit each
    void setOffIn(uint16_t grounds);
    bool resting(uint32_t now);     // a knob still in the hand when the page became another lane's

    Panel& p_;
    bool up_ = false;
    int8_t place_ = 0, lane_ = -1;
    int8_t last_[cap::kLanes] = {};         // the place each lane was left on
    bool seen_[cap::kLanes] = {};
    Record copy_;                           // C: an effect, for any lane's place
    int16_t choice_ = Effect;
    static constexpr int kMostEffects = 16;   // count-ok: the registry's, with room (tests/app/test_slot_pages.cpp holds it)
    Picker<Held, kMostEffects> pick_;
    UnitId picked_ = core::kNoUnit;         // what the visit put there last: something else is UNDO's
    int8_t dark_ = 0;                       // the effect on show that can't be had, 0: the one in the place is
    mutable Text on_;                       // the lanes why() names: its message points here
    uint32_t turnedAt_ = 0;
    bool wait_ = false;
    uint8_t rested_ = 0;                    // what rested on the lane on show at the last tick, a bit a record
};

}  // namespace app

#endif
