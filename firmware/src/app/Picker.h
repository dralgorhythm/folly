// How a page chooses what stands in a place of its own: a World's slot (app/modes/WorldMode.h). The names move with each click of the knob; the thing
// itself, its picture and its sound come together once the hand rests, so what is only passed on the way never starts. While it goes on it remembers what
// each thing it passed was set to, so going back loses nothing, and which one was there to begin with.
#pragma once
#include <stdint.h>

#include "app/Fmt.h"

namespace app {

// `Held`: what is remembered of a thing. kMost: how many things there may be, and 0 is nothing (EMPTY).
template <class Held, int kMost>
class Picker {
   public:
    static constexpr uint32_t kLandsMs = 150;   // after the last click

    bool on() const { return on_; }
    uint32_t visit() const { return on_ ? visits_ : 0; }   // its number: all of one is one step of UNDO
    uint32_t visitNow() const { return visits_ + !on_; }   // the one a turn now belongs to: its first turn is asked before it begins
    void begin(int place, const Held& h) {
        on_ = true;
        ++visits_;
        want_ = -1;
        has_ = 0;
        came_ = (int8_t)place;
        first_ = h;
        keep(place, h);
    }
    void end() { on_ = false; want_ = -1; }

    // What was there to begin with, as it was then, whatever has become of it since
    const Held* first() const { return on_ ? &first_ : nullptr; }
    int cameTo() const { return came_; }
    bool came(int place) const { return on_ && place == came_; }
    const Held* kept(int place) const { return on_ && has_ >> place & 1 ? &held_[place] : nullptr; }
    void keep(int place, const Held& h) { held_[place] = h; has_ |= 1u << place; }

    // The knob is at `place`; it lands there kLandsMs later (due), or when something else is about to happen
    void turn(int place, uint32_t now) { want_ = (int8_t)place; turnedAt_ = now; }
    bool turning() const { return want_ >= 0; }
    bool due(uint32_t now) const { return want_ >= 0 && now - turnedAt_ >= kLandsMs; }
    int at(int now) const { return want_ >= 0 ? want_ : now; }   // where the names are: ahead of what is there
    int land() { const int to = want_; want_ = -1; return to; }

   private:
    static_assert(kMost < 32, "a bit of has_ each, and one for nothing");
    Held held_[kMost + 1], first_;
    uint32_t has_ = 0, visits_ = 0, turnedAt_ = 0;
    int8_t came_ = 0, want_ = -1;
    bool on_ = false;
};

// The choices a picker's names go through (gfx/Names.h pick): how many, which is on (-1: none), and which the player came with (-1: not among them)
struct Choices { int n = 0, on = -1, came = -1; };

template <int N> void countTag(Str<N>& tag, int at, int n) { tag.num(at).add(" OF ").num(n); }

}  // namespace app
