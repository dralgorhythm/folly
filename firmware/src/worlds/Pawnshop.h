// Pawnshop: it buys hits from the lane it hears, of a LIVE lane the sounds themselves, and plays them back where they
// stood in the bar. What is left there owes interest: it comes back more often every bar, until the term is up and all
// of it is called in. Playing into a LIVE lane pays.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace pawnshop {

enum Knob : uint8_t { kBuys, kRate, kTerm, kShelves };
enum Channel : uint8_t { kLow, kMiddle, kHigh, kAll, kChannels };
constexpr int kRows = 3, kOnRow = 3;

struct Thing {
    uint8_t name;   // C2 Input: a sound's name or a hit's height; 0: none
    uint8_t vel : 7, at4 : 1;   // at4 | at: its step in the bar
    uint8_t at : 3, kind : 5;   // kind: counts what a shelf bought, for the page
    int step() const { return at4 << 3 | at; }
};
struct State {
    Thing on[kRows][kOnRow];   // the oldest first, a gap has name 0
    Thing eye[kRows], bought[kRows];   // the bar's best so far; on the counter, till the bar line
    uint16_t owes[kRows][kOnRow];   // in 256ths: how often it comes back in a bar
    uint8_t since;   // steps since you were heard, saturates
    uint8_t age;   // quiet bars since the last calling in
    uint8_t rung[kRows];   // steps since each shelf sounded, saturates
    uint8_t which[kRows];   // the thing that did
    uint8_t kinds[kRows];
    uint8_t played : 1, called : 1;   // you, in this bar; this is the bar all is called in
    uint8_t fresh : kRows;   // the shelves that got something on this bar line, a bit each
    uint16_t yours[kRows];   // the steps of this bar you played, for the page, a bit each
    uint8_t named;   // the lane it hears gives names
    uint8_t low, high;   // else: the heights heard so far, from .. to
    uint8_t turn;   // else: hits so far in this bar
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Pawnshop state over the world cap");

extern const WorldDesc kDesc;
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);   // PawnshopFace.cpp

enum Preset : uint8_t { kPocketMoney, kShortNotice, kLongLease, kFlatFee, kPresets };
extern const WorldPreset kPreset[kPresets];

int stopAt(int knob, uint8_t value);
int stopsOf(int knob);
int percent(int stop);
int termBars(int stop);   // 0: never
int strikes(const State& s, int row, int i);   // in the bar that plays
int room(int shelves, int row);   // SHELVES, the low one first: how many of `row` play
bool falls(int n, int q);   // one of n strikes spread over a bar is on its q-th step

}   // namespace pawnshop
}   // namespace worlds
