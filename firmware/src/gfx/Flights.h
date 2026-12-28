#ifndef __GFX_FLIGHTS_H
#define __GFX_FLIGHTS_H

#include <math.h>

#include "core/PictureId.h"
#include "gfx/Pets.h"

// The birds in the air over a place, drawn on its picture before anything else. They go round while the lane or the
// song plays. A row is a kind and its place; its wings are on the pets' sheet (tools/art/birds.py FLIERS).
namespace gfx {

struct Flight {
    core::UnitId place;
    uint8_t kind, count;   // kind: its column on the sheet
    int16_t x, y;   // art px: the middle of their round
    uint8_t rx, ry;   // how far they go from it
    uint8_t apart;   // of a round, in 256ths: from one bird to the next; 0: they keep a V, kGap wide
    uint16_t roundMs, wingMs;   // wingMs: a picture of the wings
    uint8_t glides;   // of 8 wingbeats
    uint32_t c, lit;
};

namespace flights {
constexpr int kWing = 14, kHigh = 9, kRow = 150, kWings = 3, kGap = 13;   // as tools/art/world_pets.py lays them
enum : uint8_t { SWIFT, NIGHTHAWK, PELICAN, RAVEN, PEREGRINE, HUMMINGBIRD };
constexpr Flight kAll[] = {
    {core::unit::Ringing, SWIFT, 7, 158, 54, 30, 10, 37, 9000, 66, 3, 0x4a4038, 0x6a5e54},
    {core::unit::String, NIGHTHAWK, 4, 74, 46, 22, 9, 64, 15000, 110, 4, 0x6a4050, 0xa86058},
    {core::unit::OpenWater, PELICAN, 5, 112, 34, 34, 3, 0, 50000, 180, 5, 0xdcd2d4, 0xf4ece4},
    {core::unit::Movers, RAVEN, 2, 160, 54, 11, 6, 90, 17000, 130, 5, 0x141830, 0x343a5c},
    {core::unit::FoldCliff, PEREGRINE, 1, 58, 53, 18, 5, 0, 16000, 90, 6, 0x5c6c84, 0xf0d8c0},
    {core::unit::Bow, HUMMINGBIRD, 1, 24, 58, 3, 2, 0, 2600, 66, 0, 0x3c8c58, 0xd55d7b},
};
}   // namespace flights

inline void drawFlights(Canvas& cv, const Backdrop* sheet, const Flight& f, uint32_t runMs) {
    using namespace flights;
    if (!sheet) return;
    for (int i = 0; i < f.count; ++i) {
        // half the birds move in one picture and half in the next: fewer tiles to send
        const uint32_t ms = runMs - (runMs + 33u * (uint32_t)i) % 66u, by = (uint32_t)i * f.apart * f.roundMs / 256u,
                       at = (ms + by) % f.roundMs;
        const float a = 6.2831853f * (float)at / (float)f.roundMs;
        const int out = i - f.count / 2;
        // no two on one line: each keeps its own height
        const int dx = f.apart ? 0 : out * kGap, dy = f.apart ? i * 5 % 7 : 3 * (out < 0 ? -out : out),
                  x = f.x + dx + (int)lroundf((float)f.rx * cosf(a)) - kWing / 2,
                  y = f.y + dy + (int)lroundf((float)f.ry * sinf(a)) - kHigh / 2;
        const uint32_t wing = (ms + (uint32_t)i * 610u) / f.wingMs;
        const int beat = wing / 4u % 8u < f.glides ? 1 : (int)(wing % 4u == 3u ? 1 : wing % 4u);
        const bool right = f.kind == HUMMINGBIRD || a > 3.1415927f;   // the way it is going
        cv.figure(x * Canvas::kPageArt, y * Canvas::kPageArt, kWing, kHigh, *sheet,
                  2 + (kWing + 2) * (f.kind * kWings + beat), kRow, f.c, f.lit, right ? Canvas::kMirror : 0);
    }
}

}   // namespace gfx

#endif
