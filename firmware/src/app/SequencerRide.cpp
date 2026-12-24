// RIDE and HANDS (C2, worlds/World.h; staged as DBOY_RIDE): the lanes that read their steps in a World's order, and the keys a hand holds on that World's page.
// Once a step, or once a key: a file of its own, compiled for size
#include "app/Sequencer.h"

#if DBOY_RIDE
namespace app {
void Sequencer::askRide(core::Tick line) {
    rode_ = 0;
    ridePat_ = tp_.pat;
    for (int s = 0; s < cap::kWorldSlots; ++s) {   // (asked afresh on every line: what was asked a step ahead may have changed, and a step read early is not read again)
        if (fingers_[s].due) {
            takeHand(s, line);
            for (int li = 0; li < kLanes; ++li) if (rideOf(head(li)) == s + 1) early_ &= (uint16_t)~(1u << li);   // (as in rideAgain)
        }
        ride_[s][0] = worlds_.ride(s, line);
        ride_[s][1] = worlds_.ride(s, line + cap::kTicksPerStep);
        tp_.rideAway[s] = (uint8_t)(ride_[s][0] & worlds::kRideStep);
    }
}

int Sequencer::ridden(int li, uint32_t place, int clock, int k, const Phrase* ph) {
    const LaneHead& h = head(li);
    const uint32_t a = ride_[rideOf(h) - 1][k], len = h.len, away = a & worlds::kRideStep, n = k ? 0 : a >> worlds::kRideHeldAt;
    if (!k) rode_ |= (uint16_t)(1u << li);
    if (!away && !n) return clock;
    const uint32_t from = riddenPlace(place, away, (uint32_t)groundLen()), beat = from - from % cap::kStepsPerBeat;
    const auto set = [&](uint32_t at) { const int i = (int)(at % len); return ph ? stepOn(ph->steps[(h.rotate + i) % ph->len]) : app::stepPlays(ground(), li, i, energy_ >= EN_LIFT); };
    uint32_t at = from;
    for (uint32_t j = 0; j < n + cap::kStepsPerBeat && n; ++j) {   // the piece's own steps, then its beat's
        at = j >= n ? beat + j - n : a & worlds::kRideBack ? from - j : from + j;
        if (set(at)) return (int)((j < n ? from : at) % len);
    }
    return away ? (int)(from % len) : clock;
}

// How far `at` is into the step that plays: 0 on its line, 1 on the next
double Sequencer::intoStep(uint64_t at) const {
    const uint32_t g = (uint32_t)tp_.gstep;
    const double s0 = ticks_.sampleOfStep(g), s1 = ticks_.sampleOfStep(g + 1);
    return s1 > s0 ? ((double)at - s0) / (s1 - s0) : 0.0;
}

// A lane key on the page of a world that has them, down or up. It counts from the next line, or from the one just gone when that is hardly over
void Sequencer::handKey(const LiveHit& h, uint64_t at) {
    using worlds::Hand;
    const int s = h.lane - LiveHit::kHands;
    if (h.key >= Hand::kKeys) { if (!h.up) worlds_.press(s, (uint8_t)(1u << (h.key - Hand::kKeys))); return; }
    Fingers& f = fingers_[s];
    uint32_t down = 0;
    int n = 0;
    for (uint32_t k = f.down; k; k >>= 4) if ((k & 15) != h.key + 1u) down |= (k & 15) << 4 * n++;   // count-ok: a nibble a key
    // A second finger a moment later: the line has been played again, and is not once more. The first door has the first turn then, as was heard
    const bool behind = down && (rode_ & kPlayedAgain) && running_ && intoStep(at) * cap::kTicksPerStep < worlds::kLateKey;
    if (!h.up) down = behind ? down | (h.key + 1u) << 4 * n : down << 4 | (h.key + 1u);
    else if (down == f.down) return;
    f.down = down;
    if (!running_ || tp_.gstep < 0) {   // (what is down at PLAY plays from its first line)
        worlds_.hold(s, Hand{});
        f = {down, down, down != 0, false};
        return;
    }
    const core::Tick line = core::tickOf((uint32_t)tp_.gstep, 0);
    const int into = (int)(intoStep(at) * cap::kTicksPerStep);
    Hand held = worlds_.hand(s);
    if (!down) {
        if (f.due) { f.up = true; return; }
        held.let = line + (core::Tick)into - worlds::kLateKey;   // (let go a little after a line, it was meant for that line)
        if (held.let < held.from) held.let = held.from;
        worlds_.hold(s, held);
    } else {
        const bool goesOn = down == held.keys && held.let == Hand::kHeld;   // (a key that came and went between two lines)
        f = {down, down, !goesOn, false};
        if (goesOn || into >= worlds::kLateKey) return;
        takeHand(s, line);
    }
    if (into < worlds::kLateKey) again_ |= (uint8_t)(1u << s);
}

void Sequencer::takeHand(int s, core::Tick line) {
    Fingers& f = fingers_[s];
    worlds_.hold(s, worlds::Hand{f.keys, line, f.up ? line : worlds::Hand::kHeld});
    f.due = false;
}

// The order changed on the line just gone (HANDS): the lanes that ride and read another step now play the line again, from here. One dear thing of its own in a
// block (process). To PRINT, to a World that hears them and to the bar's count of hits it is one line, played once.
void Sequencer::rideAgain(uint32_t nowMs) {
    if (ridePat_ != tp_.pat) return;   // (a Ground's last step, and the next one has its place)
    const uint32_t g = (uint32_t)tp_.gstep, heard = heardLanes_, ps = (uint32_t)tp_.shownStep;
    const bool turned = tp_.pstep == 0;   // (its last step, and it goes round: that step is still of the pass before)
    groundPass_ -= turned;
    uint16_t was[cap::kWorldSlots][2];
    memcpy(was, ride_, sizeof was);
    const uint16_t rode = rode_;
    askRide(core::tickOf(g, 0));
    const Ground& gr = ground();
    gr_ = &gr;
    uint32_t riders = 0, lanes = 0, back = 0, ahead = 0;   // who reads another step now, and who has it on this line; both with those who follow them
    for (int li = 0; li < kLanes; ++li) {
        const int s = rideOf(gr.lanes[li]) - 1;
        if (s < 0 || !(again_ >> s & 1)) continue;
        const auto other = [&](int k) { return ((was[s][k] ^ ride_[s][k]) & (worlds::kRideStep | worlds::kRideBack)) != 0; };
        const uint32_t bit = 1u << li, with = bit | followers_[li];
        if ((rode & (bit | kPlayedAgain)) == bit && other(0)) { lanes |= bit; back |= with; }
        else if (!(early_ & bit) || !other(1)) continue;   // (what sounds is right, and so is what was read ahead)
        riders |= bit;
        ahead |= with;
    }
    // what they had queued from the line on goes, or from the next one where this one stands, and what has begun on it ends
    for (int i = q_.count(); i-- > 0;) {
        Ev& e = q_.at(i);
        if (e.fx) continue;
        const uint32_t bit = 1u << e.note.lane;
        if (e.start) { if ((e.from > line_ ? ahead : back) & bit && e.rule == OnStep && !(e.ghost & ~kLights)) { forget(e); removeAt(i); if (i < q_.count()) ++i; } }   // (another stands there now)
        else if (back & bit && e.rule == After && e.from >= line_) { e.rule = Fixed; e.at = clock_; }
    }
    q_.reorder();
    for (int li = 0; li < kLanes; ++li)
        if (const int n = (ahead >> li & 1) && ring_ ? ring_->again(li, core::tickAt(line_), back >> li & 1 ? HitRing::kSpare : 1) : 0) { heardLanes_ &= ~(1u << li); barHits_[li] = (uint16_t)(barHits_[li] - n); }
    heardEarly_ |= early_ & riders;   // (a World has heard the next line's step, which now is not to be)
    rode_ = lanes ? rode | kPlayedAgain : rode;
    for (; lanes; lanes &= lanes - 1) {
        const int li = __builtin_ctz(lanes), clock = (int)(ps % gr.lanes[li].len), mode = sliceMode(li);
        const Phrase* ph = gr.lanes[li].source == SRC_PHRASE ? phraseFor(li, ps) : nullptr;
        const int i = ridden(li, ps, clock, 0, ph), micro = stepAt(gr, li, i).micro;
        if (ph) phraseHits(li, *ph, i, ps, line_, mode, 0, nowMs);
        else if (gr.lanes[li].source != SRC_PHRASE) readEarly(li, i, mode, line_, micro > 0 ? micro : 0, ps, g - 1, energy_ >= EN_LIFT, tp_.cards.carded >> li & 1, nowMs);
    }
    groundPass_ += turned;
    dice_ = g;
    early_ &= (uint16_t)~riders;   // what was read ahead was the clock's: the hand's is played on its line
    heardLanes_ = heard;
}

}   // namespace app
#endif
