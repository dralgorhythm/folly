#ifndef __APP_MODES_SLOTPAGES_H
#define __APP_MODES_SLOTPAGES_H

#include "app/Fmt.h"
#include "app/modes/ModeController.h"
#include "core/capacity/LaneFx.h"
#include "fx/lane/LaneFx.h"

namespace app {

// FX: the lane's effects (fx/lane/LaneFx.h), each place a full page, as WORLD is. The arrows go to the next place, a lane key to that lane's own.
// The knobs are the effect's row for its model, WET last. Three bars goes up: EFFECT, MODEL, PRESET and PLACE on the top knobs, and three bars again
// goes back. An empty place is always choosing. While it is open, EFFECT turned back to what was there brings its values back.
class SlotPages final : public ModeController {
   public:
    // Value: a value of the effect, its index added; `arg` is the lane, so that a turn with several lane keys held reaches each of them
    enum Tag : int16_t { Effect = B::Mode, Model, Preset, Place, Value, kTagEnd = Value + cap::kFxValues };
    using Settings = fx::lane::Settings;
    using Record = fx::lane::Record;
    using EffectDesc = fx::lane::EffectDesc;
    using UnitId = core::UnitId;

    explicit SlotPages(Panel& p) : p_(p) {}

    void entered();                 // on opening the page: the lane's place
    void settle();                  // each pass of the main loop: the effect picked lands once the hand rests; the lane may be another one now: its own place, and what the hand was turning rests first
    int place() const { return place_; }
    void setPlace(int place);
    bool choosing() const { return up_ || !desc(); }
    const EffectDesc* desc() const { return fx::lane::find(record().effect); }   // null: empty, or an effect this build lacks
    const EffectDesc* inPlace(int place) const;                                  // for the signs of the chain
    const Record& record() const;
    bool offHere() const;           // switched off while the Ground on show plays (Ground::laneFxOff)
    uint16_t holders() const;       // the lanes that hold the effect on show, a bit each: those that several held lane keys turn together
    void shown(int16_t* v) const;   // its values: the open step's locks, else the song's
    int preset() const { return presetOf(record()); }   // the preset its values are, or -1
    void title(Text& t) const;      // "CRUSH · ARCADE"
    // The names to choose from while choosing: those of the knob turned last
    int choices() const;
    int choice() const;
    const char* choiceName(int i) const;
    bool choosesPlace() const { return choice_ == Place; }

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

   private:
    Settings& slots(int lane) const;           // the song's
    Record& at(int lane, int place) const;
    Record& record();
    int lockKey(int value) const;
    int shown(int value) const;
    int recordAt() const;                      // which of the lane's records is in the place on show
    void put(const Record& r);                 // into the place on show
    const uint8_t* knobs() const;   // which value sits on each knob
    void close();
    void turnEffect(int d);
    Record coming() const;          // what the place will hold when the hand rests: the effect its name is at
    void land();                    // ... and holds then
    static int presetOf(const Record& r);
    static void fill(Record& r, UnitId effect);
    void movePlace(int to);
    void switchOff();
    uint16_t offIn() const;         // the Grounds the effect in the place is off in, a bit each
    void setOffIn(uint16_t grounds);
    bool resting(uint32_t now);     // a knob still in the hand when the page became another lane's
    int others(int lane, int place) const;   // effects the song holds but for that one: how many units are taken

    Panel& p_;
    bool up_ = false;
    int8_t place_ = 0, lane_ = -1;
    int8_t last_[cap::kLanes] = {};         // the place each lane was left on
    bool seen_[cap::kLanes] = {};
    Record came_;                           // what the place held when it was opened for choosing
    uint16_t cameOff_ = 0;                  // ... and the Grounds it was off in
    bool kept_ = false;
    Record copy_;                           // C: an effect, for any lane's place
    int16_t choice_ = Effect;
    int8_t want_ = -1;                      // EFFECT is still turning: the one its name is at, or -1
    uint32_t pickedAt_ = 0;
    uint32_t turnedAt_ = 0;
    bool wait_ = false;
};

}  // namespace app

#endif
