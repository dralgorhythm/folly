#pragma once
#include <stdint.h>

#include "app/Ui.h"

// What a board session looks at to time the screen (board/Session.h LoadViews, LoadWorlds): it opens one view after another and plays each twice as long
// as a part, first left alone, then with one knob turning back and forth. Only keys and knobs, so a host test walks it (tests/board/test_session_views.cpp).
namespace board {

class ViewTour {
   public:
    enum Kind : uint8_t { Views, Worlds, Engines };   // Views: the pages that move most; Worlds: WORLD, on each world in turn; Engines: each engine's scenes, and pages K8 did not time
    explicit ViewTour(Kind k) : kind_(k) {}
    static int count(Kind k);

    // Once a pass of the main loop while playing. True when a part has just ended: name() and turning() say which one, until the next pass.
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

// What each kind looks at. Views: the demo set with every lane in, and a STRING on lane 6. Worlds: the stress scene with the first world on the last lane.
// Engines: the demo set with every lane in, an engine each on the first eight.
void makeViewsScene(app::Project& pj);
void makeWorldsScene(app::Project& pj);
void makeEnginesScene(app::Project& pj);

// FX, SLOTS, its rows from the top: wherever the page stood last (it comes back there)
enum SlotsRow : uint8_t { SlotsSetup, SlotsSendA, SlotsSendB };
void openSlots(app::Ui& ui, SlotsRow row);

}  // namespace board
