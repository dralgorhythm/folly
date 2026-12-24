#ifndef __APP_MODES_MIXPAGES_H
#define __APP_MODES_MIXPAGES_H

#include "app/Fmt.h"
#include "app/modes/ModeController.h"

namespace app {

class FxMode;

// The pages beside MIX, a full page for each thing that is done to every lane. The arrows go through them and round again; MixerMode owns them. The last knob is how much: of the lane on show where there is a share of its own (its PUMP, its send), else of all.
// The three bars go up a level where there is one: the MODEL, and what is set once and left. A page shows only the knobs its model hears.
class MixPages final : public ModeController {
   public:
    enum Page : uint8_t { Theatre, Filter, Eq, Comp, Pump, SendA, SendB, PAGES };   // MIX's faces (app/modes/Views.cpp kMix): Theatre is MIX itself
    enum Tag : int16_t { Model = B::Mode + 3, Time, Preset };   // Model: arg the send slot, what it holds and that effect's model (app/FxKinds.h). Time: DELAY's MODE and TIME. Preset: the effect's knobs by a name (app/FxPresets.h)
    static constexpr uint32_t kEverything = 0xf4c868;    // gold: the bar of a value every lane shares

    MixPages(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    void open(int page);
    Page page() const { return page_; }
    bool choosing() const { return up_; }
    // Where the page's knobs stand on the panel: place i has knob order()[i] of knobs(). nullptr: as knobs() lists them
    const uint8_t* order() const;
    void level(bool on) { up_ = on; presets_ = false; }   // the choosing knobs shown, or put away (app/KeyFeel.h)
    int view() const;                // the effect on show, as FxView: a send slot's is what it holds
    int off() const;                 // what the Ground on show can switch off here (FxOff)
    void title(Text& t) const;       // "DELAY · TAPE · EVERY LANE"
    int models() const;              // how many names the choosing knob goes through; model(), modelName(): the one that is on, and each
    int model() const;
    const char* modelName(int i) const;
    int choices() const { return presets_ ? presets() : models(); }   // the names on show while choosing: the last knob turned says whose
    int choice() const { return presets_ ? preset() : model(); }
    const char* choiceName(int i) const;
    static bool laneKnob(Page page, int i);   // the lane's own: with several lane keys held it turns them all

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    const void* value(const Bind& b) const override;
    bool key(Key k) override;

   private:
    struct Knob;
    const Knob* knobs() const;   // the page's eight
    const char* name() const;
    int slot() const { return page_ == SendB; }
    int presets() const;
    int preset() const;          // -1: the knobs stand on none of them
    void turnModel(int d);
    void turnPreset(int d);
    void turnTime(int d);
    int tempo() const;
    bool fed() const;
    void whyNot(const Bind& b) const;
    void reset();

    Panel& p_;
    FxMode& fx_;
    Page page_ = Theatre;
    bool up_ = false, presets_ = false;
};

}  // namespace app

#endif
