#pragma once
#include <stdint.h>

#include "app/Ui.h"

// What a board session looks at to time the screen (LoadViews): one view after another, each in two parts, first left
// alone, then with one knob turning back and forth. Only keys and knobs, so a host test walks it
// (tests/board/test_session_views.cpp).
namespace board {

class ViewTour {
   public:
    // Views: the pages that move most; Engines: each engine's scenes, and other pages; Live: the pages that draw the
    // sound as it plays, in a song that leaves the main loop little time
    enum Kind : uint8_t { Views, Engines, Live };
    explicit ViewTour(Kind k) : kind_(k) {}
    static int count(Kind k);

    // Once a pass of the main loop while playing. True when a part has just ended: name() and turning() say which one,
    // until the next pass.
    bool step(app::Ui& ui, uint32_t now);
    const char* name() const;
    bool turning() const { return turning_; }
    bool done() const { return at_ >= count(kind_); }

    static constexpr uint32_t kPartMs = 8000;

   private:
    void open(app::Ui& ui);
    Kind kind_;
    int at_ = -1;
    bool turning_ = false, ended_ = false;
    uint32_t from_ = 0, turnedAt_ = 0;
    int turns_ = 0;
};

// What each kind looks at: the demo set with every lane in. Views: a STRING on lane 6. Engines: an engine each on the
// first eight. Live: LEMON SODA, its FM lane on PRISM.
void makeViewsScene(app::Project& pj);
void makeEnginesScene(app::Project& pj);
void makeLiveScene(app::Project& pj);

}   // namespace board
