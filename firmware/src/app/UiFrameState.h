#ifndef __APP_UIFRAMESTATE_H
#define __APP_UIFRAMESTATE_H

#include <stdint.h>

#include "app/Cards.h"
#include "app/Cell.h"
#include "app/LaneTrack.h"
#include "app/Model.h"
#include "gfx/Moments.h"
#include "gfx/Moves.h"

// The snapshot a frame is drawn from. Ui::frame() fills it after settle(); gfx::drawScreen() reads it, never the volatile Transport or the engine roles. Not atomic against the interrupt: a copy mid-step can mix two steps' fields for one frame.
namespace audio { class WaveBanks; }

namespace app {

// app/Transport.h has the meaning of each.
struct TransportView {
    uint8_t playing = 0, songPlaying = 0, pat = 0, fill = 0, songIdx = 0, playRow = 0, repLeft = 0;
    int8_t nextPat = -1;
    int16_t shownStep = -1;
    uint8_t shownPass = 0;
    uint32_t rideAway = 0;
    uint16_t groundSteps = cap::kStepsPerBar;
    int32_t gstep = -1;     // counted from PLAY
    uint8_t stepPart = 0;   // how far it has sounded, 0..255
    uint16_t bpm = 0;   // the tempo heard
    const char* waitsFor = nullptr;   // playing, and silent: the clock that has to come first
    uint16_t chordBar = 0;   // the chord heard: its bar, its degree and ChordFlags
    uint8_t chordDegree = 0, chordFlags = 0;
    float through(int steps) const { return playing && shownStep >= 0 ? ((float)(shownStep % steps) + (float)stepPart / 256.0f) / (float)steps : 0.0f; }   // 0..1; stopped 0
};

// Asked for, waiting for the bar line (core/Landing.h) or, a Ground, for the end of the one playing.
struct WaitingView {
    uint16_t mutes = 0;                 // a bit a lane
    uint16_t into = 0, outOf = 0;       // a bit a lane (Transport::seat)
    uint16_t late = 0;                  // of those, too late for this bar line
    uint16_t card[kTableSlots] = {};    // 0: none
    uint8_t lifts = 0;                  // a bit a slot
    uint8_t worlds = 0;                 // a bit a world slot
    int8_t chord = -1;                  // the degree tapped, -1: none
    bool beat = false;                  // waiting marks pulse with it
    bool song = false;                  // or a Round dealt while one plays
    uint8_t round = 0;                  // 0: a song
    const char* name = nullptr;         // null: this song's own
    int8_t ground = -1;                 // -1: none
    uint8_t beats = 0;                  // to the bar line: 4 to 1; 0 while nothing sounds
    uint8_t songBars = 0, groundBars = 0;   // until they come in; 0: at the bar line
    // What a song coming at the bar line takes with it never lands, so it is not here (Ui::waiting).
    bool atBar() const { return soon() || (song && !songBars) || (ground >= 0 && !groundBars); }
    bool any() const { return song || ground >= 0 || late || soon(); }
    bool soon() const { return mutes || ((into | outOf) & ~late) || card[0] || card[1] || card[2] || lifts || worlds || chord >= 0; }
    static_assert(kTableSlots == 3, "soon() asks every slot");
};

constexpr int kShiftMapParts = 3;   // drawn and taken away in thirds, left to right

constexpr uint32_t kLongAgoMs = gfx::kMovesLongAgo;
struct UiFrameState {
    TransportView tp;
    uint16_t group = 0;         // MIX: the lanes held to turn together, a bit a lane
    WaitingView wait;
    float home[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // TEMP: where on its bar a knob goes home to, < 0: not moved
    float live[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // where on its bar a mover has the knob now, < 0: nowhere
    Cell cells[8];
    float mover[cap::kMovers] = {};   // on their DEPTH knobs' scale (the MOD page; 0 elsewhere)
    int voices[kSounds] = {};
    float level[kSounds] = {};   // 0..1 of full scale (the MIX page; 0 elsewhere)
    int degradeLevel = 0;       // ladder steps of the CPU governor
    float duck = 0.0f;          // how far DUCK is down, 0..1 (MIX and COLOUR; 0 elsewhere)
    int active = -1;            // the knob being turned, -1: none
    uint32_t turnMs = kLongAgoMs;
    gfx::TurnWay turnWay;
    int late = -1, lateValue = 0;   // the list knob the picture still shows at lateValue (Ui::pictureLater), -1: none
    int swap = -1;              // the one it left `swapMs` ago (gfx::Swap), -1: none
    uint32_t swapMs = kLongAgoMs;
    int uncoverWay = 0;         // a new place is being uncovered (Panel::uncovers), 0: none
    float uncovered = 1.0f;     // 0..1
    bool arrives = false;
    uint32_t uncoverId = 0;     // new for each place, press and turn: the same id is the same picture, opened further
    uint8_t shiftMap = 0;       // how much is up, in kShiftMapParts
    gfx::Moves moves;           // for the selected lane
    gfx::Moments moments;       // over HOME and the Worlds
    float chase = 0.0f;         // runs after the page's first knob, on its bar
    int chaseWay = 0;           // 1 up, -1 down, 0: there
    uint32_t nowMs = 0;
    uint32_t hitAgeMs = 0;      // of the selected lane
    uint8_t hitSlice = 0;
    bool sounding = false;      // the selected lane has a voice sounding, or was just struck
    bool plays = false;         // the transport runs, or a hit by hand plays out
    const audio::WaveBanks* banks = nullptr;   // null: none
    LaneTrack track[cap::kLanes];   // HOME; empty elsewhere
    uint8_t glow[cap::kLanes] = {};   // how lit each lane's swatch is: 255 on a hard hit, then down in kGlowSteps
    uint8_t energy = 1;         // stopped, the resting level
    uint16_t cards[kTableSlots] = {};      // 0: none
    CardLife cardLeft[kTableSlots] = {};
    uint16_t thrown[cap::kSendSlots] = {}; // a bit a lane
    bool hand = false;          // HAND's key held: the hand over the page (gfx drawHand)
};

}  // namespace app

#endif
