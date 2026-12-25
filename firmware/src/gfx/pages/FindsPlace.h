// A place of FINDS (gfx/pages/Finds.cpp): its two pictures, the figures its eight things are drawn with, and how they move and light it. One file each
// (FindsBeach.cpp and its like), and a line in kPlaces. The tables are printed by the place's painter (tools/art/finds_<place>.py).
#pragma once

#include "gfx/pages/Page.h"
#include "app/Staged.h"

#if DBOY_FINDS
#include "gfx/KnockFace.h"
#include "gfx/scenes/Shapes.h"

namespace gfx::page {

constexpr uint32_t kFindHalo = 0x8fd0c0;    // the picked one's edge

struct Pose { Figure ink, flat; int16_t x, y; };   // as painted, and its bare shape; its place in the picture. In art pixels
struct Part { Figure f; int16_t x, y; };
struct Look {
    const Pose* poses;
    Part outline, shadow;     // of the shape it has before it is found (a shadow of no width: none)
    uint32_t own, ownLit;     // its two colours beside the sheet's twelve
};
struct Spot { int x, y; };    // how far a thing is from where it was painted, in screen pixels
struct Seen {
    Pose pose;
    Spot off;
    int flip;
};

struct FindScene;
struct Thing {   // one of them, about to be drawn
    Canvas& cv;
    const Backdrop& sheet;
    const FindScene& in;
    int i;            // of its place's eight
    uint8_t there;    // a bit for each of the eight that has been found
    bool picked;
    float t, g;       // its own time in seconds; 0..1, coming up
    Seen s;
    const Look& look() const;
};

constexpr int kGlints = 5;
struct FindScene {
    core::UnitId art;             // its picture; its things are on the sheet kCast after it
    const Look* looks;            // in the order of kFindRows
    const uint8_t* backToFront;
    uint32_t unfound, shade;      // what is not there yet, a shadow, and how strong they are, of 255
    uint8_t unfoundA, shadeA;
    Seen (*seen)(const Thing&);   // where it is by now (Thing::s is not set yet)
    void (*missing)(const Thing&);   // not found yet
    void (*around)(const Thing&);    // found: what it does to the place, its light, its shadow. All of these come before
    void (*stands)(const Thing&);    // ... the things
    Glint glint[kGlints];         // where its water shimmers, whatever has been found
};
extern const FindScene kFindsBeach, kFindsVillage, kFindsWoods, kFindsLake;

// What most things do in each of the three
void missing(const Thing&, uint32_t poses = 1);   // its shape, a step from what is behind it; only the picked one has a line round it. `poses`: a bit for each that makes it up
void shadow(const Thing&);
void stands(const Thing&);

void put(const Thing&, const Figure& f, int x, int y, uint32_t c, int alpha, int flip = 0);   // a bare shape
void ink(const Thing&, const Pose& p, Spot off = {0, 0});   // another part of it, as painted
// Hung by its upper edge and swinging, a strip of rows at a time, the lower the further to the side, up to `far` screen pixels; `curl`: how far its foot is
// behind. `rim`: only the line round the picked one, which is drawn first
void hangs(const Thing&, const Pose& p, float swing, float far, float curl, bool rim = false);
void glow(Canvas& cv, float cx, float cy, float rx, float ry, uint32_t c, float strong);      // a soft round light, in art pixels
int wanders(float at, float far, bool& back);   // there and back again at one pace: 0..far..0; `back`: on its way back

}  // namespace gfx::page
#endif
