#ifndef __APP_MODES_MIXPAGES_H
#define __APP_MODES_MIXPAGES_H

#include "app/Fmt.h"
#include "app/modes/ModeController.h"
#include "app/modes/Views.h"

namespace app {

class FxMode;

// MIX's pages (MixerMode owns them): the lane's stage, SCOPE and EQ, then, behind nine dots and the key of the lane's
// own, a page for each thing done to every lane. The last knob is how much: of the lane on show where it has a share
// (its PUMP, its send), else of all. A page shows only the knobs its model hears.
class MixPages final : public ModeController {
   public:
    // The lane's half first, then everything's, by key: COLOUR, FX, MIX (Views.cpp)
    enum Page : uint8_t { Theatre, Scope, LaneEq, Filter, SendA, SendB, Whole, Eq, Comp, Pump, PAGES };
    struct Run {
        Page first;
        uint8_t n;
        Place key;
    };   // behind one key: the arrows go round in them
    static Run runOf(int page);
    static int wholeOf(Place key);   // the first page of everything's half; -1: none
    // Model: arg the send slot; its effect and that one's model (app/FxKinds.h). Time: DELAY's MODE and TIME. Preset:
    // app/FxPresets.h
    enum Tag : int16_t { Model = B::Mode + 3, Time, Preset };
    static constexpr uint32_t kEverything = 0xf4c868;   // gold: a value every lane shares

    MixPages(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    void open(int page);
    void step(int way) {
        const Run r = run();
        open(r.first + (page_ - r.first + way + r.n) % r.n, way);
    }
    Page page() const { return page_; }
    Run run() const { return runOf(page_); }
    bool whole() const { return page_ >= Filter; }
    // the others have MIX's knobs (TheatreKnobs)
    bool beside() const { return page_ != Theatre && page_ != Scope && page_ != Whole; }
    bool choosing() const { return up_; }
    void level(bool on) {
        up_ = on;
        presets_ = false;
    }
    int view() const;   // an FxView: a send slot's is what it holds
    int off() const;   // an FxOff
    const char* name() const;
    void title(Text& t) const;   // "DELAY · TAPE · EVERY LANE"
    int models() const;
    // a level above to choose on (FILTER has MODEL among its eight)
    bool level() const { return page_ == SendA || page_ == SendB; }
    // the lane's EQ and everything's lie behind each other
    bool behind() const { return page_ == LaneEq || page_ == Eq; }
    void turnOver(bool on) { over_ = on; }   // that one's knobs are here (Ui::turnOver)
    bool over() const { return over_; }
    int model() const;
    const char* modelName(int i) const;
    int choices() const { return presets_ ? presets() : models(); }   // of the knob turned last
    int choice() const { return presets_ ? preset() : model(); }
    const char* choiceName(int i) const;
    static bool laneKnob(Page page, int i);

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    const void* value(const Bind& b) const override;
    bool key(Key k) override;
    // the knob just turned is not heard while another stands at rest: names that one
    void whyNot(const Bind& b) const;

   private:
    void open(int page, int way);
    struct Knob;
    const Knob* knobs(bool up) const;   // `up`: the level above, whose lower row is the page's
    int slot() const { return page_ == SendB; }
    int presets() const;
    int preset() const;   // -1: none of them
    void turnModel(int d);
    void turnPreset(int d);
    void turnTime(int d);
    int tempo() const;
    bool fed() const;
    void reset();

    Panel& p_;
    FxMode& fx_;
    Page page_ = Theatre;
    bool up_ = false, presets_ = false, over_ = false;
};

}   // namespace app

#endif
