#ifndef __GFX_MOMENTS_H
#define __GFX_MOMENTS_H

#include <stdint.h>

#include "gfx/Moves.h"   // kMovesLongAgo

// The big moments of a set, seen over HOME's rows and a World's scene as a stage's lights would show them, one motion each:
//   FILL held           light climbs from the foot, to be full on the bar line
//   the drop, or PEAK   that light goes up through the page in one sweep. PEAK that stays: the foot swells on each beat
//   BREAK               the lights go down: shade comes from the top, and stays
//   TEMP held           time is frozen: ferns of ice grow out of the corners of every page (gfx/Frost.h), fast and then ever slower, and melt when TEMP goes home
//   a song or a Round that waits for its bar: a fuse along the top of every page, as long as what is left of the bar
//   a song comes in     a light goes across, left to right
//   a Round comes in    its cards are dealt along the foot
// MomentClock knows what has happened, and when. What stays eases in and out; only what lands on a bar line begins at once, and then at the page's edge.
// Drawn by gfx/pages/Page.cpp drawMoments. tests/app/test_moments.cpp holds it to this.
namespace gfx {

struct Moments {
    static constexpr uint32_t kSweepMs = 700, kAcrossMs = 720, kDealMs = 1600;
    float heat = 1.0f;     // the Energy (app/Energy.h EnergyLevel) on its way to where it is: HOME's embers
    float climb = 0.0f;    // 0..1: FILL's light
    float shade = 0.0f;    // 0..1: BREAK
    float frost = 0.0f;    // 0..1: TEMP held
    float melt = 0.0f;     // 0..1: how far that frost has melted since
    float swell = 0.0f;    // 0..1: PEAK's beat
    float fuse = -1.0f;    // what is left of the bar a change waits for, 1..0; under 0: nothing waits
    uint32_t drop = kMovesLongAgo, song = kMovesLongAgo, deal = kMovesLongAgo;   // ms since each
};

class MomentClock {
public:
    struct Now {
        bool playing = false, temp = false, fill = false;
        bool line = false;         // a bar line is sounding (its first step)
        uint32_t toLineMs = 0;     // to the next one
        uint8_t energy = 1;
        uint8_t songs = 0, deals = 0;   // counted: songs that have come in, Rounds that have
    };
    void tick(uint32_t now, const Now& n);
    Moments at(uint32_t now, float beat) const;   // `beat`: how far into the beat it is, 0..1
    bool moves(uint32_t now) const;               // a picture now would not be the last one
    bool frosts() const { return frosts_; }       // the frost has moved: it lies over every page, the rest over HOME and the Worlds

private:
    float heat_ = 1.0f, climb_ = 0.0f, shade_ = 0.0f, frost_ = 0.0f, melt_ = 0.0f, peak_ = 0.0f;
    uint32_t ms_ = 0, drop_ = 0, song_ = 0, deal_ = 0;
    uint8_t songs_ = 0, deals_ = 0;
    bool begun_ = false, easing_ = false, frosts_ = false, peaked_ = false;
};

}  // namespace gfx

#endif
