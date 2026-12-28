#ifndef __APP_TOASTCENTER_H
#define __APP_TOASTCENTER_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"

// One message at a time: a new one replaces it, a `then` waits, an `owed` one is never dropped by a say. Times are ms,
// wrap-safe. Main loop only.
namespace app {

class ToastCenter {
   public:
    static constexpr uint32_t kToastMs = 1100, kFlashMs = 900;

    void say(const ToastMsg& m, uint32_t now) {
        toastInto(toast_, m);
        toastUntil_ = now + kToastMs;
        stays_ = toastStaysUp(m.id);
        ofPage_ = toastOfPage(m.id);
        int kept = 0;
        for (int i = 0; i < waiting_; ++i)
            if (next_[i].owed) next_[kept++] = next_[i];
        waiting_ = kept;
    }
    // Call on a key press or a knob turn: an error has been read.
    void pressed() {
        if (stays_) drop();
    }
    // A question ends at `until`, with the time to answer it.
    void hold(uint32_t until) {
        toastUntil_ = until;
        stays_ = false;
    }
    bool holds(uint32_t until) const { return toastUntil_ == until; }   // its words still show
    void drop() {
        toast_.clear();
        stays_ = false;
    }
    // Call when another page opens: a name goes with its page.
    void turned() {
        if (ofPage_) {
            drop();
            ofPage_ = false;
        }
    }
    // `m` after the toast showing. A later say() drops it unless it is `owed`. With no room left the one that waited
    // longest goes.
    void then(const ToastMsg& m, bool owed = false) {
        if (waiting_ == kWaiting) shift();
        auto& n = next_[waiting_++];
        toastInto(n.text, m);
        n.owed = owed;
        n.stays = toastStaysUp(m.id);
    }
    // Null: none.
    const char* toast(uint32_t now) const {
        return toast_.empty() || (!stays_ && (int32_t)(now - toastUntil_) >= 0) ? nullptr : toast_.c_str();
    }

    void flash(int lane, uint32_t now) {
        flashLane_ = lane;
        flashUntil_ = now + kFlashMs;
    }
    bool laneFlashing(int lane, uint32_t now) const { return flashLane_ == lane && (int32_t)(now - flashUntil_) < 0; }
    bool anyFlashing(uint32_t now) const { return flashLane_ >= 0 && laneFlashing(flashLane_, now); }
    int flashLeftMs(int lane, uint32_t now) const { return laneFlashing(lane, now) ? (int)(flashUntil_ - now) : 0; }

    // True once each time the toast or the flash started or ran out.
    bool changed(uint32_t now) {
        if (waiting_ && !toast(now)) {
            toast_ = next_[0].text;
            stays_ = next_[0].stays;   // an error that waited still stays until the next press
            ofPage_ = false;
            toastUntil_ = now + kToastMs;
            shift();
            toastShown_ = true;
            flashShown_ = anyFlashing(now);
            return true;
        }
        const bool toastNow = toast(now) != nullptr, flashNow = anyFlashing(now);
        if (toastNow == toastShown_ && flashNow == flashShown_) return false;
        toastShown_ = toastNow;
        flashShown_ = flashNow;
        return true;
    }

   private:
    static constexpr int kWaiting = 4;
    void shift() {
        --waiting_;
        for (int i = 0; i < waiting_; ++i) next_[i] = next_[i + 1];
    }
    Str<96> toast_;
    struct {
        Str<96> text;
        bool owed = false, stays = false;
    } next_[kWaiting];
    int waiting_ = 0;
    uint32_t toastUntil_ = 0;
    bool stays_ = false;   // an error
    bool ofPage_ = false;   // a page's own word
    int flashLane_ = -1;
    uint32_t flashUntil_ = 0;
    bool toastShown_ = false, flashShown_ = false;
};

}   // namespace app

#endif
