#ifndef __APP_MODES_FXMODE_H
#define __APP_MODES_FXMODE_H

#include "app/Panel.h"
#include "app/modes/ModeController.h"

namespace app {

// The values of what is done to every lane (app/FxParams.h: the two send effects, COMP, PUNCH) as knobs. MIX and the pages beside it bind them; it has
// no page of its own. A step's lock: every knob locks that the registry lets (app/ParamIds.h kFxLocks).
class FxMode final {
   public:
    // The knobs of MIX's pages (Bind::id) start at B::Mode, past the shared tags (Binding.h); + 1 is MixerMode's MixComp, bound beside FxParam
    enum Tag : int16_t { FxParam = B::Mode, LaneColour = B::Mode + 2 };   // LaneColour: the lane's own COLOUR value (Bind::arg), that a step can hold
    static constexpr int kKnobs = 8;   // count-ok: the panel's eight knobs
    // A knob names one effect value: its FxView and index, packed into Bind::arg (view * kArgStride + index). A byte is full: one value more in PUNCH, or one view, and Bind::arg has to grow
    static constexpr int kArgStride = kPunchValues;   // past the largest value index
    static constexpr int pack(int view, int i) { return view * kArgStride + i; }
    static int viewOf(int arg) { return arg / kArgStride; }
    static int indexOf(int arg) { return arg % kArgStride; }

    explicit FxMode(Panel& p) : p_(p) {}

    static constexpr int kBand = 4;   // count-ok: the knobs over the screen
    // HOME's and HAND's upper row, the whole band: TEMPO, the FILTER everything goes through (ALL FILTER), ENERGY, MAIN
    static void bindBand(Bind b[kKnobs]);
    static void bindBandBehind(Bind b[kKnobs]);   // and behind it, while the knob key is held: SWING, ALL RESO, ALL PUMP, WIDTH
    bool describeBand(const Bind& b, Cell& c) const;   // those of them that are an effect's, and the lane's RESO; false: not one
    bool applyBand(const Bind& b, int d);

    // As ModeController's: false (bar: -1) for a Bind whose id is none of the two
    bool describe(const Bind& b, Cell& c) const;
    bool apply(const Bind& b, int d);
    bool gap(const Bind& b, float& g) const;
    float bar(const Bind& b) const;
    const void* value(const Bind& b) const { return b.id == FxParam ? &song(b.arg) : b.id == LaneColour ? &p_.project().sounds[p_.curSound()].colour[b.arg] : nullptr; }

    int laneColour(int param) const;   // LaneColour's value now: the step's lock, else the lane's own
    int lockKey(int arg) const;      // the knob's key in the Ground's lock pool (-1: it does not lock)
    bool anyDuck() const;
    bool stepsBring(int key) const;   // a step of the Ground on show holds this lock
    int shown(int arg) const;        // FxParam `arg`'s value now: the step's lock, else the song's
    void put(int arg, int v);        // ... written there, for a knob that turns two of them at once
    void switchOff(int fx, const char* name);   // that effect (FxOff) off while the Ground on show plays, or on again

   private:
    bool needsFilter(const Bind& b) const;
    int16_t& song(int arg) const;    // its value in the song
    void stepsKeep(int arg);         // says so when the Ground's steps hold the value just turned

    Panel& p_;
};

}  // namespace app

#endif
