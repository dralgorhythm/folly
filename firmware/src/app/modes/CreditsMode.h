#ifndef __APP_MODES_CREDITSMODE_H
#define __APP_MODES_CREDITSMODE_H

#include "app/Panel.h"
#include "app/Thanks.h"
#include "app/modes/ModeController.h"

namespace app {

// CREDITS, the page after FINDS (app/Thanks.h, gfx::drawThanks): the word folly, then a paper boat for each thank-you. They go by themselves, one after another;
// THANKS or three bars sends one at once. One that is out stays out, until the page is opened again.
class CreditsMode final : public ModeController {
   public:
    enum Tag : int16_t { Who = B::Mode };
    static_assert(kThankCount <= 8, "a bit for each boat");

    explicit CreditsMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override { out[0] = Bind::of(Who); }   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int, Cell& c) const override {
        if (b.id != Who) return false;
        c.label.add("THANKS");
        c.value.add(who_ < 0 ? kThanksTitle.knob : kThanks[who_].knob);
        c.bar = (float)(who_ + 1) / (float)kThankCount;
        return true;
    }
    bool place(const Bind& b, int& value, int& lo, int& hi) const override {
        if (b.id != Who) return false;
        value = who_ + 1; lo = 0; hi = kThankCount;
        return true;
    }
    bool apply(const Bind& b, int d) override {
        if (b.id != Who) return false;
        thank(clampi(who_ + d, -1, kThankCount - 1), p_.clock().nowMs());
        return true;
    }

    bool key(Key k) override {   // three bars: the next boat ashore
        if (k != Key::Ok || p_.ps.shift) return false;
        for (int i = 0; i < kThankCount; ++i) if (!out(i)) { thank(i, p_.clock().nowMs()); break; }
        p_.dirty();
        return true;
    }

    void entered(uint32_t now) { who_ = -1; out_ = 0; since_ = lastAt_ = now; }
    void tick(uint32_t now) {   // the first that is still ashore, whichever were sent by hand
        if (whoMs(now) < kStaysMs) return;
        for (int i = 0; i < kThankCount; ++i) if (!out(i)) { thank(i, now); return; }
    }
    void thank(int boat, uint32_t now) {
        if (boat == who_) return;
        who_ = (int8_t)boat;
        since_ = now;
        if (boat < 0 || out(boat)) return;
        const uint32_t next = lastAt_ + kApartMs;   // one behind the other, however fast THANKS is turned
        wentAt_[boat] = lastAt_ = out_ && (int32_t)(next - now) > 0 ? next : now;
        out_ |= (uint8_t)(1u << boat);
    }
    int who() const { return who_; }          // whose name is up, of kThanks; -1: the title
    uint32_t whoMs(uint32_t now) const { return now - since_; }   // ... since when
    bool out(int boat) const { return out_ >> boat & 1; }
    uint8_t allOut() const { return out_; }   // a bit each
    uint32_t outMs(int boat, uint32_t now) const { return (int32_t)(now - wentAt_[boat]) > 0 ? now - wentAt_[boat] : 0; }

   private:
    static constexpr uint32_t kStaysMs = 6500;   // a name, if nobody turns on
    static constexpr uint32_t kApartMs = 300;
    Panel& p_;
    int8_t who_ = -1;
    uint8_t out_ = 0;                            // wentAt_ is set
    uint32_t since_ = 0, lastAt_ = 0, wentAt_[kThankCount] = {};
};

}  // namespace app

#endif
