// The knock: Folly plays a rhythm, waits, and answers the one a player plays back. This is the listening and the answering, in milliseconds
// from the main loop; the page that is open says what hits it and plays and draws what comes out (Knock::tick).
//
//  - Only one plays at a time: a hit by hand stops the far side in the middle of its own.
//  - An answer is the rhythm that was played with another ending, so it is neither a loop nor an echo. The same rhythm always gets the same answer.
//  - It knocks a few times by itself, then keeps quiet until somebody plays.
#pragma once

#ifndef DBOY_KNOCK
#define DBOY_KNOCK 0   // staged (docs/BOARD_TESTING.md)
#endif

#ifndef DBOY_FINDS
#define DBOY_FINDS 0
#endif
#define DBOY_PORCH (DBOY_KNOCK && DBOY_FINDS)   // what the shore shows once everything is found: it takes both

#if DBOY_KNOCK
#include <stdint.h>

#include "app/Fmt.h"

namespace app {

struct Rhythm {
    static constexpr int kMax = 16;   // the most it holds; of a longer one, the last hits
    struct Hit { uint16_t at; uint8_t lane, vel; bool added; };   // `at`: ms from the first; `added`: a hit the answer adds to yours, for the page to show as the far side's own
    uint8_t n = 0;
    Hit hit[kMax] = {};

    void add(uint32_t at, uint8_t lane, uint8_t vel, bool added = false);   // at or after the last one; the first one's `at` is taken as 0
    int gap(int i) const { return hit[i + 1].at - hit[i].at; }
    int pulse() const;   // the shortest gap that is meant as one, ms

    // As it lies on the card for whoever switches it on next (MY FOLLY/KNOCK.TXT): NEXT, or HEARD once somebody has heard it, then a line a hit: ms, lane, how hard
    static constexpr int kText = 6 + kMax * 13;   // the word, and "65535 10 127" a hit, each with its line end
    void print(Str<kText + 1>& o, bool heard) const;
    bool parse(const char* t, bool& heard);   // false, and empty: a line of it does not read
};
Rhythm answerTo(const Rhythm& r);

class Knock {
   public:
    enum class Who : uint8_t { Nobody, Far, You };
    static constexpr uint32_t kShortestWait = 450, kLongestWait = 1200;   // how long after your last hit it is the far side's turn, ms
    static constexpr uint32_t kAgain = 4800;   // from one knock of its own to the next, ms
    static constexpr int kKnocks = 3;          // how often it knocks unasked

    void open(uint32_t now, const Rhythm& first);   // the page opens: `first` is what it knocks
    void close() { open_ = false; who_ = Who::Nobody; }
    void hit(uint32_t now, uint8_t lane, uint8_t vel);
    const Rhythm::Hit* tick(uint32_t now);   // the far side's next hit that is due, or nullptr: ask until it is
    Who turn() const { return who_; }
    const Rhythm& heard() const { return yours_; }   // what you played last

   private:
    void play(uint32_t from) { from_ = from; next_ = 0; }
    Rhythm first_, yours_, far_;
    uint32_t from_ = 0, yoursFrom_ = 0, last_ = 0;   // where far_ and yours_ start, and your last hit
    uint8_t next_ = 0, left_ = 0;                    // far_'s next hit; knocks left
    Who who_ = Who::Nobody;
    bool open_ = false;
};

}  // namespace app
#endif
