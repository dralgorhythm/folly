// Folly plays a rhythm, waits, and answers the one a player plays back, in ms from the main loop; the page plays and
// draws it. A hit by hand stops the far side. The same rhythm always gets the same answer. It knocks kKnocks times
// unasked, then keeps quiet.
#pragma once

#include <stdint.h>

#include "app/Fmt.h"

namespace app {

struct Rhythm {
    static constexpr int kMax = 16;   // of a longer one, the last hits
    // `at`: ms from the first; `added`: the far side's own
    struct Hit {
        uint16_t at;
        uint8_t lane, vel;
        bool added;
    };
    uint8_t n = 0;
    Hit hit[kMax] = {};

    // not before the last one; the first one's `at` becomes 0
    void add(uint32_t at, uint8_t lane, uint8_t vel, bool added = false);
    int gap(int i) const { return hit[i + 1].at - hit[i].at; }
    int pulse() const;   // the shortest gap meant as one, ms

    // MY FOLLY/KNOCK.TXT: NEXT, or HEARD once somebody has heard it, then a line a hit: ms, lane, velocity
    static constexpr int kText = 6 + kMax * 13;   // the word, then "65535 10 127" and a line end a hit
    bool parse(const char* t);   // false, and empty: a line of it does not read
};
Rhythm answerTo(const Rhythm& r);

class Knock {
   public:
    enum class Who : uint8_t { Nobody, Far, You };
    // ms from your last hit to the far side's turn
    static constexpr uint32_t kShortestWait = 450, kLongestWait = 1200;
    static constexpr uint32_t kAgain = 4800;   // ms between its own knocks
    static constexpr int kKnocks = 3;

    void open(uint32_t now, const Rhythm& first);
    void close() {
        open_ = false;
        who_ = Who::Nobody;
    }
    void hit(uint32_t now, uint8_t lane, uint8_t vel);
    const Rhythm::Hit* tick(uint32_t now);   // the next hit due, or nullptr: call until it is
    Who turn() const { return who_; }
    const Rhythm& heard() const { return yours_; }

   private:
    void play(uint32_t from) {
        from_ = from;
        next_ = 0;
    }
    Rhythm first_, yours_, far_;
    uint32_t from_ = 0, yoursFrom_ = 0, last_ = 0;   // where far_ and yours_ start; your last hit
    uint8_t next_ = 0, left_ = 0;   // far_'s next hit; knocks left
    Who who_ = Who::Nobody;
    bool open_ = false;
};

}   // namespace app
