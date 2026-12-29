#ifndef __APP_UIFRAMESTATE_H
#define __APP_UIFRAMESTATE_H

#include <stdint.h>

#include "app/Cards.h"
#include "app/Cell.h"
#include "app/LaneTrack.h"
#include "app/Model.h"
#include "gfx/Bench.h"
#include "gfx/Moments.h"
#include "gfx/Moves.h"

// The snapshot a frame is drawn from. Ui::frame() fills it after settle(); gfx::drawScreen() reads only this. Not
// atomic against the interrupt: a copy mid-step can mix two steps' fields for one frame.
namespace audio {
class WaveBanks;
}

namespace app {

struct TransportView {
    uint8_t playing = 0, songPlaying = 0, pat = 0, fill = 0, songIdx = 0, playRow = 0, repLeft = 0;
    int8_t nextPat = -1;
    int16_t shownStep = -1;
    uint8_t shownPass = 0;
    uint32_t rideAway = 0;
    uint16_t groundSteps = cap::kStepsPerBar;
    int32_t gstep = -1;   // counted from PLAY
    uint8_t stepPart = 0;   // of the step, 0..255
    uint16_t bpm = 0;   // as heard
    const char* waitsFor = nullptr;   // the clock PLAY waits for; null: none
    uint16_t chordBar = 0;   // of the chord heard: bar, degree and ChordFlags
    uint8_t chordDegree = 0, chordFlags = 0;
    // 0..1; stopped 0
    float through(int steps) const {
        return playing && shownStep >= 0 ? ((float)(shownStep % steps) + (float)stepPart / 256.0f) / (float)steps
                                         : 0.0f;
    }
};

// Waiting for the bar line (core/Landing.h) or, a Ground, for the end of the one playing. `mutes` to `late`: a bit a
// lane.
struct WaitingView {
    uint16_t mutes = 0;
    uint16_t into = 0, outOf = 0;   // Transport::seat
    uint16_t late = 0;   // of those, too late for this bar line
    uint16_t card[kTableSlots] = {};
    uint8_t lifts = 0;   // a bit a slot
    uint8_t worlds = 0;   // a bit a world slot
    int8_t chord = -1;   // a degree, -1: none
    bool beat = false;   // waiting marks pulse with it
    bool song = false;   // or a Round dealt while one plays
    uint8_t round = 0;   // 0: a song
    const char* name = nullptr;   // null: this song's own
    int8_t ground = -1;
    uint8_t beats = 0;   // to the bar line: 4 to 1; 0 while nothing sounds
    uint8_t songBars = 0, groundBars = 0;   // until they come in; 0: at the bar line
    // What a song coming at the bar line takes with it never lands, so it is not here (Ui::waiting).
    bool atBar() const { return soon() || (song && !songBars) || (ground >= 0 && !groundBars); }
    bool any() const { return song || ground >= 0 || late || soon(); }
    bool soon() const {
        return mutes || ((into | outOf) & ~late) || card[0] || card[1] || card[2] || lifts || worlds || chord >= 0;
    }
    static_assert(kTableSlots == 3, "soon() asks every slot");
};

constexpr int kShiftMapParts = 3;   // drawn and removed in thirds, left to right

constexpr uint32_t kLongAgoMs = gfx::kMovesLongAgo;
struct UiFrameState {
    TransportView tp;
    uint16_t group = 0;   // MIX: the lanes that turn together, a bit a lane
    WaitingView wait;
    float home[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // TEMP: where on its bar a knob goes home to; < 0: not moved
    float live[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // where on its bar a mover has the knob now; < 0: nowhere
    Cell cells[8];
    float mover[cap::kMovers] = {};   // on their DEPTH knobs' scale (MOD only)
    int voices[kSounds] = {};
    float level[kSounds] = {};   // 0..1 of full scale (MIX only)
    int degradeLevel = 0;   // the CPU governor's ladder steps
    float duck = 0.0f;   // 0..1 (MIX and COLOUR only)
    int active = -1;   // -1: none
    uint32_t turnMs = kLongAgoMs;
    gfx::TurnWay turnWay;
    int late = -1, lateValue = 0;   // the list knob still drawn at lateValue (Ui::pictureLater); -1: none
    int swap = -1;   // the one redrawn `swapMs` ago (gfx::Swap); -1: none
    uint32_t swapMs = kLongAgoMs;
    int uncoverWay = 0;   // a new page is being uncovered (Panel::uncovers); 0: none
    float uncovered = 1.0f;
    bool arrives = false;
    uint32_t uncoverId = 0;   // new for each place, press and turn: the same id is the same picture, opened further
    uint8_t shiftMap = 0;   // parts shown, of kShiftMapParts
    gfx::Moves moves;
    gfx::Moments moments;
    float chase = 0.0f;   // follows the page's first knob, on its bar
    int chaseWay = 0;   // 1 up, -1 down, 0: there
    uint32_t nowMs = 0;
    uint32_t hitAgeMs = 0;
    uint8_t hitSlice = 0;
    bool sounding = false;   // the selected lane has a voice sounding, or was just struck
    bool plays = false;   // the transport runs, or a hit by hand plays out
    const audio::WaveBanks* banks = nullptr;
    gfx::LiveIn heard;   // LIVE's page only
    LaneTrack track[cap::kLanes];   // HOME only
    uint8_t glow[cap::kLanes] = {};   // 255 on a hard hit, then down in kGlowSteps
    uint8_t energy = 1;   // stopped, the resting level
    uint16_t cards[kTableSlots] = {};
    CardLife cardLeft[kTableSlots] = {};
    uint16_t thrown[cap::kSendSlots] = {};
    bool hand = false;   // HAND's key held
};

}   // namespace app

#endif
