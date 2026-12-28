#pragma once
#include <stdint.h>

// What BAD LINE does to each band of a piece, from its knobs alone: its page asks while the song stands still and
// nothing runs.
namespace fx {
namespace lane {
namespace badline {

enum Fate : uint8_t { OPEN, STUCK, LOST };
constexpr int kBands = 8;
struct Odds {
    float loss, stuck, together;
    uint32_t luck;
};
Odds odds(const int16_t* v);   // from the effect's values
Fate dealt(const Odds& o, int piece, int band);   // piece: which PIECE of four bars; band: 0 the lowest

}   // namespace badline
}   // namespace lane
}   // namespace fx
