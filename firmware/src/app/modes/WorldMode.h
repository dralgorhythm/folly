#ifndef __APP_MODES_WORLDMODE_H
#define __APP_MODES_WORLDMODE_H

#include "app/Picker.h"
#include "app/Staged.h"
#include "app/modes/ModeController.h"
#include "core/Capacity.h"

namespace worlds { struct WorldDesc; }

namespace app {

// WORLD (U04, design L5 and 11.3): the world the selected lane taps, its scene on screen (views/WorldView.cpp). Top row: the world's own four
// knobs; bottom row: CYCLE, MISCHIEF, QUANTIZE and the lane's CHANNEL. They edit the slot's setup on the Ground on show, which the sequencer
// latches at the next step (C2). The arrows show the other slot.
// Three bars opens CHOOSE over the scene (B10): the top knobs become WORLD, PRESET, SEED and HEARS (and QUANTIZE its GRID), so a world is picked by looking at it. An
// empty slot is always choosing. Three bars again closes it, and gives the world to the selected lane if no lane plays it yet. All that the top knobs
// change from one opening to the next is one step of UNDO (visit), and each world passed on the way keeps the settings it was left with (app/Picker.h).
// A world that lanes ride (World.h `ride`; staged, DBOY_RIDE) plays no hits: the lanes keep their own and read them in its order. So CHANNEL's place is ABOARD, the selected
// lane on or off; three bars puts the drums on, if nobody rides yet; CYCLE goes by whole rounds of its order; and QUANTIZE has nothing to do, and says so.
class WorldMode final : public ModeController {
   public:
    enum Tag : int16_t { WorldKnob = B::Mode, Cycle, Mischief, Quantize, Channel, Type, Preset, Seed, Hears, Grid, Aboard };

    explicit WorldMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;           // the world the knob is at comes now

    void entered();                 // on opening the page: the selected lane's slot (its SOURCE's, or A)
    void show(int slot);            // that slot, for the selected lane (a page come back to)
    int slot() const;               // the slot on show, following the selected lane until the arrows pick the other
    bool laneTaps() const;          // the selected lane plays this slot (so CHANNEL is its own)
    bool choosing() const;
    void settle();                  // each pass of the main loop: the world the knob is at comes once the hand rests
    Choices choices() const;        // the names to choose from: of the worlds, or of the presets, whichever knob turned last
    const char* choiceName(int i) const;
    int gives() const;              // the lane three bars gives this world to, or -1: a lane plays it already, or there is no world, or one that lanes ride
#if DBOY_RIDE
    int boards() const;             // how many lanes three bars puts on a world that lanes ride: 0 when one is on it
#endif

    void level(bool on);            // the choosing knobs shown, or put away: what was only looked at changes nothing (app/KeyFeel.h)

   private:
    struct Held { uint8_t knobs[cap::kWorldKnobs]; uint8_t shyMischief; };
    static Held heldOf(const WorldSetup& w);
    void open();                    // a visit, if none goes on
    void choose(int place);         // the slot's world, as it was left or at its own defaults, hearing a lane if it needs one
    const worlds::WorldDesc* coming(Held& h) const;   // what the names say the slot holds: what is there, or the world the knob is at
    // The presets as PRESET goes through them: what the player came with first, if it is none of them
    struct Presets { int n, at; bool own; };
    Presets presets() const;
    int hearable(int from, int dir) const;   // the next lane from `from` this slot may hear, or -1
    void done();
#if DBOY_RIDE
    uint32_t boarding() const;      // ... and which
    bool rides() const;             // the slot holds a world that lanes ride
#endif

    Panel& p_;
    static constexpr int kMostWorlds = 30;   // count-ok: the registry's, with room (WorldMode.cpp holds it)
    Picker<Held, kMostWorlds> pick_;
    int8_t pickGround_ = 0, pickSlot_ = 0;
    core::UnitId pickType_ = core::kNoUnit;   // what the visit last left in the slot: another there now came from elsewhere (UNDO, a load)
    int16_t choice_ = Type;
    bool choose_ = false;
    int8_t slot_ = 0;
    int8_t forLane_ = -1;           // the lane slot_ was picked for: another lane selected follows its own slot again
};

// A lane's channel on the world it plays: a cell here and on SOURCE.
void describeChannel(const Ground& g, const LaneHead& l, Cell& c);
bool placeChannel(const Ground& g, const LaneHead& l, int& value, int& hi);
void turnChannel(const Ground& g, LaneHead& l, int d);

}  // namespace app

#endif
