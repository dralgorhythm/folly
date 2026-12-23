#ifndef __GFX_SCENES_THEATREPLAY_H
#define __GFX_SCENES_THEATREPLAY_H

#include "gfx/Heard.h"
#include "gfx/scenes/Theatre.h"

// One lane on the paper theatre's stage with whatever effects it has. Each effect is a piece of its own, and one that is not there costs nothing: a page
// fills in the ones its lane goes through, from any knob, slot or order, and the picture follows.
namespace gfx {
namespace theatre {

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
    static constexpr int kParts = 3;   // count-ok: LOW, MID, HIGH, split where fx/FxTone.h does
    uint32_t c = 0xffffff;     // the lane's colour
    Moves moves;
    float heat = 0.0f;         // DRIVE, 0..1: the edge catches fire
    int step = 1, block = 1;   // BITS and RATE: heights in steps, and columns in blocks, of art pixels
    float tone[kParts] = {};   // dB
    int turned = -1;           // the part being turned: its edge is lit
    float comp = 0.0f;         // COMP, 0..1
    float pump = 0.0f;         // PUMP, 0..1, and how far it presses the lane down now
    float dip = 0.0f;
    uint32_t pumps = 0xffffff; // whose hits they are
    Back back[kBacks];
};

void play(Canvas& cv, const Heard& heard, const Play& p);

}  // namespace theatre
}  // namespace gfx

#endif
