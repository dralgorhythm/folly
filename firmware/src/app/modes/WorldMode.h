#ifndef __APP_MODES_WORLDMODE_H
#define __APP_MODES_WORLDMODE_H

#include "app/Picker.h"
#include "app/modes/ModeController.h"
#include "core/Capacity.h"

namespace worlds {
struct WorldDesc;
}

namespace app {

// A World plays over the lane picked, and lifts off again; the lane's own pattern stays underneath. Top row, the
// lane's; bottom row, the World's own four; the knob key brings what the World runs by. The song has a change at once,
// and the sequencer lets the lane in or out on the bar line (Transport::seat). LANE n IN is a picker (app/Picker.h):
// one visit is one UNDO, and a World gone past keeps its settings while the visit lasts. Which of the Ground's
// kWorldSlots a World has only this file knows: no page names it. A World that lanes ride (World.h `ride`) plays no
// hits: its lanes read their own in its order, so PART and RANGE do nothing.
class WorldMode final : public ModeController {
   public:
    enum Tag : int16_t {
        WorldKnob = B::Mode,
        Lane,
        Channel,
        Meanwhile,
        Range,
        Preset,
        Seed,
        Hears,
        Cycle,
        Mischief,
        Quantize,
        Grid
    };

    static constexpr int kOwnKnobs = 4;   // the lower row

    explicit WorldMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;   // the lane goes into the World the knob is at

    void entered();   // on opening the page
    int slot() const;
    void show(int slot);
    int here() const;
    bool choosing() const;   // the level above: what the World runs by
    bool listing() const;
    void settle();   // each pass of the main loop
    void otherSong() { pick_.end(); }   // (a World still being chosen was for the old one's lane)
    Choices choices() const;   // the Worlds, or the presets on the level above
    const char* choiceName(int i) const;
    void level(bool on);
    bool give(int lane, int slot);   // -1: out of its own; false: it can't, and says why

   private:
    static constexpr uint32_t kListMs = 1200;   // after the last click
    void follow();
    void open();
    const worlds::WorldDesc* coming(WorldSetup& w) const;   // the World on show, or the one the knob is at
    // own: the first is what the player had set, as it is none of them
    struct Presets {
        int n, at;
        bool own;
    };
    Presets presets() const;
    int hearable(int slot, int from, int dir) const;   // the next lane from `from` that slot may hear, or -1
    uint8_t heardFirst(int slot) const;
    bool needed(int slot, int but) const;
    int slotOf(int place) const;
    int placeNow() const;   // its place in the list; 0 none
    int partFor(int lane, int slot) const;
    bool room() const;
    bool rides() const;

    Panel& p_;
    static constexpr int kMostWorlds = 30;   // the registry's, with room (WorldMode.cpp holds it)
    Picker<WorldSetup, kMostWorlds> pick_;
    WorldSetup was_{};   // what stood in the slot this visit has made
    LaneHead had_{};
    WorldSetup hadWorlds_[cap::kWorldSlots]{};
    uint32_t turnedAt_ = 0;
    uint8_t own_[cap::kWorldKnobs] = {};
    int16_t choice_ = Lane;
    // ownPlace_: the World own_ is of, 0 none
    int8_t made_ = -1, pickGround_ = 0, pickLane_ = 0, lastPlace_ = 0, ownPlace_ = 0;
    int8_t slot_ = 0;
    int8_t forLane_ = -1;   // another lane selected follows its own World
    bool choose_ = false, looked_ = false;   // looked_: the arrows show a World that is not the lane's
};

int worldOfLane(const LaneHead& h);   // the slot, played or ridden; -1: none

void describeChannel(const Ground& g, const LaneHead& l, Cell& c);
bool placeChannel(const Ground& g, const LaneHead& l, int& value, int& hi);
void turnChannel(const Ground& g, LaneHead& l, int d);

}   // namespace app

#endif
