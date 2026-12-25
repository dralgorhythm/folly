#ifndef __APP_TOASTCENTER_H
#define __APP_TOASTCENTER_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"

// The panel's transient feedback, split out of Ui: the toast line (one message at a time: a new one replaces the one showing, a `then` waits for it) and the lane
// flash (the one lane whose part has just been changed, lit for a moment). It owns the timing and nothing else: every call is given the
// time (Services::nowMs, in ms; wrap-safe) so the main loop's clock stays in one place and the unit runs on the host without Services.
// Main loop only.
namespace app {

class ToastCenter {
public:
    static constexpr uint32_t kToastMs = 1100, kFlashMs = 900;

    // Shows `m` (an entry of the toast table, app/Toasts.h) from `now`, replacing any toast showing.
    void say(const ToastMsg& m, uint32_t now) {
        toastInto(toast_, m);
        toastUntil_ = now + kToastMs;
        stays_ = toastStaysUp(m.id);
        ofPage_ = toastOfPage(m.id);
        next_.clear();
    }
    // A key pressed or a knob turned: an error has been read.
    void pressed() { if (stays_) drop(); }
    // A question ends with the time to answer it; `drop` takes the toast off.
    void hold(uint32_t until) { toastUntil_ = until; stays_ = false; }
    void drop() { toast_.clear(); stays_ = false; }
    // Another page opens: the name of a face or a row on the page before goes with it.
    void turned() { if (ofPage_) { drop(); ofPage_ = false; } }
    // `m` once the toast showing has run out (changed() puts it up): for a call with two things to tell. A later say() drops it.
    void then(const ToastMsg& m) { toastInto(next_, m); }
    bool waits() const { return !next_.empty(); }   // one of those has not been up yet
    // The toast showing, null when there is none (never said, or it has run out).
    const char* toast(uint32_t now) const { return toast_.empty() || (!stays_ && (int32_t)(now - toastUntil_) >= 0) ? nullptr : toast_.c_str(); }

    // Lights `lane` from `now`, replacing any flash running.
    void flash(int lane, uint32_t now) {
        flashLane_ = lane;
        flashUntil_ = now + kFlashMs;
    }
    bool laneFlashing(int lane, uint32_t now) const { return flashLane_ == lane && (int32_t)(now - flashUntil_) < 0; }
    bool anyFlashing(uint32_t now) const { return flashLane_ >= 0 && laneFlashing(flashLane_, now); }
    // How long `lane` has still to flash, 0: not flashing.
    int flashLeftMs(int lane, uint32_t now) const { return laneFlashing(lane, now) ? (int)(flashUntil_ - now) : 0; }

    // True once each time the toast or the flash has started or run out since the last call: the screen is to be redrawn.
    bool changed(uint32_t now) {
        if (!next_.empty() && !toast(now)) {
            toast_ = next_;
            stays_ = ofPage_ = false;
            toastUntil_ = now + kToastMs;
            next_.clear();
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
    Str<96> toast_, next_;
    uint32_t toastUntil_ = 0;
    bool stays_ = false;   // an error: until pressed()
    bool ofPage_ = false;  // a page's own word: until turned()
    int flashLane_ = -1;
    uint32_t flashUntil_ = 0;
    bool toastShown_ = false, flashShown_ = false;
};

}  // namespace app

#endif
