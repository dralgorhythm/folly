#ifndef __APP_MODES_MIXPAGES_H
#define __APP_MODES_MIXPAGES_H

#include "app/Fmt.h"
#include "app/modes/ModeController.h"
#include "app/modes/Views.h"

namespace app {

class FxMode;

// MIX's pages (MixerMode owns them): the lane's MIX, SCOPE and EQ, then, with nine dots, those for every lane. The last
// knob is the amount: the shown lane's where it has a share (PUMP, a send), else everybody's. Only knobs the model
// hears are shown.
class MixPages final : public ModeController {
   public:
    // The lane's pages, then everybody's by key: COLOUR, FX, MIX (Views.cpp)
    enum Page : uint8_t { Theatre, Scope, LaneEq, Filter, SendA, SendB, Whole, Eq, Comp, Pump, PAGES };
    struct Run {
        Page first;
        uint8_t n;
        Place key;
    };   // the pages behind one key: the arrows go round in them
    static Run runOf(int page);
    static int wholeOf(Place key);   // everybody's first page; -1: none
    // Model: arg is the send slot; its effect and that one's model (app/FxKinds.h). Time: DELAY's MODE and TIME.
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
    int view() const;   // an FxView: for a send slot, its effect's
    int off() const;   // an FxOff
    const char* name() const;
    void title(Text& t) const;   // "DELAY · TAPE · EVERY LANE"
    int models() const;
    // has a level above for MODEL and PRESET
    bool level() const { return page_ == SendA || page_ == SendB; }
    // the lane's EQ and everybody's lie behind each other
    bool behind() const { return page_ == LaneEq || page_ == Eq; }
    void turnOver(bool on) { over_ = on; }   // show the other one's knobs (Ui::turnOver)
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
    // says which other knob must be turned up before this one is heard
    void whyNot(const Bind& b) const;

   private:
    void open(int page, int way);
    struct Knob;
    const Knob* knobs(bool up) const;   // `up`: the level above; its lower row is the page's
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
