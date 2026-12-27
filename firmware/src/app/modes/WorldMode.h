#ifndef __APP_MODES_WORLDMODE_H
#define __APP_MODES_WORLDMODE_H

#include "app/Picker.h"
#include "app/modes/ModeController.h"
#include "core/Capacity.h"

namespace worlds { struct WorldDesc; }

namespace app {

// WORLD (issue 2018): a World plays over the lane picked, and lifts off again; the lane's own pattern stays underneath. Top row, the lane's: LANE n IN (no
// World, then every World in an order that never changes), its PART in it, what its own STEPS do meanwhile, and how far its notes RANGE. Bottom row: the
// World's own four. The knob key brings what the World runs by (three bars puts it away): PRESET, SEED, HEARS, and CYCLE, MISCHIEF, QUANTIZE, GRID.
// The song has it at once, and the sequencer lets the lane in or out on the bar line (Transport::seat). LANE n IN is a picker (app/Picker.h): the names
// go with each click, the World comes when the hand rests, one visit is one UNDO, and a World gone past keeps what it was set to while the visit lasts.
// A Ground holds kWorldSlots Worlds; which place one has is nobody's business but this file's: no page names it. The arrows show its Worlds in turn.
// A World that lanes ride (World.h `ride`) plays no hits: its lanes keep their own and read them in its order, so PART and RANGE have nothing to do.
class WorldMode final : public ModeController {
   public:
    enum Tag : int16_t { WorldKnob = B::Mode, Lane, Channel, Meanwhile, Range, Preset, Seed, Hears, Cycle, Mischief, Quantize, Grid };

    static constexpr int kOwnKnobs = 4;   // where the World's own four begin: the lower row

    explicit WorldMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;           // the lane goes into the World the knob is at

    void entered();                 // on opening the page: the World of the lane picked, or the one that was on show
    int slot() const;               // the World on show
    void show(int slot);            // that one, if there is one
    int here() const;               // how many Worlds the Ground has
    bool choosing() const;          // the level above: what the World runs by
    bool listing() const;           // the names are on show
    void settle();                  // each pass of the main loop
    void otherSong() { pick_.end(); }   // (a World still being chosen was for the old one's lane)
    Choices choices() const;        // the names to choose from: the Worlds, or the presets on the level above
    const char* choiceName(int i) const;
    void level(bool on);
    bool give(int lane, int slot);  // lane into the World in `slot`, or out of its own (-1); false: it can't, and says why

   private:
    static constexpr uint32_t kListMs = 1200;   // the names stay this long after the last click
    void follow();
    void open();                    // a visit, if none goes on
    const worlds::WorldDesc* coming(WorldSetup& w) const;   // what the names say: the World on show, or the one the knob is at
    // The presets as PRESET goes through them: what the player had set first, if it is none of them
    struct Presets { int n, at; bool own; };
    Presets presets() const;
    int hearable(int slot, int from, int dir) const;   // the next lane from `from` that slot may hear, or -1
    uint8_t heardFirst(int slot) const;
    bool needed(int slot, int but) const;
    int slotOf(int place) const;
    int placeNow() const;           // the World the lane is in, by its place in the list; 0 none
    int partFor(int lane, int slot) const;
    bool room() const;
    bool rides() const;

    Panel& p_;
    static constexpr int kMostWorlds = 30;   // count-ok: the registry's, with room (WorldMode.cpp holds it)
    Picker<WorldSetup, kMostWorlds> pick_;
    WorldSetup was_{};              // what stood in the place this visit has made
    LaneHead had_{};                // the lane as it came
    WorldSetup hadWorlds_[cap::kWorldSlots]{};   // and the Worlds
    uint32_t turnedAt_ = 0;
    uint8_t own_[cap::kWorldKnobs] = {};
    int16_t choice_ = Lane;
    int8_t made_ = -1, pickGround_ = 0, pickLane_ = 0, lastPlace_ = 0, ownPlace_ = 0;   // ownPlace_: the World own_ is of, 0 none
    int8_t slot_ = 0;
    int8_t forLane_ = -1;           // the lane slot_ was picked for: another lane selected follows its own World
    bool choose_ = false, looked_ = false;   // looked_: the arrows show a World that is not the lane's
};

int worldOfLane(const LaneHead& h);   // the slot of the World the lane is in or rides, -1: none

// A lane's channel on the world it plays: PART's cell.
void describeChannel(const Ground& g, const LaneHead& l, Cell& c);
bool placeChannel(const Ground& g, const LaneHead& l, int& value, int& hi);
void turnChannel(const Ground& g, LaneHead& l, int d);

}  // namespace app

#endif
