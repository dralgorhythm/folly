// Where DECK's song page has its paper roll (gfx/pages/Row.cpp): which slot it keeps in sight, and the glide from one to the next. It stands at the slot
// picked. When the song moves to a slot whose sheet isn't whole on the screen, the roll glides to that one; picking a slot brings it back, until the
// song moves on.
#pragma once
#include <stdint.h>

namespace app {

class SongRoll {
   public:
    static constexpr int kSheetW = 288, kWide = 896, kMiddle = 304;   // px: a sheet, the window the roll shows, and where in it a slot kept in sight stands
    static constexpr uint32_t kGlideMs = 450;

    // How far a roll of n sheets is wound on, in px, to keep `slot` in sight: that one in the middle, and no gap at either end
    static int woundTo(int slot, int n) {
        const int most = n * kSheetW - kWide, at = slot * kSheetW - kMiddle;
        return most <= 0 || at < 0 ? 0 : at < most ? at : most;
    }
    static bool whole(int slot, int wound) { return slot * kSheetW >= wound && (slot + 1) * kSheetW <= wound + kWide; }

    // The page as it is drawn at `now`: n slots, the one picked, the one the song is in (-1: it isn't playing). How far the roll is wound on.
    int wound(int n, int picked, int playing, uint32_t now) {
        const bool opened = n_ < 0;
        if (opened || picked != picked_ || n != n_ || (playing < 0 && playing_ >= 0)) sight_ = picked;
        const int aim = woundTo(sight_, n);
        if (playing >= 0 && playing != playing_ && !whole(playing, aim)) sight_ = playing;
        n_ = n; picked_ = picked; playing_ = playing;
        const int to = woundTo(sight_, n);
        if (opened) at_ = to_ = to;
        else if (to != to_) { from_ = at_; to_ = to; since_ = now; }
        const uint32_t gone = now - since_;
        if (at_ != to_) {
            const int64_t t = gone < kGlideMs ? (int64_t)gone * 1024 / kGlideMs : 1024;   // sets off and arrives gently
            at_ = from_ + (int)((to_ - from_) * (t * t * (3 * 1024 - 2 * t) >> 20) / 1024);
        }
        return at_;
    }
    bool gliding() const { return at_ != to_; }
    void close() { *this = SongRoll(); }   // another page: the next time it stands where it should at once

   private:
    int n_ = -1, picked_ = 0, playing_ = -1, sight_ = 0;
    int at_ = 0, from_ = 0, to_ = 0;
    uint32_t since_ = 0;
};

}  // namespace app
