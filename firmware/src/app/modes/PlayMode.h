#ifndef __APP_MODES_PLAYMODE_H
#define __APP_MODES_PLAYMODE_H

#include "app/modes/FxMode.h"
#include "app/modes/ModeController.h"
#include "app/Panel.h"

namespace app {

// HOME, for playing: over the screen the band (FxMode::bindBand), under it the lane picked, each knob below the band's own of its kind; with the knob key held,
// the one behind each.
class PlayMode final : public ModeController {
   public:
    enum Tag : int16_t { Thin = B::Mode + 90 };   // past FxMode's, whose FxParam HOME binds too
    PlayMode(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}
    static constexpr int kBand = FxMode::kBand;

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    const void* value(const Bind& b) const override { return b.id == Thin ? &p_.lane().rests : fx_.value(b); }
    bool key(Key k) override;

   private:
    bool counted() const;   // else what THIN takes is known only as it plays
    bool needsFilter(const Bind& b) const;
    void thin(int d);

    Panel& p_;
    FxMode& fx_;
};

}  // namespace app

#endif
