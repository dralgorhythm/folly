#ifndef __APP_MODES_FXMODE_H
#define __APP_MODES_FXMODE_H

#include "app/Panel.h"
#include "app/modes/ModeController.h"

namespace app {

// The values of what is done to every lane (app/FxParams.h) as knobs, for MIX, the pages beside it and HOME; it has no
// page of its own.
class FxMode final {
   public:
    // past the shared tags (Binding.h); + 1 is MixerMode's MixComp, bound beside FxParam
    // LaneColour: the lane's own COLOUR value (Bind::arg)
    enum Tag : int16_t { FxParam = B::Mode, LaneColour = B::Mode + 2 };
    static constexpr int kKnobs = cap::kPageKnobs;
    // An effect value's FxView and index, packed into Bind::arg. The byte is full: one value more in PUNCH, or one
    // view, and Bind::arg has to grow
    static constexpr int kArgStride = kPunchValues;
    static constexpr int pack(int view, int i) { return view * kArgStride + i; }
    static int viewOf(int arg) { return arg / kArgStride; }
    static int indexOf(int arg) { return arg % kArgStride; }

    explicit FxMode(Panel& p) : p_(p) {}

    static constexpr int kBand = 4;   // the knobs over the screen
    static void bindBand(Bind b[kKnobs]);
    static void bindBandBehind(Bind b[kKnobs]);   // while the knob key is held
    bool describeBand(const Bind& b, Cell& c) const;   // false: not the one that is an effect's
    bool applyBand(const Bind& b, int d);

    // As ModeController's: false (bar: -1) for a Bind that is neither
    bool describe(const Bind& b, Cell& c) const;
    bool apply(const Bind& b, int d);
    bool gap(const Bind& b, float& g) const;
    float bar(const Bind& b) const;
    const void* value(const Bind& b) const {
        return b.id == FxParam   ? &song(b.arg)
            : b.id == LaneColour ? &p_.project().sounds[p_.curSound()].colour[b.arg]
                                 : nullptr;
    }

    int laneColour(int param) const;   // the step's lock, else the lane's own
    int lockKey(int arg) const;   // in the Ground's lock pool; -1: it does not lock
    bool anyDuck() const;
    bool stepsBring(int key) const;   // a step of the Ground on show holds this lock
    int shown(int arg) const;   // the step's lock, else the song's
    void put(int arg, int v);   // written there
    void switchOff(int fx, const char* name);   // an FxOff, while the Ground on show plays; again: on

   private:
    bool needsFilter(const Bind& b) const;
    int16_t& song(int arg) const;
    void stepsKeep(int arg);   // says so when the Ground's steps hold the value just turned

    Panel& p_;
};

}   // namespace app

#endif
