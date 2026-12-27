#ifndef __APP_UIFRAMESTATE_H
#define __APP_UIFRAMESTATE_H

#include <stdint.h>

#include "app/Cards.h"   // kTableSlots
#include "app/Cell.h"
#include "app/LaneTrack.h"
#include "app/Model.h"   // kSounds
#include "gfx/Moments.h"
#include "gfx/Moves.h"

// The read-only snapshot a frame is drawn from: what the audio interrupt moves (the transport, the voices, the degrade level), copied once so every part
// of one frame agrees, and the eight knob cells, described once. Ui::frame() fills it after settle(); gfx::drawScreen() reads it and never the volatile
// Transport or the engine roles. It holds exactly what the renderer reads today: a new view extends it with the inputs it needs and nothing more
// (.claude/skills/viewport-redesign). Not atomic against the interrupt (a copy mid-step can mix two steps' fields); one frame later it is right again.
namespace audio { class WaveBanks; }

namespace app {

// The Transport fields the screen draws, as plain values (app/Transport.h has the meaning of each).
struct TransportView {
    uint8_t playing = 0, songPlaying = 0, pat = 0, fill = 0, songIdx = 0, playRow = 0, repLeft = 0;
    int8_t nextPat = -1;
    int16_t shownStep = -1;
    uint8_t shownPass = 0;
    uint32_t rideAway = 0;
    uint16_t groundSteps = cap::kStepsPerBar;   // the length of the Ground playing
    int32_t gstep = -1;     // that step counted from PLAY (ACCENT's threes fall by it)
    uint8_t stepPart = 0;   // how far that step has sounded, 0..255 of it: what glides between steps
    uint16_t bpm = 0;   // the tempo heard (app/Transport.h tempoHeard)
    const char* waitsFor = nullptr;   // playing, and silent: the clock that has to come first (CLOCK's own word for it)
    uint16_t chordBar = 0;   // the chord heard: its bar in the progression, its degree and ChordFlags (app/Transport.h)
    uint8_t chordDegree = 0, chordFlags = 0;
    float through(int steps) const { return playing && shownStep >= 0 ? ((float)(shownStep % steps) + (float)stepPart / 256.0f) / (float)steps : 0.0f; }   // how far it is in every `steps` steps, 0 to 1; stopped 0
};

// What the player asked for that has not happened yet: it waits for the bar line (core/Landing.h) or, a Ground, for the end of the one playing.
struct WaitingView {
    uint16_t mutes = 0;                 // a bit a lane whose mute will flip
    uint16_t into = 0, outOf = 0;       // a bit a lane that goes into a World, and one that comes out (Transport::seat)
    uint16_t late = 0;                  // ... of those, the ones that came too late for this bar line, and wait for the next
    uint16_t card[kTableSlots] = {};    // the card coming to each slot of the table, 0: none
    uint8_t lifts = 0;                  // a bit a slot whose card lifts
    uint8_t worlds = 0;                 // a bit a world slot whose World was changed
    int8_t chord = -1;                  // the degree tapped, -1: none
    bool beat = false;                  // the first half of a beat: every waiting mark pulses with it
    bool song = false;                  // another song, or a Round dealt while one plays
    uint8_t round = 0;                  // ... which Round, 0: a song
    const char* name = nullptr;         // ... and what it is called, null: this song's own row
    int8_t ground = -1;                 // the Ground queued, -1: none
    uint8_t beats = 0;                  // to the bar line, the one sounding with them: 4 to 1; 0 while nothing sounds
    uint8_t songBars = 0, groundBars = 0;   // to where the song, and the Ground, come in; 0: at the bar line
    // Something comes in at the bar line. What a song that comes there takes with it never lands, so it is not here at all (Ui::waiting).
    bool atBar() const { return soon() || (song && !songBars) || (ground >= 0 && !groundBars); }
    bool any() const { return song || ground >= 0 || late || soon(); }      // the footer's NEXT is there
    bool soon() const { return mutes || ((into | outOf) & ~late) || card[0] || card[1] || card[2] || lifts || worlds || chord >= 0; }
    static_assert(kTableSlots == 3, "soon() asks every slot");   // count-ok: When, What, Where
};

constexpr int kShiftMapParts = 3;   // it is drawn and taken away in thirds, left to right

constexpr uint32_t kLongAgoMs = gfx::kMovesLongAgo;
struct UiFrameState {
    TransportView tp;
    uint16_t group = 0;         // MIX: the lanes whose keys are held, that turn together (a bit a lane); 0: none
    WaitingView wait;
    float home[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // count-ok: the eight knobs. TEMP: where the bar of a knob it moved goes home to, < 0: not moved
    float live[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // count-ok: the same. Playing: where on its bar a knob a mover moves sounds now, < 0: nothing moves it
    Cell cells[8];              // the knob strips, as Ui::cells() describes them
    float mover[cap::kMovers] = {};   // what the selected lane's movers give out now, on their DEPTH knobs' scale (the MOD page; 0 elsewhere)
    int voices[kSounds] = {};    // the voices each part has sounding (the MIXER meters)
    float level[kSounds] = {};   // what each lane adds to the mix, 0..1 of full scale (the MIX page; 0 elsewhere)
    int degradeLevel = 0;       // ladder steps the CPU governor has applied (0 while it is off)
    float duck = 0.0f;          // how far DUCK's envelope is down now, 0..1, its DEPTH in it (MIX and COLOUR; 0 elsewhere)
    int active = -1;            // the knob being turned (its capsule lights: design 5), -1 none
    uint32_t turnMs = kLongAgoMs;   // since a knob last turned
    gfx::TurnWay turnWay;       // ... and which way
    int late = -1, lateValue = 0;   // a list knob turned fast: the page's picture still shows this knob at this value (Ui::pictureLater), -1 none
    int swap = -1;              // ... or has left it `swapMs` ago (gfx::Swap), -1 none
    uint32_t swapMs = kLongAgoMs;
    int uncoverWay = 0;         // a new place is being uncovered (Panel::uncovers), 0: none
    float uncovered = 1.0f;     // ... how much of it is, 0..1
    bool arrives = false;       // ... or was so a moment ago
    uint32_t uncoverId = 0;     // ... another number for each place, and after each press and turn: the same one is the same picture, opened further
    uint8_t shiftMap = 0;       // SHIFT held alone: how much of the panel map lies over the page (C2), in kShiftMapParts
    gfx::Moves moves;           // the clocks a scene goes by, for the selected lane
    gfx::Moments moments;       // the big moments of a set: what is in the air over HOME and the Worlds
    float chase = 0.0f;         // what runs after the page's first knob, on that knob's bar: it gets there at a runner's pace, not click by click
    int chaseWay = 0;           // ... and which way it is running: 1 up, -1 down, 0: it is there
    uint32_t nowMs = 0;         // when this frame is: what eases from picture to picture goes by it
    uint32_t hitAgeMs = 0;      // since the selected lane last played a note
    uint8_t hitSlice = 0;       // Transport::hitSlice, the selected lane's
    bool sounding = false;      // that lane has a voice sounding (or was struck a moment ago and is about to)
    bool plays = false;         // its picture plays: the transport runs, or a hit by hand still plays out in it
    const audio::WaveBanks* banks = nullptr;   // PRISM's card banks (the sound pages' waves), null: none
    LaneTrack track[cap::kLanes];   // what the lanes that play by themselves just played (HOME; empty elsewhere)
    uint8_t glow[cap::kLanes] = {};   // HOME, CABLES, LANES: how lit each lane's swatch is, 0..255: full on a hard hit, then down in kGlowSteps
    uint8_t energy = 1;         // the Energy level sounding (EnergyLevel); stopped, the one the Ground rests at
    uint16_t cards[kTableSlots] = {};      // the card on each slot of the table, 0: none
    CardLife cardLeft[kTableSlots] = {};   // the bars it has left
    uint16_t thrown[cap::kSendSlots] = {}; // THROW: the lanes thrown into each send slot, a bit a lane
    bool hand = false;          // HAND's key held: the hand over the page (gfx drawHand)
};

}  // namespace app

#endif
