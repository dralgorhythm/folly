// How a page chooses what stands in a place (a World's slot). The names move with each click; the thing starts only
// once the hand rests. It remembers what each thing it passed was set to, so going back loses nothing.
#pragma once
#include <stdint.h>

#include "app/Fmt.h"

namespace app {

// kMost: how many things there may be; 0 is EMPTY.
template <class Held, int kMost>
class Picker {
   public:
    static constexpr uint32_t kLandsMs = 150;   // after the last click

    bool on() const { return on_; }
    uint32_t visit() const { return on_ ? visits_ : 0; }   // all of one is one step of UNDO
    uint32_t visitNow() const { return visits_ + !on_; }   // the visit a turn now belongs to, asked before begin()
    void begin(int place, const Held& h) {
        on_ = true;
        ++visits_;
        want_ = -1;
        has_ = 0;
        came_ = (int8_t)place;
        first_ = h;
        keep(place, h);
    }
    void end() {
        on_ = false;
        want_ = -1;
    }

    // As it was then.
    const Held* first() const { return on_ ? &first_ : nullptr; }
    int cameTo() const { return came_; }
    bool came(int place) const { return on_ && place == came_; }
    const Held* kept(int place) const { return on_ && has_ >> place & 1 ? &held_[place] : nullptr; }
    void keep(int place, const Held& h) {
        held_[place] = h;
        has_ |= 1u << place;
    }

    // The caller lands it kLandsMs later (due), or when something else is about to happen.
    void turn(int place, uint32_t now) {
        want_ = (int8_t)place;
        turnedAt_ = now;
    }
    bool turning() const { return want_ >= 0; }
    bool due(uint32_t now) const { return want_ >= 0 && now - turnedAt_ >= kLandsMs; }
    int at(int now) const { return want_ >= 0 ? want_ : now; }   // ahead of what is there
    int land() {
        const int to = want_;
        want_ = -1;
        return to;
    }

   private:
    static_assert(kMost < 32, "a bit of has_ each, and one for nothing");
    Held held_[kMost + 1], first_;
    uint32_t has_ = 0, visits_ = 0, turnedAt_ = 0;
    int8_t came_ = 0, want_ = -1;
    bool on_ = false;
};

// For gfx/Names.h pick: how many, which is on, and which the player came with (-1: none).
struct Choices {
    int n = 0, on = -1, came = -1;
};

template <int N>
void countTag(Str<N>& tag, int at, int n) {
    tag.num(at).add(" OF ").num(n);
}

}   // namespace app
