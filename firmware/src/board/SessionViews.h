#pragma once
#include <stdint.h>

#include "app/Ui.h"

// How a board session times the screen (LoadViews): each view first left alone, then with one knob turning
// (tests/board/test_session_views.cpp).
namespace board {

inline constexpr int kLivePrismLane = 4;

class ViewTour {
   public:
    // Views: the pages that move most; Engines: each engine's scenes; Live: pages that draw the sound, in a song that
    // leaves the main loop little time
    enum Kind : uint8_t { Views, Engines, Live };
    explicit ViewTour(Kind k) : kind_(k) {}
    static int count(Kind k);

    // Once a pass of the main loop while playing. True when a part has just ended: name() and turning() are its own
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

// Engines: an engine each on the first eight. The Live tour's song: playLiveSong (SessionParts.h).
void makeViewsScene(app::Project& pj);
void makeEnginesScene(app::Project& pj);

}   // namespace board
