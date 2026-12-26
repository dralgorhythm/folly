#ifndef __GFX_SCENES_THEATREPLAY_H
#define __GFX_SCENES_THEATREPLAY_H

#include "gfx/Ensemble.h"
#include "gfx/Heard.h"
#include "gfx/scenes/Theatre.h"

// What plays on the paper theatre's stage: one lane with whatever effects it has (play), and all ten with one of them in front, or the whole mix (playAll).
// Each effect is a piece of its own, and one that is not there costs nothing.
namespace gfx {
namespace theatre {

constexpr int kTones = 3;   // count-ok: LOW, MID, HIGH
constexpr float kLowHz = 220.0f, kHighHz = 3200.0f;   // fx/FxTone.h's corners, until they are moved
struct Corners { float low = kLowHz, high = kHighHz; };   // where the three parts meet, Hz
float lift(const float db[kTones], float hz, const Corners& at);   // how far a tone lifts a pitch: each part has its share of it

// What comes back of the sound, from a delay, a reverb or a chorus
struct Back {
    enum Kind : uint8_t { None, Echo, Room, Swim };
    Kind kind = None;
    float amount = 0.0f;       // 0..1, how loud it comes back
    float ms = 0.0f;           // an echo's time, a room's decay, a chorus's turn
    float again = 0.0f;        // an echo's feedback, 0..1
};

struct Play {
    static constexpr int kBacks = 3;
    uint32_t c = 0xffffff;     // the lane's colour
    Moves moves;
    float heat = 0.0f;         // DRIVE, 0..1: the edge catches fire
    int step = 1, block = 1;   // BITS and RATE: heights in steps, and columns in blocks, of art pixels
    float tone[kTones] = {};   // dB
    Corners meet;
    int turned = -1;           // the part being turned: its edge is lit
    float comp = 0.0f;         // COMP, 0..1
    float pump = 0.0f;         // PUMP, 0..1, and how far it presses the lane down now
    float dip = 0.0f;
    uint32_t pumps = 0xffffff; // whose hits they are
    int echoes = 3;            // count-ok: how many rows of an echo there is room for, to six
    Back back[kBacks];
};

void play(Canvas& cv, const Heard& heard, const Play& p);

// One of the ten
struct Player {
    uint32_t c = 0xffffff;
    float gain = 0.0f;         // dB, its fader's; kOff: not heard
    float pan = 0.0f;          // -1..1
    float pump = 0.0f;         // 0..1
};
constexpr float kOff = -60.0f;

struct Whole {
    const Player* lanes = nullptr;   // cap::kLanes of them
    int picked = 0;
    bool playing = false;
    bool all = false;                // the knob key held: everything, in gold. Else the lane picked stands in front
    Play play;                       // the picked lane's own knobs, and the moves and `pumps` of both layers (not its `dip`)
    float duck = 0.0f;               // how far PUMP's hits press now, 0..1
    // the mix's own, and they show in both layers
    float filter = 0.0f;             // -1..1: under 0 the high pitches go, over 0 the low ones. The slot of FILTER holds one of three (fx/FxPunch.h), the others are 0:
    float repeat = 0.0f;             // -1..1: every row is cut in slices, twice as many at each stop; under 0 (triplets) with more air between them
    float tape = 0.0f;               // -1..1: under 0 it stops, the rows slide down in pitch and sag; over 0 it wobbles
    float tone[kTones] = {};         // dB
    Corners meet;
    int turned = -1;                 // the part being turned, as in Play
    float width = 1.0f;              // 0..2
    float comp = 0.0f;               // 0..1
    float lengthMs = 0.0f;           // of PUMP. A turn of it sends the sun up once, and it sinks as slowly as that
    float into = 0.0f;               // DELAY INTO REVERB, 0..1
    float main = 1.0f;               // MAIN, 0..1: how high the land stands, flat at 0
};

// `heard`: the picked lane, `ten`: all. The picked lane's Heard opens with openWith().
void playAll(Canvas& cv, const Heard& heard, const Ensemble& ten, const Whole& w);
void openWith(const Ensemble& ten, int lane, float was[Heard::kSpan]);

}  // namespace theatre
}  // namespace gfx

#endif
