#ifndef __APP_MODES_CREDITSMODE_H
#define __APP_MODES_CREDITSMODE_H

#include "app/Panel.h"
#include "app/Thanks.h"
#include "app/modes/ModeController.h"

namespace app {

// CREDITS (app/Thanks.h, gfx::drawThanks): the word folly, then a bubble and a paper boat per thank-you, by themselves
// or sent by THANKS or three bars. The bubbles come five to a round, on the knock's own rhythm, and each stays a round.
// A boat stays out until the page is opened again.
class CreditsMode final : public ModeController {
   public:
    enum Tag : int16_t { Who = B::Mode };
    struct Bubble {
        int8_t who = -1;   // of kThanks; -1: none
        uint32_t at = 0, goes = 0;
        uint32_t ageMs(uint32_t now) const { return (int32_t)(now - at) > 0 ? now - at : 0; }
        uint32_t leftMs(uint32_t now) const { return (int32_t)(goes - now) > 0 ? goes - now : 0; }
    };

    explicit CreditsMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override { out[0] = Bind::of(Who); }
    bool describe(const Bind& b, int, Cell& c) const override {
        if (b.id != Who) return false;
        c.label.add("THANKS");
        c.value.add(who_ < 0 ? kThanksTitle.knob : kThanks[who_].knob);
        c.bar = (float)(who_ + 1) / (float)kThankCount;
        return true;
    }
    bool place(const Bind& b, int& value, int& lo, int& hi) const override {
        if (b.id != Who) return false;
        value = who_ + 1;
        lo = 0;
        hi = kThankCount;
        return true;
    }
    bool apply(const Bind& b, int d) override {
        if (b.id != Who) return false;
        go(clampi(who_ + d, -1, kLast), p_.clock().nowMs());
        return true;
    }

    bool key(Key k) override {
        if (k != Key::Ok || p_.ps.shift) return false;
        go(clampi(who_ + 1, 0, kLast), p_.clock().nowMs());
        p_.dirty();
        return true;
    }

    void entered(uint32_t now) {
        for (Bubble& b : bubbles_) b = {};
        who_ = far_ = -1;
        since_ = partAt_ = now;
    }
    void tick(uint32_t now) {
        const uint32_t wait = who_ < 0 ? kTitleMs : who_ < kLast ? gapMs(who_) : 0;
        if (!wait) return;
        if (who_ >= 0 && now - since_ + kClearMs >= wait && kThanks[who_ + 1].part != kThanks[who_].part)
            clear(kThanks[who_ + 1].part, now);
        if (now - since_ < wait) return;
        const uint32_t due = since_ + wait;
        go(who_ + 1, now);
        if (now - due < kStepMs) since_ = due;   // the rhythm holds, whenever the frames come
    }
    int who() const { return who_; }   // the newest, of kThanks; -1: the title
    uint32_t whoMs(uint32_t now) const { return now - since_; }
    uint32_t partMs(uint32_t now) const { return now - partAt_; }
    const Bubble& bubble(int place) const { return bubbles_[place]; }
    bool out(int boat) const { return boat <= far_; }
    bool allOut() const { return far_ == kLast; }
    uint32_t outMs(int boat, uint32_t now) const {
        return (int32_t)(now - wentAt_[boat]) > 0 ? now - wentAt_[boat] : 0;
    }

   private:
    static constexpr int kLast = kThankCount - 1;
    // three knocks and two, in sixteenths of a round
    static constexpr uint32_t kStepMs = 312, kRoundMs = 16 * kStepMs, kHits[kThanksAtOnce + 1] = {0, 3, 6, 10, 12, 16};
    static constexpr uint32_t kTitleMs = 2600, kBreathMs = 1800;   // a breath before each part
    static constexpr uint32_t kClearMs = 700;   // the last part makes way for the next
    static constexpr uint32_t kApartMs = 300;   // boats, however fast THANKS is turned

    static constexpr uint32_t gapMs(int i) {
        return (kHits[i % kThanksAtOnce + 1] - kHits[i % kThanksAtOnce]) * kStepMs +
            (kThanks[i].part != kThanks[i + 1].part ? kBreathMs : 0);
    }
    void go(int to, uint32_t now) {
        if (to == who_) return;
        const ThankPart was = who_ < 0 ? ThankPart::You : kThanks[who_].part;
        if (to < who_)
            for (Bubble& b : bubbles_)
                if (b.who >= to) b = {};
        for (int i = to > who_ ? who_ + 1 : to; i <= to; ++i)
            if (i >= 0) pop(i, now);
        who_ = (int8_t)to;
        since_ = now;
        if (to < 0 || kThanks[to].part != was) partAt_ = now;
    }
    // The bubbles of other parts go. How long until they have.
    uint32_t clear(ThankPart but, uint32_t now) {
        uint32_t left = 0;
        for (Bubble& b : bubbles_) {
            if (b.who < 0 || kThanks[b.who].part == but) continue;
            if (b.leftMs(now) > kClearMs) b.goes = now + kClearMs;
            left = b.leftMs(now) > left ? b.leftMs(now) : left;
        }
        return left;
    }
    void pop(int i, uint32_t now) {
        const uint32_t left = clear(kThanks[i].part, now), at = i == kLast ? now + left : now;
        bubbles_[i == kLast ? kThanksAtOnce : i % kThanksAtOnce] = {(int8_t)i, at, at + kRoundMs};
        if (i <= far_) return;
        const uint32_t next = far_ < 0 ? now : wentAt_[far_] + kApartMs;
        wentAt_[i] = (int32_t)(next - now) > 0 ? next : now;
        far_ = (int8_t)i;
    }

    Panel& p_;
    Bubble bubbles_[kThankPlaces];
    int8_t who_ = -1, far_ = -1;   // the newest bubble; the last boat that is out
    uint32_t since_ = 0, partAt_ = 0, wentAt_[kThankCount] = {};
};

}   // namespace app

#endif
