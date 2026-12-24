#pragma once
#include <stdint.h>

// What BAD LINE does to each band of a piece, worked out from its knobs alone. The effect goes by it, and so does its page while the song stands still:
// then nothing runs that could be asked (LaneChain::level)
namespace fx {
namespace lane {
namespace badline {

enum Fate : uint8_t { OPEN, STUCK, LOST };
constexpr int kBands = 8;
struct Odds { float loss, stuck, together; uint32_t luck; };
Odds odds(const int16_t* v);              // from the effect's values
Fate dealt(const Odds& o, int piece, int band);   // piece: which PIECE of four bars; band: 0 the lowest

}  // namespace badline
}  // namespace lane
}  // namespace fx
