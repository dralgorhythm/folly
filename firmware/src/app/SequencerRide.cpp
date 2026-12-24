// RIDE and HANDS (C2, worlds/World.h; staged as DBOY_RIDE): the lanes that read their steps in a World's order, and the keys a hand holds on that World's page.
// Once a step, or once a key: a file of its own, compiled for size
#include "app/Sequencer.h"

#if DBOY_RIDE
namespace app {
void WorldSlots::hold(int s, const worlds::Hand& h) { slots_[s].slot.hand = home_[s].slot.hand = h; }

uint32_t Sequencer::ridersOf(int s) const {
    const Ground& g = ground();
    uint32_t lanes = 0;
    for (int li = 0; li < kLanes; ++li) lanes |= (uint32_t)(rideOf(g.lanes[li]) == s + 1) << li;
    return lanes;
}

void Sequencer::askRide(core::Tick line) {
    uint32_t away = 0;
    rode_ = twice_ = 0;
    ridePat_ = tp_.pat;
    for (int s = 0; s < cap::kWorldSlots; ++s) {   // (asked afresh on every line: what was asked a step ahead may have changed, and a step read early is not read again)
        if (fingers_[s].due) {
            takeHand(s, line);
            early_ &= (uint16_t)~ridersOf(s);   // (as in rideAgain)
        }
        for (int k = 0; k < 2; ++k) ride_[s][k] = worlds_.ride(s, line + (core::Tick)k * cap::kTicksPerStep);   // count-ok: this line and the next
        away |= (ride_[s][0] & 0xffu) << 8 * s;   // count-ok: a byte a slot
    }
    tp_.rideAway = (uint16_t)away;
}

int Sequencer::ridden(int li, uint32_t place, int k, const Phrase* ph) {
    const LaneHead& h = gr_->lanes[li];
    const uint32_t a = ride_[rideOf(h) - 1][k], len = h.len, bit = 1u << li, from = riddenPlace(place, a & worlds::kRideStep, gr_->bars * (uint32_t)cap::kStepsPerBar);
    twice_ = (uint16_t)(a & worlds::kRideTwice ? twice_ | bit : twice_ & ~bit);
    if (!k) {
        rode_ |= (uint16_t)bit;
        const uint32_t n = a >> worlds::kRideHeldAt, beat = from - from % cap::kStepsPerBeat;
        for (uint32_t j = 0; n && j < n + cap::kStepsPerBeat; ++j) {   // the piece's own steps, then its beat's
            const uint32_t at = j >= n ? beat + j - n : a & worlds::kRideBack ? from - j : from + j;
            const int i = (int)(at % len);
            if (ph ? stepOn(ph->steps[(h.rotate + i) % ph->len]) : app::stepPlays(*gr_, li, i, energy_ >= EN_LIFT)) return j < n ? (int)(from % len) : i;
        }
    }
    return (int)(from % len);
}

// How far `at` is into the step that plays: 0 on its line, 1 on the next
double Sequencer::intoStep(uint64_t at) const {
    const uint32_t g = (uint32_t)tp_.gstep;
    const double s0 = ticks_.sampleOfStep(g), s1 = ticks_.sampleOfStep(g + 1);
    return s1 > s0 ? ((double)at - s0) / (s1 - s0) : 0.0;
}

// PLAY: what is down plays from the first line
void Sequencer::handsAtPlay() {
    for (int16_t& at : loopNext_) at = kNowhere;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        Fingers& f = fingers_[s];
        worlds_.hold(s, worlds::Hand{});
        f.keys = f.down;
        f.due = f.down != 0;
    }
}

// A lane key on the page of a world that has them, down or up. It counts from the next line, or from the one just gone when that is hardly over
void Sequencer::handKey(const LiveHit& h, uint64_t at) {
    using worlds::Hand;
    const int s = h.lane - LiveHit::kHands, key = h.key - Hand::kKeys;
    if (key >= 0) { if (!h.up) worlds_.press(s, (uint8_t)(1u << key)); return; }
    Fingers& f = fingers_[s];
    const bool runs = running_ && tp_.gstep >= 0;
    const int into = runs ? (int)(intoStep(at) * cap::kTicksPerStep) : worlds::kLateKey;
    const bool late = into < worlds::kLateKey;
    uint32_t down = 0, mine = h.key + 1u;
    int n = 0;
    for (uint32_t k = f.down; k; k >>= 4) if ((k & 15) != mine) { down |= (k & 15) << n; n += 4; }   // count-ok: a nibble a key
    // A second finger a moment later: the line has been played again, and is not once more. The first door has the first turn then, as was heard
    if (!h.up) {
        f.fresh = true;
        down = down && late && (rode_ & kPlayedAgain) ? down | mine << n : down << 4 | mine;
    } else if (down == f.down) return;
    f.down = down;
    if (!runs) { handsAtPlay(); return; }
    const core::Tick line = core::tickOf((uint32_t)tp_.gstep, 0);
    Hand held = worlds_.hand(s);
    if (down) {
        f.keys = down;
        f.due = down != held.keys || held.let != Hand::kHeld;   // (not one that came and went between two lines)
        f.fresh &= f.due;
        if (!f.due || !late) return;
        takeHand(s, line);
    } else {
        if (f.due && f.fresh) return;   // (let go again before its line came: one turn)
        f.due = false;                  // (the last of several let go together: what waited was only the others' going)
        const core::Tick let = line + (core::Tick)into - worlds::kLateKey;   // (let go a little after a line, it was meant for that line)
        if (let < held.from && !f.tap) held = f.was;
        held.let = let < held.from ? held.from : let;
        worlds_.hold(s, held);
    }
    if (late) again_ |= (uint8_t)(1u << s);
}

void Sequencer::takeHand(int s, core::Tick line) {
    Fingers& f = fingers_[s];
    const worlds::Hand held = worlds_.hand(s);
    const bool again = held.from == line;
    if (!again) f.was = held;
    f.tap = f.fresh || (again && f.tap);
    worlds_.hold(s, worlds::Hand{f.keys, line, f.down ? worlds::Hand::kHeld : line});
    f.due = f.fresh = false;
}

// The order changed on the line just gone (HANDS): the lanes that ride and read another step now play the line again, from here. One dear thing of its own in a
// block (process). To PRINT and to a World that hears them it is one line, played once.
void Sequencer::rideAgain(uint32_t nowMs) {
    if (ridePat_ != tp_.pat) return;   // (a Ground's last step, and the next one has its place)
    const uint32_t heard = heardLanes_, rode = rode_;
    const core::Tick line = core::tickOf((uint32_t)tp_.gstep, 0);
    uint16_t was[cap::kWorldSlots][2];
    memcpy(was, ride_, sizeof was);
    askRide(line);
    uint32_t lanes = 0, riders = 0, back = 0, ahead = 0;   // who has another step on this line, and who on this one or, read ahead, on the next; both with those who follow them
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        if (!(again_ >> s & 1)) continue;
        const uint32_t of = ridersOf(s);
        const auto other = [&](int k) { return ((was[s][k] ^ ride_[s][k]) & (worlds::kRideStep | worlds::kRideBack)) != 0; };
        if (other(0) && !(rode & kPlayedAgain)) lanes |= of & rode;   // (else what sounds is right)
        if (other(1)) riders |= of & early_;
    }
    riders |= lanes;
    for (int li = 0; li < kLanes; ++li) {
        const uint32_t with = 1u << li | followers_[li];
        if (lanes >> li & 1) {
            back |= with;
            loopNext_[li] = kNowhere;
        }
        if (riders >> li & 1) ahead |= with;
    }
    // what they had queued from the line on goes, or from the next one where this one stands, and what has begun on it ends
    for (int i = q_.count(); i-- > 0;) {
        Ev& e = q_.at(i);
        const uint32_t bit = 1u << e.note.lane;
        if (e.fx) continue;
        if (e.start) { if ((e.from > line_ ? ahead : back) & bit && e.rule == OnStep && !(e.ghost & ~kLights)) { forget(e); removeAt(i); if (i < q_.count()) ++i; } }   // (another stands there now)
        else if (back & bit && e.rule == After && e.from >= line_) { e.rule = Fixed; e.at = clock_; }
    }
    q_.reorder();
    for (int li = 0; li < kLanes && ring_; ++li) if (ahead >> li & 1) ring_->again(li, line, back >> li & 1 ? HitRing::kSpare : 1);
    rode_ = (uint16_t)(lanes ? rode | kPlayedAgain : rode);
    heardEarly_ |= early_ & riders;   // (a World has heard the next line's step, which now is not to be)
    early_ = (uint16_t)((early_ & ~riders) | (riders & ~lanes));   // (as step() has it: they have played this line)
    heardLanes_ = 0;                  // (and it hears this one once)
    const bool turned = tp_.pstep == 0;   // (its last step, and it goes round: that step is still of the pass before)
    groundPass_ -= turned;
    stepLanes((uint32_t)tp_.gstep, line_, tp_.shownStep, riders, nowMs);
    groundPass_ += turned;
    heardLanes_ = heard;
}

}   // namespace app
#endif
