#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "app/Ui.h"

// A player's two hands, at random and at a player's speed (issue #1776): lane keys, knobs, TEMP, FILL, throws, STEP, a World's doors, songs loaded, saved
// and changed while they play, takes, the break, FINDS, UNDO, a lane played from its keys. The seed alone says what they do, whatever the panel answers, so what a board did in a part
// of its log is played again on a host (tests/board/test_session_views.cpp). The heavier play, with a card pulled and MIDI in, is tests/play/test_long_play.cpp.
namespace board {

class RandomHands {
   public:
    static constexpr uint32_t kEveryMs = 40;   // a press, a turn or a wait each

    void begin(uint32_t seed) {   // in place: a copy of the plan is 300 B of the main loop's stack
        rng_ = seed * 2654435761u + 1u;   // count-ok: Knuth's multiplier
        done_ = 0;
        keys_ = 0;
        lanes_ = 0;
        at_ = count_ = waits_ = 0;
    }
    void step(app::Ui& ui, app::Transport& tp);   // every kEveryMs
    void letGo(app::Ui& ui);                      // every key that is down goes up
    uint32_t done() const { return done_; }       // presses and turns so far

   private:
    enum class Do : uint8_t { Wait, Down, Up, LaneDown, LaneUp, Turn, Again, Play, Stop };   // Again: OK once more, if the panel asks. Play, Stop: only if it isn't
    struct Act { Do what; uint8_t at; int8_t n; };
    static constexpr int kActs = 96;   // the longest gesture, with room
    struct Gesture { uint8_t weight; void (RandomHands::*plan)(); };
    static const Gesture kGestures[];

    int roll(int n) { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return (int)((rng_ >> 8) % (uint32_t)n); }   // count-ok: xorshift32
    void add(Do what, int at = 0, int n = 0) { if (count_ < kActs) acts_[count_++] = {what, (uint8_t)at, (int8_t)n}; }
    void wait(int n) { add(Do::Wait, 0, n); }
    void down(app::Key k) { add(Do::Down, (int)k); }
    void up(app::Key k) { add(Do::Up, (int)k); }
    void tap(app::Key k) { down(k); up(k); }
    void shifted(app::Key k) { down(app::Key::Shift); tap(k); up(app::Key::Shift); }
    void lane(int l, int hold = 0) { add(Do::LaneDown, l); if (hold) wait(hold); add(Do::LaneUp, l); }
    void turns(int knob, int events, int by) { for (int i = 0; i < events; ++i) add(Do::Turn, knob, by); }
    app::Key page();

    // what hands do
    void playLanes(); void holdLanes(); void turnKnobs(); void temp(); void fill(); void withKey(); void steps(); void doors(); void loadSong(); void saveSong();
    void sounds(); void deck(); void round(); void take(); void theBreak(); void finds(); void undo(); void stopAndGo(); void playKeys(); void anyKeys(); void rest();

    void act(app::Ui& ui, app::Transport& tp, const Act& a);

    uint32_t rng_ = 1, done_ = 0;
    uint64_t keys_ = 0;     // down now, a bit each
    uint16_t lanes_ = 0;
    int at_ = 0, count_ = 0, waits_ = 0;
    Act acts_[kActs];
};

}  // namespace board
