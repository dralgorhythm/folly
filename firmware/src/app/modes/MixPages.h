#ifndef __APP_MODES_MIXPAGES_H
#define __APP_MODES_MIXPAGES_H

#include "app/Fmt.h"
#include "app/modes/ModeController.h"
#include "app/modes/Views.h"

namespace app {

class FxMode;

// MIX's pages: the lane's stage, its SCOPE and its EQ, then a full page for each thing that is done to every lane, behind nine dots and the key of the lane's own; MixerMode owns them. The last knob is how much: of the lane on show where there is a share of its own (its PUMP, its send), else of all.
// The three bars go up a level where there is one: the MODEL, and what is set once and left. A page shows only the knobs its model hears.
class MixPages final : public ModeController {
   public:
    // The lane's half first: MIX itself, its SCOPE, and its EQ. Then everything's, by the key each stands behind with nine dots (Views.cpp wholeFaces): COLOUR, FX, MIX
    enum Page : uint8_t { Theatre, Scope, LaneEq, Filter, SendA, SendB, Whole, Eq, Comp, Pump, PAGES };
    struct Run { Page first; uint8_t n; Place key; };   // the pages behind one key: the arrows go round in them
    static Run runOf(int page);
    static int wholeOf(Place key);   // the first page of everything's half of that key's place, or -1: it has none
    enum Tag : int16_t { Model = B::Mode + 3, Time, Preset };   // Model: arg the send slot, what it holds and that effect's model (app/FxKinds.h). Time: DELAY's MODE and TIME. Preset: the effect's knobs by a name (app/FxPresets.h)
    static constexpr uint32_t kEverything = 0xf4c868;    // gold: the bar of a value every lane shares

    MixPages(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    void open(int page);
    void step(int way) { const Run r = run(); open(r.first + (page_ - r.first + way + r.n) % r.n, way); }
    Page page() const { return page_; }
    Run run() const { return runOf(page_); }
    bool whole() const { return page_ >= Filter; }                       // everything's half
    bool beside() const { return page_ != Theatre && page_ != Scope && page_ != Whole; }   // it has knobs of its own: the stage and SCOPE have MIX's (TheatreKnobs)
    bool choosing() const { return up_; }
    // Where the page's knobs stand on the panel: place i has knob order()[i] of knobs(). nullptr: as knobs() lists them
    const uint8_t* order() const;
    void level(bool on) { up_ = on; presets_ = false; }   // the choosing knobs shown, or put away (app/KeyFeel.h)
    int view() const;                // the effect on show, as FxView: a send slot's is what it holds
    int off() const;                 // what the Ground on show can switch off here (FxOff)
    const char* name() const;      // "DELAY": the page on show
    void title(Text& t) const;       // "DELAY · TAPE · EVERY LANE"
    int models() const;              // how many names the choosing knob goes through; model(), modelName(): the one that is on, and each
    bool level() const { return page_ == SendA || page_ == SendB; }   // what it is, its model and a preset are chosen a level up (FILTER has MODEL among its eight)
    bool behind() const { return page_ == LaneEq || page_ == Eq; }   // the lane's EQ and everything's lie behind each other
    void turnOver(bool on) { over_ = on; }                           // ... and that one's knobs are here (Ui::turnOver)
    bool over() const { return over_; }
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
    void whyNot(const Bind& b) const;   // the knob just turned is not heard while another stands at rest: a word that names that one

   private:
    void open(int page, int way);
    struct Knob;
    const Knob* knobs(bool up) const;   // the page's eight; `up`: the level above it, whose lower row is the page's
    int slot() const { return page_ == SendB; }
    int presets() const;
    int preset() const;          // -1: the knobs stand on none of them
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

}  // namespace app

#endif
